#include "include/kernel/application_recovery_view.h"

namespace kernel { namespace application_recovery_view {
bool sameTarget(native_app_health::Identity a, native_app_health::Identity b) {
    return a.execution.runtimeId && a.execution.runtimeId == b.execution.runtimeId &&
        a.execution.generation == b.execution.generation && a.execution.slot == b.execution.slot &&
        a.scheduler.runtimeId == b.scheduler.runtimeId &&
        a.scheduler.generation == b.scheduler.generation && a.scheduler.slot == b.scheduler.slot;
}
Row makeRow(const managed_execution::SnapshotV1& x, const native_app_health::SnapshotV1* h,
    bool cooperative, const native_app_recovery::SnapshotV1* r,
    const native_app_recovery::SnapshotV1* outcome,
    application_recovery_policy::Decision decision) {
    Row row{};
    row.target.execution = x.handle;
    row.lifecycle = x.state;
    row.health = native_app_health::State::Unmonitored;
    row.policy = decision;
    for (size_t n = 0; n + 1 < sizeof(row.name) && x.appId[n]; ++n) {
        unsigned char ch = static_cast<unsigned char>(x.appId[n]);
        row.name[n] = ch >= 32 && ch <= 126 ? static_cast<char>(ch) : '?';
    }
    if (h) {
        row.target = h->identity;
        row.health = h->state;
        row.monitored = h->enabled;
        row.lastProgressTick = h->lastProgressTick;
    }
    row.cooperative = cooperative;
    if (r) {
        row.hasRecovery = true; row.recovery = r->state;
    }
    if (outcome) {
        row.hasOutcome = true; row.outcome = outcome->state;
        row.progressDeadline = outcome->state == native_app_recovery::State::TimedOut &&
            outcome->acknowledgement == native_app_recovery::Ack::Accepted;
    }
    return row;
}
const char* lifecycleLabel(managed_execution::State s) {
    using S = managed_execution::State;
    switch (s) {
    case S::Created: return "Starting";
    case S::Running: return "Running";
    case S::Yielded: return "Running (yielded)";
    case S::Exited: return "Application closed";
    case S::Faulted: return "Application faulted";
    default: return "Unknown";
    }
}
const char* healthLabel(native_app_health::State s) {
    using S = native_app_health::State;
    switch (s) {
    case S::Unmonitored: return "Monitoring unavailable";
    case S::Initializing: return "Checking responsiveness";
    case S::Responsive: return "Responding";
    case S::SuspectedStall: return "May not be responding";
    case S::PersistentStall: return "Not responding";
    case S::Recovered: return "Responding again";
    case S::Indeterminate: return "Responsiveness unknown";
    case S::Completed: return "Application closed";
    case S::Faulted: return "Application faulted";
    }
    return "Responsiveness unknown";
}
const char* recoveryLabel(native_app_recovery::State s) {
    using S = native_app_recovery::State;
    switch (s) {
    case S::Pending: return "Recovery requested";
    case S::Acknowledged: return "Acknowledged; waiting for progress";
    case S::Recovered: return "Recovery confirmed";
    case S::Declined: return "Application declined recovery";
    case S::TimedOut: return "Recovery request timed out";
    case S::TargetEnded: return "Application ended";
    case S::Indeterminate: return "Recovery timing unknown";
    }
    return "Recovery status unknown";
}
} }
