#include "include/kernel/native_app_health.h"
#if (defined(GXOS_SECURITY3H_HEALTH_DIAGNOSTIC) || defined(GXOS_SECURITY3H3_UI_DIAGNOSTIC)) && defined(GXOS_BARE_METAL) && !defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
#include "include/kernel/serial_debug.h"
#define HEALTH_LOG_TRANSITIONS 1
#endif

namespace kernel { namespace native_app_health {
namespace {
bool valid(Identity i) {
    return i.execution.runtimeId && i.execution.generation &&
        i.execution.slot < managed_execution::kMaximumRecords &&
        i.scheduler.runtimeId && i.scheduler.generation &&
        i.scheduler.slot >= native_scheduler::Runtime::kKernelTaskSlots &&
        i.scheduler.slot < native_scheduler::Runtime::kMaximumContexts;
}
bool same(Identity a, Identity b) {
    return a.execution.runtimeId == b.execution.runtimeId &&
        a.execution.generation == b.execution.generation &&
        a.execution.slot == b.execution.slot &&
        a.scheduler.runtimeId == b.scheduler.runtimeId &&
        a.scheduler.generation == b.scheduler.generation &&
        a.scheduler.slot == b.scheduler.slot;
}
void transition(SnapshotV1& s, State next, Reason reason) {
    if (s.state == next) return;
    s.previous = s.state;
    s.state = next;
    s.reason = reason;
    if (s.transitions != UINT32_MAX) ++s.transitions;
#if defined(HEALTH_LOG_TRANSITIONS)
    serial::puts("[SECURITY3H] runtimeId=0x");
    serial::put_hex64(s.identity.execution.runtimeId);
    serial::puts(" generation=0x"); serial::put_hex32(s.identity.execution.generation);
    serial::puts(" old=0x"); serial::put_hex32(static_cast<uint32_t>(s.previous));
    serial::puts(" state=0x"); serial::put_hex32(static_cast<uint32_t>(next));
    serial::puts(" reason=0x"); serial::put_hex32(static_cast<uint32_t>(reason));
    serial::puts(" progressTick=0x"); serial::put_hex64(s.lastProgressTick);
    serial::puts(" evaluationTick=0x"); serial::put_hex64(s.lastEvaluationTick);
    serial::puts(" deadline=0x"); serial::put_hex32(s.policy.deadlineTicks);
    serial::puts(" missed=0x"); serial::put_hex32(s.missedDeadlines);
    serial::putc('\n');
#endif
}
bool clock_ok(SnapshotV1& s, Clock c) {
    if (!c.available || c.tick == UINT64_MAX) {
        s.timingValid = false;
        transition(s, State::Indeterminate, Reason::ClockUnavailable);
        return false;
    }
    if (!s.timingValid) {
        s.timingValid = true;
        s.startTick = s.lastProgressTick = s.lastEvaluationTick = c.tick;
        s.missedDeadlines = s.recoveryObservations = 0;
        transition(s, State::Initializing, Reason::Started);
        return true;
    }
    if (c.tick < s.lastEvaluationTick || c.tick < s.lastProgressTick) {
        s.timingValid = false;
        transition(s, State::Indeterminate, Reason::ClockReversed);
        return false;
    }
    return true;
}
}
void Runtime::initialize() {
    if (m_initialized) return;
    for (uint32_t n = 0; n < kCapacity; ++n) m_records[n] = Record{};
    m_initialized = true;
}
Runtime::Record* Runtime::find(Identity i) {
    if (!m_initialized || !valid(i)) return nullptr;
    for (uint32_t n = 0; n < kCapacity; ++n)
        if (m_records[n].occupied && same(m_records[n].value.identity, i))
            return &m_records[n];
    return nullptr;
}
const Runtime::Record* Runtime::find(Identity i) const {
    if (!m_initialized || !valid(i)) return nullptr;
    for (uint32_t n = 0; n < kCapacity; ++n)
        if (m_records[n].occupied && same(m_records[n].value.identity, i))
            return &m_records[n];
    return nullptr;
}
Result Runtime::bind(Identity i, Policy p, Clock c) {
    if (!m_initialized) return Result::NotInitialized;
    if (!valid(i) || !p.id || !p.periodTicks || !p.deadlineTicks ||
        p.periodTicks > p.deadlineTicks || p.persistentMisses < 2 ||
        p.recoveryProgress < 2) return Result::InvalidArgument;
    if (find(i)) return Result::Duplicate;
    int slot = -1;
    for (uint32_t n = 0; n < kCapacity; ++n) {
        const Record& r = m_records[n];
        if (r.occupied && r.value.active &&
            (r.value.identity.execution.slot == i.execution.slot ||
             r.value.identity.scheduler.slot == i.scheduler.slot))
            return Result::Duplicate;
        if (slot < 0 && (!r.occupied || !r.value.active)) slot = static_cast<int>(n);
    }
    if (slot < 0) return Result::CapacityExhausted;
    Record& r = m_records[slot];
    r = Record{};
    r.occupied = true;
    SnapshotV1& s = r.value;
    s.version = 1; s.identity = i; s.policy = p; s.active = true; s.enabled = true;
    s.startTick = s.lastProgressTick = s.lastEvaluationTick = c.tick;
    s.timingValid = c.available && c.tick != UINT64_MAX;
    transition(s, State::Initializing, Reason::Started);
    if (!c.available || c.tick == UINT64_MAX)
        transition(s, State::Indeterminate, Reason::ClockUnavailable);
    return Result::Ok;
}
Result Runtime::progress(Identity i, uint64_t sequence, Clock c) {
    Record* r = find(i);
    if (!r) return Result::Stale;
    SnapshotV1& s = r->value;
    if (!s.active) return Result::Terminal;
    if (!clock_ok(s, c)) return Result::InvalidProgress;
    if (!sequence || sequence <= s.progressSequence) return Result::InvalidProgress;
    s.progressSequence = sequence;
    s.lastProgressTick = c.tick;
    s.missedDeadlines = 0;
    if (s.state == State::SuspectedStall || s.state == State::PersistentStall) {
        s.recoveryObservations = 1;
        transition(s, State::Recovered, Reason::Recovery);
    } else if (s.state == State::Recovered) {
        if (s.recoveryObservations < UINT8_MAX) ++s.recoveryObservations;
        if (s.recoveryObservations >= s.policy.recoveryProgress)
            transition(s, State::Responsive, Reason::Progress);
    } else {
        transition(s, State::Responsive, Reason::Progress);
    }
    return Result::Ok;
}
Result Runtime::evaluate(Identity i, Clock c) {
    Record* r = find(i);
    if (!r) return Result::Stale;
    SnapshotV1& s = r->value;
    if (!s.active) return Result::Terminal;
    if (!clock_ok(s, c)) return Result::Ok;
    if (c.tick - s.lastEvaluationTick < s.policy.periodTicks) return Result::Ok;
    s.lastEvaluationTick = c.tick;
    // Count distinct elapsed deadline windows, including delayed evaluations.
    uint64_t elapsed = (c.tick - s.lastProgressTick) / s.policy.deadlineTicks;
    if (!elapsed) return Result::Ok;
    s.missedDeadlines = elapsed > UINT8_MAX ? UINT8_MAX : static_cast<uint8_t>(elapsed);
    if (s.missedDeadlines >= s.policy.persistentMisses)
        transition(s, State::PersistentStall, Reason::RepeatedDeadline);
    else transition(s, State::SuspectedStall, Reason::Deadline);
    return Result::Ok;
}
Result Runtime::finish(Identity i, bool faulted) {
    Record* r = find(i);
    if (!r) return Result::Stale;
    if (!r->value.active) return Result::Terminal;
    r->value.active = false;
    transition(r->value, faulted ? State::Faulted : State::Completed, Reason::Lifecycle);
    return Result::Ok;
}
Result Runtime::query(Identity i, const managed_execution::Runtime& executions,
                      SnapshotV1* output) const {
    if (!output) return Result::InvalidArgument;
    const Record* r = find(i);
    if (!r) return Result::Stale;
    managed_execution::SnapshotV1 snapshot{};
    if (executions.query(i.execution, &snapshot) != managed_execution::Result::Ok)
        return Result::Unauthorized;
    *output = r->value;
    return Result::Ok;
}
Result Runtime::inspect(Identity i, SnapshotV1* out) const {
    if (!out) return Result::InvalidArgument;
    const Record* r = find(i);
    if (!r) return Result::Stale;
    *out = r->value;
    return Result::Ok;
}
Result Runtime::queryExecution(const managed_execution::Handle& h,
                               const managed_execution::Runtime& executions,
                               SnapshotV1* out) const {
    if (!out) return Result::InvalidArgument;
    for (uint32_t n = 0; n < kCapacity; ++n) {
        const auto& r = m_records[n];
        const auto& e = r.value.identity.execution;
        if (r.occupied && e.runtimeId == h.runtimeId && e.generation == h.generation && e.slot == h.slot)
            return query(r.value.identity, executions, out);
    }
    return Result::Stale;
}
} }
