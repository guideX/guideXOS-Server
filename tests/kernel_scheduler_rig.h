// Hosted rig for the kernel's own scheduler (process.cpp) and bare-metal runtime
// sources. Replaced: the register switch (Windows fibers) and the timer (each
// halt with interrupts enabled is one 10 ms tick). It is not evidence of the
// real context switch or of real interrupts.
#pragma once

#include "kernel/core/include/kernel/arch.h"
#include "kernel/core/include/kernel/pit.h"
#include "kernel/core/include/kernel/process.h"
#include "kernel/core/include/kernel/vga.h"
#include <arch/context_switch.h>
#include "runtime/thread/guidexos_native_thread.h"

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
static uint32_t s_checks = 0u, s_failures = 0u;
static void (*s_onHalt)() = nullptr;   // stands in for a device interrupt

#define CHECK(c) do { ++s_checks; if (!(c)) { ++s_failures; std::printf("  FAIL line %d: %s\n", __LINE__, #c); } } while (0)

namespace kernel {
namespace arch { namespace amd64 {
void enable_interrupts() { s_interrupts = true; }
void disable_interrupts() { s_interrupts = false; }
void halt() {
    if (++s_ticks > 200000u) { std::printf("  FAIL no progress\n"); std::fflush(stdout); std::_Exit(3); }
    if (!s_interrupts) return;
    process::timer_tick();
    if (s_onHalt != nullptr) s_onHalt();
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

// Runs each case in its own process: no argument runs all, <n> runs one.
static int runCases(int argc, char** argv, const char* name, int cases, void (*run)(int)) {
    if (argc == 2) {
        kernel::process::init();
        run(std::atoi(argv[1]));
        std::printf("case=%s checks=%u failures=%u\n", argv[1], s_checks, s_failures);
        std::fflush(stdout);
        std::_Exit(s_failures != 0u);
    }
    int failed = 0;
    for (int i = 0; i < cases; ++i) {
        const std::string index = std::to_string(i);
        if (_spawnl(_P_WAIT, argv[0], "case", index.c_str(), nullptr) != 0) ++failed;
    }
    std::printf("%s cases=%d failed=%d\n", name, cases, failed);
    return failed != 0;
}
