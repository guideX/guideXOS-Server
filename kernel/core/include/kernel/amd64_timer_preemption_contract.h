#pragma once

#include <stddef.h>
#include <stdint.h>
#include "kernel/amd64_protected_task_contract.h"

namespace kernel {
namespace amd64_timer_preemption {

static const uint64_t kIrq0Vector = 32u;
static const uint64_t kInterruptEnableFlag = 1ull << 9;
static const uint64_t kTrapFlag = 1ull << 8;
static const uint64_t kDirectionFlag = 1ull << 10;
static const uint64_t kIoPrivilegeLevel = 3ull << 12;
static const uint64_t kNestedTaskFlag = 1ull << 14;
static const uint64_t kVirtual8086Flag = 1ull << 17;

// The IRQ0 stub normalizes the no-error-code hardware frame to the same
// vector/error prefix used by the exception stubs, then saves every GPR.
// This is an interrupt frame, not the voluntary SwitchContext ABI.
#pragma pack(push, 1)
struct InterruptContext {
    uint64_t r15;
    uint64_t r14;
    uint64_t r13;
    uint64_t r12;
    uint64_t r11;
    uint64_t r10;
    uint64_t r9;
    uint64_t r8;
    uint64_t rdi;
    uint64_t rsi;
    uint64_t rbp;
    uint64_t rbx;
    uint64_t rdx;
    uint64_t rcx;
    uint64_t rax;
    uint64_t vector;
    uint64_t errorCode;
    uint64_t rip;
    uint64_t cs;
    uint64_t rflags;
    uint64_t rsp;
    uint64_t ss;
};
#pragma pack(pop)

static_assert(sizeof(InterruptContext) == 176u,
              "AMD64 timer interrupt frame size must match the assembly stub");
static_assert(offsetof(InterruptContext, vector) == 120u,
              "AMD64 timer vector offset mismatch");
static_assert(offsetof(InterruptContext, rip) == 136u,
              "AMD64 timer RIP offset mismatch");
static_assert(offsetof(InterruptContext, cs) == 144u,
              "AMD64 timer CS offset mismatch");
static_assert(offsetof(InterruptContext, rflags) == 152u,
              "AMD64 timer RFLAGS offset mismatch");
static_assert(offsetof(InterruptContext, rsp) == 160u,
              "AMD64 timer RSP offset mismatch");
static_assert(offsetof(InterruptContext, ss) == 168u,
              "AMD64 timer SS offset mismatch");

struct Eligibility {
    const InterruptContext* context;
    uint32_t taskIdentity;
    uint32_t activeTaskIdentity;
    amd64_protected_task::TaskState taskState;
    uint64_t taskCr3;
    uint64_t activeCr3;
    uint64_t codeBase;
    uint64_t codeBytes;
    uint64_t stackBase;
    uint64_t stackBytes;
};

inline bool valid_user_irq0_context(const Eligibility& e)
{
    if (!e.context || e.taskIdentity == 0u ||
        e.taskIdentity != e.activeTaskIdentity ||
        e.taskState != amd64_protected_task::TaskState::Running ||
        (e.taskCr3 & 0x000FFFFFFFFFF000ull) == 0u ||
        (e.taskCr3 & 0x000FFFFFFFFFF000ull) !=
            (e.activeCr3 & 0x000FFFFFFFFFF000ull) ||
        e.codeBytes == 0u || e.stackBytes == 0u) {
        return false;
    }

    const InterruptContext& c = *e.context;
    const uint64_t forbidden = kTrapFlag | kDirectionFlag | kIoPrivilegeLevel |
                               kNestedTaskFlag | kVirtual8086Flag;
    return c.vector == kIrq0Vector && c.errorCode == 0u &&
           c.cs == amd64_protected_task::kUserCodeSelector &&
           c.ss == amd64_protected_task::kUserDataSelector &&
           (c.rflags & 0x2u) != 0u &&
           (c.rflags & kInterruptEnableFlag) != 0u &&
           (c.rflags & forbidden) == 0u &&
           c.rip >= e.codeBase && c.rip - e.codeBase < e.codeBytes &&
           c.rsp >= e.stackBase && c.rsp - e.stackBase <= e.stackBytes;
}

} // namespace amd64_timer_preemption
} // namespace kernel
