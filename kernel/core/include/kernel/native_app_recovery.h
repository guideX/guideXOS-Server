#pragma once
#include "native_app_health.h"

namespace kernel { namespace native_app_recovery {
using Identity = native_app_health::Identity;
using Clock = native_app_health::Clock;
enum class Action : uint8_t { SafeCheckpoint = 1 };
enum class State : uint8_t {
    Pending, Acknowledged, Recovered, Declined, TimedOut, TargetEnded, Indeterminate
};
enum class Ack : uint8_t { None, Accepted, Declined };
enum class Result : uint8_t {
    Ok, InvalidArgument, NotInitialized, Unauthorized, Unavailable, Unsupported,
    Duplicate, CapacityExhausted, Stale, Expired, WrongOwner, InvalidState
};
struct Handle { uint64_t id; uint32_t generation; uint32_t slot; };
struct SnapshotV1 {
    uint16_t version;
    Identity target;
    Handle handle;
    Action action;
    State state;
    Ack acknowledgement;
    uint64_t createdTick, deadlineTick, acknowledgementTick, lastObservedTick;
    uint64_t acknowledgementSequence, progressSequence, progressTick;
};

// Trusted single-CPU kernel interface. Calls are serialized outside IRQ context.
// A binding is created only by the launcher for an opted-in scheduler context.
class Runtime {
public:
    static const uint32_t kCapacity = 4;
    static const uint64_t kMaximumDuration = 6000;
    void initialize();
    Result bind(Identity target);
    Result request(Identity target, Action action, Clock now, uint64_t deadline,
                   const managed_execution::Runtime& executions, Handle* output);
    // For trusted kernel policy only. Application callers cannot select this path.
    Result requestFromKernel(Identity target, Action action, Clock now, uint64_t deadline,
                             const managed_execution::Runtime& executions, Handle* output);
    Result poll(Identity current, Clock now, SnapshotV1* output);
    Result acknowledge(Identity current, Handle handle, Ack ack,
                       uint64_t sequence, Clock now);
    Result progress(Identity current, uint64_t sequence, Clock now);
    void evaluate(Identity target, Clock now);
    void finish(Identity target);
    Result query(Handle handle, const managed_execution::Runtime& executions,
                 SnapshotV1* output) const;
    Result queryTarget(Identity target, const managed_execution::Runtime& executions,
                       SnapshotV1* output) const;
    Result queryLastTerminal(Identity target, const managed_execution::Runtime& executions,
                             SnapshotV1* output) const;
    bool supports(Identity target) const;
private:
    struct Binding { bool occupied; Identity target; };
    struct Record { bool occupied; SnapshotV1 value; };
    Binding bindings[kCapacity];
    Record records[kCapacity];
    uint64_t nextId;
    bool initialized;
    Result requestImpl(Identity, Action, Clock, uint64_t,
                       const managed_execution::Runtime&, Handle*, bool kernelCaller);
    bool bound(Identity target) const;
    Record* find(Handle handle);
    static bool update(Record& record, Clock now);
};
Runtime& runtime();
} }
