// RECOVERY3-R3B3 hosted regression of the finalizer-worker gate.
//
// Production code under test: the kernel scheduler (process.cpp), the
// bare-metal wait queue, event and native-thread sources, the gate header, and
// the worker functions of nativeaot_application.cpp, which the script extracts
// verbatim into worker_region.inc and stop_region.inc.
//
// Replaced: the register switch (Windows fibers), the timer (each halt with
// interrupts enabled is one 10 ms tick), and every entry into the runtime,
// which only counts. This is not evidence of the real context switch.
//
// Each case runs in its own process: `gate` runs all, `gate <n>` runs one.

#include "kernel/core/include/kernel/arch.h"
#include "kernel/core/include/kernel/pit.h"
#include "kernel/core/include/kernel/process.h"
#include "kernel/core/include/kernel/vga.h"
#include <arch/context_switch.h>
#include "dotnet_worker_gate.h"
#include "kernel/core/include/kernel/dotnet_task_arena_contract.h"
#include "runtime/thread/guidexos_native_thread.h"
#include "tools/dotnet/runtime-pack/src/platform/guidexos_nativeaot_pal_abi_bridge.h"
#include "tools/dotnet/runtime-pack/src/platform/guidexos_nativeaot_pal_contract.h"
#include "tools/dotnet/runtime-pack/src/platform/guidexos_nativeaot_threadstore_adapter.h"

#include <process.h>
#include <cstdio>
#include <cstdlib>
#include <string>

extern "C" {
__declspec(dllimport) void* __stdcall ConvertThreadToFiber(void*);
__declspec(dllimport) void* __stdcall CreateFiber(size_t, void(__stdcall*)(void*), void*);
__declspec(dllimport) void __stdcall SwitchToFiber(void*);
void kernel_thread_exit();
}

// Defined together: the scheduler checks that the top is above the bottom.
__asm__(".data\n.balign 16\n.globl boot_stack_bottom\nboot_stack_bottom: .space 4096\n"
        ".globl boot_stack_top\nboot_stack_top: .space 16\n.text\n");

static bool s_interrupts = true;
static uint64_t s_ticks = 0u, s_gs = 0x1000u;
static uint32_t s_attached = 0u, s_invoked = 0u, s_detached = 0u, s_checks = 0u, s_failures = 0u;
static std::string s_serial;

#define CHECK(c) do { ++s_checks; if (!(c)) { ++s_failures; std::printf("  FAIL line %d: %s\n", __LINE__, #c); } } while (0)

namespace kernel {
namespace arch { namespace amd64 {
void enable_interrupts() { s_interrupts = true; }
void disable_interrupts() { s_interrupts = false; }
void halt() {
    if (++s_ticks > 200000u) { std::printf("  FAIL no progress\n"); std::fflush(stdout); std::_Exit(3); }
    if (s_interrupts) process::timer_tick();
}
uint64_t read_msr(uint32_t) { return s_gs; }
namespace context {
struct Start { void (*entry)(void*); void* argument; };
static void __stdcall fiberMain(void* raw) {   // thread_entry_wrapper
    const Start start = *static_cast<Start*>(raw);
    enable_interrupts();
    start.entry(start.argument);
    kernel_thread_exit();
}
void arch_thread_create(ArchThreadData* data, uint64_t, void (*entry)(void*), void* argument) {
    *data = ArchThreadData{};
    data->fpu_state = CreateFiber(0, fiberMain, new Start{entry, argument});
}
void arch_thread_destroy(ArchThreadData* data) { *data = ArchThreadData{}; }
void arch_switch_to(ArchThreadData*, ArchThreadData* next) {
    static void* boot = nullptr;
    if (boot == nullptr) boot = ConvertThreadToFiber(nullptr);
    SwitchToFiber(next->fpu_state != nullptr ? next->fpu_state : boot);
}
} } }
namespace pit {
uint64_t ticks() { return s_ticks; }
uint64_t ticks_for_nanoseconds(uint64_t ns, bool* valid) { if (valid) *valid = true; return (ns + 9999999u) / 10000000u; }
}
namespace vga { void print(const char*) {} void print_dec(int) {} }
}

namespace guidexos { namespace nativeaot { namespace threadstore {
Result attachCurrentThread() { ++s_attached; return Result::Success; }
Result detachCurrentThread() { ++s_detached; return Result::Success; }
} } }
extern "C" uintptr_t guidexos_nativeaot_pal_bridge_invoke_worker(
    guidexos_nativeaot_pal_win64_worker_entry, void*) { ++s_invoked; return 7u; }

namespace kernel { namespace nativeaot { namespace {
namespace serial {   // found before kernel::serial, which writes to a port
void puts(const char* text) { s_serial += text; }
void put_hex32(uint32_t v) { char b[16]; std::snprintf(b, sizeof b, "%08X", v); s_serial += b; }
}
constexpr uint32_t kMaxEventSlots = 8u;
constexpr uint32_t kMaxWorkerSlots = 4u;
struct EventSlot { bool active; };
EventSlot g_eventSlots[kMaxEventSlots] = {};
uint64_t g_installationGeneration = 1u;
alignas(16) uint8_t g_tlsBlock[0x110] = {};
bool artifactContains(uintptr_t) { return true; }
uint64_t taskArenaTlsWord(uint32_t offset) { return *reinterpret_cast<const volatile uint64_t*>(g_tlsBlock + offset); }
#include "worker_region.inc"
#include "stop_region.inc"
} } }

using namespace kernel::nativeaot;
namespace gate = kernel::dotnet_worker_gate;
using gate::GateState;
using gate::StopStatus;
using gxos::runtime::WaitTimeout;

static const auto kEntry = reinterpret_cast<guidexos_nativeaot_pal_win64_worker_entry>(0x1234u);
static guidexos_nativeaot_pal_worker_handle s_handle;

static int32_t makeWorker() { return createWorker(kEntry, nullptr, 8192u, &s_handle); }
static void letOthersRun() {
    static gxos::runtime::Event never;
    if (!never.isInitialized()) (void)never.initialize(gxos::runtime::EventMode::ManualReset, false);
    (void)never.wait(WaitTimeout::finiteMilliseconds(30));
}
static bool runtimeUntouched() { return s_attached == 0u && s_invoked == 0u && s_detached == 0u; }
static gxos::runtime::ThreadHandle spawn(gxos::runtime::NativeThreadEntry entry) {
    gxos::runtime::ThreadHandle handle;
    CHECK(gxos::runtime::createThread(entry, nullptr, {}, &handle) == gxos::runtime::ThreadResult::Ok);
    return handle;
}
static uint32_t s_otherRuns = 0u;
static uintptr_t otherThread(void*) { ++s_otherRuns; return 0u; }
static uintptr_t hogThread(void*) { for (int i = 0; i < 50; ++i) kernel::arch::halt(); return 0u; }
static uintptr_t cursorThread(void*) { g_tlsBlock[GUIDEXOS_TASK_ARENA_TLS_THREAD_OFFSET] ^= 8u; return 0u; }
static uintptr_t limitThread(void*) { g_tlsBlock[GUIDEXOS_TASK_ARENA_TLS_THREAD_OFFSET + 8u] ^= 8u; return 0u; }
static uintptr_t frameThread(void*) {
    g_tlsBlock[GUIDEXOS_TASK_ARENA_TLS_THREAD_OFFSET + GUIDEXOS_TASK_ARENA_TRANSITION_FRAME_OFFSET] ^= 8u; return 0u; }
static uintptr_t gsThread(void*) { s_gs ^= 0x1000u; return 0u; }

static void stopsCleanly(uint32_t timeout = 2000u) {
    CHECK(stopGatedWorker(timeout) == StopStatus::Ok);
    CHECK(g_workerGate.state() == GateState::Stopped);
    CHECK(!g_workers[0].active);
    CHECK(s_interrupts);
    CHECK(runtimeUntouched());
}

static void queued() {                     // never dispatched before the stop
    CHECK(g_workerGate.engage() && makeWorker() == 0);
    stopsCleanly();
    CHECK(s_ticks == 0u);
}
static void waiting() {                    // parked on the gate
    CHECK(g_workerGate.engage() && makeWorker() == 0);
    letOthersRun();
    CHECK(g_workers[0].active && runtimeUntouched());
    stopsCleanly();
}
static void repeated() {
    CHECK(g_workerGate.engage() && makeWorker() == 0);
    stopsCleanly();
    CHECK(stopGatedWorker(10u) == StopStatus::AlreadyStopped);
    CHECK(joinWorker(s_handle, 10u, nullptr) == -1 && destroyWorker(s_handle) == -1);
}
static void secondWorker() {
    CHECK(g_workerGate.engage() && !g_workerGate.engage() && makeWorker() == 0);
    guidexos_nativeaot_pal_worker_handle other{};
    CHECK(createWorker(kEntry, nullptr, 8192u, &other) == -4);
    CHECK(!g_workers[1].active);
    stopsCleanly();
    CHECK(createWorker(kEntry, nullptr, 8192u, &other) == -4 && !g_workers[0].active);
    letOthersRun();
    CHECK(runtimeUntouched());
}
static void joinTimeout() {                // held worker: a plain join times out
    CHECK(g_workerGate.engage() && makeWorker() == 0);
    CHECK(joinWorker(s_handle, 50u, nullptr) == 1 && s_ticks >= 5u);
    CHECK(g_workers[0].active && g_workerGate.state() == GateState::Held);
    stopsCleanly();
}
static void stopTimeout() {                // another thread hogs the processor
    CHECK(g_workerGate.engage());
    (void)spawn(hogThread);
    CHECK(makeWorker() == 0);
    CHECK(stopGatedWorker(100u) == StopStatus::JoinTimedOut);
    CHECK(g_workers[0].active && !g_workers[0].joined && g_workerGate.state() == GateState::Stopping);
    stopsCleanly();
}
static void outcomes() {
    CHECK(stopGatedWorker(10u) == StopStatus::NoWorker);
    struct Row { int32_t join; uintptr_t result; int32_t release; StopStatus expected; uint32_t released; };
    const Row rows[] = {
        {1, 0u, 0, StopStatus::JoinTimedOut, 0u}, {-1, 0u, 0, StopStatus::JoinFailed, 0u},
        {0, 0u, 0, StopStatus::UnexpectedExit, 0u}, {0, gate::kStoppedAtGate, -2, StopStatus::ReleaseFailed, 1u},
        {0, gate::kStoppedAtGate, 0, StopStatus::Ok, 1u} };
    for (const Row& row : rows) {
        gate::WorkerGate local{};
        uint32_t released = 0u;
        CHECK(!local.claim(&local) && local.engage() && !local.claim(nullptr) && local.claim(&local));
        const StopStatus got = gate::stop_worker(local, 10u,
            [&](uint32_t, uintptr_t* r) { *r = row.result; return row.join; },
            [&]() { ++released; return row.release; });
        CHECK(got == row.expected && released == row.released);
        CHECK((local.state() == GateState::Stopped) == (row.expected == StopStatus::Ok));
    }
    gate::WorkerGate broken{};             // a wait that fails is not a stop
    CHECK(broken.hold() == 0u);
}
static void ungated() {                    // default behaviour is unchanged
    CHECK(makeWorker() == 0);
    uintptr_t result = 0u;
    CHECK(joinWorker(s_handle, 1000u, &result) == 0 && result == 7u);
    CHECK(s_attached == 1u && s_invoked == 1u && s_detached == 1u && destroyWorker(s_handle) == 0);
}
static void createFailure() {              // no thread slot left
    CHECK(g_workerGate.engage());
    gxos::runtime::ThreadHandle handles[15];
    for (auto& handle : handles) handle = spawn(otherThread);
    CHECK(makeWorker() == -2 && g_workerGate.state() == GateState::Engaged && !g_workers[0].active);
    for (auto& handle : handles)
        CHECK(gxos::runtime::joinThread(handle, WaitTimeout::infinite(), nullptr) == gxos::runtime::WaitResult::Signaled);
    CHECK(s_otherRuns == 15u && makeWorker() == 0);
    stopsCleanly();
}
static void kernelStop(gxos::runtime::NativeThreadEntry intruder, bool expected) {
    g_eventSlots[2].active = g_eventSlots[5].active = true;
    CHECK(g_workerGate.engage() && makeWorker() == 0);
    if (intruder != nullptr) (void)spawn(intruder);   // runs during the join
    s_serial.clear();
    CHECK(stopTaskArenaWorker() == expected);
    CHECK((s_serial == "[TASK-ARENA-R3B3] worker-stop=pass status=stopped thread-state=unchanged "
                       "workers=0x00000000 events=0x00000002 finalizers=never-run\n") == expected);
    CHECK((s_serial.find("worker-stop=fail status=stopped thread-state=changed") != std::string::npos) == !expected);
}

static void run(int index) {
    switch (index) {
    case 0: return queued();
    case 1: return waiting();
    case 2: return repeated();
    case 3: return secondWorker();
    case 4: return joinTimeout();
    case 5: return stopTimeout();
    case 6: return outcomes();
    case 7: return ungated();
    case 8: return createFailure();
    case 9: return kernelStop(nullptr, true);
    case 10: return kernelStop(cursorThread, false);
    case 11: return kernelStop(limitThread, false);
    case 12: return kernelStop(frameThread, false);
    case 13: return kernelStop(gsThread, false);
    }
}

int main(int argc, char** argv) {
    constexpr int kCases = 14;
    if (argc == 2) {
        kernel::process::init();
        run(std::atoi(argv[1]));
        std::printf("case=%s checks=%u failures=%u\n", argv[1], s_checks, s_failures);
        std::fflush(stdout);
        std::_Exit(s_failures != 0u);
    }
    int failed = 0;
    for (int i = 0; i < kCases; ++i) {
        const std::string index = std::to_string(i);
        if (_spawnl(_P_WAIT, argv[0], "gate", index.c_str(), nullptr) != 0) ++failed;
    }
    std::printf("DOTNET_WORKER_GATE cases=%d failed=%d\n", kCases, failed);
    return failed != 0;
}
