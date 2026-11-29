#include "kernel/amd64_protected_task_contract.h"
#include "kernel/amd64_timer_preemption_contract.h"

using kernel::amd64_protected_task::TaskState;
using kernel::amd64_timer_preemption::Eligibility;
using kernel::amd64_timer_preemption::InterruptContext;

static int expect(bool condition, int code)
{
    return condition ? 0 : code;
}

int main()
{
    InterruptContext context{};
    context.vector = kernel::amd64_timer_preemption::kIrq0Vector;
    context.errorCode = 0u;
    context.rip = kernel::amd64_protected_task::kTaskUserCodeAddress + 14u;
    context.cs = kernel::amd64_protected_task::kUserCodeSelector;
    context.rflags = 0x202u;
    context.rsp = kernel::amd64_protected_task::kTaskUserStackAddress + 0xFF0u;
    context.ss = kernel::amd64_protected_task::kUserDataSelector;

    Eligibility eligibility{};
    eligibility.context = &context;
    eligibility.taskIdentity = 0x523000u;
    eligibility.activeTaskIdentity = 0x523000u;
    eligibility.taskState = TaskState::Running;
    eligibility.taskCr3 = 0x12345000u;
    eligibility.activeCr3 = 0x12345018u;
    eligibility.codeBase = kernel::amd64_protected_task::kTaskUserCodeAddress;
    eligibility.codeBytes = kernel::amd64_protected_task::kPageBytes;
    eligibility.stackBase = kernel::amd64_protected_task::kTaskUserStackAddress;
    eligibility.stackBytes = kernel::amd64_protected_task::kPageBytes;

    if (int e = expect(kernel::amd64_timer_preemption::valid_user_irq0_context(eligibility), 1)) return e;

    InterruptContext saved = context;
    context.vector = 33u;
    if (int e = expect(!kernel::amd64_timer_preemption::valid_user_irq0_context(eligibility), 2)) return e;
    context = saved;
    context.errorCode = 1u;
    if (int e = expect(!kernel::amd64_timer_preemption::valid_user_irq0_context(eligibility), 3)) return e;
    context = saved;
    context.cs = kernel::amd64_protected_task::kKernelCodeSelector;
    if (int e = expect(!kernel::amd64_timer_preemption::valid_user_irq0_context(eligibility), 4)) return e;
    context = saved;
    context.ss = kernel::amd64_protected_task::kKernelDataSelector;
    if (int e = expect(!kernel::amd64_timer_preemption::valid_user_irq0_context(eligibility), 5)) return e;
    context = saved;
    context.rflags &= ~kernel::amd64_timer_preemption::kInterruptEnableFlag;
    if (int e = expect(!kernel::amd64_timer_preemption::valid_user_irq0_context(eligibility), 6)) return e;
    context = saved;
    context.rflags |= kernel::amd64_timer_preemption::kDirectionFlag;
    if (int e = expect(!kernel::amd64_timer_preemption::valid_user_irq0_context(eligibility), 7)) return e;
    context = saved;
    context.rflags |= kernel::amd64_timer_preemption::kTrapFlag;
    if (int e = expect(!kernel::amd64_timer_preemption::valid_user_irq0_context(eligibility), 8)) return e;
    context = saved;
    context.rip = eligibility.codeBase + eligibility.codeBytes;
    if (int e = expect(!kernel::amd64_timer_preemption::valid_user_irq0_context(eligibility), 9)) return e;
    context = saved;
    context.rsp = eligibility.stackBase - 1u;
    if (int e = expect(!kernel::amd64_timer_preemption::valid_user_irq0_context(eligibility), 10)) return e;
    context = saved;
    eligibility.activeTaskIdentity++;
    if (int e = expect(!kernel::amd64_timer_preemption::valid_user_irq0_context(eligibility), 11)) return e;
    eligibility.activeTaskIdentity--;
    eligibility.activeCr3 += 0x1000u;
    if (int e = expect(!kernel::amd64_timer_preemption::valid_user_irq0_context(eligibility), 12)) return e;
    eligibility.activeCr3 -= 0x1000u;
    eligibility.taskState = TaskState::Ready;
    if (int e = expect(!kernel::amd64_timer_preemption::valid_user_irq0_context(eligibility), 13)) return e;

    if (int e = expect(kernel::amd64_protected_task::can_transition(TaskState::Running, TaskState::Ready), 14)) return e;
    if (int e = expect(kernel::amd64_protected_task::can_transition(TaskState::Ready, TaskState::Running), 15)) return e;
    if (int e = expect(!kernel::amd64_protected_task::can_transition(TaskState::Exited, TaskState::Running), 16)) return e;

    kernel::amd64_protected_task::UserIretFrame userFrame{};
    if (int e = expect(kernel::amd64_protected_task::build_user_iret_frame(
            kernel::amd64_protected_task::kTaskUserCodeAddress,
            kernel::amd64_protected_task::kTaskUserStackAddress + 0xFF0u,
            &userFrame, 0x202u) && userFrame.rflags == 0x202u, 17)) return e;

    kernel::amd64_protected_task::UserExitFrame exitFrame{};
    exitFrame.cs = kernel::amd64_protected_task::kUserCodeSelector;
    exitFrame.userSs = kernel::amd64_protected_task::kUserDataSelector;
    exitFrame.rip = kernel::amd64_protected_task::kTaskUserCodeAddress + 80u;
    exitFrame.userRsp = context.rsp = kernel::amd64_protected_task::kTaskUserStackAddress + 0xFF0u;
    exitFrame.rax = kernel::amd64_protected_task::kExitRequestOperation;
    exitFrame.rdi = kernel::amd64_protected_task::kExitRequestMagic;
    exitFrame.rflags = 0x10202u; // RF may be processor-added; IF is expected for this task.
    if (int e = expect(kernel::amd64_protected_task::valid_exit_request(
            exitFrame, exitFrame.rip, exitFrame.userRsp, 0x202u), 18)) return e;
    if (int e = expect(!kernel::amd64_protected_task::valid_exit_request(
            exitFrame, exitFrame.rip, exitFrame.userRsp, 0x2u), 19)) return e;

    return 0;
}
