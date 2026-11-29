//
// Protected-task foundation glue (DOTNET_RECOVERY3-R1).
//
// The default production profile compiles this file to nothing.
//
// The CPL3 diagnostic profile (kernel/Makefile CPL3_DIAGNOSTIC=1) links the
// adapted S22R28 entry/exit assembly. This file supplies only the symbols that
// assembly references, plus a readiness report:
//   * the saved kernel continuation slots, and
//   * a fail-closed vector 0x80 exit dispatcher.
// It deliberately does not declare or call gxos_amd64_enter_user. The task
// address-space provider, frame owner, exit gate and recovery continuation
// are RECOVERY3-R2+ work, so R1 cannot enter CPL3 in any profile.
//
// Provenance: the extern "C" slot names and the dispatcher signature follow
// Main S22R28 14be308b kernel/core/protected_task.cpp. The lifecycle itself is
// not ported.
//

#if defined(__x86_64__) && defined(GXOS_ENABLE_CPL3_DIAGNOSTIC)

#include "include/kernel/amd64_privilege_foundation.h"
#include "include/kernel/amd64_protected_task_contract.h"
#include "include/kernel/arch.h"
#include "include/kernel/interrupts.h"
#include "include/kernel/protected_task_foundation.h"
#include "include/kernel/serial_debug.h"

static_assert(__builtin_offsetof(kernel::amd64_protected_task::UserExitFrame, r15) == 0u,
              "exit stub pushes r15 last");
static_assert(__builtin_offsetof(kernel::amd64_protected_task::UserExitFrame, rax) == 112u,
              "exit stub pushes rax first (15 GPRs)");
static_assert(__builtin_offsetof(kernel::amd64_protected_task::UserExitFrame, rip) == 120u,
              "CPU frame follows the 15 saved GPRs");
static_assert(sizeof(kernel::amd64_protected_task::UserExitFrame) == 160u,
              "UserExitFrame is 15 GPRs plus the five-qword CPU frame");

extern "C" {
uint64_t gxos_protected_task_kernel_resume_rsp = 0u;
uint64_t gxos_protected_task_kernel_resume_rip = 0u;
uint64_t gxos_protected_task_kernel_resume_rflags = 0u;
uint64_t gxos_protected_task_kernel_fs_base = 0u;
uint64_t gxos_protected_task_kernel_gs_base = 0u;
extern uint8_t gxos_amd64_user_entry_stack_bottom[];
extern uint8_t gxos_amd64_user_entry_stack_top[];
extern uint8_t gxos_amd64_user_exit_stub[];
extern uint8_t gxos_amd64_user_exit_stub_end[];

// No task can exist in R1 and no 0x80 gate is installed, so reaching this
// dispatcher means the CPU delivered an exit nobody authorized. Fail closed.
void gxos_amd64_user_exit_dispatch(
    const kernel::amd64_protected_task::UserExitFrame* frame)
{
    (void)frame;
    kernel::serial::puts("[CPL3] exit-dispatch=unexpected task=none action=halt\n");
    kernel::arch::disable_interrupts();
    for (;;) {
        kernel::arch::halt();
    }
}
}

namespace kernel {
namespace protected_task {

void report_foundation_readiness()
{
    const uint64_t stackBottom =
        reinterpret_cast<uintptr_t>(gxos_amd64_user_entry_stack_bottom);
    const uint64_t stackTop =
        reinterpret_cast<uintptr_t>(gxos_amd64_user_entry_stack_top);
    const bool stackOk =
        stackTop > stackBottom &&
        stackTop - stackBottom == amd64_privilege::kTransitionStackBytes &&
        (stackBottom & 0x0Fu) == 0u && (stackTop & 0x0Fu) == 0u;
    const bool entryLinked =
        reinterpret_cast<uintptr_t>(gxos_amd64_user_exit_stub_end) >
        reinterpret_cast<uintptr_t>(gxos_amd64_user_exit_stub);

    serial::puts("[CPL3] foundation selectors=");
    serial::puts(interrupts::user_selectors_valid() ? "valid" : "INVALID");
    serial::puts(" transition-stack=");
    serial::puts(stackOk ? "owned" : "INVALID");
    serial::puts(" entry=");
    serial::puts(entryLinked ? "linked" : "MISSING");
    serial::puts(" exit-gate=");
    serial::puts(interrupts::user_exit_gate_valid() ? "installed" : "absent");
    serial::puts(" execution=disabled reason=task-address-space-not-ported\n");

    if (!interrupts::user_selectors_valid() || !stackOk || !entryLinked) {
        // A diagnostic build whose foundation is incomplete must not keep
        // running as if it were a CPL3-capable candidate.
        serial::puts("[CPL3] foundation=FAILED action=halt\n");
        arch::disable_interrupts();
        for (;;) {
            arch::halt();
        }
    }
}

} // namespace protected_task
} // namespace kernel

#endif
