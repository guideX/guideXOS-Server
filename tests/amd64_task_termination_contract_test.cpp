#include "kernel/amd64_task_termination_contract.h"

using kernel::amd64_protected_task::TaskState;
using kernel::amd64_task_termination::CancellationEligibility;
using kernel::amd64_task_termination::CancellationRejection;
using kernel::amd64_task_termination::ReapEligibility;
using kernel::amd64_task_termination::ReapRejection;

static int expect(bool condition, int code)
{
    return condition ? 0 : code;
}

int main()
{
    using namespace kernel::amd64_task_termination;
    CancellationEligibility cancel{};
    cancel.taskIdentity = 0x523001u;
    cancel.activeTaskIdentity = 0x523001u;
    cancel.requestTaskIdentity = 0x523001u;
    cancel.taskGeneration = 9u;
    cancel.activeGeneration = 9u;
    cancel.requestGeneration = 9u;
    cancel.taskState = TaskState::Running;
    cancel.diagnosticClassEligible = true;
    cancel.activeDescriptor = true;
    cancel.userOrigin = true;
    cancel.interruptedContextValid = true;
    cancel.cr3OwnershipValid = true;
    cancel.continuationValid = true;
    cancel.schedulerHealthy = true;
    cancel.reaperOwnershipValid = true;
    cancel.irqAcknowledged = true;

    if (int e = expect(cancellation_rejection(cancel) == CancellationRejection::None, 1)) return e;
    cancel.diagnosticClassEligible = false;
    if (int e = expect(cancellation_rejection(cancel) == CancellationRejection::DiagnosticClass, 2)) return e;
    cancel.diagnosticClassEligible = true;
    cancel.activeDescriptor = false;
    if (int e = expect(cancellation_rejection(cancel) == CancellationRejection::NoActiveTask, 3)) return e;
    cancel.activeDescriptor = true;
    cancel.activeTaskIdentity++;
    if (int e = expect(cancellation_rejection(cancel) == CancellationRejection::StaleTaskIdentity, 4)) return e;
    cancel.activeTaskIdentity--;
    cancel.requestGeneration++;
    if (int e = expect(cancellation_rejection(cancel) == CancellationRejection::StaleTaskGeneration, 5)) return e;
    cancel.requestGeneration--;
    cancel.requestAlreadyPending = true;
    if (int e = expect(cancellation_rejection(cancel) == CancellationRejection::DuplicateRequest, 6)) return e;
    cancel.requestAlreadyPending = false;
    cancel.taskState = TaskState::Ready;
    if (int e = expect(cancellation_rejection(cancel) == CancellationRejection::TaskNotRunning, 7)) return e;
    cancel.taskState = TaskState::Running;
    cancel.userOrigin = false;
    if (int e = expect(cancellation_rejection(cancel) == CancellationRejection::KernelOrigin, 8)) return e;
    cancel.userOrigin = true;
    cancel.interruptedContextValid = false;
    if (int e = expect(cancellation_rejection(cancel) == CancellationRejection::InvalidInterruptedContext, 9)) return e;
    cancel.interruptedContextValid = true;
    cancel.cr3OwnershipValid = false;
    if (int e = expect(cancellation_rejection(cancel) == CancellationRejection::Cr3Ownership, 10)) return e;
    cancel.cr3OwnershipValid = true;
    cancel.continuationValid = false;
    if (int e = expect(cancellation_rejection(cancel) == CancellationRejection::InvalidContinuation, 11)) return e;
    cancel.continuationValid = true;
    cancel.schedulerHealthy = false;
    if (int e = expect(cancellation_rejection(cancel) == CancellationRejection::SchedulerState, 32)) return e;
    cancel.schedulerHealthy = true;
    cancel.reaperOwnershipValid = false;
    if (int e = expect(cancellation_rejection(cancel) == CancellationRejection::ReaperOwnership, 33)) return e;
    cancel.reaperOwnershipValid = true;
    cancel.irqAcknowledged = false;
    if (int e = expect(cancellation_rejection(cancel) == CancellationRejection::IrqNotAcknowledged, 34)) return e;

    if (int e = expect(kernel::amd64_protected_task::can_transition(
            TaskState::Running, TaskState::TerminationRequested), 14)) return e;
    if (int e = expect(kernel::amd64_protected_task::can_transition(
            TaskState::TerminationRequested, TaskState::Quiesced), 15)) return e;
    if (int e = expect(kernel::amd64_protected_task::can_transition(
            TaskState::Quiesced, TaskState::Reaped), 16)) return e;
    if (int e = expect(kernel::amd64_protected_task::can_transition(
            TaskState::Running, TaskState::Faulted) &&
            kernel::amd64_protected_task::can_transition(
                TaskState::Faulted, TaskState::Quiesced) &&
            kernel::amd64_protected_task::can_transition(
                TaskState::Faulted, TaskState::Reaped), 36)) return e;
    if (int e = expect(!kernel::amd64_protected_task::can_transition(
            TaskState::Faulted, TaskState::Ready), 37)) return e;
    if (int e = expect(!kernel::amd64_protected_task::can_transition(
            TaskState::TerminationRequested, TaskState::Ready), 17)) return e;
    if (int e = expect(!kernel::amd64_protected_task::can_transition(
            TaskState::Quiesced, TaskState::Running), 18)) return e;
    if (int e = expect(kernel::amd64_protected_task::is_terminal_state(
            TaskState::TerminationRequested) &&
            kernel::amd64_protected_task::is_terminal_state(TaskState::Quiesced) &&
            !kernel::amd64_protected_task::scheduler_may_select(TaskState::TerminationRequested) &&
            !kernel::amd64_protected_task::scheduler_may_resume(TaskState::Quiesced), 19)) return e;

    ReapEligibility reap{};
    reap.taskIdentity = 0x523001u;
    reap.requestTaskIdentity = 0x523001u;
    reap.taskGeneration = 9u;
    reap.requestGeneration = 9u;
    reap.taskState = TaskState::Quiesced;
    reap.activeCr3 = 0x12345000u;
    reap.kernelCr3 = 0x12345000u;
    reap.activeTaskAbsent = true;
    reap.lifecycleStackActive = true;
    reap.irqStackInactive = true;
    reap.schedulerStackInactive = true;
    reap.userEntryStackInactive = true;
    reap.terminationCommitted = true;
    reap.resourceOwnershipValid = true;

    if (int e = expect(reap_rejection(reap) == ReapRejection::None, 20)) return e;
    reap.requestTaskIdentity++;
    if (int e = expect(reap_rejection(reap) == ReapRejection::TaskIdentity, 21)) return e;
    reap.requestTaskIdentity--;
    reap.requestGeneration++;
    if (int e = expect(reap_rejection(reap) == ReapRejection::TaskGeneration, 22)) return e;
    reap.requestGeneration--;
    reap.taskState = TaskState::TerminationRequested;
    if (int e = expect(reap_rejection(reap) == ReapRejection::TaskNotQuiesced, 23)) return e;
    reap.taskState = TaskState::Quiesced;
    reap.activeTaskAbsent = false;
    if (int e = expect(reap_rejection(reap) == ReapRejection::ActiveTaskReference, 24)) return e;
    reap.activeTaskAbsent = true;
    reap.activeCr3 += 0x1000u;
    if (int e = expect(reap_rejection(reap) == ReapRejection::KernelCr3NotActive, 25)) return e;
    reap.activeCr3 -= 0x1000u;
    reap.lifecycleStackActive = false;
    if (int e = expect(reap_rejection(reap) == ReapRejection::LifecycleStackInactive, 26)) return e;
    reap.lifecycleStackActive = true;
    reap.irqStackInactive = false;
    if (int e = expect(reap_rejection(reap) == ReapRejection::IrqStackActive, 27)) return e;
    reap.irqStackInactive = true;
    reap.schedulerStackInactive = false;
    if (int e = expect(reap_rejection(reap) == ReapRejection::SchedulerStackActive, 28)) return e;
    reap.schedulerStackInactive = true;
    reap.userEntryStackInactive = false;
    if (int e = expect(reap_rejection(reap) == ReapRejection::UserEntryStackActive, 29)) return e;
    reap.userEntryStackInactive = true;
    reap.terminationCommitted = false;
    if (int e = expect(reap_rejection(reap) == ReapRejection::TerminationNotCommitted, 30)) return e;
    reap.terminationCommitted = true;
    reap.resourceOwnershipValid = false;
    if (int e = expect(reap_rejection(reap) == ReapRejection::ResourceOwnership, 31)) return e;
    reap.resourceOwnershipValid = true;
    reap.reapingAlreadyStarted = true;
    if (int e = expect(reap_rejection(reap) == ReapRejection::DuplicateReap, 35)) return e;

    return 0;
}
