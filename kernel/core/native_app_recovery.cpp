#include "include/kernel/native_app_recovery.h"

namespace kernel { namespace native_app_recovery {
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
bool live(State s) { return s == State::Pending || s == State::Acknowledged; }
bool clockValid(Clock c) { return c.available && c.tick != UINT64_MAX; }
}
void Runtime::initialize() {
    if (initialized) return;
    for (uint32_t n = 0; n < kCapacity; ++n) {
        bindings[n] = Binding{};
        records[n] = Record{};
    }
    nextId = 1;
    initialized = true;
}
bool Runtime::bound(Identity i) const {
    if (!initialized || !valid(i)) return false;
    for (uint32_t n = 0; n < kCapacity; ++n)
        if (bindings[n].occupied && same(bindings[n].target, i)) return true;
    return false;
}
Runtime::Record* Runtime::find(Handle h) {
    if (!initialized || !h.id || !h.generation || h.slot >= kCapacity) return nullptr;
    Record& r = records[h.slot];
    return r.occupied && r.value.handle.id == h.id &&
        r.value.handle.generation == h.generation ? &r : nullptr;
}
Result Runtime::bind(Identity i) {
    if (!initialized) return Result::NotInitialized;
    if (!valid(i)) return Result::InvalidArgument;
    int free = -1;
    for (uint32_t n = 0; n < kCapacity; ++n) {
        if (bindings[n].occupied &&
            (bindings[n].target.execution.slot == i.execution.slot ||
             bindings[n].target.scheduler.slot == i.scheduler.slot))
            return Result::Duplicate;
        if (!bindings[n].occupied && free < 0) free = static_cast<int>(n);
    }
    if (free < 0) return Result::CapacityExhausted;
    bindings[free] = Binding{true, i};
    return Result::Ok;
}
bool Runtime::update(Record& r, Clock c) {
    if (!live(r.value.state)) return false;
    SnapshotV1& s = r.value;
    if (!clockValid(c) || c.tick < s.lastObservedTick ||
        (s.acknowledgement != Ack::None && c.tick < s.acknowledgementTick)) {
        s.state = State::Indeterminate;
        return false;
    }
    s.lastObservedTick = c.tick;
    if (c.tick >= s.deadlineTick) { s.state = State::TimedOut; return false; }
    return true;
}
Result Runtime::request(Identity i, Action action, Clock c, uint64_t deadline,
                        const managed_execution::Runtime& executions, Handle* out) {
    return requestImpl(i, action, c, deadline, executions, out, false);
}
Result Runtime::requestFromKernel(Identity i, Action action, Clock c, uint64_t deadline,
                                  const managed_execution::Runtime& executions, Handle* out) {
    return requestImpl(i, action, c, deadline, executions, out, true);
}
Result Runtime::requestImpl(Identity i, Action action, Clock c, uint64_t deadline,
                            const managed_execution::Runtime& executions, Handle* out,
                            bool kernelCaller) {
    if (!initialized) return Result::NotInitialized;
    if (!out || !valid(i) || !clockValid(c) || deadline == UINT64_MAX ||
        deadline <= c.tick || deadline - c.tick > kMaximumDuration) return Result::InvalidArgument;
    const auto authorization = kernelCaller ? executions.authorizeKernelRecovery(i.execution)
                                            : executions.authorizeRecovery(i.execution);
    if (authorization == managed_execution::Result::Unauthorized) return Result::Unauthorized;
    if (authorization != managed_execution::Result::Ok) return Result::Unavailable;
    if (action != Action::SafeCheckpoint) return Result::Unsupported;
    if (!bound(i)) return Result::Unavailable;
    int free = -1;
    for (uint32_t n = 0; n < kCapacity; ++n) {
        Record& r = records[n];
        if (r.occupied && same(r.value.target, i) && live(r.value.state)) {
            if (update(r, c)) return Result::Duplicate;
        }
        if ((!r.occupied || !live(r.value.state)) && free < 0)
            free = static_cast<int>(n);
    }
    if (free < 0 || nextId == UINT64_MAX) return Result::CapacityExhausted;
    Record& r = records[free];
    uint32_t generation = r.occupied ? r.value.handle.generation : 0;
    if (generation == UINT32_MAX) return Result::CapacityExhausted;
    r = Record{};
    r.occupied = true;
    SnapshotV1& s = r.value;
    s.version = 1; s.target = i; s.action = action; s.state = State::Pending;
    s.handle = Handle{nextId++, generation + 1, static_cast<uint32_t>(free)};
    s.createdTick = s.lastObservedTick = c.tick; s.deadlineTick = deadline;
    *out = s.handle;
    return Result::Ok;
}
Result Runtime::poll(Identity current, Clock c, SnapshotV1* out) {
    if (!out) return Result::InvalidArgument;
    if (!bound(current)) return Result::WrongOwner;
    for (uint32_t n = 0; n < kCapacity; ++n) {
        Record& r = records[n];
        if (r.occupied && same(r.value.target, current) && update(r, c) &&
            r.value.state == State::Pending) { *out = r.value; return Result::Ok; }
    }
    return Result::Unavailable;
}
Result Runtime::acknowledge(Identity current, Handle h, Ack ack, uint64_t seq, Clock c) {
    Record* r = find(h);
    if (!r) return Result::Stale;
    if (!bound(current) || !same(current, r->value.target)) return Result::WrongOwner;
    if (!update(*r, c)) return r->value.state == State::TimedOut ? Result::Expired : Result::InvalidState;
    if (r->value.state != State::Pending) return Result::InvalidState;
    if (ack != Ack::Accepted && ack != Ack::Declined) return Result::InvalidArgument;
    r->value.acknowledgement = ack;
    r->value.acknowledgementTick = c.tick;
    r->value.acknowledgementSequence = seq;
    r->value.state = ack == Ack::Accepted ? State::Acknowledged : State::Declined;
    return Result::Ok;
}
Result Runtime::progress(Identity current, uint64_t seq, Clock c) {
    if (!bound(current)) return Result::WrongOwner;
    for (uint32_t n = 0; n < kCapacity; ++n) {
        Record& r = records[n];
        if (!r.occupied || !same(r.value.target, current) ||
            r.value.state != State::Acknowledged) continue;
        if (!update(r, c)) return r.value.state == State::TimedOut ? Result::Expired : Result::InvalidState;
        if (!seq || seq <= r.value.acknowledgementSequence) return Result::InvalidArgument;
        r.value.progressSequence = seq; r.value.progressTick = c.tick;
        r.value.state = State::Recovered;
        return Result::Ok;
    }
    return Result::Unavailable;
}
void Runtime::evaluate(Identity i, Clock c) {
    if (!initialized) return;
    for (uint32_t n = 0; n < kCapacity; ++n)
        if (records[n].occupied && same(records[n].value.target, i)) update(records[n], c);
}
void Runtime::finish(Identity i) {
    if (!initialized) return;
    for (uint32_t n = 0; n < kCapacity; ++n) {
        if (records[n].occupied && same(records[n].value.target, i) && live(records[n].value.state))
            records[n].value.state = State::TargetEnded;
        if (bindings[n].occupied && same(bindings[n].target, i)) bindings[n] = Binding{};
    }
}
Result Runtime::query(Handle h, const managed_execution::Runtime& executions, SnapshotV1* out) const {
    if (!out) return Result::InvalidArgument;
    if (!initialized || !h.id || !h.generation || h.slot >= kCapacity) return Result::Stale;
    const Record& r = records[h.slot];
    if (!r.occupied || r.value.handle.id != h.id || r.value.handle.generation != h.generation)
        return Result::Stale;
    managed_execution::SnapshotV1 snapshot{};
    if (executions.query(r.value.target.execution, &snapshot) != managed_execution::Result::Ok)
        return Result::Unauthorized;
    *out = r.value;
    return Result::Ok;
}
bool Runtime::supports(Identity target) const { return bound(target); }
Result Runtime::queryTarget(Identity target, const managed_execution::Runtime& executions,
                            SnapshotV1* out) const {
    if (!out) return Result::InvalidArgument;
    const Record* latest = nullptr;
    if (!initialized) return Result::NotInitialized;
    for (uint32_t n = 0; n < kCapacity; ++n) {
        const Record& r = records[n];
        if (r.occupied && same(r.value.target, target) &&
            (!latest || r.value.handle.id > latest->value.handle.id)) latest = &r;
    }
    return latest ? query(latest->value.handle, executions, out) : Result::Unavailable;
}
Result Runtime::queryLastTerminal(Identity target, const managed_execution::Runtime& executions,
                                  SnapshotV1* out) const {
    if (!out) return Result::InvalidArgument;
    if (!initialized) return Result::NotInitialized;
    const Record* latest = nullptr;
    for (uint32_t n = 0; n < kCapacity; ++n) {
        const Record& r = records[n];
        if (r.occupied && same(r.value.target, target) && !live(r.value.state) &&
            (!latest || r.value.handle.id > latest->value.handle.id)) latest = &r;
    }
    return latest ? query(latest->value.handle, executions, out) : Result::Unavailable;
}
Runtime& runtime() { static Runtime instance{}; return instance; }
} }
