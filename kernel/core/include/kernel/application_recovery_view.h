#pragma once
#include "application_recovery_policy.h"

namespace kernel { namespace application_recovery_view {
struct Row {
    native_app_health::Identity target;
    char name[managed_execution::kApplicationIdCapacity];
    managed_execution::State lifecycle;
    native_app_health::State health;
    application_recovery_policy::Decision policy;
    uint64_t lastProgressTick;
    bool monitored, cooperative, hasRecovery, progressDeadline, hasOutcome;
    native_app_recovery::State recovery, outcome;
};
Row makeRow(const managed_execution::SnapshotV1& execution,
    const native_app_health::SnapshotV1* health, bool cooperative,
    const native_app_recovery::SnapshotV1* recovery,
    const native_app_recovery::SnapshotV1* outcome,
    application_recovery_policy::Decision decision);
bool sameTarget(native_app_health::Identity a, native_app_health::Identity b);
// These desktop entry points recheck the current session on every call.
size_t enumerate(Row* rows, size_t capacity);
native_app_recovery::Result request(native_app_health::Identity selected);
const char* lifecycleLabel(managed_execution::State state);
const char* healthLabel(native_app_health::State state);
const char* recoveryLabel(native_app_recovery::State state);
}
}
