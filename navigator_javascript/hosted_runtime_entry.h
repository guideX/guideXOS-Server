#pragma once

// Hosted-only entry serialization for the static Navigator realm. This file
// is deliberately not included by the portable/freestanding interpreter.

#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <thread>

namespace gxos {
namespace javascript {

enum class HostedRuntimeEntryStatus {
    Entered,
    OwnerNotEstablished,
    WrongThread,
    ShuttingDown,
};

// A short mutex protects only the owner token, lifecycle state, and active
// entry count. It is never held while runtime or user callback code executes,
// so supported synchronous same-thread reentry remains possible.
class HostedRuntimeEntryGate {
public:
    // Called once by the designated Navigator process entry before it touches
    // runtime state. Regular entries can never claim an unset owner token.
    HostedRuntimeEntryStatus establishCurrentThreadAsOwner()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (shuttingDown_) return HostedRuntimeEntryStatus::ShuttingDown;
        const std::thread::id current = std::this_thread::get_id();
        if (owner_ == std::thread::id()) {
            owner_ = current;
            return HostedRuntimeEntryStatus::Entered;
        }
        return owner_ == current ? HostedRuntimeEntryStatus::Entered
            : HostedRuntimeEntryStatus::WrongThread;
    }

    HostedRuntimeEntryStatus enter()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (shuttingDown_) return HostedRuntimeEntryStatus::ShuttingDown;

        const std::thread::id current = std::this_thread::get_id();
        if (owner_ == std::thread::id()) {
            return HostedRuntimeEntryStatus::OwnerNotEstablished;
        }
        if (owner_ != current) return HostedRuntimeEntryStatus::WrongThread;

        ++activeEntries_;
        return HostedRuntimeEntryStatus::Entered;
    }

    void leave()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (activeEntries_ == 0u) return;
        --activeEntries_;
        if (activeEntries_ == 0u) idle_.notify_all();
    }

    bool isOwnerThread() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return owner_ != std::thread::id() &&
            owner_ == std::this_thread::get_id() && !shuttingDown_;
    }

    // Called after the owning hosted process has stopped accepting callbacks.
    // Foreign shutdown may wait for an in-flight owner entry to unwind. Calling
    // this reentrantly from the owner thread is rejected to avoid self-deadlock.
    bool closeAndWait()
    {
        std::unique_lock<std::mutex> lock(mutex_);
        if (activeEntries_ != 0u && owner_ == std::this_thread::get_id())
            return false;
        shuttingDown_ = true;
        idle_.wait(lock, [this] { return activeEntries_ == 0u; });
        return true;
    }

#if defined(GXOS_JAVASCRIPT_TEST_FAILURE_INJECTION)
    std::size_t activeEntriesForTesting() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return activeEntries_;
    }

    bool shuttingDownForTesting() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return shuttingDown_;
    }
#endif

private:
    mutable std::mutex mutex_;
    std::condition_variable idle_;
    std::thread::id owner_;
    std::size_t activeEntries_ = 0u;
    bool shuttingDown_ = false;
};

class HostedRuntimeEntryScope {
public:
    explicit HostedRuntimeEntryScope(HostedRuntimeEntryGate& gate)
        : gate_(&gate), status_(gate.enter())
    {
    }

    HostedRuntimeEntryScope(const HostedRuntimeEntryScope&) = delete;
    HostedRuntimeEntryScope& operator=(const HostedRuntimeEntryScope&) = delete;
    HostedRuntimeEntryScope(HostedRuntimeEntryScope&&) = delete;
    HostedRuntimeEntryScope& operator=(HostedRuntimeEntryScope&&) = delete;

    ~HostedRuntimeEntryScope()
    {
        if (entered()) gate_->leave();
    }

    bool entered() const
    {
        return status_ == HostedRuntimeEntryStatus::Entered;
    }

    HostedRuntimeEntryStatus status() const { return status_; }

private:
    HostedRuntimeEntryGate* gate_;
    HostedRuntimeEntryStatus status_;
};

} // namespace javascript
} // namespace gxos
