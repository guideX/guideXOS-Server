// A thread that exits while nothing else is ready must not strand the threads
// that become ready later. Runs the kernel's process.cpp on the hosted rig.
#include "kernel_scheduler_rig.h"

using gxos::runtime::Event;
using gxos::runtime::EventMode;
using gxos::runtime::ThreadCreateOptions;
using gxos::runtime::ThreadHandle;
using gxos::runtime::ThreadResult;
using gxos::runtime::WaitResult;
using gxos::runtime::WaitTimeout;

static Event s_event;
static uint32_t s_runs = 0u;

static ThreadHandle spawn(gxos::runtime::NativeThreadEntry entry, bool detached = false) {
    ThreadCreateOptions options;
    options.detached = detached;
    ThreadHandle handle;
    CHECK(gxos::runtime::createThread(entry, nullptr, options, &handle) == ThreadResult::Ok);
    return handle;
}
static WaitResult sleep(uint64_t milliseconds) {
    Event never(EventMode::ManualReset, false);
    return never.wait(WaitTimeout::finiteMilliseconds(milliseconds));
}
static uintptr_t leaves(void*) { ++s_runs; return 9u; }
static uintptr_t sleepsThenSignals(void*) {
    CHECK(sleep(50) == WaitResult::TimedOut);
    ++s_runs;
    (void)s_event.signal();
    return 0u;
}
static void tearsDownItself(void*) {
    ++s_runs;
    (void)kernel::process::terminate_process_threads(5);
    CHECK(false);   // never resumes
}
static void ordinary(void*) { ++s_runs; }
static void deviceInterrupt() { if (s_ticks == 7u) (void)s_event.signal(); }

static void timerWake() {                  // the reported hang
    const ThreadHandle handle = spawn(leaves);
    CHECK(sleep(30) == WaitResult::TimedOut);
    CHECK(s_runs == 1u && s_ticks == 3u && s_interrupts);
    uintptr_t result = 0u;
    CHECK(gxos::runtime::joinThread(handle, WaitTimeout::zero(), &result) == WaitResult::Signaled && result == 9u);
    CHECK(sleep(10) == WaitResult::TimedOut);   // the scheduler is still usable
}
static void interruptWake() {
    s_onHalt = deviceInterrupt;
    (void)spawn(leaves);
    CHECK(s_event.wait() == WaitResult::Signaled && s_runs == 1u && s_ticks == 7u && s_interrupts);
}
static void otherThreadWakes() {           // the woken thread is not the first one
    (void)spawn(sleepsThenSignals);
    (void)spawn(leaves);
    CHECK(s_event.wait() == WaitResult::Signaled && s_runs == 2u && s_ticks == 5u);
}
static void detachedReuse() {              // more exits than there are thread slots
    for (uint32_t i = 0u; i < 40u; ++i) {
        (void)spawn(leaves, true);
        CHECK(sleep(10) == WaitResult::TimedOut);
    }
    CHECK(s_runs == 40u && s_ticks == 40u);
}
static void ordinaryThread() {
    CHECK(kernel::process::create_thread(5, ordinary, nullptr, "ordinary") != 0);
    CHECK(sleep(30) == WaitResult::TimedOut && s_runs == 1u && s_ticks == 3u);
}
static void processTeardown() {            // a process that removes its own threads
    CHECK(kernel::process::create_thread(5, tearsDownItself, nullptr, "teardown") != 0);
    CHECK(sleep(30) == WaitResult::TimedOut && s_runs == 1u && s_ticks == 3u && s_interrupts);
    CHECK(sleep(10) == WaitResult::TimedOut);
}
static void readyThread() {                // something is ready: no idling
    const ThreadHandle handle = spawn(leaves);
    CHECK(gxos::runtime::joinThread(handle, WaitTimeout::infinite(), nullptr) == WaitResult::Signaled);
    CHECK(s_runs == 1u && s_ticks == 0u && s_interrupts);
}

static void run(int index) {
    (void)s_event.initialize(EventMode::AutoReset, false);
    switch (index) {
    case 0: return timerWake();
    case 1: return interruptWake();
    case 2: return otherThreadWakes();
    case 3: return detachedReuse();
    case 4: return ordinaryThread();
    case 5: return processTeardown();
    case 6: return readyThread();
    }
}

int main(int argc, char** argv) { return runCases(argc, argv, "KERNEL_THREAD_EXIT", 7, run); }
