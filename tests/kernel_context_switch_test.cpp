// The AMD64 context switch must preserve every register that the compiler's
// calling convention says a call preserves. Runs the kernel's own
// context_switch.cpp and process.cpp on the hosted rig.
#include "kernel_scheduler_rig.h"
#include <cstring>

namespace context = kernel::arch::amd64::context;
using gxos::runtime::Event;
using gxos::runtime::EventMode;
using gxos::runtime::ThreadCreateOptions;
using gxos::runtime::ThreadHandle;
using gxos::runtime::WaitResult;
using gxos::runtime::WaitTimeout;

// Win64 callee-saved: 8 general registers, then xmm6-xmm15.
struct Registers { uint64_t general[8]; uint64_t xmm[10][2]; };
static const char* const kNames[8] = { "rbx", "rbp", "r12", "r13", "r14", "r15", "rsi", "rdi" };

// Loads every register from `in`, calls switch_context(old, next), then stores
// every register to `out`. The return value is the stack pointer drift.
extern "C" uint64_t switch_probe(context::SwitchContext** old, context::SwitchContext* next,
                                 const Registers* in, Registers* out);
__asm__(R"(
.text
.globl switch_probe
switch_probe:
    push %rbx; push %rbp; push %rsi; push %rdi; push %r12; push %r13; push %r14; push %r15
    sub $0xE8, %rsp
    movups %xmm6, 0x40(%rsp);  movups %xmm7, 0x50(%rsp);  movups %xmm8, 0x60(%rsp)
    movups %xmm9, 0x70(%rsp);  movups %xmm10, 0x80(%rsp); movups %xmm11, 0x90(%rsp)
    movups %xmm12, 0xA0(%rsp); movups %xmm13, 0xB0(%rsp); movups %xmm14, 0xC0(%rsp)
    movups %xmm15, 0xD0(%rsp)
    mov %r9, 0x28(%rsp)
    mov %rsp, 0x30(%rsp)
    mov %r8, %rax
    movups 0x40(%rax), %xmm6;  movups 0x50(%rax), %xmm7;  movups 0x60(%rax), %xmm8
    movups 0x70(%rax), %xmm9;  movups 0x80(%rax), %xmm10; movups 0x90(%rax), %xmm11
    movups 0xA0(%rax), %xmm12; movups 0xB0(%rax), %xmm13; movups 0xC0(%rax), %xmm14
    movups 0xD0(%rax), %xmm15
    mov 0x00(%rax), %rbx; mov 0x08(%rax), %rbp; mov 0x10(%rax), %r12; mov 0x18(%rax), %r13
    mov 0x20(%rax), %r14; mov 0x28(%rax), %r15; mov 0x30(%rax), %rsi; mov 0x38(%rax), %rdi
    call switch_context
    mov 0x28(%rsp), %rax
    mov %rbx, 0x00(%rax); mov %rbp, 0x08(%rax); mov %r12, 0x10(%rax); mov %r13, 0x18(%rax)
    mov %r14, 0x20(%rax); mov %r15, 0x28(%rax); mov %rsi, 0x30(%rax); mov %rdi, 0x38(%rax)
    movups %xmm6, 0x40(%rax);  movups %xmm7, 0x50(%rax);  movups %xmm8, 0x60(%rax)
    movups %xmm9, 0x70(%rax);  movups %xmm10, 0x80(%rax); movups %xmm11, 0x90(%rax)
    movups %xmm12, 0xA0(%rax); movups %xmm13, 0xB0(%rax); movups %xmm14, 0xC0(%rax)
    movups %xmm15, 0xD0(%rax)
    mov %rsp, %rax
    sub 0x30(%rsp), %rax
    movups 0x40(%rsp), %xmm6;  movups 0x50(%rsp), %xmm7;  movups 0x60(%rsp), %xmm8
    movups 0x70(%rsp), %xmm9;  movups 0x80(%rsp), %xmm10; movups 0x90(%rsp), %xmm11
    movups 0xA0(%rsp), %xmm12; movups 0xB0(%rsp), %xmm13; movups 0xC0(%rsp), %xmm14
    movups 0xD0(%rsp), %xmm15
    add $0xE8, %rsp
    pop %r15; pop %r14; pop %r13; pop %r12; pop %rdi; pop %rsi; pop %rbp; pop %rbx
    ret
)");

static context::SwitchContext* s_main = nullptr;
static context::SwitchContext* s_other = nullptr;
static uint32_t s_rounds = 0u;
alignas(16) static uint8_t s_stack[32768];

static Registers pattern(uint64_t seed) {
    Registers r;
    uint64_t words[sizeof(Registers) / 8u];
    for (uint32_t i = 0u; i < sizeof(words) / 8u; ++i) words[i] = seed * 0x0101010101010101u + i * 0x9E3779B97F4A7C15u;
    std::memcpy(&r, words, sizeof(r));
    return r;
}
static uint32_t lost(const Registers& in, const Registers& out, bool report) {
    uint32_t count = 0u;
    for (uint32_t i = 0u; i < 8u; ++i) {
        if (in.general[i] == out.general[i]) continue;
        ++count;
        if (report) std::printf("  lost %s\n", kNames[i]);
    }
    for (uint32_t i = 0u; i < 10u; ++i) {
        if (std::memcmp(in.xmm[i], out.xmm[i], 16u) == 0) continue;
        ++count;
        if (report) std::printf("  lost xmm%u\n", i + 6u);
    }
    return count;
}

static uint32_t s_otherLost = 0u, s_misaligned = 0u;
static uint64_t s_otherDrift = 0u;
static void* s_argument = nullptr;
static void otherThread(void* argument) {
    s_argument = argument;
    s_misaligned = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(__builtin_frame_address(0)) & 15u);
    for (;;) {
        ++s_rounds;
        const Registers in = pattern(0x80u + s_rounds);
        Registers out;
        s_otherDrift |= switch_probe(&s_other, s_main, &in, &out);
        s_otherLost += lost(in, out, false);
    }
}

static void registers() {                  // both threads, several rounds
    s_other = context::init_context(reinterpret_cast<uint64_t>(s_stack + sizeof(s_stack)), otherThread, &s_rounds);
    for (uint32_t round = 1u; round <= 4u; ++round) {
        const Registers in = pattern(round);
        Registers out;
        CHECK(switch_probe(&s_main, s_other, &in, &out) == 0u);
        CHECK(lost(in, out, round == 1u) == 0u);
        CHECK(s_rounds == round);
    }
    CHECK(s_otherLost == 0u && s_otherDrift == 0u);
    CHECK(s_argument == &s_rounds && s_misaligned == 0u);
}

static uintptr_t returns(void*) { return 0x3B3u; }
static void join(WaitTimeout timeout) {    // the join that the guest refused
    ThreadCreateOptions options;
    for (uint32_t i = 0u; i < 20u; ++i) {
        ThreadHandle handle;
        CHECK(gxos::runtime::createThread(returns, nullptr, options, &handle) == gxos::runtime::ThreadResult::Ok);
        uintptr_t result = 0u;
        CHECK(gxos::runtime::joinThread(handle, timeout, &result) == WaitResult::Signaled && result == 0x3B3u);
        CHECK(gxos::runtime::joinThread(handle, timeout, &result) == WaitResult::Invalid);
    }
}

static Event s_ping, s_pong;
static uintptr_t echo(void*) {
    for (uint32_t i = 0u; i < 50u; ++i) {
        if (s_ping.wait() != WaitResult::Signaled) return 1u;
        (void)s_pong.signal();
    }
    return 2u;
}
static void pingPong() {                   // repeated blocking on both sides
    (void)s_ping.initialize(EventMode::AutoReset, false);
    (void)s_pong.initialize(EventMode::AutoReset, false);
    ThreadCreateOptions options;
    ThreadHandle handle;
    CHECK(gxos::runtime::createThread(echo, nullptr, options, &handle) == gxos::runtime::ThreadResult::Ok);
    for (uint32_t i = 0u; i < 50u; ++i) {
        (void)s_ping.signal();
        CHECK(s_pong.wait(WaitTimeout::finiteMilliseconds(1000)) == WaitResult::Signaled);
    }
    uintptr_t result = 0u;
    CHECK(gxos::runtime::joinThread(handle, WaitTimeout::finiteMilliseconds(2000), &result) == WaitResult::Signaled && result == 2u);
}

static void run(int index) {
    switch (index) {
    case 0: return registers();
    case 1: return join(WaitTimeout::infinite());
    case 2: return join(WaitTimeout::finiteMilliseconds(2000));
    case 3: return pingPong();
    }
}

int main(int argc, char** argv) { return runCases(argc, argv, "KERNEL_CONTEXT_SWITCH", 4, run); }
