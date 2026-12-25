#pragma once

#include <stdint.h>
#include "kernel/amd64_protected_task_contract.h"

namespace kernel {
namespace amd64_task_termination {

enum class CancellationRejection : uint8_t {
    None = 0,
    DiagnosticClass,
    NoActiveTask,
    StaleTaskIdentity,
    StaleTaskGeneration,
    DuplicateRequest,
    TaskNotRunning,
    KernelOrigin,
    InvalidInterruptedContext,
    Cr3Ownership,
    InvalidContinuation,
    SchedulerState,
    ReaperOwnership,
    IrqNotAcknowledged
};

struct CancellationEligibility {
    uint32_t taskIdentity;
    uint32_t activeTaskIdentity;
    uint32_t requestTaskIdentity;
    uint32_t taskGeneration;
    uint32_t activeGeneration;
    uint32_t requestGeneration;
    amd64_protected_task::TaskState taskState;
    bool diagnosticClassEligible;
    bool activeDescriptor;
    bool userOrigin;
    bool interruptedContextValid;
    bool cr3OwnershipValid;
    bool continuationValid;
    bool schedulerHealthy;
    bool reaperOwnershipValid;
    bool irqAcknowledged;
    bool requestAlreadyPending;
};

inline CancellationRejection cancellation_rejection(
    const CancellationEligibility& e)
{
    using amd64_protected_task::TaskState;
    if (e.requestAlreadyPending) return CancellationRejection::DuplicateRequest;
    if (!e.diagnosticClassEligible) return CancellationRejection::DiagnosticClass;
    if (!e.activeDescriptor || e.taskIdentity == 0u || e.activeTaskIdentity == 0u)
        return CancellationRejection::NoActiveTask;
    if (e.taskIdentity != e.activeTaskIdentity ||
        e.taskIdentity != e.requestTaskIdentity)
        return CancellationRejection::StaleTaskIdentity;
    if (e.taskGeneration == 0u || e.taskGeneration != e.activeGeneration ||
        e.taskGeneration != e.requestGeneration)
        return CancellationRejection::StaleTaskGeneration;
    if (e.taskState != TaskState::Running)
        return CancellationRejection::TaskNotRunning;
    if (!e.userOrigin) return CancellationRejection::KernelOrigin;
    if (!e.interruptedContextValid)
        return CancellationRejection::InvalidInterruptedContext;
    if (!e.cr3OwnershipValid) return CancellationRejection::Cr3Ownership;
    if (!e.continuationValid) return CancellationRejection::InvalidContinuation;
    if (!e.schedulerHealthy) return CancellationRejection::SchedulerState;
    if (!e.reaperOwnershipValid) return CancellationRejection::ReaperOwnership;
    if (!e.irqAcknowledged) return CancellationRejection::IrqNotAcknowledged;
    return CancellationRejection::None;
}

struct ReapEligibility {
    uint32_t taskIdentity;
    uint32_t requestTaskIdentity;
    uint32_t taskGeneration;
    uint32_t requestGeneration;
    amd64_protected_task::TaskState taskState;
    uint64_t activeCr3;
    uint64_t kernelCr3;
    bool activeTaskAbsent;
    bool lifecycleStackActive;
    bool irqStackInactive;
    bool schedulerStackInactive;
    bool userEntryStackInactive;
    bool terminationCommitted;
    bool resourceOwnershipValid;
    bool reapingAlreadyStarted;
};

enum class ReapRejection : uint8_t {
    None = 0,
    TaskIdentity,
    TaskGeneration,
    TaskNotQuiesced,
    ActiveTaskReference,
    KernelCr3NotActive,
    LifecycleStackInactive,
    IrqStackActive,
    SchedulerStackActive,
    UserEntryStackActive,
    TerminationNotCommitted,
    ResourceOwnership,
    DuplicateReap
};

inline ReapRejection reap_rejection(const ReapEligibility& e)
{
    using amd64_protected_task::TaskState;
    if (e.reapingAlreadyStarted) return ReapRejection::DuplicateReap;
    if (e.taskIdentity == 0u || e.taskIdentity != e.requestTaskIdentity)
        return ReapRejection::TaskIdentity;
    if (e.taskGeneration == 0u || e.taskGeneration != e.requestGeneration)
        return ReapRejection::TaskGeneration;
    if (e.taskState != TaskState::Quiesced) return ReapRejection::TaskNotQuiesced;
    if (!e.activeTaskAbsent) return ReapRejection::ActiveTaskReference;
    if (e.kernelCr3 == 0u || e.activeCr3 != e.kernelCr3)
        return ReapRejection::KernelCr3NotActive;
    if (!e.lifecycleStackActive) return ReapRejection::LifecycleStackInactive;
    if (!e.irqStackInactive) return ReapRejection::IrqStackActive;
    if (!e.schedulerStackInactive) return ReapRejection::SchedulerStackActive;
    if (!e.userEntryStackInactive) return ReapRejection::UserEntryStackActive;
    if (!e.terminationCommitted) return ReapRejection::TerminationNotCommitted;
    if (!e.resourceOwnershipValid) return ReapRejection::ResourceOwnership;
    return ReapRejection::None;
}

inline const char* cancellation_rejection_name(CancellationRejection reason)
{
    switch (reason) {
    case CancellationRejection::None: return "eligible";
    case CancellationRejection::DiagnosticClass: return "diagnostic-class";
    case CancellationRejection::NoActiveTask: return "no-active-task";
    case CancellationRejection::StaleTaskIdentity: return "stale-task-identity";
    case CancellationRejection::StaleTaskGeneration: return "stale-task-generation";
    case CancellationRejection::DuplicateRequest: return "duplicate-request";
    case CancellationRejection::TaskNotRunning: return "task-not-running";
    case CancellationRejection::KernelOrigin: return "kernel-origin";
    case CancellationRejection::InvalidInterruptedContext: return "invalid-interrupted-context";
    case CancellationRejection::Cr3Ownership: return "cr3-ownership";
    case CancellationRejection::InvalidContinuation: return "invalid-continuation";
    case CancellationRejection::SchedulerState: return "scheduler-state";
    case CancellationRejection::ReaperOwnership: return "reaper-ownership";
    case CancellationRejection::IrqNotAcknowledged: return "irq-not-acknowledged";
    }
    return "unknown";
}

inline const char* reap_rejection_name(ReapRejection reason)
{
    switch (reason) {
    case ReapRejection::None: return "eligible";
    case ReapRejection::TaskIdentity: return "task-identity";
    case ReapRejection::TaskGeneration: return "task-generation";
    case ReapRejection::TaskNotQuiesced: return "task-not-quiesced";
    case ReapRejection::ActiveTaskReference: return "active-task-reference";
    case ReapRejection::KernelCr3NotActive: return "kernel-cr3-not-active";
    case ReapRejection::LifecycleStackInactive: return "lifecycle-stack-inactive";
    case ReapRejection::IrqStackActive: return "irq-stack-active";
    case ReapRejection::SchedulerStackActive: return "scheduler-stack-active";
    case ReapRejection::UserEntryStackActive: return "user-entry-stack-active";
    case ReapRejection::TerminationNotCommitted: return "termination-not-committed";
    case ReapRejection::ResourceOwnership: return "resource-ownership";
    case ReapRejection::DuplicateReap: return "duplicate-reap";
    }
    return "unknown";
}

} // namespace amd64_task_termination
} // namespace kernel
