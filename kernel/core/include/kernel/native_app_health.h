#pragma once
#include "managed_execution.h"
#include "native_scheduler.h"

namespace kernel { namespace native_app_health {

enum class State : uint8_t {
    Unmonitored, Initializing, Responsive, SuspectedStall, PersistentStall,
    Recovered, Indeterminate, Completed, Faulted
};
enum class Reason : uint8_t {
    None, Started, Progress, Deadline, RepeatedDeadline, Recovery,
    ClockUnavailable, ClockReversed, Lifecycle
};
struct Policy {
    uint32_t id;
    uint32_t periodTicks;
    uint32_t deadlineTicks;
    uint8_t persistentMisses;
    uint8_t recoveryProgress;
};
struct Clock { uint64_t tick; bool available; };
struct Identity {
    managed_execution::Handle execution;
    native_scheduler::Handle scheduler;
};
struct SnapshotV1 {
    uint16_t version;
    Identity identity;
    Policy policy;
    uint64_t startTick, lastProgressTick, lastEvaluationTick, progressSequence;
    uint32_t transitions;
    uint8_t missedDeadlines, recoveryObservations;
    State state, previous;
    Reason reason;
    bool active, enabled, timingValid;
};
enum class Result : uint8_t {
    Ok, InvalidArgument, NotInitialized, CapacityExhausted, Duplicate,
    Stale, Terminal, Unauthorized, InvalidProgress
};

// Trusted kernel diagnostic interface. Callers serialize access outside IRQ
// context and bind only handles obtained from the launcher.
class Runtime {
public:
    static const uint32_t kCapacity = 4;
    void initialize();
    Result bind(Identity identity, Policy policy, Clock clock);
    Result progress(Identity identity, uint64_t sequence, Clock clock);
    Result evaluate(Identity identity, Clock clock);
    Result finish(Identity identity, bool faulted);
    // ProcessQuery authorization is delegated to the managed registry.
    Result query(Identity identity, const managed_execution::Runtime& executions,
                 SnapshotV1* output) const;
    Result queryExecution(const managed_execution::Handle& execution,
                          const managed_execution::Runtime& executions,
                          SnapshotV1* output) const;
    // Trusted scheduler-root observation only. User-facing queries use query().
    Result inspect(Identity identity, SnapshotV1* output) const;
private:
    struct Record { bool occupied; SnapshotV1 value; };
    Record m_records[kCapacity];
    bool m_initialized;
    Record* find(Identity identity);
    const Record* find(Identity identity) const;
};
} }
