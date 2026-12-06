#include "compositor_stop_contract.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <thread>

namespace {

bool expect(bool condition, const char* label)
{
    std::printf("%s: %s\n", condition ? "PASS" : "FAIL", label);
    return condition;
}

struct DelayedWorker {
    std::mutex mutex;
    std::condition_variable changed;
    bool stopRequested = false;
    bool completionReleased = false;
    bool finished = false;
    int stopRequestCount = 0;
    std::thread worker;

    DelayedWorker()
        : worker([this] {
            std::unique_lock<std::mutex> lock(mutex);
            changed.wait(lock, [this] { return stopRequested; });
            changed.wait(lock, [this] { return completionReleased; });
            finished = true;
            lock.unlock();
            changed.notify_all();
        })
    {
    }

    ~DelayedWorker()
    {
        releaseCompletion();
        if (worker.joinable()) worker.join();
    }

    void requestStop()
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            ++stopRequestCount;
            stopRequested = true;
        }
        changed.notify_all();
    }

    bool waitForCompletion(std::uint64_t timeoutMs, int* exitCode)
    {
        std::unique_lock<std::mutex> lock(mutex);
        if (!changed.wait_for(lock, std::chrono::milliseconds(timeoutMs),
                [this] { return finished; })) return false;
        if (exitCode != nullptr) *exitCode = 0;
        return true;
    }

    void releaseCompletion()
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            completionReleased = true;
        }
        changed.notify_all();
    }

    int requestCount()
    {
        std::lock_guard<std::mutex> lock(mutex);
        return stopRequestCount;
    }

    bool isFinished()
    {
        std::lock_guard<std::mutex> lock(mutex);
        return finished;
    }
};

} // namespace

int main()
{
    bool ok = true;
    DelayedWorker delayed;
    std::atomic<bool> teardownEligible{false};
    std::atomic<int> observedExitCode{-1};
    std::thread shutdown([&] {
        observedExitCode = gxos::detail::stopAndWaitForWorkerCompletion(
            [&] { delayed.requestStop(); },
            [&](std::uint64_t timeoutMs, int* exitCode) {
                return delayed.waitForCompletion(timeoutMs, exitCode);
            }, 10u);
        teardownEligible = true;
    });

    const auto retryDeadline = std::chrono::steady_clock::now() +
        std::chrono::seconds(2);
    while (delayed.requestCount() < 2 &&
        std::chrono::steady_clock::now() < retryDeadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ok &= expect(delayed.requestCount() >= 2,
        "a timed wait retries the stop request");
    ok &= expect(!delayed.isFinished(),
        "the worker remains delayed before barrier release");
    ok &= expect(!teardownEligible.load(),
        "teardown cannot advance while completion is unconfirmed");

    delayed.releaseCompletion();
    const auto completionDeadline = std::chrono::steady_clock::now() +
        std::chrono::seconds(2);
    while (!teardownEligible.load() &&
        std::chrono::steady_clock::now() < completionDeadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (shutdown.joinable()) shutdown.join();
    ok &= expect(delayed.isFinished(),
        "released worker reports actual completion");
    ok &= expect(teardownEligible.load(),
        "teardown becomes eligible after confirmed completion");
    ok &= expect(observedExitCode.load() == 0,
        "the confirmed worker exit code is preserved");

    int immediateStopRequests = 0;
    const int immediateExitCode = gxos::detail::stopAndWaitForWorkerCompletion(
        [&] { ++immediateStopRequests; },
        [](std::uint64_t, int* exitCode) {
            *exitCode = 7;
            return true;
        }, 10u);
    ok &= expect(immediateStopRequests == 1 && immediateExitCode == 7,
        "an already completed worker needs one stop request and preserves status");
    std::printf("JS138 compositor delayed-worker checks: %s\n",
        ok ? "7/7 passed" : "FAILED");
    return ok ? 0 : 1;
}
