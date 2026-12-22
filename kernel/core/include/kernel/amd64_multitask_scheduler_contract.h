#pragma once

#include <stddef.h>
#include <stdint.h>

#include "kernel/amd64_protected_task_contract.h"
#include "kernel/amd64_timer_preemption_contract.h"

namespace kernel {
namespace amd64_multitask_scheduler {

static const uint8_t kRunnableQueueCapacity = 2u;

struct TaskHandle {
    uint32_t identity;
    uint32_t generation;
    uint8_t slot;
};

struct RunnableQueue {
    TaskHandle entries[kRunnableQueueCapacity];
    uint8_t head;
    uint8_t count;
};

enum class QueueResult : uint8_t {
    Ok = 0,
    Empty,
    Full,
    Duplicate,
    InvalidHandle,
    NotRunnable,
    NotFound
};

inline bool valid_handle(const TaskHandle& handle)
{
    return handle.identity != 0u && handle.generation != 0u &&
           handle.slot < kRunnableQueueCapacity;
}

inline bool handle_matches(const TaskHandle& handle, uint32_t identity,
                           uint32_t generation, uint8_t slot)
{
    return valid_handle(handle) && handle.identity == identity &&
           handle.generation == generation && handle.slot == slot;
}

inline bool valid_workload_loop_bounds(uint64_t loopStart, uint64_t loopEnd,
                                       uint64_t codeBase, uint64_t codeBytes)
{
    if (codeBase == 0u || codeBytes == 0u || loopStart < codeBase ||
        loopEnd <= loopStart) return false;
    const uint64_t codeEnd = codeBase + codeBytes;
    return codeEnd >= codeBase && loopEnd <= codeEnd;
}

inline bool workload_loop_contains_rip(uint64_t rip, uint64_t loopStart,
                                       uint64_t loopEnd)
{
    return loopStart != 0u && loopEnd > loopStart &&
           rip >= loopStart && rip < loopEnd;
}

inline bool valid_survivor_progress(uint64_t iterations, uint64_t observations,
                                    uint64_t limit)
{
    return observations != 0u && iterations != 0u && iterations < limit;
}

inline bool workload_or_initialization_contains_rip(uint64_t rip,
                                                     uint64_t initializationStart,
                                                     uint64_t loopStart,
                                                     uint64_t loopEnd,
                                                     bool noProgressObserved)
{
    return workload_loop_contains_rip(rip, loopStart, loopEnd) ||
           (noProgressObserved && initializationStart != 0u &&
            initializationStart < loopStart && loopStart < loopEnd &&
            rip >= initializationStart && rip < loopStart);
}

inline bool valid_isolation_continuation_return(bool survivorResumeIssued,
                                                bool taskATerminalEventPending,
                                                bool taskAReaped,
                                                bool survivorExited,
                                                bool runnableQueueEmpty,
                                                bool kernelCr3Active)
{
    if (!survivorResumeIssued) return taskATerminalEventPending;
    return !taskATerminalEventPending && taskAReaped && survivorExited &&
           runnableQueueEmpty && kernelCr3Active;
}

inline bool queue_contains(const RunnableQueue& queue, const TaskHandle& handle)
{
    if (!valid_handle(handle) || queue.count > kRunnableQueueCapacity ||
        queue.head >= kRunnableQueueCapacity) return false;
    for (uint8_t i = 0u; i < queue.count; ++i) {
        const TaskHandle& entry = queue.entries[(queue.head + i) % kRunnableQueueCapacity];
        if (entry.identity == handle.identity &&
            entry.generation == handle.generation && entry.slot == handle.slot) return true;
    }
    return false;
}

inline QueueResult enqueue(RunnableQueue* queue, const TaskHandle& handle)
{
    if (!queue || !valid_handle(handle) || queue->count > kRunnableQueueCapacity ||
        queue->head >= kRunnableQueueCapacity) return QueueResult::InvalidHandle;
    if (queue_contains(*queue, handle)) return QueueResult::Duplicate;
    if (queue->count == kRunnableQueueCapacity) return QueueResult::Full;
    const uint8_t tail = static_cast<uint8_t>(
        (queue->head + queue->count) % kRunnableQueueCapacity);
    queue->entries[tail] = handle;
    ++queue->count;
    return QueueResult::Ok;
}

inline QueueResult enqueue_ready(RunnableQueue* queue, const TaskHandle& handle,
                                 amd64_protected_task::TaskState state)
{
    if (state != amd64_protected_task::TaskState::Ready) return QueueResult::NotRunnable;
    return enqueue(queue, handle);
}

inline QueueResult dequeue(RunnableQueue* queue, TaskHandle* outHandle)
{
    if (!queue || !outHandle || queue->count > kRunnableQueueCapacity ||
        queue->head >= kRunnableQueueCapacity) return QueueResult::InvalidHandle;
    if (queue->count == 0u) return QueueResult::Empty;
    *outHandle = queue->entries[queue->head];
    if (!valid_handle(*outHandle)) return QueueResult::InvalidHandle;
    queue->head = static_cast<uint8_t>((queue->head + 1u) % kRunnableQueueCapacity);
    --queue->count;
    return QueueResult::Ok;
}

inline QueueResult remove(RunnableQueue* queue, const TaskHandle& handle)
{
    if (!queue || !valid_handle(handle) || queue->count > kRunnableQueueCapacity ||
        queue->head >= kRunnableQueueCapacity) return QueueResult::InvalidHandle;
    TaskHandle retained[kRunnableQueueCapacity]{};
    uint8_t retainedCount = 0u;
    bool removed = false;
    for (uint8_t i = 0u; i < queue->count; ++i) {
        const TaskHandle entry = queue->entries[(queue->head + i) % kRunnableQueueCapacity];
        if (entry.identity == handle.identity &&
            entry.generation == handle.generation && entry.slot == handle.slot) {
            removed = true;
        } else {
            retained[retainedCount++] = entry;
        }
    }
    if (!removed) return QueueResult::NotFound;
    queue->head = 0u;
    queue->count = retainedCount;
    for (uint8_t i = 0u; i < retainedCount; ++i) queue->entries[i] = retained[i];
    return QueueResult::Ok;
}

// This stable object is owned by a task slot. The interrupt frame itself is
// copied off the shared IST2 stack before the scheduler can return to another
// task, so later IRQs cannot overwrite it.
struct alignas(16) SavedTaskContext {
    amd64_timer_preemption::InterruptContext interrupt;
    uint64_t cr3;
    uint32_t identity;
    uint32_t generation;
    uint8_t valid;
    uint8_t reserved[7];
};

static_assert(offsetof(SavedTaskContext, interrupt) == 0u,
              "saved task context interrupt frame must lead the object");
static_assert(offsetof(SavedTaskContext, cr3) == 176u,
              "saved task context CR3 offset mismatch");
static_assert(offsetof(SavedTaskContext, identity) == 184u,
              "saved task context identity offset mismatch");
static_assert(offsetof(SavedTaskContext, generation) == 188u,
              "saved task context generation offset mismatch");
static_assert(offsetof(SavedTaskContext, valid) == 192u,
              "saved task context validity offset mismatch");
static_assert(sizeof(SavedTaskContext) == 208u,
              "saved task context size/alignment mismatch");
static_assert(alignof(SavedTaskContext) == 16u,
              "saved task context must be SIMD-safe aligned storage");

struct SavedContextEligibility {
    const SavedTaskContext* saved;
    uint32_t taskIdentity;
    uint32_t taskGeneration;
    amd64_protected_task::TaskState taskState;
    uint64_t taskCr3;
    uint64_t codeBase;
    uint64_t codeBytes;
    uint64_t stackBase;
    uint64_t stackBytes;
};

inline bool valid_saved_context(const SavedContextEligibility& e)
{
    if (!e.saved || e.saved->valid != 1u || e.taskIdentity == 0u ||
        e.taskGeneration == 0u || e.saved->identity != e.taskIdentity ||
        e.saved->generation != e.taskGeneration ||
        e.taskState != amd64_protected_task::TaskState::Ready ||
        (e.saved->cr3 & 0x000FFFFFFFFFF000ull) == 0u ||
        (e.saved->cr3 & 0x000FFFFFFFFFF000ull) !=
            (e.taskCr3 & 0x000FFFFFFFFFF000ull)) return false;

    amd64_timer_preemption::Eligibility context{};
    context.context = &e.saved->interrupt;
    context.taskIdentity = e.taskIdentity;
    context.activeTaskIdentity = e.taskIdentity;
    context.taskState = amd64_protected_task::TaskState::Running;
    context.taskCr3 = e.saved->cr3;
    context.activeCr3 = e.saved->cr3;
    context.codeBase = e.codeBase;
    context.codeBytes = e.codeBytes;
    context.stackBase = e.stackBase;
    context.stackBytes = e.stackBytes;
    return amd64_timer_preemption::valid_user_irq0_context(context);
}

enum class RetirementRejection : uint8_t {
    None = 0,
    InvalidHandle,
    StaleIdentity,
    StaleGeneration,
    TaskNotTerminal,
    ActiveTaskReference,
    KernelCr3NotActive,
    LifecycleStackInactive,
    StillRunnable,
    ContextNotOwned,
    ResourceOwnership,
    SurvivorState,
    SurvivorContext,
    SurvivorResources,
    DuplicateReap
};

struct RetirementEligibility {
    TaskHandle handle;
    uint32_t taskIdentity;
    uint32_t taskGeneration;
    amd64_protected_task::TaskState taskState;
    uint64_t activeCr3;
    uint64_t kernelCr3;
    bool activeTaskAbsent;
    bool lifecycleStackActive;
    bool handleInRunnableQueue;
    bool taskContextRetired;
    bool resourceOwnershipValid;
    bool survivorPresent;
    bool survivorReady;
    bool survivorContextValid;
    bool survivorResourcesOwned;
    bool alreadyReaped;
};

inline RetirementRejection retirement_rejection(const RetirementEligibility& e)
{
    using amd64_protected_task::TaskState;
    if (e.alreadyReaped) return RetirementRejection::DuplicateReap;
    if (!valid_handle(e.handle)) return RetirementRejection::InvalidHandle;
    if (e.taskIdentity == 0u || e.handle.identity != e.taskIdentity)
        return RetirementRejection::StaleIdentity;
    if (e.taskGeneration == 0u || e.handle.generation != e.taskGeneration)
        return RetirementRejection::StaleGeneration;
    if (e.taskState != TaskState::Quiesced && e.taskState != TaskState::Exited)
        return RetirementRejection::TaskNotTerminal;
    if (!e.activeTaskAbsent) return RetirementRejection::ActiveTaskReference;
    if (e.kernelCr3 == 0u || e.activeCr3 != e.kernelCr3)
        return RetirementRejection::KernelCr3NotActive;
    if (!e.lifecycleStackActive) return RetirementRejection::LifecycleStackInactive;
    if (e.handleInRunnableQueue) return RetirementRejection::StillRunnable;
    if (!e.taskContextRetired) return RetirementRejection::ContextNotOwned;
    if (!e.resourceOwnershipValid) return RetirementRejection::ResourceOwnership;
    if (e.survivorPresent && !e.survivorReady)
        return RetirementRejection::SurvivorState;
    if (e.survivorPresent && !e.survivorContextValid)
        return RetirementRejection::SurvivorContext;
    if (e.survivorPresent && !e.survivorResourcesOwned)
        return RetirementRejection::SurvivorResources;
    return RetirementRejection::None;
}

} // namespace amd64_multitask_scheduler
} // namespace kernel
