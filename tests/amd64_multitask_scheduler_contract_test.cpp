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
