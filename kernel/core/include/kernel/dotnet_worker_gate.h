// RECOVERY3-R3B3: a gate that keeps the NativeAOT finalizer worker out of
// runtime code, so that it can be stopped and joined.
//
// The runtime's finalizer entry never returns once it has had a request, and
// every native thread shares one GS base and one TLS block. A worker held here
// has touched neither, so it can simply return.
//
// Consequence: finalizers never run for an image whose worker is gated, and
// GC.WaitForPendingFinalizers() would wait forever.
//
// Header-only, so profiles that do not use it keep their object set.

#pragma once

#include "runtime/synchronization/guidexos_event.h"

namespace kernel {
namespace dotnet_worker_gate {

// Returned by hold() after a requested stop, and by nothing else.
constexpr uintptr_t kStoppedAtGate = 0x3B3u;

enum class GateState : uint32_t {
    Off,          // workers are not gated
    Engaged,      // the next worker created belongs to the gate
    Held,         // one worker exists and may not enter the runtime
    Stopping,     // stop requested; the worker has not been released yet
    Stopped       // the worker has been joined and its slot released
};

enum class StopStatus : uint32_t {
    Ok,
    NoWorker,
    AlreadyStopped,
    SignalFailed,
    JoinTimedOut,    // the worker, its stack and its image must be kept
    JoinFailed,
    UnexpectedExit,  // joined, but it did not leave through a stop request
    ReleaseFailed
};

inline const char* stop_status_name(StopStatus status) {
    switch (status) {
    case StopStatus::Ok: return "stopped";
    case StopStatus::NoWorker: return "no-worker";
    case StopStatus::AlreadyStopped: return "already-stopped";
    case StopStatus::SignalFailed: return "signal-failed";
    case StopStatus::JoinTimedOut: return "join-timed-out";
    case StopStatus::JoinFailed: return "join-failed";
    case StopStatus::UnexpectedExit: return "unexpected-exit";
    case StopStatus::ReleaseFailed: return "release-failed";
    }
    return "unknown";
}

// All-zero is the Off state, so a static instance needs no constructor.
class WorkerGate {
public:
    bool engage() {
        if (state_ != GateState::Off) return false;
        state_ = GateState::Engaged;
        return true;
    }

    bool engaged() const { return state_ != GateState::Off; }
    GateState state() const { return state_; }

    // Claims the single worker. Called before its thread is created.
    bool claim(const void* worker) {
        if (state_ != GateState::Engaged || worker == nullptr) return false;
        if (!release_.isInitialized() &&
            !release_.initialize(gxos::runtime::EventMode::ManualReset, false)) return false;
        worker_ = worker;
        state_ = GateState::Held;
        return true;
    }

    // Undoes claim() when the thread could not be created.
    void unclaim() {
        if (state_ != GateState::Held) return;
        worker_ = nullptr;
        state_ = GateState::Engaged;
    }

    bool owns(const void* worker) const { return worker != nullptr && worker == worker_; }

    // Worker side. Any wake other than a requested stop also leaves, with a
    // different result: no outcome lets the worker into the runtime.
    uintptr_t hold() {
        if (!stopRequested()) (void)release_.wait();
        return stopRequested() ? kStoppedAtGate : 0u;
    }

    // Stopper side. The flag precedes the signal, so a worker that has not
    // run yet sees it without waiting.
    bool requestStop() {
        state_ = GateState::Stopping;
        __atomic_store_n(&stop_, 1u, __ATOMIC_RELEASE);
        return release_.signal() == gxos::runtime::EventStatus::Ok;
    }

    void markStopped() {
        worker_ = nullptr;
        state_ = GateState::Stopped;
    }

private:
    bool stopRequested() const { return __atomic_load_n(&stop_, __ATOMIC_ACQUIRE) != 0u; }

    GateState state_;
    uint32_t stop_;
    const void* worker_;
    gxos::runtime::Event release_;
};

// join(timeoutMilliseconds, &result): 0 joined, 1 timed out, else failed.
// release(): 0 on success; only called for a worker that has been joined.
// After JoinTimedOut the call may be repeated.
template <typename Join, typename Release>
StopStatus stop_worker(WorkerGate& gate, uint32_t timeoutMilliseconds,
                       Join join, Release release) {
    if (gate.state() == GateState::Stopped) return StopStatus::AlreadyStopped;
    if (gate.state() != GateState::Held &&
        gate.state() != GateState::Stopping) return StopStatus::NoWorker;
    if (!gate.requestStop()) return StopStatus::SignalFailed;
    uintptr_t result = 0u;
    const int32_t joined = join(timeoutMilliseconds, &result);
    if (joined == 1) return StopStatus::JoinTimedOut;
    if (joined != 0) return StopStatus::JoinFailed;
    if (result != kStoppedAtGate) return StopStatus::UnexpectedExit;
    if (release() != 0) return StopStatus::ReleaseFailed;
    gate.markStopped();
    return StopStatus::Ok;
}

} // namespace dotnet_worker_gate
} // namespace kernel
