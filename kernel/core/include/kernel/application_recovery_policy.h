#pragma once
#include "native_app_recovery.h"

namespace kernel { namespace application_recovery_policy {
enum class Eligibility : uint8_t {
    Available, MonitoringUnavailable, RecoveryUnsupported, TargetNotActive,
    TargetIdentityChanged, RequestAlreadyPending, CooldownActive, RetryLimitReached,
    Unauthorized, ClockUnavailable, RecoveryAlreadyObserved, NoPersistentStall, CapacityExhausted
};
struct Limits {
    uint8_t attempts;
    uint32_t cooldownTicks, deadlineTicks;
};
struct Decision {
    Eligibility eligibility;
    uint8_t attempts;
    uint64_t cooldownRemaining;
};
// PIT is configured at 100 Hz by kernel startup.
constexpr Limits kDiagnosticDefaults{2, 500, 1000};

// Trusted kernel calls, serialized on the scheduler root / desktop path.
// No calls from IRQ context. The recovery runtime owns request state.
class Runtime {
public:
    static constexpr uint32_t kCapacity = 4;
    void initialize(Limits limits = kDiagnosticDefaults);
    void observe(const native_app_health::SnapshotV1& health, native_app_health::Clock now);
    void finish(native_app_health::Identity target);
    bool lastOutcome(native_app_health::Identity target,
        const managed_execution::Runtime& executions, native_app_recovery::SnapshotV1* output);
    Decision evaluate(native_app_health::Identity target, native_app_health::Clock now,
        const native_app_health::Runtime& health, const native_app_recovery::Runtime& recovery,
        const managed_execution::Runtime& executions);
    native_app_recovery::Result request(native_app_health::Identity target,
        native_app_health::Clock now, const native_app_health::Runtime& health,
        native_app_recovery::Runtime& recovery, const managed_execution::Runtime& executions,
        native_app_recovery::Handle* output);
private:
    struct Episode {
        bool occupied, stalled, progressed, hasRequest, terminalSeen, clockValid, hasOutcome;
        native_app_health::Identity target;
        native_app_recovery::Handle request;
        native_app_recovery::SnapshotV1 outcome;
        uint64_t stallSequence, lastTick, terminalTick;
        uint8_t attempts;
    };
    Episode episodes[kCapacity];
    Limits limits;
    bool initialized;
    Episode* find(native_app_health::Identity target);
    void sync(Episode& episode, native_app_health::Clock now,
        const native_app_recovery::Runtime& recovery, const managed_execution::Runtime& executions);
};
Runtime& runtime();
const char* explanation(Eligibility eligibility);
} }
