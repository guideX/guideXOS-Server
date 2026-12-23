#include "include/kernel/application_recovery_policy.h"

namespace kernel { namespace application_recovery_policy {
namespace {
bool same(native_app_health::Identity a, native_app_health::Identity b) {
    return a.execution.runtimeId == b.execution.runtimeId &&
        a.execution.generation == b.execution.generation && a.execution.slot == b.execution.slot &&
        a.scheduler.runtimeId == b.scheduler.runtimeId &&
        a.scheduler.generation == b.scheduler.generation && a.scheduler.slot == b.scheduler.slot;
}
bool clockOk(native_app_health::Clock c) { return c.available && c.tick != UINT64_MAX; }
bool stalled(native_app_health::State s) {
    return s == native_app_health::State::SuspectedStall ||
        s == native_app_health::State::PersistentStall;
}
bool live(native_app_recovery::State s) {
    return s == native_app_recovery::State::Pending || s == native_app_recovery::State::Acknowledged;
}
}
void Runtime::initialize(Limits p) {
    if (initialized) return;
    if (!p.attempts || p.attempts > 8 || !p.cooldownTicks || !p.deadlineTicks ||
        p.deadlineTicks > native_app_recovery::Runtime::kMaximumDuration) return;
    limits = p;
    for (auto& e : episodes) e = Episode{};
    initialized = true;
}
Runtime::Episode* Runtime::find(native_app_health::Identity target) {
    for (auto& e : episodes) if (e.occupied && same(e.target, target)) return &e;
    return nullptr;
}
void Runtime::observe(const native_app_health::SnapshotV1& h, native_app_health::Clock c) {
    if (!initialized || !h.identity.execution.runtimeId || !h.identity.scheduler.runtimeId) return;
    if (!h.active) { finish(h.identity); return; }
    Episode* e = find(h.identity);
    if (!e) {
        for (auto& slot : episodes) if (!slot.occupied) {
            e = &slot; *e = Episode{}; e->occupied = true; e->target = h.identity; break;
        }
    }
    if (!e) return;
    if (!clockOk(c) || (e->clockValid && c.tick < e->lastTick)) {
        // Keep the high-water mark until the clock catches up.
        return;
    }
    e->clockValid = true; e->lastTick = c.tick;
    if (stalled(h.state) && (!e->stalled || e->progressed)) {
        e->stalled = true; e->progressed = false; e->stallSequence = h.progressSequence;
        e->attempts = 0;
        // A prior live request remains authoritative until it terminates.
    } else if ((h.state == native_app_health::State::Recovered ||
                h.state == native_app_health::State::Responsive) &&
               h.progressSequence > e->stallSequence && e->stalled) {
        e->progressed = true;
    }
}
void Runtime::finish(native_app_health::Identity target) {
    Episode* e = find(target);
    if (e) *e = Episode{};
}
void Runtime::sync(Episode& e, native_app_health::Clock c,
    const native_app_recovery::Runtime& recovery, const managed_execution::Runtime& executions) {
    if (!e.hasRequest || e.terminalSeen || !clockOk(c)) return;
    native_app_recovery::SnapshotV1 r{};
    if (recovery.query(e.request, executions, &r) != native_app_recovery::Result::Ok) {
        // The bounded request record was recycled. Fail closed for the cooldown.
        e.terminalSeen = true; e.terminalTick = c.tick; return;
    }
    if (!live(r.state)) {
        e.terminalSeen = true;
        e.terminalTick = r.lastObservedTick > c.tick ? c.tick : r.lastObservedTick;
        e.outcome = r;
        e.hasOutcome = true;
    }
}
bool Runtime::lastOutcome(native_app_health::Identity target,
    const managed_execution::Runtime& executions, native_app_recovery::SnapshotV1* out) {
    managed_execution::SnapshotV1 authorized{};
    if (!out || executions.query(target.execution, &authorized) != managed_execution::Result::Ok)
        return false;
    Episode* e = find(target);
    if (!e || !e->hasOutcome) return false;
    *out = e->outcome;
    return true;
}
Decision Runtime::evaluate(native_app_health::Identity target, native_app_health::Clock c,
    const native_app_health::Runtime& health, const native_app_recovery::Runtime& recovery,
    const managed_execution::Runtime& executions) {
    Decision d{Eligibility::TargetIdentityChanged, 0, 0};
    if (!initialized) return d;
    managed_execution::SnapshotV1 x{};
    auto q = executions.query(target.execution, &x);
    if (q == managed_execution::Result::Unauthorized) { d.eligibility = Eligibility::Unauthorized; return d; }
    if (q != managed_execution::Result::Ok) return d;
    if (x.state != managed_execution::State::Running && x.state != managed_execution::State::Yielded) {
        d.eligibility = Eligibility::TargetNotActive; return d;
    }
    native_app_health::SnapshotV1 h{};
    if (health.query(target, executions, &h) != native_app_health::Result::Ok || !h.enabled) {
        if (health.queryExecution(target.execution, executions, &h) == native_app_health::Result::Ok &&
            !same(h.identity, target)) {
            d.eligibility = Eligibility::TargetIdentityChanged; return d;
        }
        d.eligibility = Eligibility::MonitoringUnavailable; return d;
    }
    if (!recovery.supports(target)) { d.eligibility = Eligibility::RecoveryUnsupported; return d; }
    if (executions.authorizeRecovery(target.execution) != managed_execution::Result::Ok) {
        d.eligibility = Eligibility::Unauthorized; return d;
    }
    if (!clockOk(c) || !h.timingValid) { d.eligibility = Eligibility::ClockUnavailable; return d; }
    observe(h, c);
    Episode* e = find(target);
    if (!e) { d.eligibility = Eligibility::CapacityExhausted; return d; }
    if (!e->clockValid || c.tick < e->lastTick ||
        c.tick > UINT64_MAX - limits.deadlineTicks - 1) {
        d.eligibility = Eligibility::ClockUnavailable; return d;
    }
    sync(*e, c, recovery, executions);
    d.attempts = e->attempts;
    if (e->hasRequest && !e->terminalSeen) {
        d.eligibility = Eligibility::RequestAlreadyPending; return d;
    }
    if (h.state != native_app_health::State::PersistentStall || e->progressed) {
        d.eligibility = e->progressed ? Eligibility::RecoveryAlreadyObserved : Eligibility::NoPersistentStall;
        return d;
    }
    if (e->attempts >= limits.attempts) { d.eligibility = Eligibility::RetryLimitReached; return d; }
    if (e->hasRequest && e->terminalSeen && e->attempts) {
        uint64_t elapsed = c.tick >= e->terminalTick ? c.tick - e->terminalTick : 0;
        if (elapsed < limits.cooldownTicks) {
            d.cooldownRemaining = limits.cooldownTicks - elapsed;
            d.eligibility = Eligibility::CooldownActive; return d;
        }
    }
    d.eligibility = Eligibility::Available;
    return d;
}
native_app_recovery::Result Runtime::request(native_app_health::Identity target,
    native_app_health::Clock c, const native_app_health::Runtime& health,
    native_app_recovery::Runtime& recovery, const managed_execution::Runtime& executions,
    native_app_recovery::Handle* output) {
    using R = native_app_recovery::Result;
    if (!output) return R::InvalidArgument;
    Decision d = evaluate(target, c, health, recovery, executions);
    if (d.eligibility == Eligibility::Unauthorized) return R::Unauthorized;
    if (d.eligibility == Eligibility::RequestAlreadyPending) return R::Duplicate;
    if (d.eligibility != Eligibility::Available) return R::Unavailable;
    R r = recovery.request(target, native_app_recovery::Action::SafeCheckpoint, c,
                           c.tick + limits.deadlineTicks, executions, output);
    if (r == R::Ok) {
        Episode* e = find(target);
        if (!e) return R::Unavailable;
        ++e->attempts; e->request = *output; e->hasRequest = true; e->terminalSeen = false;
    }
    return r;
}
Runtime& runtime() { static Runtime instance{}; return instance; }
const char* explanation(Eligibility e) {
    switch (e) {
    case Eligibility::Available: return "Recovery available";
    case Eligibility::MonitoringUnavailable: return "Persistent stall required";
    case Eligibility::RecoveryUnsupported: return "Cooperative recovery unavailable";
    case Eligibility::TargetNotActive: return "Application closed";
    case Eligibility::TargetIdentityChanged: return "Application changed";
    case Eligibility::RequestAlreadyPending: return "Recovery already requested";
    case Eligibility::CooldownActive: return "Recovery cooldown active";
    case Eligibility::RetryLimitReached: return "Recovery attempt limit reached";
    case Eligibility::Unauthorized: return "Recovery not authorized";
    case Eligibility::ClockUnavailable: return "Timing unknown";
    case Eligibility::RecoveryAlreadyObserved: return "Application progress resumed";
    case Eligibility::NoPersistentStall: return "Persistent stall required";
    case Eligibility::CapacityExhausted: return "Recovery policy capacity reached";
    }
    return "Recovery unavailable";
}
} }
