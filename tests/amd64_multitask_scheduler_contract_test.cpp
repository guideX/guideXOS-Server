#include "kernel/amd64_multitask_scheduler_contract.h"

using namespace kernel::amd64_multitask_scheduler;
using kernel::amd64_protected_task::TaskState;
using kernel::amd64_timer_preemption::InterruptContext;

static int expect(bool condition, int code)
{
    return condition ? 0 : code;
}

static TaskHandle handle(uint32_t id, uint32_t generation, uint8_t slot)
{
    TaskHandle value{};
    value.identity = id;
    value.generation = generation;
    value.slot = slot;
    return value;
}

int main()
{
    if (int e = expect(valid_survivor_progress(1u, 1u, 100u) &&
                       valid_survivor_progress(99u, 2u, 100u) &&
                       !valid_survivor_progress(0u, 1u, 100u) &&
                       !valid_survivor_progress(1u, 0u, 100u) &&
                       !valid_survivor_progress(100u, 1u, 100u) &&
                       !valid_survivor_progress(101u, 1u, 100u), 59)) return e;
    const uint64_t codeBase = kernel::amd64_protected_task::kTaskUserCodeAddress;
    const uint64_t integerLoopStart = codeBase + 9u;
    const uint64_t integerLoopEnd = codeBase + 21u;
    const uint64_t extendedLoopStart = codeBase + 42u;
    const uint64_t extendedLoopEnd = codeBase + 53u;
    const uint64_t extendedFallbackLoopStart = codeBase + 34u;
    const uint64_t extendedFallbackLoopEnd = codeBase + 45u;
    if (int e = expect(valid_workload_loop_bounds(integerLoopStart, integerLoopEnd,
                                                   codeBase, 0x1000u), 53)) return e;
    if (int e = expect(workload_loop_contains_rip(integerLoopStart, integerLoopStart,
                                                   integerLoopEnd) &&
                       workload_loop_contains_rip(extendedLoopStart + 4u,
                                                   extendedLoopStart, extendedLoopEnd), 54)) return e;
    if (int e = expect(!workload_loop_contains_rip(codeBase + 30u,
                                                   extendedLoopStart, extendedLoopEnd) &&
                       !workload_loop_contains_rip(extendedLoopEnd,
                                                   extendedLoopStart, extendedLoopEnd), 55)) return e;
    if (int e = expect(workload_or_initialization_contains_rip(
                           codeBase + 0x23u, codeBase, codeBase + 0x25u,
                           codeBase + 0x30u, true) &&
                       workload_or_initialization_contains_rip(
                           codeBase + 0x28u, codeBase, codeBase + 0x25u,
                           codeBase + 0x30u, false), 57)) return e;
    if (int e = expect(!workload_or_initialization_contains_rip(
                           codeBase + 0x23u, codeBase, codeBase + 0x25u,
                           codeBase + 0x30u, false) &&
                       !workload_or_initialization_contains_rip(
                           codeBase - 1u, codeBase, codeBase + 0x25u,
                           codeBase + 0x30u, true) &&
                       !workload_or_initialization_contains_rip(
                           codeBase + 0x30u, codeBase, codeBase + 0x25u,
                           codeBase + 0x30u, true), 58)) return e;
    if (int e = expect(valid_workload_loop_bounds(extendedLoopStart, extendedLoopEnd,
                                                   codeBase, 0x1000u) &&
                       valid_workload_loop_bounds(extendedFallbackLoopStart,
                                                  extendedFallbackLoopEnd,
                                                  codeBase, 0x1000u) &&
                       !valid_workload_loop_bounds(extendedLoopEnd, extendedLoopEnd,
                                                    codeBase, 0x1000u) &&
                       !valid_workload_loop_bounds(codeBase + 0x1000u,
                                                    codeBase + 0x1001u,
                                                    codeBase, 0x1000u), 56)) return e;

    RunnableQueue queue{};
    TaskHandle selected{};
    if (int e = expect(dequeue(&queue, &selected) == QueueResult::Empty, 1)) return e;

    const TaskHandle a = handle(0x523300u, 7u, 0u);
    const TaskHandle b = handle(0x523301u, 8u, 1u);
    if (int e = expect(enqueue_ready(&queue, a, TaskState::Running) ==
                       QueueResult::NotRunnable && queue.count == 0u, 19)) return e;
    if (int e = expect(handle_matches(a, a.identity, a.generation, a.slot), 20)) return e;
    if (int e = expect(!handle_matches(a, a.identity, a.generation + 1u, a.slot), 21)) return e;
    if (int e = expect(enqueue_ready(&queue, a, TaskState::Ready) == QueueResult::Ok, 2)) return e;
    if (int e = expect(enqueue_ready(&queue, a, TaskState::Ready) == QueueResult::Duplicate, 3)) return e;
    if (int e = expect(enqueue_ready(&queue, b, TaskState::Ready) == QueueResult::Ok, 4)) return e;
    if (int e = expect(enqueue(&queue, handle(3u, 1u, 2u)) ==
                       QueueResult::InvalidHandle, 5)) return e;
    if (int e = expect(enqueue_ready(&queue, handle(0x523302u, 9u, 0u), TaskState::Ready) ==
                       QueueResult::Full, 6)) return e;
    if (int e = expect(dequeue(&queue, &selected) == QueueResult::Ok &&
                       selected.identity == a.identity && selected.generation == a.generation, 7)) return e;
    if (int e = expect(enqueue_ready(&queue, a, TaskState::Ready) == QueueResult::Ok, 8)) return e;
    if (int e = expect(remove(&queue, handle(a.identity, a.generation + 1u, a.slot)) ==
                       QueueResult::NotFound, 9)) return e;
    if (int e = expect(remove(&queue, b) == QueueResult::Ok, 10)) return e;
    if (int e = expect(dequeue(&queue, &selected) == QueueResult::Ok &&
                       selected.identity == a.identity, 11)) return e;
    if (int e = expect(dequeue(&queue, &selected) == QueueResult::Empty, 12)) return e;
    const TaskHandle reused = handle(a.identity, a.generation + 1u, a.slot);
    if (int e = expect(enqueue_ready(&queue, reused, TaskState::Ready) == QueueResult::Ok, 22)) return e;
    if (int e = expect(remove(&queue, a) == QueueResult::NotFound, 23)) return e;
    if (int e = expect(dequeue(&queue, &selected) == QueueResult::Ok &&
                       handle_matches(selected, reused.identity, reused.generation, reused.slot), 24)) return e;

    // Terminal removal is selective: removing A leaves B's generation-bound
    // handle and FIFO position intact.
    queue = RunnableQueue{};
    if (int e = expect(enqueue_ready(&queue, b, TaskState::Ready) == QueueResult::Ok, 26)) return e;
    if (int e = expect(enqueue_ready(&queue, a, TaskState::Ready) == QueueResult::Ok, 27)) return e;
    if (int e = expect(remove(&queue, a) == QueueResult::Ok && queue.count == 1u &&
                       queue_contains(queue, b) && !queue_contains(queue, a), 28)) return e;
    if (int e = expect(dequeue(&queue, &selected) == QueueResult::Ok &&
                       handle_matches(selected, b.identity, b.generation, b.slot), 29)) return e;

    RetirementEligibility retirement{};
    retirement.handle = a;
    retirement.taskIdentity = a.identity;
    retirement.taskGeneration = a.generation;
    retirement.taskState = TaskState::Quiesced;
    retirement.activeCr3 = 0x1000u;
    retirement.kernelCr3 = 0x1000u;
    retirement.activeTaskAbsent = true;
    retirement.lifecycleStackActive = true;
    retirement.taskContextRetired = true;
    retirement.resourceOwnershipValid = true;
    retirement.survivorPresent = true;
    retirement.survivorReady = true;
    retirement.survivorContextValid = true;
    retirement.survivorResourcesOwned = true;
    if (int e = expect(retirement_rejection(retirement) == RetirementRejection::None, 30)) return e;
    retirement.taskState = TaskState::Ready;
    if (int e = expect(retirement_rejection(retirement) == RetirementRejection::TaskNotTerminal, 36)) return e;
    retirement.taskState = TaskState::Faulted;
    if (int e = expect(retirement_rejection(retirement) == RetirementRejection::TaskNotTerminal, 37)) return e;
    retirement.taskState = TaskState::Exited;
    retirement.survivorReady = false;
    if (int e = expect(retirement_rejection(retirement) == RetirementRejection::SurvivorState, 38)) return e;
    retirement.survivorReady = true;
    retirement.survivorResourcesOwned = false;
    if (int e = expect(retirement_rejection(retirement) == RetirementRejection::SurvivorResources, 39)) return e;
    retirement.survivorResourcesOwned = true;
    retirement.survivorPresent = false;
    if (int e = expect(retirement_rejection(retirement) == RetirementRejection::None, 40)) return e;
    retirement.survivorPresent = true;
    retirement.handleInRunnableQueue = true;
    if (int e = expect(retirement_rejection(retirement) == RetirementRejection::StillRunnable, 31)) return e;
    retirement.handleInRunnableQueue = false;
    retirement.survivorContextValid = false;
    if (int e = expect(retirement_rejection(retirement) == RetirementRejection::SurvivorContext, 32)) return e;
    retirement.survivorContextValid = true;
    retirement.activeCr3 += 0x1000u;
    if (int e = expect(retirement_rejection(retirement) == RetirementRejection::KernelCr3NotActive, 33)) return e;
    retirement.activeCr3 -= 0x1000u;
    retirement.lifecycleStackActive = false;
    if (int e = expect(retirement_rejection(retirement) == RetirementRejection::LifecycleStackInactive, 41)) return e;
    retirement.lifecycleStackActive = true;
    retirement.activeTaskAbsent = false;
    if (int e = expect(retirement_rejection(retirement) == RetirementRejection::ActiveTaskReference, 42)) return e;
    retirement.activeTaskAbsent = true;
    retirement.taskContextRetired = false;
    if (int e = expect(retirement_rejection(retirement) == RetirementRejection::ContextNotOwned, 43)) return e;
    retirement.taskContextRetired = true;
    retirement.resourceOwnershipValid = false;
    if (int e = expect(retirement_rejection(retirement) == RetirementRejection::ResourceOwnership, 44)) return e;
    retirement.resourceOwnershipValid = true;
    retirement.taskGeneration++;
    if (int e = expect(retirement_rejection(retirement) == RetirementRejection::StaleGeneration, 34)) return e;
    retirement.taskGeneration--;
    retirement.alreadyReaped = true;
    if (int e = expect(retirement_rejection(retirement) == RetirementRejection::DuplicateReap, 35)) return e;

    if (int e = expect(valid_isolation_continuation_return(
            false, true, false, false, false, false), 45)) return e;
    if (int e = expect(!valid_isolation_continuation_return(
            false, false, true, true, true, true), 46)) return e;
    if (int e = expect(valid_isolation_continuation_return(
            true, false, true, true, true, true), 47)) return e;
    if (int e = expect(!valid_isolation_continuation_return(
            true, true, true, true, true, true), 48)) return e;
    if (int e = expect(!valid_isolation_continuation_return(
            true, false, false, true, true, true), 49)) return e;
    if (int e = expect(!valid_isolation_continuation_return(
            true, false, true, false, true, true), 50)) return e;
    if (int e = expect(!valid_isolation_continuation_return(
            true, false, true, true, false, true), 51)) return e;
    if (int e = expect(!valid_isolation_continuation_return(
            true, false, true, true, true, false), 52)) return e;

    SavedTaskContext saved{};
    saved.valid = 1u;
    saved.identity = a.identity;
    saved.generation = a.generation;
    saved.cr3 = 0x12345000u;
    InterruptContext& frame = saved.interrupt;
    frame.vector = kernel::amd64_timer_preemption::kIrq0Vector;
    frame.rip = kernel::amd64_protected_task::kTaskUserCodeAddress + 20u;
    frame.cs = kernel::amd64_protected_task::kUserCodeSelector;
    frame.rflags = 0x202u;
    frame.rsp = kernel::amd64_protected_task::kTaskUserStackAddress + 0xFF0u;
    frame.ss = kernel::amd64_protected_task::kUserDataSelector;
    frame.r15 = 15u; frame.r14 = 14u; frame.r13 = 13u; frame.r12 = 12u;
    frame.r11 = 11u; frame.r10 = 10u; frame.r9 = 9u; frame.r8 = 8u;
    frame.rdi = 7u; frame.rsi = 6u; frame.rbp = 5u; frame.rbx = 4u;
    frame.rdx = 3u; frame.rcx = 2u; frame.rax = 1u;
    SavedTaskContext savedCopy = saved;
    if (int e = expect(savedCopy.interrupt.r15 == 15u && savedCopy.interrupt.r14 == 14u &&
                       savedCopy.interrupt.r13 == 13u && savedCopy.interrupt.r12 == 12u &&
                       savedCopy.interrupt.r11 == 11u && savedCopy.interrupt.r10 == 10u &&
                       savedCopy.interrupt.r9 == 9u && savedCopy.interrupt.r8 == 8u &&
                       savedCopy.interrupt.rdi == 7u && savedCopy.interrupt.rsi == 6u &&
                       savedCopy.interrupt.rbp == 5u && savedCopy.interrupt.rbx == 4u &&
                       savedCopy.interrupt.rdx == 3u && savedCopy.interrupt.rcx == 2u &&
                       savedCopy.interrupt.rax == 1u, 25)) return e;

    SavedContextEligibility eligibility{};
    eligibility.saved = &saved;
    eligibility.taskIdentity = a.identity;
    eligibility.taskGeneration = a.generation;
    eligibility.taskState = TaskState::Ready;
    eligibility.taskCr3 = 0x12345018u;
    eligibility.codeBase = kernel::amd64_protected_task::kTaskUserCodeAddress;
    eligibility.codeBytes = kernel::amd64_protected_task::kPageBytes;
    eligibility.stackBase = kernel::amd64_protected_task::kTaskUserStackAddress;
    eligibility.stackBytes = kernel::amd64_protected_task::kPageBytes;
    if (int e = expect(valid_saved_context(eligibility), 13)) return e;
    ++eligibility.taskGeneration;
    if (int e = expect(!valid_saved_context(eligibility), 14)) return e;
    --eligibility.taskGeneration;
    saved.cr3 += 0x1000u;
    if (int e = expect(!valid_saved_context(eligibility), 15)) return e;
    saved.cr3 -= 0x1000u;
    frame.rip = eligibility.codeBase + eligibility.codeBytes;
    if (int e = expect(!valid_saved_context(eligibility), 16)) return e;
    frame.rip = eligibility.codeBase + 20u;
    saved.valid = 0u;
    if (int e = expect(!valid_saved_context(eligibility), 17)) return e;
    saved.valid = 1u;
    eligibility.taskState = TaskState::Exited;
    if (int e = expect(!valid_saved_context(eligibility), 18)) return e;

    return 0;
}
