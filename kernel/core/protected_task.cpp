#include "include/kernel/protected_task.h"
#include "include/kernel/amd64_exception_contract.h"
#include "include/kernel/amd64_protected_task_contract.h"
#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
#include "include/kernel/amd64_timer_preemption_contract.h"
#include "include/kernel/pit.h"
#endif
#if defined(GXOS_ENABLE_S22R32_MULTITASK_DIAGNOSTIC)
#include "include/kernel/amd64_multitask_scheduler_contract.h"
#endif
#if defined(GXOS_ENABLE_S22R31_CPL3_TERMINATION_DIAGNOSTIC)
#include "include/kernel/amd64_task_termination_contract.h"
#endif
#include "include/kernel/arch.h"
#include "include/kernel/interrupts.h"
#include "include/kernel/native_elf_fault.h"
#include "include/kernel/physical_frame_owner.h"
#include "include/kernel/serial_debug.h"
#include "include/kernel/task_address_space.h"

#if defined(__x86_64__) || defined(_M_X64)
extern "C" {
uint64_t gxos_protected_task_kernel_resume_rsp = 0u;
uint64_t gxos_protected_task_kernel_resume_rip = 0u;
uint64_t gxos_protected_task_kernel_resume_rflags = 0u;
uint64_t gxos_protected_task_kernel_fs_base = 0u;
uint64_t gxos_protected_task_kernel_gs_base = 0u;
extern uint8_t gxos_amd64_user_entry_stack_bottom[];
extern uint8_t gxos_amd64_user_entry_stack_top[];
extern uint8_t gxos_task_lifecycle_stack_bottom[];
extern uint8_t gxos_task_lifecycle_stack_top[];
extern uint8_t gxos_s22r30_scheduler_stack_bottom[];
extern uint8_t gxos_s22r30_scheduler_stack_top[];
extern uint8_t gxos_s22r30_irq_stack[];
extern uint8_t gxos_amd64_user_kernel_resume[];
void gxos_amd64_call_s22r30_scheduler_stack(void (*entry)(void*), void* arg,
                                             uint64_t stackTop);
[[noreturn]] void gxos_amd64_abandon_irq0_to_kernel_continuation(uint64_t kernelCr3);
#if defined(GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC)
extern uint8_t gxos_s22r33_cleanup_stack_bottom[];
extern uint8_t gxos_s22r33_cleanup_stack_top[];
[[noreturn]] void gxos_amd64_call_s22r33_cleanup_stack(void (*entry)(void*),
                                                        void* arg);
[[noreturn]] void gxos_amd64_resume_s22r32_context(
    const kernel::amd64_timer_preemption::InterruptContext* context,
    uint64_t taskCr3);
#endif
}
#endif

namespace kernel {
namespace interrupts {
bool set_user_entry_stack(uint64_t stackBase, uint64_t stackBytes);
bool user_selectors_valid();
bool user_exit_gate_valid();
uint64_t irq0_dispatch_count();
void get_pic_masks(uint8_t* masterMask, uint8_t* slaveMask);
void set_pic_masks(uint8_t masterMask, uint8_t slaveMask);
}
}

namespace kernel {
namespace protected_task {

#if defined(__x86_64__) || defined(_M_X64)

namespace {

static const uint64_t kCr3AddressMask = 0x000FFFFFFFFFF000ull;
static const uint64_t kExpectedUserDataValue = 42u;
static const uint64_t kExpectedUserCodeSelector =
    amd64_protected_task::kUserCodeSelector;
static const uint32_t kDiagnosticTaskIdBase = 0x522800u;
static const uint32_t kDiagnosticTaskCycles = 3u;
static const uint64_t kUserStackPointer =
    memory::kTaskUserStackAddress + memory::kOwnedFrameBytes - 16u;
static const uint64_t kUserExitRip = memory::kTaskUserCodeAddress + 50u;
static const uint64_t kPageFaultError = 0x4u;
static const uint64_t kGeneralProtectionError = (0x81u << 3u) | 0x2u;

enum class TerminalStatus : uint8_t {
    None = 0,
    Exited,
    Faulted,
    Terminated
};

enum class DiagnosticKind : uint8_t {
    Normal = 0,
    PageFault,
    InvalidOpcode,
    GeneralProtection,
    TimerPreemption,
    TimerTermination,
    TimerMultitaskA,
    TimerMultitaskB
};

struct ProtectedTaskDescriptor {
    uint32_t identity;
    uint32_t generation;
    amd64_protected_task::TaskState state;
    memory::TaskAddressSpace addressSpace;
    uint64_t kernelCr3;
    uint64_t codeFrame;
    uint64_t dataFrame;
    uint64_t stackFrame;
    uint64_t expectedExitRip;
    uint64_t expectedUserRsp;
    uint64_t expectedUserRflags;
    uint64_t observedExitRip;
    uint64_t observedExitCs;
    uint64_t observedFaultVector;
    uint64_t observedFaultError;
    uint64_t observedFaultRip;
    uint64_t observedFaultCr2;
    uint64_t expectedFaultVector;
    uint64_t expectedFaultError;
    uint64_t expectedFaultCr2;
    DiagnosticKind diagnosticKind;
    amd64_exception::FaultRecord savedFault;
    amd64_protected_task::UserExitFrame savedExitFrame;
    uint64_t userResult;
    TerminalStatus terminalStatus;
};

#if defined(GXOS_ENABLE_S22R32_MULTITASK_DIAGNOSTIC)
static const uint64_t kS22R32WorkloadIterations = 100000000u;
static const uint64_t kS22R32DoneMarkerA = 0xA22A000000000001ull;
static const uint64_t kS22R32DoneMarkerB = 0xB22B000000000002ull;
static const uint8_t kS22R32SequenceCapacity = 64u;

struct S22R32TaskSlot {
    ProtectedTaskDescriptor task;
    amd64_multitask_scheduler::SavedTaskContext context;
    memory::FrameAccounting baselineBefore;
    uint64_t lastIterations;
    uint64_t progressObservations;
    uint64_t savedInterrupts;
    uint64_t resumedAfterPreemption;
    uint64_t cancellationInterrupts;
    uint64_t cancellationProgressAtRequest;
    uint8_t started;
    bool cancellationCommitted;
};

struct S22R32Counters {
    uint64_t irqEntries;
    uint64_t schedulerDecisions;
    uint64_t taskSwitches;
    uint64_t sameTaskResumes;
    uint64_t completedTasks;
    uint64_t invalidContexts;
    uint64_t sequenceOverflow;
    uint8_t sequence[kS22R32SequenceCapacity];
    uint8_t sequenceCount;
};

static S22R32TaskSlot s_s22r32Tasks[amd64_multitask_scheduler::kRunnableQueueCapacity]{};
static amd64_multitask_scheduler::RunnableQueue s_s22r32RunnableQueue{};
static S22R32Counters s_s22r32Counters{};
static volatile bool s_s22r32MultitaskActive = false;
static volatile bool s_s22r32SchedulerBusy = false;
static uint8_t s_s22r32CurrentSlot = 0xFFu;

#if defined(GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC)
enum class S22R33Scenario : uint8_t { None = 0, Fault, Cancel };
static const uint64_t kS22R33CancellationIrqBudget = 2u;
static S22R33Scenario s_s22r33Scenario = S22R33Scenario::None;
static memory::FrameAccounting s_s22r33InitialAccounting{};
static volatile bool s_s22r33FaultAccepted = false;
static volatile bool s_s22r33CancelAccepted = false;
static volatile bool s_s22r33SurvivorResumeIssued = false;
static uint64_t s_s22r33SurvivorProgressAtRetirement = 0u;
static uint64_t s_s22r33CancelExitDispatches = 0u;
#endif
#endif

static ProtectedTaskDescriptor s_task{};
static ProtectedTaskDescriptor* s_activeTask = nullptr;
static bool s_cycleFailed = false;
static uint32_t s_taskGeneration = 0u;

#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
static const uint64_t kS22R30WorkloadIterations = 100000000u;
static const uint64_t kS22R30SchedulerCanary = 0x5332325233305343ull;
static volatile bool s_s22r30PreemptionActive = false;

struct S22R30Counters {
    volatile uint64_t cpl3TimerInterrupts;
    volatile uint64_t schedulerEntries;
    volatile uint64_t eligibleDecisions;
    volatile uint64_t contextSwitches;
    volatile uint64_t kernelProgress;
    volatile uint64_t resumeCommits;
    volatile uint64_t resumeObserved;
    volatile uint64_t contextRestoreFailures;
    volatile uint64_t terminationRequests;
    volatile uint64_t reapingEvents;
    volatile uint64_t lastIterations;
    volatile uint64_t lastRax;
    volatile uint64_t lastRip;
    volatile uint64_t lastRflags;
    volatile uint64_t lastRsp;
    volatile uint64_t lastCs;
    volatile uint64_t lastSs;
    volatile uint64_t lastVector;
    volatile uint64_t lastErrorCode;
    volatile uint64_t lastRbx;
};

static S22R30Counters s_s22r30Counters{};
#endif

#if defined(GXOS_ENABLE_S22R31_CPL3_TERMINATION_DIAGNOSTIC)
static const uint64_t kS22R31CancellationIrqBudget = 4u;

struct S22R31TerminationRecord {
    uint32_t taskIdentity;
    uint32_t taskGeneration;
    uint64_t requestIrqCount;
    uint64_t taskCr3;
    uint64_t kernelCr3;
    uint64_t progressAtRequest;
    uint64_t progressAtContinuation;
    uint64_t exitDispatchesAtStart;
    uint64_t exitDispatchesAtContinuation;
    amd64_task_termination::CancellationRejection eligibilityResult;
    amd64_timer_preemption::InterruptContext interruptedContext;
    bool armed;
    bool requestCommitted;
    bool quiesced;
    bool reapingStarted;
    bool reaped;
};

static S22R31TerminationRecord s_s22r31Termination{};
static volatile uint64_t s_s22r31EligibleIrqCount = 0u;
static volatile uint64_t s_s22r31ExitDispatchCount = 0u;
static bool s_s22r31CancellationConsumed = false;
#endif

extern "C" void gxos_amd64_call_on_lifecycle_stack(void (*entry)(void*), void* context);
extern "C" void gxos_amd64_enter_user(uint64_t entry, uint64_t userRsp,
                                       uint64_t userRflags);
[[noreturn]] static void halt_forever()
{
    arch::disable_interrupts();
    for (;;) arch::halt();
}

static bool transition_task(amd64_protected_task::TaskState next)
{
    if (!amd64_protected_task::can_transition(s_task.state, next)) return false;
    s_task.state = next;
    return true;
}

#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
static void s22r30_increment(volatile uint64_t* counter)
{
    if (*counter != ~static_cast<uint64_t>(0u)) ++*counter;
}

struct S22R30Snapshot {
    uint64_t pitTicks;
    uint64_t irq0Dispatches;
    uint64_t cpl3TimerInterrupts;
    uint64_t schedulerEntries;
    uint64_t eligibleDecisions;
    uint64_t contextSwitches;
    uint64_t kernelProgress;
    uint64_t resumeCommits;
    uint64_t resumeObserved;
    uint64_t contextRestoreFailures;
    uint64_t terminationRequests;
    uint64_t reapingEvents;
    uint64_t taskIdentity;
    uint64_t taskCr3;
    uint64_t activeCr3;
    uint64_t lastIterations;
    uint64_t lastRax;
    uint64_t lastRip;
    uint64_t lastRflags;
    uint64_t lastRsp;
    uint64_t lastCs;
    uint64_t lastSs;
    uint64_t lastVector;
    uint64_t lastErrorCode;
    uint64_t lastRbx;
    uint8_t picMasterMask;
    uint8_t picSlaveMask;
    uint8_t kernelIf;
    uint8_t taskIf;
    uint8_t eligible;
};

static uint64_t current_rflags()
{
    uint64_t flags = 0u;
    asm volatile("pushfq; popq %0" : "=r"(flags) : : "memory");
    return flags;
}

static S22R30Snapshot take_s22r30_snapshot()
{
    const uint64_t priorFlags = current_rflags();
    arch::disable_interrupts();
    S22R30Snapshot snapshot{};
    snapshot.pitTicks = pit::ticks();
    snapshot.irq0Dispatches = interrupts::irq0_dispatch_count();
    snapshot.cpl3TimerInterrupts = s_s22r30Counters.cpl3TimerInterrupts;
    snapshot.schedulerEntries = s_s22r30Counters.schedulerEntries;
    snapshot.eligibleDecisions = s_s22r30Counters.eligibleDecisions;
    snapshot.contextSwitches = s_s22r30Counters.contextSwitches;
    snapshot.kernelProgress = s_s22r30Counters.kernelProgress;
    snapshot.resumeCommits = s_s22r30Counters.resumeCommits;
    snapshot.resumeObserved = s_s22r30Counters.resumeObserved;
    snapshot.contextRestoreFailures = s_s22r30Counters.contextRestoreFailures;
    snapshot.terminationRequests = s_s22r30Counters.terminationRequests;
    snapshot.reapingEvents = s_s22r30Counters.reapingEvents;
    snapshot.taskIdentity = s_task.identity;
    snapshot.taskCr3 = s_task.addressSpace.rootPhysicalAddress & kCr3AddressMask;
    snapshot.activeCr3 = arch::read_cr3() & kCr3AddressMask;
    snapshot.lastIterations = s_s22r30Counters.lastIterations;
    snapshot.lastRax = s_s22r30Counters.lastRax;
    snapshot.lastRip = s_s22r30Counters.lastRip;
    snapshot.lastRflags = s_s22r30Counters.lastRflags;
    snapshot.lastRsp = s_s22r30Counters.lastRsp;
    snapshot.lastCs = s_s22r30Counters.lastCs;
    snapshot.lastSs = s_s22r30Counters.lastSs;
    snapshot.lastVector = s_s22r30Counters.lastVector;
    snapshot.lastErrorCode = s_s22r30Counters.lastErrorCode;
    snapshot.lastRbx = s_s22r30Counters.lastRbx;
    interrupts::get_pic_masks(&snapshot.picMasterMask, &snapshot.picSlaveMask);
    snapshot.kernelIf = (priorFlags & amd64_timer_preemption::kInterruptEnableFlag) != 0u ? 1u : 0u;
    snapshot.taskIf = (s_task.expectedUserRflags & amd64_timer_preemption::kInterruptEnableFlag) != 0u ? 1u : 0u;
    snapshot.eligible = s_s22r30PreemptionActive &&
        s_activeTask == &s_task &&
        s_task.state == amd64_protected_task::TaskState::Running ? 1u : 0u;
    if ((priorFlags & amd64_timer_preemption::kInterruptEnableFlag) != 0u) {
        arch::enable_interrupts();
    }
    return snapshot;
}

static void initialize_s22r30_scheduler_stack()
{
    uint64_t* words = reinterpret_cast<uint64_t*>(gxos_s22r30_scheduler_stack_bottom);
    for (uint32_t i = 0u; i < 8u; ++i) words[i] = kS22R30SchedulerCanary ^ i;
}

static bool s22r30_scheduler_stack_intact()
{
    const uint64_t* words = reinterpret_cast<const uint64_t*>(gxos_s22r30_scheduler_stack_bottom);
    for (uint32_t i = 0u; i < 8u; ++i) {
        if (words[i] != (kS22R30SchedulerCanary ^ i)) return false;
    }
    return true;
}

static uint64_t xor_1_to_n(uint64_t n)
{
    switch (n & 3u) {
    case 0u: return n;
    case 1u: return 1u;
    case 2u: return n + 1u;
    default: return 0u;
    }
}

static void reset_s22r30_counters()
{
    s_s22r30Counters.cpl3TimerInterrupts = 0u;
    s_s22r30Counters.schedulerEntries = 0u;
    s_s22r30Counters.eligibleDecisions = 0u;
    s_s22r30Counters.contextSwitches = 0u;
    s_s22r30Counters.kernelProgress = 0u;
    s_s22r30Counters.resumeCommits = 0u;
    s_s22r30Counters.resumeObserved = 0u;
    s_s22r30Counters.contextRestoreFailures = 0u;
    s_s22r30Counters.terminationRequests = 0u;
    s_s22r30Counters.reapingEvents = 0u;
    s_s22r30Counters.lastIterations = 0u;
    s_s22r30Counters.lastRax = 0u;
    s_s22r30Counters.lastRip = 0u;
    s_s22r30Counters.lastRflags = 0u;
    s_s22r30Counters.lastRsp = 0u;
    s_s22r30Counters.lastCs = 0u;
    s_s22r30Counters.lastSs = 0u;
    s_s22r30Counters.lastVector = 0u;
    s_s22r30Counters.lastErrorCode = 0u;
    s_s22r30Counters.lastRbx = 0u;
}

static void print_s22r30_snapshot(const char* label,
                                  const S22R30Snapshot& snapshot)
{
    serial::puts("[S22R30-WORKLOAD-"); serial::puts(label); serial::puts("]");
    serial::puts(" task=0x"); serial::put_hex64(snapshot.taskIdentity);
    serial::puts(" PIT="); serial::put_hex64(snapshot.pitTicks);
    serial::puts(" IRQ0="); serial::put_hex64(snapshot.irq0Dispatches);
    serial::puts(" CPL3-IRQ0="); serial::put_hex64(snapshot.cpl3TimerInterrupts);
    serial::puts(" scheduler="); serial::put_hex64(snapshot.schedulerEntries);
    serial::puts(" eligible="); serial::put_hex64(snapshot.eligibleDecisions);
    serial::puts(" context-switches="); serial::put_hex64(snapshot.contextSwitches);
    serial::puts(" kernel-progress="); serial::put_hex64(snapshot.kernelProgress);
    serial::puts(" resume-commits="); serial::put_hex64(snapshot.resumeCommits);
    serial::puts(" resume-observed="); serial::put_hex64(snapshot.resumeObserved);
    serial::puts(" restore-failures="); serial::put_hex64(snapshot.contextRestoreFailures);
    serial::puts(" termination-requests="); serial::put_hex64(snapshot.terminationRequests);
    serial::puts(" reaped="); serial::put_hex64(snapshot.reapingEvents);
    serial::puts(" kernel-IF="); serial::put_hex8(snapshot.kernelIf);
    serial::puts(" task-IF="); serial::put_hex8(snapshot.taskIf);
    serial::puts(" PIC-master=0x"); serial::put_hex8(snapshot.picMasterMask);
    serial::puts(" PIC-slave=0x"); serial::put_hex8(snapshot.picSlaveMask);
    serial::puts(" eligible-state="); serial::put_hex8(snapshot.eligible);
    serial::puts(" task-CR3=0x"); serial::put_hex64(snapshot.taskCr3);
    serial::puts(" active-CR3=0x"); serial::put_hex64(snapshot.activeCr3);
    serial::puts(" RIP=0x"); serial::put_hex64(snapshot.lastRip);
    serial::puts(" RSP=0x"); serial::put_hex64(snapshot.lastRsp);
    serial::puts(" CS=0x"); serial::put_hex64(snapshot.lastCs);
    serial::puts(" SS=0x"); serial::put_hex64(snapshot.lastSs);
    serial::puts(" RFLAGS=0x"); serial::put_hex64(snapshot.lastRflags);
    serial::puts(" vector=0x"); serial::put_hex64(snapshot.lastVector);
    serial::puts(" error=0x"); serial::put_hex64(snapshot.lastErrorCode);
    serial::puts(" RAX=0x"); serial::put_hex64(snapshot.lastRax);
    serial::puts(" RBX=0x"); serial::put_hex64(snapshot.lastRbx);
    serial::puts(" iterations=0x"); serial::put_hex64(snapshot.lastIterations);
    serial::putc('\n');
}

[[noreturn]] static void s22r30_preemption_fail(
    const char* reason,
    const amd64_timer_preemption::InterruptContext* context)
{
    s22r30_increment(&s_s22r30Counters.contextRestoreFailures);
    serial::puts("[S22R30-SCHED] failure=");
    serial::puts(reason);
    serial::puts(" task=0x"); serial::put_hex32(s_task.identity);
    serial::puts(" state=0x"); serial::put_hex8(static_cast<uint8_t>(s_task.state));
    serial::puts(" CR3=0x"); serial::put_hex64(arch::read_cr3() & kCr3AddressMask);
    if (context) {
        serial::puts(" vector=0x"); serial::put_hex64(context->vector);
        serial::puts(" RIP=0x"); serial::put_hex64(context->rip);
        serial::puts(" CS=0x"); serial::put_hex64(context->cs);
        serial::puts(" RFLAGS=0x"); serial::put_hex64(context->rflags);
        serial::puts(" RSP=0x"); serial::put_hex64(context->rsp);
        serial::puts(" SS=0x"); serial::put_hex64(context->ss);
        serial::puts(" RAX=0x"); serial::put_hex64(context->rax);
        serial::puts(" RBX=0x"); serial::put_hex64(context->rbx);
    }
    serial::putc('\n');
    halt_forever();
}

static void s22r30_scheduler_step(void* argument)
{
    const auto* context = static_cast<const amd64_timer_preemption::InterruptContext*>(argument);
    if (!context || s_activeTask != &s_task ||
        s_task.state != amd64_protected_task::TaskState::Ready ||
        s_task.identity == 0u || !s_task.addressSpace.initialized ||
        (arch::read_cr3() & kCr3AddressMask) !=
            (s_task.addressSpace.rootPhysicalAddress & kCr3AddressMask)) {
        s22r30_preemption_fail("scheduler-context-ownership", context);
    }

    s22r30_increment(&s_s22r30Counters.schedulerEntries);
    s22r30_increment(&s_s22r30Counters.kernelProgress);
    if (!transition_task(amd64_protected_task::TaskState::Running)) {
        s22r30_preemption_fail("scheduler-runnable-selection", context);
    }
}

#if defined(GXOS_ENABLE_S22R31_CPL3_TERMINATION_DIAGNOSTIC)
static uint64_t s22r31_current_rsp()
{
    uint64_t value = 0u;
    asm volatile("mov %%rsp, %0" : "=r"(value) : : "memory");
    return value;
}

static bool s22r31_pointer_in_range(uint64_t pointer, uint64_t base, uint64_t top)
{
    return top >= base && pointer >= base && pointer < top;
}

static bool s22r31_irq_stack_intact()
{
    const uint64_t* words = reinterpret_cast<const uint64_t*>(gxos_s22r30_irq_stack);
    const uint64_t canary = 0x5332325233304951ull;
    for (uint32_t i = 0u; i < 8u; ++i) {
        if (words[i] != (canary ^ i)) return false;
    }
    return true;
}

static bool s22r31_interrupt_frame_on_ist2(
    const amd64_timer_preemption::InterruptContext* context)
{
    const uint64_t base = reinterpret_cast<uintptr_t>(gxos_s22r30_irq_stack);
    const uint64_t top = base + 16u * 1024u;
    const uint64_t pointer = reinterpret_cast<uintptr_t>(context);
    return pointer >= base + 64u && pointer <= top - sizeof(*context);
}

static bool s22r31_saved_lifecycle_continuation_valid()
{
    const uint64_t base = reinterpret_cast<uintptr_t>(gxos_task_lifecycle_stack_bottom);
    const uint64_t top = reinterpret_cast<uintptr_t>(gxos_task_lifecycle_stack_top);
    const uint64_t rsp = gxos_protected_task_kernel_resume_rsp;
    const uint64_t flags = gxos_protected_task_kernel_resume_rflags;
    const uint64_t forbidden = amd64_timer_preemption::kTrapFlag |
        amd64_timer_preemption::kDirectionFlag |
        amd64_timer_preemption::kIoPrivilegeLevel |
        amd64_timer_preemption::kNestedTaskFlag |
        amd64_timer_preemption::kVirtual8086Flag;
    return s22r31_pointer_in_range(rsp, base + 64u, top) &&
           (rsp & 0xFu) == 8u &&
           gxos_protected_task_kernel_resume_rip ==
               reinterpret_cast<uintptr_t>(gxos_amd64_user_kernel_resume) &&
           (flags & 0x2u) != 0u && (flags & forbidden) == 0u;
}

static bool s22r31_task_resources_owned()
{
    if (!s_task.addressSpace.initialized ||
        s_task.addressSpace.taskId != s_task.identity ||
        (s_task.addressSpace.rootPhysicalAddress & kCr3AddressMask) == 0u) {
        return false;
    }
    memory::FrameInfo root{};
    memory::FrameInfo code{};
    memory::FrameInfo data{};
    memory::FrameInfo stack{};
    return memory::query_frame(s_task.addressSpace.rootPhysicalAddress, &root) ==
               memory::FrameStatus::Ok &&
           root.kind == memory::FrameKind::PageTableStorage &&
           root.taskId == s_task.identity &&
           memory::query_frame(s_task.codeFrame, &code) == memory::FrameStatus::Ok &&
           code.kind == memory::FrameKind::TaskPrivateCode &&
           code.taskId == s_task.identity && code.mapped &&
           memory::query_frame(s_task.dataFrame, &data) == memory::FrameStatus::Ok &&
           data.kind == memory::FrameKind::TaskPrivateData &&
           data.taskId == s_task.identity && data.mapped &&
           memory::query_frame(s_task.stackFrame, &stack) == memory::FrameStatus::Ok &&
           stack.kind == memory::FrameKind::TaskPrivateStack &&
           stack.taskId == s_task.identity && stack.mapped;
}

static void s22r31_log_cancellation_rejection(
    amd64_task_termination::CancellationRejection reason)
{
    serial::puts("[S22R31-CANCEL] decision=REJECTED predicate=");
    serial::puts(amd64_task_termination::cancellation_rejection_name(reason));
    serial::puts(" task=0x"); serial::put_hex32(s_task.identity);
    serial::puts(" generation=0x"); serial::put_hex32(s_task.generation);
    serial::puts(" state=0x"); serial::put_hex8(static_cast<uint8_t>(s_task.state));
    serial::puts(" CR3=0x"); serial::put_hex64(arch::read_cr3() & kCr3AddressMask);
    serial::putc('\n');
}

[[noreturn]] static void s22r31_termination_fail(
    const char* reason,
    const amd64_timer_preemption::InterruptContext* context)
{
    serial::puts("[S22R31-CANCEL] failure="); serial::puts(reason);
    serial::puts(" task=0x"); serial::put_hex32(s_task.identity);
    serial::puts(" generation=0x"); serial::put_hex32(s_task.generation);
    serial::puts(" state=0x"); serial::put_hex8(static_cast<uint8_t>(s_task.state));
    serial::puts(" CR3=0x"); serial::put_hex64(arch::read_cr3() & kCr3AddressMask);
    serial::puts(" RSP=0x"); serial::put_hex64(s22r31_current_rsp());
    if (context) {
        serial::puts(" vector=0x"); serial::put_hex64(context->vector);
        serial::puts(" RIP=0x"); serial::put_hex64(context->rip);
        serial::puts(" CS=0x"); serial::put_hex64(context->cs);
        serial::puts(" RFLAGS=0x"); serial::put_hex64(context->rflags);
    }
    serial::putc('\n');
    halt_forever();
}

static bool s22r31_reap_contract_valid()
{
    const uint64_t rsp = s22r31_current_rsp();
    const uint64_t lifecycleBase = reinterpret_cast<uintptr_t>(gxos_task_lifecycle_stack_bottom);
    const uint64_t lifecycleTop = reinterpret_cast<uintptr_t>(gxos_task_lifecycle_stack_top);
    const uint64_t irqBase = reinterpret_cast<uintptr_t>(gxos_s22r30_irq_stack);
    const uint64_t irqTop = irqBase + 16u * 1024u;
    const uint64_t schedulerBase = reinterpret_cast<uintptr_t>(gxos_s22r30_scheduler_stack_bottom);
    const uint64_t schedulerTop = reinterpret_cast<uintptr_t>(gxos_s22r30_scheduler_stack_top);
    const uint64_t entryBase = reinterpret_cast<uintptr_t>(gxos_amd64_user_entry_stack_bottom);
    const uint64_t entryTop = reinterpret_cast<uintptr_t>(gxos_amd64_user_entry_stack_top);

    amd64_task_termination::ReapEligibility eligibility{};
    eligibility.taskIdentity = s_task.identity;
    eligibility.requestTaskIdentity = s_s22r31Termination.taskIdentity;
    eligibility.taskGeneration = s_task.generation;
    eligibility.requestGeneration = s_s22r31Termination.taskGeneration;
    eligibility.taskState = s_task.state;
    eligibility.activeCr3 = arch::read_cr3();
    eligibility.kernelCr3 = s_task.kernelCr3;
    eligibility.activeTaskAbsent = s_activeTask == nullptr;
    eligibility.lifecycleStackActive =
        s22r31_pointer_in_range(rsp, lifecycleBase, lifecycleTop);
    eligibility.irqStackInactive = !s22r31_pointer_in_range(rsp, irqBase, irqTop) &&
                                   s22r31_irq_stack_intact();
    eligibility.schedulerStackInactive =
        !s22r31_pointer_in_range(rsp, schedulerBase, schedulerTop) &&
        s22r30_scheduler_stack_intact();
    eligibility.userEntryStackInactive =
        !s22r31_pointer_in_range(rsp, entryBase, entryTop);
    eligibility.terminationCommitted = s_s22r31Termination.requestCommitted &&
        s_task.terminalStatus == TerminalStatus::Terminated;
    eligibility.resourceOwnershipValid = s22r31_task_resources_owned();
    eligibility.reapingAlreadyStarted = s_s22r31Termination.reapingStarted;
    const amd64_task_termination::ReapRejection rejection =
        amd64_task_termination::reap_rejection(eligibility);
    if (rejection != amd64_task_termination::ReapRejection::None) {
        serial::puts("[S22R31-REAP] decision=REJECTED predicate=");
        serial::puts(amd64_task_termination::reap_rejection_name(rejection));
        serial::puts(" task=0x"); serial::put_hex32(s_task.identity);
        serial::puts(" generation=0x"); serial::put_hex32(s_task.generation);
        serial::puts(" CR3=0x"); serial::put_hex64(arch::read_cr3() & kCr3AddressMask);
        serial::puts(" RSP=0x"); serial::put_hex64(rsp);
        serial::putc('\n');
        return false;
    }
    return true;
}

[[noreturn]] static void s22r31_cancel_to_lifecycle()
{
    if (!s22r31_irq_stack_intact() || !s22r30_scheduler_stack_intact()) {
        s22r30_preemption_fail("cancellation-stack-canary", &s_s22r31Termination.interruptedContext);
    }
    gxos_amd64_abandon_irq0_to_kernel_continuation(s_task.kernelCr3);
}

static bool s22r31_request_cancellation(
    const amd64_timer_preemption::InterruptContext* context)
{
    if (!s_s22r31Termination.armed || s_s22r31CancellationConsumed) return false;
    if (s_s22r31EligibleIrqCount != ~static_cast<uint64_t>(0u))
        ++s_s22r31EligibleIrqCount;
    if (s_s22r31EligibleIrqCount < kS22R31CancellationIrqBudget) return false;

    amd64_task_termination::CancellationEligibility eligibility{};
    eligibility.taskIdentity = s_task.identity;
    eligibility.activeTaskIdentity = s_activeTask ? s_activeTask->identity : 0u;
    eligibility.requestTaskIdentity = s_s22r31Termination.taskIdentity;
    eligibility.taskGeneration = s_task.generation;
    eligibility.activeGeneration = s_activeTask ? s_activeTask->generation : 0u;
    eligibility.requestGeneration = s_s22r31Termination.taskGeneration;
    eligibility.taskState = s_task.state;
    eligibility.diagnosticClassEligible =
        s_task.diagnosticKind == DiagnosticKind::TimerTermination &&
        s_s22r31Termination.armed;
    eligibility.activeDescriptor = s_activeTask == &s_task;
    eligibility.userOrigin = context &&
        amd64_protected_task::is_user_origin(context->cs);
    eligibility.interruptedContextValid = context &&
        s22r31_interrupt_frame_on_ist2(context) &&
        amd64_timer_preemption::valid_user_irq0_context({
            context, s_task.identity,
            s_activeTask ? s_activeTask->identity : 0u,
            s_task.state, s_task.addressSpace.rootPhysicalAddress,
            arch::read_cr3(), memory::kTaskUserCodeAddress,
            memory::kOwnedFrameBytes, memory::kTaskUserStackAddress,
            memory::kOwnedFrameBytes});
    eligibility.cr3OwnershipValid =
        (arch::read_cr3() & kCr3AddressMask) ==
            (s_task.addressSpace.rootPhysicalAddress & kCr3AddressMask) &&
        s_task.addressSpace.taskId == s_task.identity;
    eligibility.continuationValid = s22r31_saved_lifecycle_continuation_valid() &&
        (s_task.kernelCr3 & kCr3AddressMask) != 0u;
    eligibility.schedulerHealthy = s_s22r30Counters.cpl3TimerInterrupts ==
            kS22R31CancellationIrqBudget &&
        s_s22r30Counters.eligibleDecisions + 1u == kS22R31CancellationIrqBudget &&
        s_s22r30Counters.schedulerEntries == s_s22r30Counters.eligibleDecisions &&
        s_s22r30Counters.contextSwitches == s_s22r30Counters.eligibleDecisions &&
        s_s22r30Counters.kernelProgress == s_s22r30Counters.eligibleDecisions &&
        s_s22r30Counters.resumeCommits == s_s22r30Counters.eligibleDecisions &&
        s22r30_scheduler_stack_intact();
    eligibility.reaperOwnershipValid = s22r31_task_resources_owned();
    eligibility.irqAcknowledged = true; // irq_dispatch calls this only after PIC EOI.
    eligibility.requestAlreadyPending = s_s22r31Termination.requestCommitted ||
        s_task.state == amd64_protected_task::TaskState::TerminationRequested ||
        s_task.state == amd64_protected_task::TaskState::Quiesced ||
        s_task.state == amd64_protected_task::TaskState::Reaped;
    const amd64_task_termination::CancellationRejection rejection =
        amd64_task_termination::cancellation_rejection(eligibility);
    s_s22r31Termination.eligibilityResult = rejection;
    if (rejection != amd64_task_termination::CancellationRejection::None) {
        s_s22r31CancellationConsumed = true;
        s22r31_log_cancellation_rejection(rejection);
        return false;
    }

    uint64_t* data = static_cast<uint64_t*>(memory::task_frame_pointer(
        s_task.dataFrame, memory::FrameKind::TaskPrivateData, s_task.identity));
    if (!data || context->rip < memory::kTaskUserCodeAddress + 10u ||
        context->rip > memory::kTaskUserCodeAddress + 15u || data[0] == 0u) {
        s_s22r31CancellationConsumed = true;
        s_s22r31Termination.eligibilityResult =
            amd64_task_termination::CancellationRejection::InvalidInterruptedContext;
        s22r31_log_cancellation_rejection(s_s22r31Termination.eligibilityResult);
        return false;
    }

    s_s22r31Termination.requestIrqCount = interrupts::irq0_dispatch_count();
    s_s22r31Termination.taskCr3 = arch::read_cr3() & kCr3AddressMask;
    s_s22r31Termination.kernelCr3 = s_task.kernelCr3;
    s_s22r31Termination.progressAtRequest = data[0];
    s_s22r31Termination.interruptedContext = *context;
    s_s22r31Termination.requestCommitted = true;
    s_s22r31Termination.armed = false;
    s_s22r31CancellationConsumed = true;
    s22r30_increment(&s_s22r30Counters.terminationRequests);
    s_task.terminalStatus = TerminalStatus::Terminated;
    if (!transition_task(amd64_protected_task::TaskState::TerminationRequested)) {
        s_s22r31Termination.requestCommitted = false;
        s22r30_preemption_fail("cancellation-state-transition", context);
    }

    serial::puts("[S22R31-CANCEL] request task=0x"); serial::put_hex32(s_task.identity);
    serial::puts(" generation=0x"); serial::put_hex32(s_task.generation);
    serial::puts(" source=kernel-irq0-budget irq=0x");
    serial::put_hex64(s_s22r31Termination.requestIrqCount);
    serial::puts(" eligible-user-irqs=0x"); serial::put_hex64(s_s22r31EligibleIrqCount);
    serial::puts(" prior-resume-commits=0x");
    serial::put_hex64(s_s22r30Counters.resumeCommits);
    serial::puts(" active-state=Running eligibility=PASS decision=TERMINATE progress=0x");
    serial::put_hex64(s_s22r31Termination.progressAtRequest);
    serial::puts(" resume=forbidden eoi=complete\n");

    s_activeTask = nullptr;
    s_s22r30PreemptionActive = false;
    s22r31_cancel_to_lifecycle();
}
#endif

static void s22r30_handle_irq0(
    const amd64_timer_preemption::InterruptContext* context)
{
    if (!s_s22r30PreemptionActive) return;
    s22r30_increment(&s_s22r30Counters.cpl3TimerInterrupts);

    amd64_timer_preemption::Eligibility eligibility{};
    eligibility.context = context;
    eligibility.taskIdentity = s_task.identity;
    eligibility.activeTaskIdentity = s_activeTask ? s_activeTask->identity : 0u;
    eligibility.taskState = s_task.state;
    eligibility.taskCr3 = s_task.addressSpace.rootPhysicalAddress;
    eligibility.activeCr3 = arch::read_cr3();
    eligibility.codeBase = memory::kTaskUserCodeAddress;
    eligibility.codeBytes = memory::kOwnedFrameBytes;
    eligibility.stackBase = memory::kTaskUserStackAddress;
    eligibility.stackBytes = memory::kOwnedFrameBytes;
    if (!amd64_timer_preemption::valid_user_irq0_context(eligibility)) {
        s22r30_preemption_fail("ineligible-user-interrupt-frame", context);
    }

#if defined(GXOS_ENABLE_S22R31_CPL3_TERMINATION_DIAGNOSTIC)
    if (s_task.diagnosticKind == DiagnosticKind::TimerTermination &&
        s22r31_request_cancellation(context)) {
        s22r30_preemption_fail("cancellation-returned-to-irq", context);
    }
#endif

    const uint64_t loopBegin = memory::kTaskUserCodeAddress + 14u;
    const uint64_t loopEnd = memory::kTaskUserCodeAddress + 25u;
    const bool inWorkloadLoop = context->rip >= loopBegin && context->rip <= loopEnd;
    if (inWorkloadLoop && context->rax > kS22R30WorkloadIterations) {
        s22r30_preemption_fail("workload-progress-range", context);
    }
    if (inWorkloadLoop && s_s22r30Counters.lastIterations != 0u &&
        context->rax < s_s22r30Counters.lastIterations) {
        s22r30_preemption_fail("workload-progress-regressed", context);
    }
    if (inWorkloadLoop && s_s22r30Counters.cpl3TimerInterrupts > 1u &&
        context->rax > s_s22r30Counters.lastIterations) {
        s22r30_increment(&s_s22r30Counters.resumeObserved);
    }
    if (inWorkloadLoop) {
        s_s22r30Counters.lastIterations = context->rax;
    }
    s_s22r30Counters.lastRax = context->rax;
    s_s22r30Counters.lastRip = context->rip;
    s_s22r30Counters.lastRflags = context->rflags;
    s_s22r30Counters.lastRsp = context->rsp;
    s_s22r30Counters.lastCs = context->cs;
    s_s22r30Counters.lastSs = context->ss;
    s_s22r30Counters.lastVector = context->vector;
    s_s22r30Counters.lastErrorCode = context->errorCode;
    s_s22r30Counters.lastRbx = context->rbx;
    s22r30_increment(&s_s22r30Counters.eligibleDecisions);
    if (!transition_task(amd64_protected_task::TaskState::Ready)) {
        s22r30_preemption_fail("running-to-ready-transition", context);
    }

    gxos_amd64_call_s22r30_scheduler_stack(
        &s22r30_scheduler_step, const_cast<amd64_timer_preemption::InterruptContext*>(context),
        reinterpret_cast<uintptr_t>(gxos_s22r30_scheduler_stack_top));
    if (s_task.state != amd64_protected_task::TaskState::Running ||
        !s22r30_scheduler_stack_intact()) {
        s22r30_preemption_fail("scheduler-stack-return", context);
    }
    s22r30_increment(&s_s22r30Counters.contextSwitches);
    s22r30_increment(&s_s22r30Counters.resumeCommits);
}
#endif

static bool same_accounting(const memory::FrameAccounting& a,
                            const memory::FrameAccounting& b)
{
    return a.capacityFrames == b.capacityFrames &&
           a.freeFrames == b.freeFrames &&
           a.reservedFrames == b.reservedFrames &&
           a.kernelOwnedFrames == b.kernelOwnedFrames &&
           a.sharedKernelFrames == b.sharedKernelFrames &&
           a.taskDataFrames == b.taskDataFrames &&
           a.taskCodeFrames == b.taskCodeFrames &&
           a.taskStackFrames == b.taskStackFrames &&
           a.pageTableFrames == b.pageTableFrames &&
           a.mappedTaskFrames == b.mappedTaskFrames;
}

static void log_address_space_status(const char* label,
                                     memory::AddressSpaceStatus status);
static bool release_unmapped_frame(uint64_t physical,
                                   memory::FrameKind kind,
                                   uint32_t taskId);

#if defined(GXOS_ENABLE_S22R32_MULTITASK_DIAGNOSTIC) && \
    defined(GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC)
static bool s22r32_task_reap_delta_valid(const memory::FrameAccounting& before,
                                         const memory::FrameAccounting& after)
{
    if (before.pageTableFrames < after.pageTableFrames ||
        before.freeFrames > after.freeFrames) return false;
    const uint32_t pageTableDelta = before.pageTableFrames - after.pageTableFrames;
    return before.capacityFrames == after.capacityFrames &&
           before.reservedFrames == after.reservedFrames &&
           before.kernelOwnedFrames == after.kernelOwnedFrames &&
           before.sharedKernelFrames == after.sharedKernelFrames &&
           before.taskDataFrames == after.taskDataFrames + 1u &&
           before.taskCodeFrames == after.taskCodeFrames + 1u &&
           before.taskStackFrames == after.taskStackFrames + 1u &&
           pageTableDelta != 0u &&
           before.mappedTaskFrames == after.mappedTaskFrames + 3u &&
           after.freeFrames == before.freeFrames + 3u + pageTableDelta;
}

static bool cleanup_task_selective(const memory::AddressSpacePlatform& platform)
{
    uint64_t currentRsp = 0u;
    asm volatile("mov %%rsp, %0" : "=r"(currentRsp) : : "memory");
    const uint64_t lifecycleBase = reinterpret_cast<uintptr_t>(gxos_task_lifecycle_stack_bottom);
    const uint64_t lifecycleTop = reinterpret_cast<uintptr_t>(gxos_task_lifecycle_stack_top);
    const uint64_t cleanupBase = reinterpret_cast<uintptr_t>(gxos_s22r33_cleanup_stack_bottom);
    const uint64_t cleanupTop = reinterpret_cast<uintptr_t>(gxos_s22r33_cleanup_stack_top);
    const bool lifecycleStackActive = currentRsp >= lifecycleBase && currentRsp < lifecycleTop;
    const bool cleanupStackActive = currentRsp >= cleanupBase && currentRsp < cleanupTop;
    if (s_activeTask != nullptr || (!lifecycleStackActive && !cleanupStackActive) ||
        (s_task.addressSpace.initialized &&
         (arch::read_cr3() & kCr3AddressMask) ==
             (s_task.addressSpace.rootPhysicalAddress & kCr3AddressMask)) ||
        !s22r31_task_resources_owned()) {
        serial::puts("[S22R33-REAP] failure=quiescence-or-ownership\n");
        return false;
    }

    memory::FrameAccounting before{};
    memory::get_frame_accounting(&before);
    if (s_task.addressSpace.initialized) {
        const memory::AddressSpaceStatus status =
            memory::destroy_task_address_space(&s_task.addressSpace, platform);
        if (status != memory::AddressSpaceStatus::Ok) {
            log_address_space_status("S22R33-selective-teardown", status);
            return false;
        }
    }
    if (!release_unmapped_frame(s_task.codeFrame, memory::FrameKind::TaskPrivateCode,
                                s_task.identity) ||
        !release_unmapped_frame(s_task.dataFrame, memory::FrameKind::TaskPrivateData,
                                s_task.identity) ||
        !release_unmapped_frame(s_task.stackFrame, memory::FrameKind::TaskPrivateStack,
                                s_task.identity)) {
        serial::puts("[S22R33-REAP] failure=task-owned-frame-release\n");
        return false;
    }
    memory::FrameAccounting after{};
    memory::get_frame_accounting(&after);
    if (!s22r32_task_reap_delta_valid(before, after)) {
        serial::puts("[S22R33-REAP] failure=selective-frame-delta\n");
        return false;
    }
    if (!transition_task(amd64_protected_task::TaskState::Reaped)) return false;
    return true;
}
#endif

static void log_address_space_status(const char* label,
                                     memory::AddressSpaceStatus status)
{
    serial::puts("[CPL3] ");
    serial::puts(label);
    serial::puts(" status=");
    serial::puts(memory::address_space_status_name(status));
    serial::putc('\n');
}

static void log_frame_status(const char* label, memory::FrameStatus status)
{
    serial::puts("[CPL3] ");
    serial::puts(label);
    serial::puts(" status=");
    serial::puts(memory::frame_status_name(status));
    serial::putc('\n');
}

static void write_u64(void* address, uint64_t value)
{
    uint8_t* bytes = static_cast<uint8_t*>(address);
    for (uint32_t i = 0u; i < 8u; ++i) {
        bytes[i] = static_cast<uint8_t>(value >> (i * 8u));
    }
}

static uint64_t fill_diagnostic_payload(uint8_t* code, DiagnosticKind kind)
{
    if (kind == DiagnosticKind::InvalidOpcode) {
        code[0] = 0x0Fu;
        code[1] = 0x0Bu; // UD2: processor-generated #UD at CPL3.
        return 0u;
    }
    if (kind == DiagnosticKind::GeneralProtection) {
        code[0] = 0xCDu;
        code[1] = 0x81u; // Absent DPL0 IDT gate: processor-generated #GP(0x40A).
        return 0u;
    }
    if (kind == DiagnosticKind::PageFault) {
        // Read the explicitly unmapped CPL3 guard page. The following UD2 is
        // an unexpected-path sentinel: eligibility requires the expected
        // #PF, so a successful read cannot be misreported as recovery.
        code[0] = 0x48u; code[1] = 0xBBu; // movabs rbx, imm64
        write_u64(code + 2u, memory::kTaskUserStackGuardAddress);
        code[10] = 0x48u; code[11] = 0x8Bu; code[12] = 0x03u; // mov rax,[rbx]
        code[13] = 0x0Fu; code[14] = 0x0Bu;
        return 0u;
    }
#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
    if (kind == DiagnosticKind::TimerPreemption) {
        // Fixed integer-only workload: RAX counts completed iterations and
        // RBX accumulates XOR(1..RAX). It performs no yield, syscall, I/O, or
        // kernel call until the bounded loop has completed.
        static const uint8_t payload[] = {
            0x48u, 0xC7u, 0xC0u, 0u, 0u, 0u, 0u, // mov rax,0
            0x31u, 0xDBu,                         // xor ebx,ebx
            0xB9u, 0u, 0u, 0u, 0u,               // mov ecx,iterations
            0x48u, 0xFFu, 0xC0u,                 // loop: inc rax
            0x48u, 0x31u, 0xC3u,                 // xor rbx,rax
            0x48u, 0x39u, 0xC8u,                 // cmp rax,rcx
            0x72u, 0xF5u,                        // jb loop
            0x48u, 0xBAu, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
            0x48u, 0x89u, 0x02u,                 // mov [rdx],rax
            0x48u, 0xBAu, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
            0x48u, 0x89u, 0x1Au,                 // mov [rdx],rbx
            0x48u, 0xBAu, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
            0x48u, 0xC7u, 0x02u, 0x2Au, 0u, 0u, 0u, // mov [rdx],42
            0xB8u, 0x01u, 0u, 0u, 0u,             // exit operation
            0xBFu, 0x28u, 0x52u, 0x32u, 0x53u,   // exit magic
            0xCDu, 0x80u,                         // int 0x80
            0x0Fu, 0x0Bu                          // unreachable sentinel
        };
        for (uint32_t i = 0u; i < sizeof(payload); ++i) code[i] = payload[i];
        code[10] = static_cast<uint8_t>(kS22R30WorkloadIterations);
        code[11] = static_cast<uint8_t>(kS22R30WorkloadIterations >> 8);
        code[12] = static_cast<uint8_t>(kS22R30WorkloadIterations >> 16);
        code[13] = static_cast<uint8_t>(kS22R30WorkloadIterations >> 24);
        write_u64(code + 27u, memory::kTaskUserDataAddress + 8u);
        write_u64(code + 40u, memory::kTaskUserDataAddress + 16u);
        write_u64(code + 53u, memory::kTaskUserDataAddress);
        return memory::kTaskUserCodeAddress + 80u;
    }
#endif

#if defined(GXOS_ENABLE_S22R32_MULTITASK_DIAGNOSTIC)
    if (kind == DiagnosticKind::TimerMultitaskA ||
        kind == DiagnosticKind::TimerMultitaskB) {
        // Both loops are bounded, integer-only, and do not yield. Task A
        // accumulates XOR(1..RAX); task B accumulates SUM(1..RAX). A private
        // completion marker is written only after the bounded loop finishes,
        // then the task spins until the kernel retires it on a later IRQ0.
        uint32_t cursor = 0u;
        code[cursor++] = 0x31u; code[cursor++] = 0xC0u; // xor eax,eax
        code[cursor++] = 0x31u; code[cursor++] = 0xDBu; // xor ebx,ebx
        code[cursor++] = 0xB9u;                         // mov ecx,iterations
        code[cursor++] = static_cast<uint8_t>(kS22R32WorkloadIterations);
        code[cursor++] = static_cast<uint8_t>(kS22R32WorkloadIterations >> 8);
        code[cursor++] = static_cast<uint8_t>(kS22R32WorkloadIterations >> 16);
        code[cursor++] = static_cast<uint8_t>(kS22R32WorkloadIterations >> 24);
        const uint32_t loopOffset = cursor;
        code[cursor++] = 0x48u; code[cursor++] = 0xFFu; code[cursor++] = 0xC0u; // inc rax
        if (kind == DiagnosticKind::TimerMultitaskA) {
            code[cursor++] = 0x48u; code[cursor++] = 0x31u; code[cursor++] = 0xC3u; // xor rbx,rax
        } else {
            code[cursor++] = 0x48u; code[cursor++] = 0x01u; code[cursor++] = 0xC3u; // add rbx,rax
        }
        code[cursor++] = 0x48u; code[cursor++] = 0x39u; code[cursor++] = 0xC8u; // cmp rax,rcx
        code[cursor++] = 0x72u;
        const int32_t loopDisplacement = static_cast<int32_t>(loopOffset) -
            static_cast<int32_t>(cursor + 1u);
        code[cursor++] = static_cast<uint8_t>(loopDisplacement); // jb loop

        code[cursor++] = 0x48u; code[cursor++] = 0xBAu; // movabs rdx,data
        write_u64(code + cursor, memory::kTaskUserDataAddress); cursor += 8u;
        code[cursor++] = 0x48u; code[cursor++] = 0x89u; code[cursor++] = 0x02u; // mov [rdx],rax
        code[cursor++] = 0x48u; code[cursor++] = 0xBAu; // movabs rdx,data+8
        write_u64(code + cursor, memory::kTaskUserDataAddress + 8u); cursor += 8u;
        code[cursor++] = 0x48u; code[cursor++] = 0x89u; code[cursor++] = 0x1Au; // mov [rdx],rbx
        code[cursor++] = 0x49u; code[cursor++] = 0xBAu; // movabs r10,done marker
        write_u64(code + cursor, kind == DiagnosticKind::TimerMultitaskA ?
            kS22R32DoneMarkerA : kS22R32DoneMarkerB); cursor += 8u;
        code[cursor++] = 0x48u; code[cursor++] = 0xBAu; // movabs rdx,data+16
        write_u64(code + cursor, memory::kTaskUserDataAddress + 16u); cursor += 8u;
        code[cursor++] = 0x4Cu; code[cursor++] = 0x89u; code[cursor++] = 0x12u; // mov [rdx],r10
        const uint64_t spinAddress = memory::kTaskUserCodeAddress + cursor;
        code[cursor++] = 0xEBu; code[cursor++] = 0xFEu; // jmp $ (kernel retires on IRQ0)
        return spinAddress;
    }
#endif

#if defined(GXOS_ENABLE_S22R31_CPL3_TERMINATION_DIAGNOSTIC)
    if (kind == DiagnosticKind::TimerTermination) {
        // Non-cooperative, integer-only loop. There is no syscall or exit path;
        // each iteration advances a task-private counter visible to the IRQ handler.
        static const uint8_t payload[] = {
            0x48u, 0xB8u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, // movabs rax,userData
            0x48u, 0xFFu, 0x00u,                             // loop: inc qword [rax]
            0xEBu, 0xFBu                                    // jmp loop
        };
        for (uint32_t i = 0u; i < sizeof(payload); ++i) code[i] = payload[i];
        write_u64(code + 2u, memory::kTaskUserDataAddress);
        return memory::kTaskUserCodeAddress + 10u;
    }
#endif

    // movabs rbx, userData; mov rax,[rbx]; inc rax; mov [rbx],rax;
    // xor ecx,ecx; mov cx,cs; movabs rdx,userData+8; mov [rdx],rcx;
    // mov eax,exit-operation; mov edi,magic; int 0x80; ud2.
    static const uint8_t payload[] = {
        0x48u, 0xBBu, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
        0x48u, 0x8Bu, 0x03u,
        0x48u, 0x83u, 0xC0u, 0x01u,
        0x48u, 0x89u, 0x03u,
        0x31u, 0xC9u,
        0x66u, 0x8Cu, 0xC9u,
        0x48u, 0xBAu, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
        0x48u, 0x89u, 0x0Au,
        0xB8u, 0x01u, 0u, 0u, 0u,
        0xBFu, 0x28u, 0x52u, 0x32u, 0x53u,
        0xCDu, 0x80u,
        0x0Fu, 0x0Bu
    };
    for (uint32_t i = 0u; i < sizeof(payload); ++i) code[i] = payload[i];
    write_u64(code + 2u, memory::kTaskUserDataAddress);
    write_u64(code + 27u, memory::kTaskUserDataAddress + 8u);
    return kUserExitRip;
}

static bool mapping_has_permissions(memory::TaskAddressSpace* space,
                                    uint64_t virtualAddress,
                                    bool writable,
                                    bool executable,
                                    const memory::AddressSpacePlatform& platform)
{
    memory::MappingPermissions permissions{};
    if (memory::query_task_mapping(space, virtualAddress, &permissions, platform) !=
        memory::AddressSpaceStatus::Ok) return false;
    return permissions.present && permissions.userAccessible &&
           permissions.writable == writable &&
           permissions.executable == executable;
}

static bool validate_mappings(const memory::AddressSpacePlatform& platform)
{
    if (!mapping_has_permissions(&s_task.addressSpace,
                                 memory::kTaskUserCodeAddress, false, true, platform) ||
        !mapping_has_permissions(&s_task.addressSpace,
                                 memory::kTaskUserDataAddress, true, false, platform) ||
        !mapping_has_permissions(&s_task.addressSpace,
                                 memory::kTaskUserStackAddress, true, false, platform)) {
        return false;
    }
    memory::MappingPermissions guard{};
    if (memory::query_task_mapping(&s_task.addressSpace,
            memory::kTaskUserStackGuardAddress, &guard, platform) !=
        memory::AddressSpaceStatus::MappingNotFound) {
        return false;
    }

    const uint64_t kernelAddress = reinterpret_cast<uintptr_t>(&s_task);
    memory::MappingPermissions kernelMapping{};
    if (memory::query_task_mapping(&s_task.addressSpace, kernelAddress,
                                   &kernelMapping, platform) !=
        memory::AddressSpaceStatus::Ok || !kernelMapping.present ||
        kernelMapping.userAccessible || kernelMapping.writable == false) {
        return false;
    }
    return memory::verify_task_access(&s_task.addressSpace, kernelAddress,
               memory::UserAccess::Read, platform) ==
           memory::AddressSpaceStatus::AccessDenied;
}

static bool release_unmapped_frame(uint64_t physical,
                                   memory::FrameKind kind,
                                   uint32_t taskId)
{
    if (physical == 0u) return true;
    memory::FrameInfo info{};
    const memory::FrameStatus query = memory::query_frame(physical, &info);
    if (query != memory::FrameStatus::Ok) return false;
    if (info.kind == memory::FrameKind::Free && info.taskId == 0u) return true;
    if (info.taskId != taskId || info.kind != kind || info.mapped) return false;
    return memory::release_task_frame(physical, kind, taskId) == memory::FrameStatus::Ok;
}

static bool cleanup_task(const memory::AddressSpacePlatform& platform,
                         const memory::FrameAccounting& baseline)
{
    uint64_t currentRsp = 0u;
    asm volatile("mov %%rsp, %0" : "=r"(currentRsp) : : "memory");
    const uint64_t lifecycleBase = reinterpret_cast<uintptr_t>(gxos_task_lifecycle_stack_bottom);
    const uint64_t lifecycleTop = reinterpret_cast<uintptr_t>(gxos_task_lifecycle_stack_top);
    bool safeOffStackContext = s_activeTask == nullptr;
#if defined(GXOS_BARE_METAL)
    safeOffStackContext = safeOffStackContext && currentRsp >= lifecycleBase &&
                          currentRsp < lifecycleTop;
#else
    (void)currentRsp;
    (void)lifecycleBase;
    (void)lifecycleTop;
#endif
    if (!safeOffStackContext ||
        (s_task.addressSpace.initialized &&
         (arch::read_cr3() & kCr3AddressMask) ==
             (s_task.addressSpace.rootPhysicalAddress & kCr3AddressMask))) {
        serial::puts("[CPL3] cleanup rejected predicate=active-task-cr3-or-stack\n");
        return false;
    }
    if (s_task.addressSpace.initialized) {
        const memory::AddressSpaceStatus status =
            memory::destroy_task_address_space(&s_task.addressSpace, platform);
        if (status != memory::AddressSpaceStatus::Ok) {
            log_address_space_status("teardown", status);
            return false;
        }
    }
    if (!release_unmapped_frame(s_task.codeFrame, memory::FrameKind::TaskPrivateCode,
                                s_task.identity) ||
        !release_unmapped_frame(s_task.dataFrame, memory::FrameKind::TaskPrivateData,
                                s_task.identity) ||
        !release_unmapped_frame(s_task.stackFrame, memory::FrameKind::TaskPrivateStack,
                                s_task.identity)) {
        serial::puts("[CPL3] rollback status=owned-frame-not-released\n");
        return false;
    }

    memory::FrameAccounting after{};
    memory::get_frame_accounting(&after);
    if (!same_accounting(baseline, after)) {
        serial::puts("[CPL3] rollback status=frame-accounting-mismatch\n");
        return false;
    }
    if (s_task.state != amd64_protected_task::TaskState::Reaped) {
        if (!transition_task(amd64_protected_task::TaskState::Reaped)) return false;
    }
    return true;
}

static void cleanup_failure_or_halt(const memory::AddressSpacePlatform& platform,
                                    const memory::FrameAccounting& baseline)
{
    if (!cleanup_task(platform, baseline)) {
        serial::puts("[CPL3] cleanup failed; stopping diagnostic kernel path\n");
        halt_forever();
    }
}

static bool allocate_and_map(memory::FrameKind kind,
                             uint64_t virtualAddress,
                             uint64_t* outPhysical,
                             const memory::AddressSpacePlatform& platform)
{
    const memory::FrameStatus allocation =
        memory::allocate_task_frame(kind, s_task.identity, outPhysical);
    if (allocation != memory::FrameStatus::Ok) {
        log_frame_status("allocation", allocation);
        return false;
    }
    const memory::AddressSpaceStatus mapping = memory::map_task_frame(
        &s_task.addressSpace, virtualAddress, *outPhysical, platform);
    if (mapping != memory::AddressSpaceStatus::Ok) {
        log_address_space_status("mapping", mapping);
        return false;
    }
    return true;
}

static const char* diagnostic_name(DiagnosticKind kind)
{
    switch (kind) {
    case DiagnosticKind::PageFault: return "page-fault";
    case DiagnosticKind::InvalidOpcode: return "invalid-opcode";
    case DiagnosticKind::GeneralProtection: return "general-protection";
    case DiagnosticKind::TimerPreemption: return "timer-preemption";
    case DiagnosticKind::TimerTermination: return "timer-termination";
    case DiagnosticKind::TimerMultitaskA: return "timer-multitask-A";
    case DiagnosticKind::TimerMultitaskB: return "timer-multitask-B";
    default: return "normal-exit";
    }
}

static bool is_fault_kind(DiagnosticKind kind)
{
    return kind == DiagnosticKind::PageFault ||
           kind == DiagnosticKind::InvalidOpcode ||
           kind == DiagnosticKind::GeneralProtection;
}

static uint64_t expected_vector(DiagnosticKind kind)
{
    switch (kind) {
    case DiagnosticKind::PageFault: return 14u;
    case DiagnosticKind::InvalidOpcode: return 6u;
    case DiagnosticKind::GeneralProtection: return 13u;
    default: return 0u;
    }
}

static uint64_t expected_error(DiagnosticKind kind)
{
    switch (kind) {
    case DiagnosticKind::PageFault: return kPageFaultError;
    case DiagnosticKind::GeneralProtection: return kGeneralProtectionError;
    default: return 0u;
    }
}

static uint64_t expected_cr2(DiagnosticKind kind)
{
    return kind == DiagnosticKind::PageFault ?
        memory::kTaskUserStackGuardAddress : 0u;
}

static bool run_one_cycle(uint32_t cycle, uint32_t taskIdBase,
                          DiagnosticKind kind)
{
    memory::AddressSpacePlatform platform = memory::amd64_address_space_platform();
    memory::FrameAccounting baseline{};
    memory::get_frame_accounting(&baseline);
#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
    if (kind == DiagnosticKind::TimerPreemption ||
        kind == DiagnosticKind::TimerTermination) reset_s22r30_counters();
#endif
#if defined(GXOS_ENABLE_S22R31_CPL3_TERMINATION_DIAGNOSTIC)
    if (kind == DiagnosticKind::TimerTermination) {
        s_s22r31Termination = S22R31TerminationRecord{};
        s_s22r31EligibleIrqCount = 0u;
        s_s22r31ExitDispatchCount = 0u;
        s_s22r31CancellationConsumed = false;
    }
#endif

    s_task = ProtectedTaskDescriptor{};
    s_task.identity = taskIdBase + cycle;
    if (s_taskGeneration == ~static_cast<uint32_t>(0u)) {
        serial::puts("[CPL3] task creation status=generation-exhausted\n");
        return false;
    }
    s_task.generation = ++s_taskGeneration;
    s_task.diagnosticKind = kind;
    s_task.expectedFaultVector = expected_vector(kind);
    s_task.expectedFaultError = expected_error(kind);
    s_task.expectedFaultCr2 = expected_cr2(kind);
    s_task.state = amd64_protected_task::TaskState::Empty;
    s_task.kernelCr3 = arch::read_cr3();
    if ((s_task.kernelCr3 & kCr3AddressMask) == 0u ||
        !transition_task(amd64_protected_task::TaskState::Created)) {
        serial::puts("[CPL3] task creation status=invalid-kernel-context\n");
        return false;
    }

    s_task.expectedUserRflags = amd64_protected_task::kUserRflags;
#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
    if (kind == DiagnosticKind::TimerPreemption ||
        kind == DiagnosticKind::TimerTermination) {
        s_task.expectedUserRflags = amd64_protected_task::kUserRflags |
            amd64_timer_preemption::kInterruptEnableFlag;
    }
#endif
    s_task.expectedUserRsp = kUserStackPointer;

    memory::AddressSpaceStatus addressStatus = memory::create_task_address_space(
        &s_task.addressSpace, s_task.identity,
        s_task.kernelCr3 & kCr3AddressMask, platform);
    if (addressStatus != memory::AddressSpaceStatus::Ok) {
        log_address_space_status("create", addressStatus);
        cleanup_failure_or_halt(platform, baseline);
        return false;
    }

    if (!allocate_and_map(memory::FrameKind::TaskPrivateCode,
                          memory::kTaskUserCodeAddress, &s_task.codeFrame, platform) ||
        !allocate_and_map(memory::FrameKind::TaskPrivateData,
                          memory::kTaskUserDataAddress, &s_task.dataFrame, platform) ||
        !allocate_and_map(memory::FrameKind::TaskPrivateStack,
                          memory::kTaskUserStackAddress, &s_task.stackFrame, platform)) {
        cleanup_failure_or_halt(platform, baseline);
        return false;
    }

    uint8_t* code = static_cast<uint8_t*>(memory::task_frame_pointer(
        s_task.codeFrame, memory::FrameKind::TaskPrivateCode, s_task.identity));
    uint64_t* data = static_cast<uint64_t*>(memory::task_frame_pointer(
        s_task.dataFrame, memory::FrameKind::TaskPrivateData, s_task.identity));
    if (!code || !data) {
        serial::puts("[CPL3] task creation status=frame-map-unavailable\n");
        cleanup_failure_or_halt(platform, baseline);
        return false;
    }
    s_task.expectedExitRip = fill_diagnostic_payload(code, kind);
    data[0] = kind == DiagnosticKind::TimerTermination ? 0u : 41u;
    data[1] = 0u;
    data[2] = 0u;

    if (!validate_mappings(platform)) {
        serial::puts("[CPL3] task creation status=permission-validation-failed\n");
        cleanup_failure_or_halt(platform, baseline);
        return false;
    }
    amd64_protected_task::UserIretFrame userFrame{};
    if (!amd64_protected_task::build_user_iret_frame(
            memory::kTaskUserCodeAddress, kUserStackPointer, &userFrame,
            s_task.expectedUserRflags) ||
        userFrame.cs != amd64_protected_task::kUserCodeSelector ||
        userFrame.ss != amd64_protected_task::kUserDataSelector ||
        userFrame.rflags != s_task.expectedUserRflags) {
        serial::puts("[CPL3] task creation status=user-entry-frame-invalid\n");
        cleanup_failure_or_halt(platform, baseline);
        return false;
    }

    const uint64_t entryStackBase =
        reinterpret_cast<uintptr_t>(gxos_amd64_user_entry_stack_bottom);
    const uint64_t entryStackTop =
        reinterpret_cast<uintptr_t>(gxos_amd64_user_entry_stack_top);
    if (!interrupts::user_selectors_valid() ||
        !interrupts::user_exit_gate_valid() ||
        !interrupts::set_user_entry_stack(entryStackBase,
                                          entryStackTop - entryStackBase)) {
        serial::puts("[CPL3] task creation status=tss-or-selector-invalid\n");
        cleanup_failure_or_halt(platform, baseline);
        return false;
    }
    if (!transition_task(amd64_protected_task::TaskState::Ready) ||
        !transition_task(amd64_protected_task::TaskState::Running)) {
        serial::puts("[CPL3] task creation status=invalid-lifecycle-transition\n");
        cleanup_failure_or_halt(platform, baseline);
        return false;
    }

    s_activeTask = &s_task;
    const uint64_t taskCr3 = s_task.addressSpace.rootPhysicalAddress |
                             (s_task.kernelCr3 & 0x18u);
    arch::write_cr3(taskCr3);
    if ((arch::read_cr3() & kCr3AddressMask) !=
        (s_task.addressSpace.rootPhysicalAddress & kCr3AddressMask)) {
        arch::write_cr3(s_task.kernelCr3);
        s_activeTask = nullptr;
        s_task.terminalStatus = TerminalStatus::Faulted;
        (void)transition_task(amd64_protected_task::TaskState::Faulted);
        serial::puts("[CPL3] task activation status=cr3-write-mismatch\n");
        cleanup_failure_or_halt(platform, baseline);
        return false;
    }

    serial::puts("[CPL3] entry task=0x"); serial::put_hex32(s_task.identity);
    serial::puts(" generation=0x"); serial::put_hex32(s_task.generation);
    serial::puts(" scenario="); serial::puts(diagnostic_name(kind));
    serial::puts(" CR3=0x"); serial::put_hex64(arch::read_cr3() & kCr3AddressMask);
    serial::puts(" RIP=0x"); serial::put_hex64(memory::kTaskUserCodeAddress);
    serial::puts(" RSP=0x"); serial::put_hex64(kUserStackPointer);
    serial::puts(" CS=0x"); serial::put_hex16(amd64_protected_task::kUserCodeSelector);
    serial::puts(" SS=0x"); serial::put_hex16(amd64_protected_task::kUserDataSelector);
    serial::puts(" IF=");
    serial::put_hex8((s_task.expectedUserRflags & 0x200u) != 0u ? 1u : 0u);
    serial::putc('\n');

#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
    S22R30Snapshot s22r30Begin{};
    S22R30Snapshot s22r30End{};
    uint8_t previousMasterMask = 0u;
    uint8_t previousSlaveMask = 0u;
    const bool isS22R30Workload = kind == DiagnosticKind::TimerPreemption;
    const bool isS22R31Workload = kind == DiagnosticKind::TimerTermination;
    if (isS22R30Workload || isS22R31Workload) {
        interrupts::get_pic_masks(&previousMasterMask, &previousSlaveMask);
        interrupts::set_pic_masks(0xFEu, 0xFFu);
        initialize_s22r30_scheduler_stack();
        s_s22r30PreemptionActive = true;
#if defined(GXOS_ENABLE_S22R31_CPL3_TERMINATION_DIAGNOSTIC)
        if (isS22R31Workload) {
            s_s22r31Termination.taskIdentity = s_task.identity;
            s_s22r31Termination.taskGeneration = s_task.generation;
            s_s22r31Termination.taskCr3 = s_task.addressSpace.rootPhysicalAddress & kCr3AddressMask;
            s_s22r31Termination.kernelCr3 = s_task.kernelCr3;
            s_s22r31Termination.exitDispatchesAtStart = s_s22r31ExitDispatchCount;
            s_s22r31Termination.eligibilityResult =
                amd64_task_termination::CancellationRejection::None;
            s_s22r31Termination.armed = true;
            serial::puts("[S22R31-WORKLOAD] id=integer-private-counter-loop mode=non-cooperative infinite=1 exit-path=none trigger=verified-user-irq0-count:4\n");
        }
#endif
        s22r30Begin = take_s22r30_snapshot();
        print_s22r30_snapshot("BEGIN", s22r30Begin);
        if (isS22R30Workload) {
            serial::puts("[S22R30-WORKLOAD] id=integer-xor-100m mode=non-yielding finite=1\n");
        }
    }
#endif

    gxos_amd64_enter_user(memory::kTaskUserCodeAddress, kUserStackPointer,
                           s_task.expectedUserRflags);

#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
    if (isS22R30Workload || isS22R31Workload) {
        if (isS22R30Workload) s22r30End = take_s22r30_snapshot();
        s_s22r30PreemptionActive = false;
        interrupts::set_pic_masks(previousMasterMask, previousSlaveMask);
        if (isS22R30Workload) print_s22r30_snapshot("END", s22r30End);
    }
#endif

#if defined(GXOS_ENABLE_S22R31_CPL3_TERMINATION_DIAGNOSTIC)
    if (isS22R31Workload) {
        const uint64_t currentRsp = s22r31_current_rsp();
        const uint64_t lifecycleBase = reinterpret_cast<uintptr_t>(gxos_task_lifecycle_stack_bottom);
        const uint64_t lifecycleTop = reinterpret_cast<uintptr_t>(gxos_task_lifecycle_stack_top);
        if (arch::read_cr3() != s_task.kernelCr3 || s_activeTask != nullptr ||
            s_task.state != amd64_protected_task::TaskState::TerminationRequested ||
            s_task.terminalStatus != TerminalStatus::Terminated ||
            !s_s22r31Termination.requestCommitted || s_s22r31Termination.armed ||
            !s_s22r31CancellationConsumed ||
            s_s22r31Termination.taskIdentity != s_task.identity ||
            s_s22r31Termination.taskGeneration != s_task.generation ||
            currentRsp < lifecycleBase || currentRsp >= lifecycleTop ||
            !s22r31_irq_stack_intact() || !s22r30_scheduler_stack_intact()) {
            s22r31_termination_fail("lifecycle-continuation-validation",
                                    &s_s22r31Termination.interruptedContext);
        }

        uint64_t* data = static_cast<uint64_t*>(memory::task_frame_pointer(
            s_task.dataFrame, memory::FrameKind::TaskPrivateData, s_task.identity));
        s_s22r31Termination.progressAtContinuation = data ? data[0] : 0u;
        s_s22r31Termination.exitDispatchesAtContinuation = s_s22r31ExitDispatchCount;
        if (!data || s_s22r31Termination.progressAtContinuation == 0u ||
            s_s22r31Termination.progressAtContinuation !=
                s_s22r31Termination.progressAtRequest ||
            s_s22r31Termination.exitDispatchesAtContinuation !=
                s_s22r31Termination.exitDispatchesAtStart) {
            s22r31_termination_fail("user-resumed-or-exit-dispatched",
                                    &s_s22r31Termination.interruptedContext);
        }
        if (!transition_task(amd64_protected_task::TaskState::Quiesced)) {
            s22r31_termination_fail("quiesced-transition", nullptr);
        }
        s_s22r31Termination.quiesced = true;
        if (!s22r31_reap_contract_valid()) {
            s22r31_termination_fail("off-stack-reap-contract", nullptr);
        }

        serial::puts("[S22R31-CANCEL] acknowledged task=0x");
        serial::put_hex32(s_task.identity);
        serial::puts(" generation=0x"); serial::put_hex32(s_task.generation);
        serial::puts(" state=Quiesced continuation=saved-kernel-lifecycle");
        serial::puts(" kernel-CR3=restored RSP=0x"); serial::put_hex64(currentRsp);
        serial::puts(" IRQ0-EOI=complete IRETQ-to-task=0 user-exit-dispatches=0");
        serial::puts(" progress-at-request=0x");
        serial::put_hex64(s_s22r31Termination.progressAtRequest);
        serial::puts(" progress-at-continuation=0x");
        serial::put_hex64(s_s22r31Termination.progressAtContinuation);
        serial::putc('\n');

        s_s22r31Termination.reapingStarted = true;
        if (!cleanup_task(platform, baseline)) {
            s22r31_termination_fail("resource-reclamation-failed", nullptr);
        }
        s_s22r31Termination.reaped =
            s_task.state == amd64_protected_task::TaskState::Reaped;
        if (!s_s22r31Termination.reaped) {
            s22r31_termination_fail("reaped-state-missing", nullptr);
        }
        s22r30_increment(&s_s22r30Counters.reapingEvents);
        serial::puts("[S22R31-REAP] result=PASS task=0x");
        serial::put_hex32(s_s22r31Termination.taskIdentity);
        serial::puts(" generation=0x"); serial::put_hex32(s_s22r31Termination.taskGeneration);
        serial::puts(" state=Reaped active-task=0 active-CR3=kernel");
        serial::puts(" code-data-stack=freed page-tables=freed private-allocations=0");
        serial::puts(" frames=baseline shared-kernel-mappings=retained double-reap=0\n");
        s_task = ProtectedTaskDescriptor{};
        return true;
    }
#endif

    if (is_fault_kind(kind)) {
        const uint64_t taskRootMask = s_task.addressSpace.rootPhysicalAddress & kCr3AddressMask;
        if (arch::read_cr3() != s_task.kernelCr3 || s_activeTask != nullptr ||
            s_task.state != amd64_protected_task::TaskState::Faulted ||
            s_task.terminalStatus != TerminalStatus::Faulted ||
            s_task.savedFault.taskId != s_task.identity ||
            (s_task.savedFault.taskCr3 & kCr3AddressMask) != taskRootMask ||
            s_task.savedFault.frame.vector != s_task.expectedFaultVector ||
            s_task.savedFault.frame.errorCode != s_task.expectedFaultError ||
            s_task.savedFault.frame.cs != amd64_protected_task::kUserCodeSelector ||
            s_task.savedFault.frame.userSs != amd64_protected_task::kUserDataSelector ||
            s_task.savedFault.cr2 != s_task.expectedFaultCr2) {
            serial::puts("[CPL3-FAULT] continuation status=validation-failed kernel=halt\n");
            halt_forever();
        }
        s_task.observedFaultVector = s_task.savedFault.frame.vector;
        s_task.observedFaultError = s_task.savedFault.frame.errorCode;
        s_task.observedFaultRip = s_task.savedFault.frame.rip;
        s_task.observedFaultCr2 = s_task.savedFault.cr2;
        if (!cleanup_task(platform, baseline)) {
            serial::puts("[CPL3-FAULT] task teardown failed after exception\n");
            return false;
        }
        serial::puts("[CPL3-FAULT] recovered task=0x"); serial::put_hex32(s_task.identity);
        serial::puts(" vector=0x"); serial::put_hex64(s_task.observedFaultVector);
        serial::puts(" error=0x"); serial::put_hex64(s_task.observedFaultError);
        serial::puts(" RIP=0x"); serial::put_hex64(s_task.observedFaultRip);
        serial::puts(" CS=0x"); serial::put_hex64(s_task.savedFault.frame.cs);
        serial::puts(" RSP=0x"); serial::put_hex64(s_task.savedFault.frame.userRsp);
        serial::puts(" SS=0x"); serial::put_hex64(s_task.savedFault.frame.userSs);
        serial::puts(" CR2=0x"); serial::put_hex64(s_task.observedFaultCr2);
        serial::puts(" task-CR3=0x"); serial::put_hex64(s_task.savedFault.taskCr3 & kCr3AddressMask);
        serial::puts(" kernel-CR3=0x"); serial::put_hex64(s_task.kernelCr3);
        serial::puts(" free-frames-baseline=0x"); serial::put_hex64(baseline.freeFrames);
        serial::puts(" continuation=kernel cleanup=verified state=reaped accounting=baseline\n");
        return true;
    }

    if (arch::read_cr3() != s_task.kernelCr3 || s_activeTask != nullptr ||
        s_task.state != amd64_protected_task::TaskState::Exited ||
        s_task.terminalStatus != TerminalStatus::Exited ||
        s_task.userResult != kExpectedUserDataValue ||
        s_task.observedExitCs != kExpectedUserCodeSelector ||
        s_task.observedExitRip != s_task.expectedExitRip) {
        serial::puts("[CPL3] return status=unexpected-kernel-state\n");
        cleanup_failure_or_halt(platform, baseline);
        return false;
    }

#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
    bool s22r30Passed = true;
    if (kind == DiagnosticKind::TimerPreemption) {
        const uint64_t pitDelta = s22r30End.pitTicks - s22r30Begin.pitTicks;
        const uint64_t irqDelta = s22r30End.irq0Dispatches - s22r30Begin.irq0Dispatches;
        s22r30Passed = data[0] == kExpectedUserDataValue &&
            data[1] == kS22R30WorkloadIterations &&
            data[2] == xor_1_to_n(kS22R30WorkloadIterations) &&
            pitDelta >= 3u && irqDelta >= 3u &&
            s22r30End.cpl3TimerInterrupts >= 3u &&
            s22r30End.schedulerEntries == s22r30End.eligibleDecisions &&
            s22r30End.eligibleDecisions == s22r30End.contextSwitches &&
            s22r30End.contextSwitches == s22r30End.kernelProgress &&
            s22r30End.kernelProgress == s22r30End.resumeCommits &&
            s22r30End.resumeObserved >= 2u &&
            s22r30End.contextRestoreFailures == 0u &&
            s22r30Begin.taskIf == 1u && s22r30End.taskIf == 1u &&
            (s22r30End.lastRflags & amd64_timer_preemption::kInterruptEnableFlag) != 0u &&
            s22r30End.picMasterMask == 0xFEu &&
            s22r30End.picSlaveMask == 0xFFu;
        serial::puts("[S22R30-WORKLOAD-RESULT] checksum=0x");
        serial::put_hex64(data[2]);
        serial::puts(" iterations=0x"); serial::put_hex64(data[1]);
        serial::puts(" PIT-delta=0x"); serial::put_hex64(pitDelta);
        serial::puts(" IRQ0-delta=0x"); serial::put_hex64(irqDelta);
        serial::puts(" status="); serial::puts(s22r30Passed ? "PASS" : "PARTIAL");
        serial::putc('\n');
    }
#endif

    if (!cleanup_task(platform, baseline)) {
        serial::puts("[CPL3] task teardown failed after user exit\n");
        return false;
    }
    serial::puts("[CPL3] exit task=0x"); serial::put_hex32(s_task.identity);
    serial::puts(" actual-CS=0x"); serial::put_hex64(s_task.observedExitCs);
    serial::puts(" result=0x"); serial::put_hex64(s_task.userResult);
    serial::puts(" cleanup=verified state=reaped\n");
#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
    if (kind == DiagnosticKind::TimerPreemption) {
        s22r30_increment(&s_s22r30Counters.reapingEvents);
        serial::puts("[S22R30-SCHED] termination-requests=0 reaping-events=");
        serial::put_hex64(s_s22r30Counters.reapingEvents);
        serial::puts(" active-task=0 resources=inactive cleanup=verified\n");
    }
#endif
    s_task = ProtectedTaskDescriptor{};
#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
    if (kind == DiagnosticKind::TimerPreemption) return s22r30Passed;
#endif
    return true;
}

#if defined(GXOS_ENABLE_S22R32_MULTITASK_DIAGNOSTIC)
static uint64_t s22r32_mask_interrupts()
{
    uint64_t flags = 0u;
    asm volatile("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    return flags;
}

static void s22r32_restore_interrupts(uint64_t flags)
{
    if ((flags & amd64_timer_preemption::kInterruptEnableFlag) != 0u) {
        asm volatile("sti" : : : "memory");
    }
}

static bool transition_descriptor(ProtectedTaskDescriptor& task,
                                  amd64_protected_task::TaskState next)
{
    if (!amd64_protected_task::can_transition(task.state, next)) return false;
    task.state = next;
    return true;
}

static bool initialize_s22r32_task(S22R32TaskSlot* slot,
                                   uint32_t identity,
                                   DiagnosticKind kind,
                                   const memory::AddressSpacePlatform& platform)
{
    const bool boundedMultitaskKind = kind == DiagnosticKind::TimerMultitaskA ||
                                      kind == DiagnosticKind::TimerMultitaskB;
#if defined(GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC)
    const bool isolatedTerminalKind = slot == &s_s22r32Tasks[0] &&
        (kind == DiagnosticKind::PageFault || kind == DiagnosticKind::TimerTermination);
#else
    const bool isolatedTerminalKind = false;
#endif
    if (!slot || (!boundedMultitaskKind && !isolatedTerminalKind)) return false;
    const uint64_t savedFlags = s22r32_mask_interrupts();
    const ProtectedTaskDescriptor previousTask = s_task;
    *slot = S22R32TaskSlot{};
    memory::get_frame_accounting(&slot->baselineBefore);
    s_task = ProtectedTaskDescriptor{};
    s_task.identity = identity;
    if (s_taskGeneration == ~static_cast<uint32_t>(0u) || identity == 0u) {
        serial::puts("[S22R32-CREATE] failure=identity-or-generation-exhausted\n");
        s_task = previousTask;
        s22r32_restore_interrupts(savedFlags);
        return false;
    }
    s_task.generation = ++s_taskGeneration;
    s_task.diagnosticKind = kind;
    s_task.expectedFaultVector = expected_vector(kind);
    s_task.expectedFaultError = expected_error(kind);
    s_task.expectedFaultCr2 = expected_cr2(kind);
    s_task.state = amd64_protected_task::TaskState::Empty;
    s_task.kernelCr3 = arch::read_cr3();
    if ((s_task.kernelCr3 & kCr3AddressMask) == 0u ||
        !transition_task(amd64_protected_task::TaskState::Created)) {
        serial::puts("[S22R32-CREATE] failure=invalid-kernel-context\n");
        s_task = previousTask;
        s22r32_restore_interrupts(savedFlags);
        return false;
    }
    s_task.expectedUserRflags = amd64_protected_task::kUserRflags |
        amd64_timer_preemption::kInterruptEnableFlag;
    s_task.expectedUserRsp = kUserStackPointer;

    const auto failAndRestore = [&]() {
        cleanup_failure_or_halt(platform, slot->baselineBefore);
        *slot = S22R32TaskSlot{};
        s_task = previousTask;
        s22r32_restore_interrupts(savedFlags);
        return false;
    };

    const memory::AddressSpaceStatus addressStatus = memory::create_task_address_space(
        &s_task.addressSpace, s_task.identity,
        s_task.kernelCr3 & kCr3AddressMask, platform);
    if (addressStatus != memory::AddressSpaceStatus::Ok) {
        log_address_space_status("S22R32-create", addressStatus);
        return failAndRestore();
    }
    if (!allocate_and_map(memory::FrameKind::TaskPrivateCode,
                          memory::kTaskUserCodeAddress, &s_task.codeFrame, platform) ||
        !allocate_and_map(memory::FrameKind::TaskPrivateData,
                          memory::kTaskUserDataAddress, &s_task.dataFrame, platform) ||
        !allocate_and_map(memory::FrameKind::TaskPrivateStack,
                          memory::kTaskUserStackAddress, &s_task.stackFrame, platform)) {
        return failAndRestore();
    }

    uint8_t* code = static_cast<uint8_t*>(memory::task_frame_pointer(
        s_task.codeFrame, memory::FrameKind::TaskPrivateCode, s_task.identity));
    uint64_t* data = static_cast<uint64_t*>(memory::task_frame_pointer(
        s_task.dataFrame, memory::FrameKind::TaskPrivateData, s_task.identity));
    if (!code || !data) {
        serial::puts("[S22R32-CREATE] failure=owned-frame-map-unavailable\n");
        return failAndRestore();
    }
    s_task.expectedExitRip = fill_diagnostic_payload(code, kind);
    data[0] = 0u;
    data[1] = 0u;
    data[2] = 0u;
    if (!validate_mappings(platform)) {
        serial::puts("[S22R32-CREATE] failure=private-mapping-validation\n");
        return failAndRestore();
    }
    amd64_protected_task::UserIretFrame initialFrame{};
    if (!amd64_protected_task::build_user_iret_frame(
            memory::kTaskUserCodeAddress, kUserStackPointer, &initialFrame,
            s_task.expectedUserRflags) ||
        initialFrame.cs != amd64_protected_task::kUserCodeSelector ||
        initialFrame.ss != amd64_protected_task::kUserDataSelector ||
        initialFrame.rflags != s_task.expectedUserRflags) {
        serial::puts("[S22R32-CREATE] failure=initial-iret-frame\n");
        return failAndRestore();
    }
    const uint64_t entryStackBase =
        reinterpret_cast<uintptr_t>(gxos_amd64_user_entry_stack_bottom);
    const uint64_t entryStackTop =
        reinterpret_cast<uintptr_t>(gxos_amd64_user_entry_stack_top);
    if (!interrupts::user_selectors_valid() || !interrupts::user_exit_gate_valid() ||
        !interrupts::set_user_entry_stack(entryStackBase,
                                          entryStackTop - entryStackBase) ||
        !transition_task(amd64_protected_task::TaskState::Ready)) {
        serial::puts("[S22R32-CREATE] failure=tss-selector-or-ready-state\n");
        return failAndRestore();
    }

    slot->task = s_task;
    slot->context.interrupt.vector = amd64_timer_preemption::kIrq0Vector;
    slot->context.interrupt.errorCode = 0u;
    slot->context.interrupt.rip = memory::kTaskUserCodeAddress;
    slot->context.interrupt.cs = amd64_protected_task::kUserCodeSelector;
    slot->context.interrupt.rflags = s_task.expectedUserRflags;
    slot->context.interrupt.rsp = s_task.expectedUserRsp;
    slot->context.interrupt.ss = amd64_protected_task::kUserDataSelector;
    slot->context.cr3 = s_task.addressSpace.rootPhysicalAddress |
                        (s_task.kernelCr3 & 0x18u);
    slot->context.identity = s_task.identity;
    slot->context.generation = s_task.generation;
    slot->context.valid = 1u;
    s_task = previousTask;
    s22r32_restore_interrupts(savedFlags);

    serial::puts("[S22R32-CREATE] task=0x"); serial::put_hex32(slot->task.identity);
    serial::puts(" generation=0x"); serial::put_hex32(slot->task.generation);
    serial::puts(" CR3=0x"); serial::put_hex64(slot->task.addressSpace.rootPhysicalAddress & kCr3AddressMask);
    serial::puts(" code-frame=0x"); serial::put_hex64(slot->task.codeFrame);
    serial::puts(" data-frame=0x"); serial::put_hex64(slot->task.dataFrame);
    serial::puts(" stack-frame=0x"); serial::put_hex64(slot->task.stackFrame);
    serial::puts(" state=Ready\n");
    return true;
}

static bool s22r32_task_resources_owned(const ProtectedTaskDescriptor& task)
{
    if (!task.addressSpace.initialized || task.identity == 0u ||
        task.generation == 0u || task.addressSpace.taskId != task.identity ||
        (task.addressSpace.rootPhysicalAddress & kCr3AddressMask) == 0u) return false;
    memory::FrameInfo root{};
    memory::FrameInfo code{};
    memory::FrameInfo data{};
    memory::FrameInfo stack{};
    return memory::query_frame(task.addressSpace.rootPhysicalAddress, &root) ==
               memory::FrameStatus::Ok && root.kind == memory::FrameKind::PageTableStorage &&
           root.taskId == task.identity &&
           memory::query_frame(task.codeFrame, &code) == memory::FrameStatus::Ok &&
           code.kind == memory::FrameKind::TaskPrivateCode && code.taskId == task.identity &&
           code.mapped &&
           memory::query_frame(task.dataFrame, &data) == memory::FrameStatus::Ok &&
           data.kind == memory::FrameKind::TaskPrivateData && data.taskId == task.identity &&
           data.mapped &&
           memory::query_frame(task.stackFrame, &stack) == memory::FrameStatus::Ok &&
           stack.kind == memory::FrameKind::TaskPrivateStack && stack.taskId == task.identity &&
           stack.mapped;
}

static S22R32TaskSlot* s22r32_resolve(const amd64_multitask_scheduler::TaskHandle& handle)
{
    if (!amd64_multitask_scheduler::valid_handle(handle)) return nullptr;
    S22R32TaskSlot* slot = &s_s22r32Tasks[handle.slot];
    return amd64_multitask_scheduler::handle_matches(
        handle, slot->task.identity, slot->task.generation, handle.slot) ? slot : nullptr;
}

[[noreturn]] static void s22r32_scheduler_fail(
    const char* invariant,
    const amd64_timer_preemption::InterruptContext* context)
{
    ++s_s22r32Counters.invalidContexts;
    serial::puts("[S22R32-SCHED] failure="); serial::puts(invariant);
    serial::puts(" current=0x");
    if (s_s22r32CurrentSlot < amd64_multitask_scheduler::kRunnableQueueCapacity)
        serial::put_hex32(s_s22r32Tasks[s_s22r32CurrentSlot].task.identity);
    else serial::put_hex32(0u);
    serial::puts(" next=0x"); serial::put_hex32(
        s_activeTask ? s_activeTask->identity : 0u);
    serial::puts(" queue-depth=0x"); serial::put_hex8(s_s22r32RunnableQueue.count);
    serial::puts(" CR3=0x"); serial::put_hex64(arch::read_cr3() & kCr3AddressMask);
    if (context) {
        serial::puts(" RIP=0x"); serial::put_hex64(context->rip);
        serial::puts(" RSP=0x"); serial::put_hex64(context->rsp);
        serial::puts(" RFLAGS=0x"); serial::put_hex64(context->rflags);
    }
    serial::putc('\n');
    halt_forever();
}

static uint64_t s22r32_expected_checksum(uint8_t slot)
{
    if (slot == 0u) return xor_1_to_n(kS22R32WorkloadIterations);
    return (kS22R32WorkloadIterations * (kS22R32WorkloadIterations + 1u)) / 2u;
}

static uint64_t s22r32_done_marker(uint8_t slot)
{
    return slot == 0u ? kS22R32DoneMarkerA : kS22R32DoneMarkerB;
}

static bool s22r32_workload_completed(uint8_t index,
                                      const amd64_timer_preemption::InterruptContext& context)
{
    if (index >= amd64_multitask_scheduler::kRunnableQueueCapacity) return false;
    const ProtectedTaskDescriptor& task = s_s22r32Tasks[index].task;
    if (task.diagnosticKind != DiagnosticKind::TimerMultitaskA &&
        task.diagnosticKind != DiagnosticKind::TimerMultitaskB) return false;
    if (context.rip != task.expectedExitRip) return false;
    const uint64_t* data = static_cast<const uint64_t*>(memory::task_frame_pointer(
        task.dataFrame, memory::FrameKind::TaskPrivateData, task.identity));
    return data && data[0] == kS22R32WorkloadIterations &&
           data[1] == s22r32_expected_checksum(index) &&
           data[2] == s22r32_done_marker(index) &&
           context.rax == kS22R32WorkloadIterations && context.rbx == data[1];
}

static void s22r32_record_sequence(uint8_t slot)
{
    if (s_s22r32Counters.sequenceCount < kS22R32SequenceCapacity) {
        s_s22r32Counters.sequence[s_s22r32Counters.sequenceCount++] = slot;
    } else {
        ++s_s22r32Counters.sequenceOverflow;
    }
}

static amd64_multitask_scheduler::TaskHandle s22r32_handle_for(uint8_t index)
{
    amd64_multitask_scheduler::TaskHandle handle{};
    if (index < amd64_multitask_scheduler::kRunnableQueueCapacity) {
        handle.identity = s_s22r32Tasks[index].task.identity;
        handle.generation = s_s22r32Tasks[index].task.generation;
        handle.slot = index;
    }
    return handle;
}

static bool s22r32_queue_valid()
{
    if (s_s22r32RunnableQueue.count > amd64_multitask_scheduler::kRunnableQueueCapacity ||
        s_s22r32RunnableQueue.head >= amd64_multitask_scheduler::kRunnableQueueCapacity)
        return false;
    for (uint8_t i = 0u; i < s_s22r32RunnableQueue.count; ++i) {
        const amd64_multitask_scheduler::TaskHandle& handle =
            s_s22r32RunnableQueue.entries[(s_s22r32RunnableQueue.head + i) %
                amd64_multitask_scheduler::kRunnableQueueCapacity];
        S22R32TaskSlot* slot = s22r32_resolve(handle);
        if (!slot || slot->task.state != amd64_protected_task::TaskState::Ready ||
            slot->task.terminalStatus != TerminalStatus::None ||
            !s22r32_task_resources_owned(slot->task) ||
            !amd64_multitask_scheduler::valid_saved_context({
                &slot->context, slot->task.identity, slot->task.generation,
                slot->task.state, slot->task.addressSpace.rootPhysicalAddress,
                memory::kTaskUserCodeAddress, memory::kOwnedFrameBytes,
                memory::kTaskUserStackAddress, memory::kOwnedFrameBytes})) return false;
    }
    return true;
}

static bool s22r32_same_saved_context(
    const amd64_multitask_scheduler::SavedTaskContext& left,
    const amd64_multitask_scheduler::SavedTaskContext& right)
{
    const uint64_t* a = reinterpret_cast<const uint64_t*>(&left);
    const uint64_t* b = reinterpret_cast<const uint64_t*>(&right);
    for (uint32_t i = 0u; i < sizeof(left) / sizeof(uint64_t); ++i) {
        if (a[i] != b[i]) return false;
    }
    return true;
}

#if defined(GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC)
static bool s22r33_lifecycle_context_valid()
{
    const uint64_t rsp = s22r31_current_rsp();
    const uint64_t base = reinterpret_cast<uintptr_t>(gxos_task_lifecycle_stack_bottom);
    const uint64_t top = reinterpret_cast<uintptr_t>(gxos_task_lifecycle_stack_top);
    const uint64_t cleanupBase = reinterpret_cast<uintptr_t>(gxos_s22r33_cleanup_stack_bottom);
    const uint64_t cleanupTop = reinterpret_cast<uintptr_t>(gxos_s22r33_cleanup_stack_top);
    const uint64_t continuationRsp = gxos_protected_task_kernel_resume_rsp;
    const bool activeStackValid = s22r31_pointer_in_range(rsp, base, top) ||
                                  s22r31_pointer_in_range(rsp, cleanupBase, cleanupTop);
    return activeStackValid &&
           s22r31_pointer_in_range(continuationRsp, base + 64u, top) &&
           arch::read_cr3() == s_s22r32Tasks[0].task.kernelCr3 &&
           s_activeTask == nullptr && !s_s22r32SchedulerBusy &&
           s22r30_scheduler_stack_intact() && s22r31_irq_stack_intact();
}

[[noreturn]] static void s22r33_commit_cancellation(
    uint8_t currentIndex,
    const amd64_timer_preemption::InterruptContext* context)
{
    if (currentIndex != 0u || !context ||
        s_s22r33Scenario != S22R33Scenario::Cancel) {
        s22r32_scheduler_fail("cancellation-scenario-owner", context);
    }
    S22R32TaskSlot& current = s_s22r32Tasks[currentIndex];
    S22R32TaskSlot& survivor = s_s22r32Tasks[1u];
    uint64_t* currentData = static_cast<uint64_t*>(memory::task_frame_pointer(
        current.task.dataFrame, memory::FrameKind::TaskPrivateData, current.task.identity));
    const amd64_multitask_scheduler::TaskHandle survivorHandle = s22r32_handle_for(1u);
    const bool survivorReady = survivor.task.state == amd64_protected_task::TaskState::Ready &&
        survivor.task.terminalStatus == TerminalStatus::None &&
        amd64_multitask_scheduler::queue_contains(s_s22r32RunnableQueue, survivorHandle) &&
        survivor.lastIterations != 0u &&
        survivor.lastIterations < kS22R32WorkloadIterations &&
        survivor.progressObservations != 0u && s22r32_task_resources_owned(survivor.task) &&
        amd64_multitask_scheduler::valid_saved_context({
            &survivor.context, survivor.task.identity, survivor.task.generation,
            survivor.task.state, survivor.task.addressSpace.rootPhysicalAddress,
            memory::kTaskUserCodeAddress, memory::kOwnedFrameBytes,
            memory::kTaskUserStackAddress, memory::kOwnedFrameBytes});
    amd64_task_termination::CancellationEligibility eligibility{};
    eligibility.taskIdentity = current.task.identity;
    eligibility.activeTaskIdentity = s_activeTask ? s_activeTask->identity : 0u;
    eligibility.requestTaskIdentity = current.task.identity;
    eligibility.taskGeneration = current.task.generation;
    eligibility.activeGeneration = s_activeTask ? s_activeTask->generation : 0u;
    eligibility.requestGeneration = current.task.generation;
    eligibility.taskState = current.task.state;
    eligibility.diagnosticClassEligible =
        current.task.diagnosticKind == DiagnosticKind::TimerTermination && survivorReady;
    eligibility.activeDescriptor = s_activeTask == &current.task;
    eligibility.userOrigin = amd64_protected_task::is_user_origin(context->cs);
    eligibility.interruptedContextValid = s22r31_interrupt_frame_on_ist2(context) &&
        amd64_timer_preemption::valid_user_irq0_context({
            context, current.task.identity,
            s_activeTask ? s_activeTask->identity : 0u,
            current.task.state, current.task.addressSpace.rootPhysicalAddress,
            arch::read_cr3(), memory::kTaskUserCodeAddress,
            memory::kOwnedFrameBytes, memory::kTaskUserStackAddress,
            memory::kOwnedFrameBytes});
    eligibility.cr3OwnershipValid =
        (arch::read_cr3() & kCr3AddressMask) ==
            (current.task.addressSpace.rootPhysicalAddress & kCr3AddressMask) &&
        current.task.addressSpace.taskId == current.task.identity;
    eligibility.continuationValid = s22r31_saved_lifecycle_continuation_valid();
    eligibility.schedulerHealthy = s_s22r32SchedulerBusy && s22r32_queue_valid() &&
        current.savedInterrupts != 0u &&
        current.savedInterrupts <= s_s22r32Counters.irqEntries &&
        current.cancellationInterrupts == kS22R33CancellationIrqBudget &&
        s22r30_scheduler_stack_intact();
    eligibility.reaperOwnershipValid = s22r32_task_resources_owned(current.task);
    eligibility.irqAcknowledged = true; // irq_dispatch sends PIC EOI before scheduler dispatch.
    eligibility.requestAlreadyPending = current.cancellationCommitted ||
        current.task.terminalStatus != TerminalStatus::None;
    const amd64_task_termination::CancellationRejection rejection =
        amd64_task_termination::cancellation_rejection(eligibility);
    if (rejection != amd64_task_termination::CancellationRejection::None ||
        !currentData || currentData[0] == 0u ||
        context->rip < memory::kTaskUserCodeAddress + 10u ||
        context->rip > memory::kTaskUserCodeAddress + 15u ||
        currentData[0] < current.lastIterations ||
        current.resumedAfterPreemption == 0u || !s22r31_saved_lifecycle_continuation_valid()) {
        serial::puts("[S22R33-CANCEL] decision=REJECTED predicate=");
        serial::puts(amd64_task_termination::cancellation_rejection_name(rejection));
        serial::puts(" survivor-state=invalid progress-A=0x");
        serial::put_hex64(currentData ? currentData[0] : 0u);
        serial::putc('\n');
        s22r32_scheduler_fail("cancellation-eligibility", context);
    }

    current.lastIterations = currentData[0];
    current.cancellationProgressAtRequest = currentData[0];
    current.cancellationCommitted = true;
    current.context.valid = 0u;
    current.task.terminalStatus = TerminalStatus::Terminated;
    if (!transition_descriptor(current.task,
            amd64_protected_task::TaskState::TerminationRequested)) {
        s22r32_scheduler_fail("cancellation-state-transition", context);
    }
    s_s22r33CancelAccepted = true;
    s_s22r33SurvivorProgressAtRetirement = survivor.lastIterations;
    s_activeTask = nullptr;
    s_s22r32CurrentSlot = 0xFFu;
    s_s22r32SchedulerBusy = false;
    s_s22r32MultitaskActive = false;
    s_s22r30PreemptionActive = false;
    arch::write_cr3(current.task.kernelCr3);
    if (arch::read_cr3() != current.task.kernelCr3) {
        s22r32_scheduler_fail("cancellation-kernel-cr3", context);
    }
    serial::puts("[S22R33-CANCEL] request task=0x");
    serial::put_hex32(current.task.identity);
    serial::puts(" generation=0x"); serial::put_hex32(current.task.generation);
    serial::puts(" source=kernel-irq0-budget eligible-user-irqs=0x");
    serial::put_hex64(current.cancellationInterrupts);
    serial::puts(" noncooperative=1 voluntary-exit=0 progress-A=0x");
    serial::put_hex64(current.cancellationProgressAtRequest);
    serial::puts(" survivor=0x"); serial::put_hex32(survivor.task.identity);
    serial::puts(" survivor-progress=0x");
    serial::put_hex64(s_s22r33SurvivorProgressAtRetirement);
    serial::puts(" resume=forbidden eoi=complete IRETQ-to-A=0 observed-A-exits=0\n");
    gxos_amd64_abandon_irq0_to_kernel_continuation(current.task.kernelCr3);
}
#endif

static void s22r32_scheduler_step(void* argument)
{
    const auto* context = static_cast<const amd64_timer_preemption::InterruptContext*>(argument);
    uint64_t schedulerFlags = 0u;
    asm volatile("pushfq; popq %0" : "=r"(schedulerFlags) : : "memory");
    if (s_s22r32SchedulerBusy ||
        (schedulerFlags & amd64_timer_preemption::kInterruptEnableFlag) != 0u) {
        s22r32_scheduler_fail("scheduler-reentry-or-interrupts-enabled", context);
    }
    s_s22r32SchedulerBusy = true;
    if (!s_s22r32MultitaskActive || !context ||
        s_s22r32CurrentSlot >= amd64_multitask_scheduler::kRunnableQueueCapacity ||
        s_activeTask != &s_s22r32Tasks[s_s22r32CurrentSlot].task) {
        s22r32_scheduler_fail("active-slot-identity", context);
    }
    const uint64_t irqBase = reinterpret_cast<uintptr_t>(gxos_s22r30_irq_stack);
    const uint64_t irqTop = irqBase + 16u * 1024u;
    const uint64_t frameAddress = reinterpret_cast<uintptr_t>(context);
    if (frameAddress < irqBase + 64u || frameAddress > irqTop - sizeof(*context)) {
        s22r32_scheduler_fail("interrupt-frame-not-on-ist2", context);
    }

    const uint8_t currentIndex = s_s22r32CurrentSlot;
    S22R32TaskSlot& current = s_s22r32Tasks[currentIndex];
    const uint64_t activeCr3 = arch::read_cr3();
    if (current.task.state != amd64_protected_task::TaskState::Running ||
        current.task.identity == 0u || current.task.generation == 0u ||
        !s22r32_task_resources_owned(current.task) ||
        current.task.addressSpace.taskId != current.task.identity ||
        !amd64_timer_preemption::valid_user_irq0_context({
            context, current.task.identity, s_activeTask->identity,
            current.task.state, current.task.addressSpace.rootPhysicalAddress,
            activeCr3, memory::kTaskUserCodeAddress, memory::kOwnedFrameBytes,
            memory::kTaskUserStackAddress, memory::kOwnedFrameBytes})) {
        s22r32_scheduler_fail("running-task-context-or-ownership", context);
    }

    current.context.interrupt = *context;
    current.context.cr3 = activeCr3;
    current.context.identity = current.task.identity;
    current.context.generation = current.task.generation;
    current.context.valid = 1u;
    ++current.savedInterrupts;
    ++s_s22r32Counters.irqEntries;

#if defined(GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC)
    if (s_s22r33Scenario == S22R33Scenario::Cancel && currentIndex == 0u &&
        current.task.diagnosticKind == DiagnosticKind::TimerTermination) {
        uint64_t* data = static_cast<uint64_t*>(memory::task_frame_pointer(
            current.task.dataFrame, memory::FrameKind::TaskPrivateData,
            current.task.identity));
        if (!data || context->rip < memory::kTaskUserCodeAddress + 10u ||
            context->rip > memory::kTaskUserCodeAddress + 15u || data[0] == 0u ||
            data[0] < current.lastIterations) {
            s22r32_scheduler_fail("noncooperative-progress-context", context);
        }
        if (data[0] > current.lastIterations) {
            current.lastIterations = data[0];
            ++current.progressObservations;
        }
        ++current.cancellationInterrupts;
        if (current.cancellationInterrupts == kS22R33CancellationIrqBudget)
            s22r33_commit_cancellation(currentIndex, context);
        if (current.cancellationInterrupts > kS22R33CancellationIrqBudget)
            s22r32_scheduler_fail("cancellation-budget-overrun", context);
    } else
#endif
    if (current.task.diagnosticKind != DiagnosticKind::TimerTermination &&
        context->rip >= memory::kTaskUserCodeAddress + 9u &&
        context->rip < memory::kTaskUserCodeAddress + 20u) {
        if (context->rax > kS22R32WorkloadIterations ||
            context->rax < current.lastIterations) {
            s22r32_scheduler_fail("task-progress-range-or-regression", context);
        }
        if (context->rax > current.lastIterations) {
            current.lastIterations = context->rax;
            ++current.progressObservations;
        }
    }

    const bool completed = s22r32_workload_completed(currentIndex, *context);
    if (completed) {
        if (current.lastIterations < kS22R32WorkloadIterations) {
            current.lastIterations = kS22R32WorkloadIterations;
            ++current.progressObservations;
        }
        if (!transition_descriptor(current.task, amd64_protected_task::TaskState::Exited)) {
            s22r32_scheduler_fail("running-to-exited-transition", context);
        }
        current.task.terminalStatus = TerminalStatus::Exited;
        ++s_s22r32Counters.completedTasks;
        const uint64_t* data = static_cast<const uint64_t*>(memory::task_frame_pointer(
            current.task.dataFrame, memory::FrameKind::TaskPrivateData,
            current.task.identity));
        serial::puts("[S22R32-COMPLETE] task=0x"); serial::put_hex32(current.task.identity);
        serial::puts(" generation=0x"); serial::put_hex32(current.task.generation);
        serial::puts(" iterations=0x"); serial::put_hex64(data ? data[0] : 0u);
        serial::puts(" checksum=0x"); serial::put_hex64(data ? data[1] : 0u);
        serial::puts(" marker=0x"); serial::put_hex64(data ? data[2] : 0u);
        serial::puts(" decision=RETIRE-on-IRQ0\n");
    } else if (!transition_descriptor(current.task,
                                      amd64_protected_task::TaskState::Ready)) {
        s22r32_scheduler_fail("running-to-ready-transition", context);
    }

    if (!completed) {
        amd64_multitask_scheduler::TaskHandle currentHandle{};
        currentHandle.identity = current.task.identity;
        currentHandle.generation = current.task.generation;
        currentHandle.slot = currentIndex;
        const amd64_multitask_scheduler::QueueResult pushed =
            amd64_multitask_scheduler::enqueue_ready(
                &s_s22r32RunnableQueue, currentHandle, current.task.state);
        if (pushed != amd64_multitask_scheduler::QueueResult::Ok) {
            s22r32_scheduler_fail("runnable-enqueue", context);
        }
    }

    amd64_multitask_scheduler::TaskHandle selectedHandle{};
    const amd64_multitask_scheduler::QueueResult selected =
        amd64_multitask_scheduler::dequeue(&s_s22r32RunnableQueue, &selectedHandle);
    if (selected == amd64_multitask_scheduler::QueueResult::Empty) {
        const auto terminal = [](amd64_protected_task::TaskState state) {
            return state == amd64_protected_task::TaskState::TerminationRequested ||
                   state == amd64_protected_task::TaskState::Quiesced ||
                   state == amd64_protected_task::TaskState::Exited ||
                   state == amd64_protected_task::TaskState::Faulted ||
                   state == amd64_protected_task::TaskState::Reaped;
        };
        uint64_t expectedCompletions =
            amd64_multitask_scheduler::kRunnableQueueCapacity;
#if defined(GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC)
        if (s_s22r33Scenario != S22R33Scenario::None) expectedCompletions = 1u;
        const bool isolationTerminalValid =
            s_s22r33Scenario == S22R33Scenario::None ||
            (s_s22r32Tasks[0].task.state == amd64_protected_task::TaskState::Reaped &&
             s_s22r32Tasks[1].task.state == amd64_protected_task::TaskState::Exited &&
             ((s_s22r33Scenario == S22R33Scenario::Fault &&
               s_s22r33FaultAccepted &&
               s_s22r32Tasks[0].task.terminalStatus == TerminalStatus::Faulted) ||
              (s_s22r33Scenario == S22R33Scenario::Cancel &&
               s_s22r33CancelAccepted &&
               s_s22r32Tasks[0].task.terminalStatus == TerminalStatus::Terminated)));
#else
        const bool isolationTerminalValid = true;
#endif
        if (s_s22r32Counters.completedTasks != expectedCompletions ||
            !terminal(s_s22r32Tasks[0].task.state) ||
            !terminal(s_s22r32Tasks[1].task.state) || !isolationTerminalValid ||
            !s_s22r30PreemptionActive || !s22r31_saved_lifecycle_continuation_valid() ||
            !s22r30_scheduler_stack_intact()) {
            s22r32_scheduler_fail("empty-queue-without-safe-completion", context);
        }
        s_s22r32MultitaskActive = false;
        s_s22r30PreemptionActive = false;
        s_s22r32SchedulerBusy = false;
        s_activeTask = nullptr;
        s_s22r32CurrentSlot = 0xFFu;
        arch::write_cr3(current.task.kernelCr3);
        if (arch::read_cr3() != current.task.kernelCr3) {
            s22r32_scheduler_fail("kernel-cr3-before-lifecycle", context);
        }
        gxos_amd64_abandon_irq0_to_kernel_continuation(current.task.kernelCr3);
    }
    if (selected != amd64_multitask_scheduler::QueueResult::Ok) {
        s22r32_scheduler_fail("runnable-dequeue", context);
    }
    S22R32TaskSlot* next = s22r32_resolve(selectedHandle);
    if (!next || next->task.state != amd64_protected_task::TaskState::Ready ||
        next->task.terminalStatus != TerminalStatus::None ||
        !s22r32_task_resources_owned(next->task) ||
        !amd64_multitask_scheduler::valid_saved_context({
            &next->context, next->task.identity, next->task.generation,
            next->task.state, next->task.addressSpace.rootPhysicalAddress,
            memory::kTaskUserCodeAddress, memory::kOwnedFrameBytes,
            memory::kTaskUserStackAddress, memory::kOwnedFrameBytes})) {
        s22r32_scheduler_fail("selected-task-stale-terminal-or-invalid-context", context);
    }

    if (!transition_descriptor(next->task, amd64_protected_task::TaskState::Running)) {
        s22r32_scheduler_fail("ready-to-running-transition", context);
    }
    if (next->savedInterrupts != 0u) ++next->resumedAfterPreemption;
    next->started = 1u;
    *const_cast<amd64_timer_preemption::InterruptContext*>(context) = next->context.interrupt;
    const uint64_t nextCr3 = next->context.cr3;
    const uint64_t expectedNextCr3 = next->task.addressSpace.rootPhysicalAddress |
                                      (next->task.kernelCr3 & 0x18u);
    if ((nextCr3 & kCr3AddressMask) !=
            (expectedNextCr3 & kCr3AddressMask) ||
        (arch::read_cr3() & kCr3AddressMask) !=
            (current.task.addressSpace.rootPhysicalAddress & kCr3AddressMask)) {
        s22r32_scheduler_fail("target-cr3-ownership", context);
    }
    arch::write_cr3(nextCr3);
    if ((arch::read_cr3() & kCr3AddressMask) !=
        (next->task.addressSpace.rootPhysicalAddress & kCr3AddressMask)) {
        s22r32_scheduler_fail("target-cr3-activation", context);
    }

    ++s_s22r32Counters.schedulerDecisions;
    if (currentIndex != selectedHandle.slot) ++s_s22r32Counters.taskSwitches;
    else ++s_s22r32Counters.sameTaskResumes;
    if (s_s22r32Counters.sequenceCount == 0u) {
        s22r32_record_sequence(currentIndex);
    }
    s22r32_record_sequence(selectedHandle.slot);
    s_activeTask = &next->task;
    s_s22r32CurrentSlot = selectedHandle.slot;
    if (s_s22r32Counters.schedulerDecisions <= 4u) {
        serial::puts("[S22R32-SWITCH] from=0x"); serial::put_hex32(current.task.identity);
        serial::puts(" to=0x"); serial::put_hex32(next->task.identity);
        serial::puts(" from-CR3=0x");
        serial::put_hex64(current.task.addressSpace.rootPhysicalAddress & kCr3AddressMask);
        serial::puts(" to-CR3=0x");
        serial::put_hex64(next->task.addressSpace.rootPhysicalAddress & kCr3AddressMask);
        serial::puts(" frame=stable-task-owned queue=0x");
        serial::put_hex8(s_s22r32RunnableQueue.count);
        serial::putc('\n');
    }
    if (!s22r30_scheduler_stack_intact()) {
        s22r32_scheduler_fail("scheduler-stack-canary", context);
    }
    s_s22r32SchedulerBusy = false;
}

static void s22r32_handle_irq0(
    const amd64_timer_preemption::InterruptContext* context)
{
    if (!context) s22r32_scheduler_fail("null-interrupt-context", nullptr);
    gxos_amd64_call_s22r30_scheduler_stack(
        &s22r32_scheduler_step,
        const_cast<amd64_timer_preemption::InterruptContext*>(context),
        reinterpret_cast<uintptr_t>(gxos_s22r30_scheduler_stack_top));
    if (!s22r30_scheduler_stack_intact()) {
        s22r32_scheduler_fail("scheduler-stack-return-canary", context);
    }
}

static bool reap_s22r32_task(S22R32TaskSlot* slot,
                             const memory::AddressSpacePlatform& platform,
                             bool selective = false)
{
    if (!slot || s_activeTask != nullptr) return false;
    const amd64_protected_task::TaskState state = slot->task.state;
    if (selective) {
#if defined(GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC)
        const uint64_t rsp = s22r31_current_rsp();
        const uint64_t lifecycleBase = reinterpret_cast<uintptr_t>(gxos_task_lifecycle_stack_bottom);
        const uint64_t lifecycleTop = reinterpret_cast<uintptr_t>(gxos_task_lifecycle_stack_top);
        const uint64_t cleanupBase = reinterpret_cast<uintptr_t>(gxos_s22r33_cleanup_stack_bottom);
        const uint64_t cleanupTop = reinterpret_cast<uintptr_t>(gxos_s22r33_cleanup_stack_top);
        const uint8_t slotIndex = slot == &s_s22r32Tasks[0] ? 0u :
                                  slot == &s_s22r32Tasks[1] ? 1u : 0xFFu;
        const uint8_t survivorIndex = slotIndex == 0u ? 1u : 0u;
        const bool survivorPresent = survivorIndex <
                amd64_multitask_scheduler::kRunnableQueueCapacity &&
            s_s22r32Tasks[survivorIndex].task.state !=
                amd64_protected_task::TaskState::Empty &&
            s_s22r32Tasks[survivorIndex].task.state !=
                amd64_protected_task::TaskState::Reaped;
        const S22R32TaskSlot* survivor = survivorPresent ?
            &s_s22r32Tasks[survivorIndex] : nullptr;
        const bool survivorContextValid = survivor &&
            survivor->task.state == amd64_protected_task::TaskState::Ready &&
            amd64_multitask_scheduler::valid_saved_context({
                &survivor->context, survivor->task.identity, survivor->task.generation,
                survivor->task.state, survivor->task.addressSpace.rootPhysicalAddress,
                memory::kTaskUserCodeAddress, memory::kOwnedFrameBytes,
                memory::kTaskUserStackAddress, memory::kOwnedFrameBytes});
        amd64_multitask_scheduler::RetirementEligibility eligibility{};
        eligibility.handle = s22r32_handle_for(slotIndex);
        eligibility.taskIdentity = slot->task.identity;
        eligibility.taskGeneration = slot->task.generation;
        eligibility.taskState = slot->task.state;
        eligibility.activeCr3 = arch::read_cr3();
        eligibility.kernelCr3 = slot->task.kernelCr3;
        eligibility.activeTaskAbsent = s_activeTask == nullptr;
        eligibility.lifecycleStackActive = slotIndex <
            amd64_multitask_scheduler::kRunnableQueueCapacity &&
            (s22r31_pointer_in_range(rsp, lifecycleBase, lifecycleTop) ||
             s22r31_pointer_in_range(rsp, cleanupBase, cleanupTop));
        eligibility.handleInRunnableQueue =
            amd64_multitask_scheduler::queue_contains(
                s_s22r32RunnableQueue, eligibility.handle);
        eligibility.taskContextRetired = slot->context.valid == 0u;
        eligibility.resourceOwnershipValid = s22r32_task_resources_owned(slot->task);
        eligibility.survivorPresent = survivorPresent;
        eligibility.survivorReady = !survivorPresent ||
            (survivor->task.state == amd64_protected_task::TaskState::Ready &&
             amd64_multitask_scheduler::queue_contains(s_s22r32RunnableQueue,
                s22r32_handle_for(survivorIndex)) && s22r32_queue_valid());
        eligibility.survivorContextValid = !survivorPresent || survivorContextValid;
        eligibility.survivorResourcesOwned = !survivorPresent ||
            s22r32_task_resources_owned(survivor->task);
        eligibility.alreadyReaped = state == amd64_protected_task::TaskState::Reaped;
        if (amd64_multitask_scheduler::retirement_rejection(eligibility) !=
                amd64_multitask_scheduler::RetirementRejection::None ||
            (state != amd64_protected_task::TaskState::Quiesced &&
             state != amd64_protected_task::TaskState::Exited) ||
            !s22r32_queue_valid()) return false;
#else
        return false;
#endif
    } else {
        if (s_s22r32RunnableQueue.count != 0u || slot->context.valid != 1u ||
            (state != amd64_protected_task::TaskState::Created &&
             state != amd64_protected_task::TaskState::Ready &&
             state != amd64_protected_task::TaskState::Exited &&
             state != amd64_protected_task::TaskState::Faulted)) return false;
    }
    const uint64_t savedFlags = s22r32_mask_interrupts();
    const ProtectedTaskDescriptor previousTask = s_task;
    s_task = slot->task;
    if (!selective) slot->context.valid = 0u;
#if defined(GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC)
    const bool ok = selective ? cleanup_task_selective(platform) :
                                cleanup_task(platform, slot->baselineBefore);
#else
    const bool ok = cleanup_task(platform, slot->baselineBefore);
#endif
    slot->task = s_task;
    s_task = previousTask;
    s22r32_restore_interrupts(savedFlags);
    if (!ok || slot->task.state != amd64_protected_task::TaskState::Reaped) return false;
    serial::puts(selective ? "[S22R33-REAP] task=0x" : "[S22R32-REAP] task=0x");
    serial::put_hex32(slot->task.identity);
    serial::puts(" generation=0x"); serial::put_hex32(slot->task.generation);
    serial::puts(" resources=off-stack CR3=kernel context-retired=1 state=Reaped");
    if (selective) {
        serial::puts(" queue-depth=0x"); serial::put_hex8(s_s22r32RunnableQueue.count);
        serial::puts(" survivor-resources=preserved");
    }
    serial::putc('\n');
    return true;
}

static void print_s22r32_sequence()
{
    serial::puts("[S22R32-SEQUENCE] decisions=0x");
    serial::put_hex64(s_s22r32Counters.schedulerDecisions);
    serial::puts(" switches=0x"); serial::put_hex64(s_s22r32Counters.taskSwitches);
    serial::puts(" task-ids=");
    for (uint8_t i = 0u; i < s_s22r32Counters.sequenceCount; ++i) {
        if (i != 0u) serial::putc(',');
        const uint8_t slot = s_s22r32Counters.sequence[i];
        serial::puts(slot == 0u ? "A:" : "B:");
        serial::put_hex32(slot < amd64_multitask_scheduler::kRunnableQueueCapacity ?
            s_s22r32Tasks[slot].task.identity : 0u);
    }
    serial::puts(" overflow=0x"); serial::put_hex64(s_s22r32Counters.sequenceOverflow);
    serial::putc('\n');
}

static bool run_s22r32_multitask_diagnostic()
{
    const memory::AddressSpacePlatform platform = memory::amd64_address_space_platform();
    memory::FrameAccounting initialAccounting{};
    memory::get_frame_accounting(&initialAccounting);
    s_s22r32Tasks[0] = S22R32TaskSlot{};
    s_s22r32Tasks[1] = S22R32TaskSlot{};
    s_s22r32RunnableQueue = amd64_multitask_scheduler::RunnableQueue{};
    s_s22r32Counters = S22R32Counters{};
    s_s22r32CurrentSlot = 0xFFu;
    s_s22r32SchedulerBusy = false;
    s_activeTask = nullptr;

    if (!initialize_s22r32_task(&s_s22r32Tasks[0], 0x523300u,
                                DiagnosticKind::TimerMultitaskA, platform)) {
        return false;
    }
    if (!initialize_s22r32_task(&s_s22r32Tasks[1], 0x523301u,
                                DiagnosticKind::TimerMultitaskB, platform)) {
        if (!reap_s22r32_task(&s_s22r32Tasks[0], platform)) {
            serial::puts("[S22R32] failure=cleanup-after-second-task-create\n");
            halt_forever();
        }
        return false;
    }
    if (s_s22r32Tasks[0].task.generation == s_s22r32Tasks[1].task.generation ||
        s_s22r32Tasks[0].task.identity == s_s22r32Tasks[1].task.identity ||
        s_s22r32Tasks[0].task.addressSpace.rootPhysicalAddress ==
            s_s22r32Tasks[1].task.addressSpace.rootPhysicalAddress ||
        s_s22r32Tasks[0].task.codeFrame == s_s22r32Tasks[1].task.codeFrame ||
        s_s22r32Tasks[0].task.dataFrame == s_s22r32Tasks[1].task.dataFrame ||
        s_s22r32Tasks[0].task.stackFrame == s_s22r32Tasks[1].task.stackFrame) {
        serial::puts("[S22R32] failure=duplicate-task-identity-or-resource\n");
        if (!reap_s22r32_task(&s_s22r32Tasks[1], platform) ||
            !reap_s22r32_task(&s_s22r32Tasks[0], platform)) {
            serial::puts("[S22R32] failure=duplicate-resource-cleanup\n");
            halt_forever();
        }
        return false;
    }

    amd64_multitask_scheduler::TaskHandle taskB{};
    taskB.identity = s_s22r32Tasks[1].task.identity;
    taskB.generation = s_s22r32Tasks[1].task.generation;
    taskB.slot = 1u;
    const amd64_multitask_scheduler::QueueResult initialAdmission =
        amd64_multitask_scheduler::enqueue_ready(
            &s_s22r32RunnableQueue, taskB, s_s22r32Tasks[1].task.state);
    if (initialAdmission != amd64_multitask_scheduler::QueueResult::Ok ||
        !transition_descriptor(s_s22r32Tasks[0].task,
                               amd64_protected_task::TaskState::Running)) {
        serial::puts("[S22R32] failure=initial-runnable-admission\n");
        if (initialAdmission == amd64_multitask_scheduler::QueueResult::Ok &&
            amd64_multitask_scheduler::remove(&s_s22r32RunnableQueue, taskB) !=
                amd64_multitask_scheduler::QueueResult::Ok) {
            serial::puts("[S22R32] failure=initial-queue-removal\n");
            halt_forever();
        }
        if (!reap_s22r32_task(&s_s22r32Tasks[1], platform) ||
            !reap_s22r32_task(&s_s22r32Tasks[0], platform)) {
            serial::puts("[S22R32] failure=initial-admission-cleanup\n");
            halt_forever();
        }
        return false;
    }

    uint8_t previousMasterMask = 0u;
    uint8_t previousSlaveMask = 0u;
    interrupts::get_pic_masks(&previousMasterMask, &previousSlaveMask);
    interrupts::set_pic_masks(0xFEu, 0xFFu);
    initialize_s22r30_scheduler_stack();
    const uint64_t pitTicksBegin = pit::ticks();
    s_s22r32Tasks[0].started = 1u;
    s_activeTask = &s_s22r32Tasks[0].task;
    s_s22r32CurrentSlot = 0u;
    s_s22r32MultitaskActive = true;
    s_s22r30PreemptionActive = true;
    arch::write_cr3(s_s22r32Tasks[0].context.cr3);
    if ((arch::read_cr3() & kCr3AddressMask) !=
        (s_s22r32Tasks[0].task.addressSpace.rootPhysicalAddress & kCr3AddressMask)) {
        s22r32_scheduler_fail("initial-task-cr3-activation", nullptr);
    }

    serial::puts("[S22R32] workload=A:xor-100m,B:sum-100m policy=round-robin ");
    serial::puts("queue=2 user-yield=0 cpu-state=integer-only cpu-owner=boot-cpu\n");
    gxos_amd64_enter_user(memory::kTaskUserCodeAddress,
                           s_s22r32Tasks[0].task.expectedUserRsp,
                           s_s22r32Tasks[0].task.expectedUserRflags);

    s_s22r30PreemptionActive = false;
    s_s22r32MultitaskActive = false;
    interrupts::set_pic_masks(previousMasterMask, previousSlaveMask);
    const bool safelyRetired = s_activeTask == nullptr &&
        s_s22r32RunnableQueue.count == 0u &&
        !s_s22r32SchedulerBusy &&
        arch::read_cr3() == s_s22r32Tasks[0].task.kernelCr3 &&
        s_s22r32Counters.completedTasks == 2u &&
        s_s22r32Tasks[0].task.state == amd64_protected_task::TaskState::Exited &&
        s_s22r32Tasks[1].task.state == amd64_protected_task::TaskState::Exited;
    if (!safelyRetired) {
        serial::puts("[S22R32] failure=return-with-live-or-queued-context; kernel halted\n");
        halt_forever();
    }
    const uint64_t pitTicksEnd = pit::ticks();
    const bool sequenceValid = s_s22r32Counters.sequenceCount >= 4u &&
        s_s22r32Counters.sequence[0] == 0u &&
        s_s22r32Counters.sequence[1] == 1u &&
        s_s22r32Counters.sequence[2] == 0u &&
        s_s22r32Counters.sequence[3] == 1u;
    const bool schedulingContractValid =
        s_s22r32Counters.taskSwitches >= 3u &&
        s_s22r32Counters.schedulerDecisions >= 3u &&
        s_s22r32Counters.irqEntries >= 4u &&
        s_s22r32Counters.invalidContexts == 0u && sequenceValid &&
        pitTicksEnd > pitTicksBegin && s22r30_scheduler_stack_intact() &&
        s22r31_irq_stack_intact();

    bool progressAndContextValid = true;
    for (uint8_t i = 0u; i < amd64_multitask_scheduler::kRunnableQueueCapacity; ++i) {
        const S22R32TaskSlot& slot = s_s22r32Tasks[i];
        const uint64_t* data = static_cast<const uint64_t*>(memory::task_frame_pointer(
            slot.task.dataFrame, memory::FrameKind::TaskPrivateData, slot.task.identity));
        const uint64_t expected = s22r32_expected_checksum(i);
        const bool taskValid = data &&
            data[0] == kS22R32WorkloadIterations && data[1] == expected &&
            data[2] == s22r32_done_marker(i) && slot.lastIterations == kS22R32WorkloadIterations &&
            slot.progressObservations != 0u && slot.savedInterrupts != 0u &&
            slot.resumedAfterPreemption != 0u && slot.context.valid == 1u &&
            slot.context.identity == slot.task.identity &&
            slot.context.generation == slot.task.generation &&
            (slot.context.cr3 & kCr3AddressMask) ==
                (slot.task.addressSpace.rootPhysicalAddress & kCr3AddressMask) &&
            slot.context.interrupt.rip == slot.task.expectedExitRip &&
            slot.context.interrupt.cs == amd64_protected_task::kUserCodeSelector &&
            slot.context.interrupt.ss == amd64_protected_task::kUserDataSelector &&
            slot.context.interrupt.rsp == slot.task.expectedUserRsp &&
            slot.task.state == amd64_protected_task::TaskState::Exited &&
            slot.task.terminalStatus == TerminalStatus::Exited;
        progressAndContextValid = progressAndContextValid && taskValid;
        serial::puts("[S22R32-RESULT] task=0x"); serial::put_hex32(slot.task.identity);
        serial::puts(" generation=0x"); serial::put_hex32(slot.task.generation);
        serial::puts(" CR3=0x");
        serial::put_hex64(slot.task.addressSpace.rootPhysicalAddress & kCr3AddressMask);
        serial::puts(" progress=0x"); serial::put_hex64(slot.lastIterations);
        serial::puts(" observations=0x"); serial::put_hex64(slot.progressObservations);
        serial::puts(" saved=0x"); serial::put_hex64(slot.savedInterrupts);
        serial::puts(" resumed=0x"); serial::put_hex64(slot.resumedAfterPreemption);
        serial::puts(" checksum=0x"); serial::put_hex64(data ? data[1] : 0u);
        serial::puts(" expected=0x"); serial::put_hex64(expected);
        serial::puts(" result="); serial::puts(taskValid ? "PASS" : "FAIL");
        serial::putc('\n');
    }
    print_s22r32_sequence();
    const uint64_t currentRsp = s22r31_current_rsp();
    const uint64_t lifecycleBase = reinterpret_cast<uintptr_t>(gxos_task_lifecycle_stack_bottom);
    const uint64_t lifecycleTop = reinterpret_cast<uintptr_t>(gxos_task_lifecycle_stack_top);
    if (currentRsp < lifecycleBase || currentRsp >= lifecycleTop) {
        serial::puts("[S22R32] failure=lifecycle-stack-ownership; kernel halted\n");
        halt_forever();
    }
    if (!reap_s22r32_task(&s_s22r32Tasks[1], platform) ||
        !reap_s22r32_task(&s_s22r32Tasks[0], platform)) {
        serial::puts("[S22R32] failure=off-stack-reaping; kernel halted\n");
        halt_forever();
    }
    memory::FrameAccounting finalAccounting{};
    memory::get_frame_accounting(&finalAccounting);
    if (!same_accounting(initialAccounting, finalAccounting)) {
        serial::puts("[S22R32] failure=frame-accounting-not-restored; kernel halted\n");
        halt_forever();
    }
    if (!progressAndContextValid || !schedulingContractValid) {
        serial::puts("[S22R32] status=PARTIAL safe-retirement=PASS cleanup=PASS ");
        serial::puts("scheduler-or-workload-contract=FAIL\n");
        return false;
    }
    serial::puts("[S22R32] status=PASS switches=0x");
    serial::put_hex64(s_s22r32Counters.taskSwitches);
    serial::puts(" same-task-resumes=0x"); serial::put_hex64(s_s22r32Counters.sameTaskResumes);
    serial::puts(" IRQ0=0x"); serial::put_hex64(s_s22r32Counters.irqEntries);
    serial::puts(" PIT-delta=0x"); serial::put_hex64(pitTicksEnd - pitTicksBegin);
    serial::puts(" sequence=A,B,A,B isolated-CR3=2 private-stacks=2 ");
    serial::puts("completed=2 reaped=2 frames=baseline invalid-contexts=0\n");
    return true;
}
#endif

#if defined(GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC)
static bool s22r33_one_task_accounting(const memory::FrameAccounting& baseline,
                                      const memory::FrameAccounting& remaining)
{
    return baseline.capacityFrames == remaining.capacityFrames &&
           baseline.reservedFrames == remaining.reservedFrames &&
           baseline.kernelOwnedFrames == remaining.kernelOwnedFrames &&
           baseline.sharedKernelFrames == remaining.sharedKernelFrames &&
           remaining.taskDataFrames == baseline.taskDataFrames + 1u &&
           remaining.taskCodeFrames == baseline.taskCodeFrames + 1u &&
           remaining.taskStackFrames == baseline.taskStackFrames + 1u &&
           remaining.pageTableFrames > baseline.pageTableFrames &&
           remaining.mappedTaskFrames == baseline.mappedTaskFrames + 3u &&
           remaining.freeFrames < baseline.freeFrames;
}

[[noreturn]] static void s22r33_resume_survivor()
{
    S22R32TaskSlot& survivor = s_s22r32Tasks[1u];
    amd64_multitask_scheduler::TaskHandle handle{};
    if (!s22r33_lifecycle_context_valid() || s_s22r32RunnableQueue.count != 1u ||
        s_s22r33SurvivorResumeIssued ||
        !s22r32_queue_valid() ||
        amd64_multitask_scheduler::dequeue(&s_s22r32RunnableQueue, &handle) !=
            amd64_multitask_scheduler::QueueResult::Ok ||
        !amd64_multitask_scheduler::handle_matches(
            handle, survivor.task.identity, survivor.task.generation, 1u) ||
        survivor.task.state != amd64_protected_task::TaskState::Ready ||
        survivor.task.terminalStatus != TerminalStatus::None ||
        !s22r32_task_resources_owned(survivor.task) ||
        !amd64_multitask_scheduler::valid_saved_context({
            &survivor.context, survivor.task.identity, survivor.task.generation,
            survivor.task.state, survivor.task.addressSpace.rootPhysicalAddress,
            memory::kTaskUserCodeAddress, memory::kOwnedFrameBytes,
            memory::kTaskUserStackAddress, memory::kOwnedFrameBytes}) ||
        !transition_descriptor(survivor.task, amd64_protected_task::TaskState::Running)) {
        s22r32_scheduler_fail("survivor-resume-context", nullptr);
    }
    ++survivor.resumedAfterPreemption;
    survivor.started = 1u;
    s_activeTask = &survivor.task;
    s_s22r32CurrentSlot = 1u;
    s_s22r32SchedulerBusy = false;
    s_s22r32MultitaskActive = true;
    s_s22r30PreemptionActive = true;
    s22r32_record_sequence(1u);
    serial::puts("[S22R33-SURVIVOR] resume task=0x");
    serial::put_hex32(survivor.task.identity);
    serial::puts(" generation=0x"); serial::put_hex32(survivor.task.generation);
    serial::puts(" CR3=0x");
    serial::put_hex64(survivor.context.cr3 & kCr3AddressMask);
    serial::puts(" saved-RAX=0x");
    serial::put_hex64(survivor.context.interrupt.rax);
    serial::puts(" saved-RIP=0x");
    serial::put_hex64(survivor.context.interrupt.rip);
    serial::puts(" previous-progress=0x");
    serial::put_hex64(s_s22r33SurvivorProgressAtRetirement);
    serial::puts(" context-owner=task-slot continuation=survivor\n");
    s_s22r33SurvivorResumeIssued = true;
    interrupts::set_pic_masks(0xFEu, 0xFFu);
    gxos_amd64_resume_s22r32_context(&survivor.context.interrupt,
                                     survivor.context.cr3);
}

[[noreturn]] static void s22r33_reap_faulted_task_and_resume_survivor(void*)
{
    S22R32TaskSlot& taskA = s_s22r32Tasks[0];
    S22R32TaskSlot& survivor = s_s22r32Tasks[1];
    const bool faultEvent = taskA.task.state == amd64_protected_task::TaskState::Faulted &&
                            s_s22r33FaultAccepted;
    const bool cancelEvent = taskA.task.state ==
            amd64_protected_task::TaskState::TerminationRequested &&
        s_s22r33CancelAccepted;
    const bool taskATerminalEventPending = faultEvent || cancelEvent;
    const bool lifecycleReturnValid =
        amd64_multitask_scheduler::valid_isolation_continuation_return(
            s_s22r33SurvivorResumeIssued, taskATerminalEventPending,
            taskA.task.state == amd64_protected_task::TaskState::Reaped,
            survivor.task.state == amd64_protected_task::TaskState::Exited,
            s_s22r32RunnableQueue.count == 0u,
            (arch::read_cr3() & kCr3AddressMask) ==
                (s_task.kernelCr3 & kCr3AddressMask));
    if (!lifecycleReturnValid)
        s22r32_scheduler_fail("s22r33-fault-cancellation-path-separation", nullptr);
    if (!taskATerminalEventPending || s_s22r33SurvivorResumeIssued ||
        !s22r33_lifecycle_context_valid() || s_s22r32MultitaskActive ||
        s_s22r30PreemptionActive || s_s22r32CurrentSlot != 0xFFu ||
        !s22r32_queue_valid() || s_s22r32RunnableQueue.count != 1u ||
        survivor.task.state != amd64_protected_task::TaskState::Ready ||
        survivor.lastIterations == 0u ||
        survivor.lastIterations >= kS22R32WorkloadIterations ||
        survivor.context.interrupt.rax != survivor.lastIterations ||
        survivor.savedInterrupts == 0u ||
        !s22r32_task_resources_owned(survivor.task) ||
        !amd64_multitask_scheduler::queue_contains(
            s_s22r32RunnableQueue, s22r32_handle_for(1u))) {
        s22r32_scheduler_fail("s22r33-lifecycle-survivor-precondition", nullptr);
    }
    if ((s_s22r33Scenario == S22R33Scenario::Fault) != faultEvent ||
        (s_s22r33Scenario == S22R33Scenario::Cancel) != cancelEvent) {
        s22r32_scheduler_fail("s22r33-fault-cancellation-path-separation", nullptr);
    }
    if (cancelEvent && (taskA.cancellationInterrupts != kS22R33CancellationIrqBudget ||
        taskA.cancellationProgressAtRequest == 0u ||
        taskA.resumedAfterPreemption == 0u || s_s22r33CancelExitDispatches != 0u ||
        taskA.context.valid != 0u)) {
        s22r32_scheduler_fail("s22r33-cancellation-proof", nullptr);
    }
    if (faultEvent && (taskA.task.savedFault.taskId != taskA.task.identity ||
        taskA.task.savedFault.frame.vector != 14u ||
        taskA.task.savedFault.frame.errorCode != kPageFaultError ||
        taskA.task.savedFault.cr2 != memory::kTaskUserStackGuardAddress ||
        (taskA.task.savedFault.taskCr3 & kCr3AddressMask) !=
            (taskA.task.addressSpace.rootPhysicalAddress & kCr3AddressMask))) {
        s22r32_scheduler_fail("s22r33-fault-record-proof", nullptr);
    }

    const memory::AddressSpacePlatform platform = memory::amd64_address_space_platform();
    const amd64_multitask_scheduler::SavedTaskContext survivorContext = survivor.context;
    const uint64_t survivorProgressBefore = survivor.lastIterations;
    if (!transition_descriptor(taskA.task, amd64_protected_task::TaskState::Quiesced))
        s22r32_scheduler_fail("s22r33-quiesced-transition", nullptr);
    serial::puts("[S22R33-REAP] request task=0x");
    serial::put_hex32(taskA.task.identity);
    serial::puts(" generation=0x"); serial::put_hex32(taskA.task.generation);
    serial::puts(" state=Quiesced queue-depth=0x");
    serial::put_hex8(s_s22r32RunnableQueue.count);
    serial::puts(" survivor=0x"); serial::put_hex32(survivor.task.identity);
    serial::puts(" saved-RAX=0x");
    serial::put_hex64(survivorContext.interrupt.rax);
    serial::puts(" progress=0x"); serial::put_hex64(survivorProgressBefore);
    serial::puts(" active-CR3=kernel lifecycle-stack=isolated off-stack=1\n");
    if (!reap_s22r32_task(&taskA, platform, true) ||
        !s22r32_same_saved_context(survivorContext, survivor.context) ||
        survivor.task.state != amd64_protected_task::TaskState::Ready ||
        !s22r32_task_resources_owned(survivor.task) || !s22r32_queue_valid()) {
        s22r32_scheduler_fail("s22r33-selective-reap-survivor-preservation", nullptr);
    }
    memory::FrameAccounting afterRetireA{};
    memory::get_frame_accounting(&afterRetireA);
    if (!s22r33_one_task_accounting(s_s22r33InitialAccounting, afterRetireA))
        s22r32_scheduler_fail("s22r33-one-task-frame-accounting", nullptr);
    serial::puts("[S22R33-REAP] selective=PASS survivor-context-unchanged=1 ");
    serial::puts("survivor-code-data-stack=owned=1 remaining-data=0x");
    serial::put_hex32(afterRetireA.taskDataFrames);
    serial::puts(" remaining-code=0x"); serial::put_hex32(afterRetireA.taskCodeFrames);
    serial::puts(" remaining-stack=0x"); serial::put_hex32(afterRetireA.taskStackFrames);
    serial::puts(" page-tables=0x"); serial::put_hex32(afterRetireA.pageTableFrames);
    serial::puts(" free-before=0x"); serial::put_hex32(s_s22r33InitialAccounting.freeFrames);
    serial::puts(" free-after=0x"); serial::put_hex32(afterRetireA.freeFrames);
    serial::putc('\n');
    s22r33_resume_survivor();
}

static bool run_s22r33_isolation_diagnostic(S22R33Scenario scenario,
                                            uint32_t identityBase)
{
    if (scenario != S22R33Scenario::Fault && scenario != S22R33Scenario::Cancel)
        return false;
    const memory::AddressSpacePlatform platform = memory::amd64_address_space_platform();
    memory::get_frame_accounting(&s_s22r33InitialAccounting);
    s_s22r33Scenario = scenario;
    s_s22r33FaultAccepted = false;
    s_s22r33CancelAccepted = false;
    s_s22r33SurvivorResumeIssued = false;
    s_s22r33SurvivorProgressAtRetirement = 0u;
    s_s22r33CancelExitDispatches = 0u;
    s_s22r32Tasks[0] = S22R32TaskSlot{};
    s_s22r32Tasks[1] = S22R32TaskSlot{};
    s_s22r32RunnableQueue = amd64_multitask_scheduler::RunnableQueue{};
    s_s22r32Counters = S22R32Counters{};
    s_s22r32CurrentSlot = 0xFFu;
    s_s22r32SchedulerBusy = false;
    s_s22r32MultitaskActive = false;
    s_s22r30PreemptionActive = false;
    s_activeTask = nullptr;
    reset_s22r30_counters();

    const DiagnosticKind taskAKind = scenario == S22R33Scenario::Fault ?
        DiagnosticKind::PageFault : DiagnosticKind::TimerTermination;
    if (!initialize_s22r32_task(&s_s22r32Tasks[0], identityBase, taskAKind, platform)) {
        serial::puts("[S22R33] failure=task-creation\n");
        return false;
    }
    if (!initialize_s22r32_task(&s_s22r32Tasks[1], identityBase + 1u,
                                 DiagnosticKind::TimerMultitaskB, platform)) {
        if (!reap_s22r32_task(&s_s22r32Tasks[0], platform)) {
            serial::puts("[S22R33] failure=cleanup-after-task-creation\n");
            halt_forever();
        }
        serial::puts("[S22R33] failure=task-creation\n");
        return false;
    }
    if (s_s22r32Tasks[0].task.identity == s_s22r32Tasks[1].task.identity ||
        s_s22r32Tasks[0].task.generation == s_s22r32Tasks[1].task.generation ||
        s_s22r32Tasks[0].task.addressSpace.rootPhysicalAddress ==
            s_s22r32Tasks[1].task.addressSpace.rootPhysicalAddress ||
        s_s22r32Tasks[0].task.dataFrame == s_s22r32Tasks[1].task.dataFrame) {
        serial::puts("[S22R33] failure=task-identity-or-ownership-collision\n");
        if (!reap_s22r32_task(&s_s22r32Tasks[1], platform) ||
            !reap_s22r32_task(&s_s22r32Tasks[0], platform)) halt_forever();
        return false;
    }

    const uint8_t initialSlot = scenario == S22R33Scenario::Fault ? 1u : 0u;
    const uint8_t queuedSlot = initialSlot == 0u ? 1u : 0u;
    amd64_multitask_scheduler::TaskHandle queuedHandle = s22r32_handle_for(queuedSlot);
    if (amd64_multitask_scheduler::enqueue_ready(
            &s_s22r32RunnableQueue, queuedHandle,
            s_s22r32Tasks[queuedSlot].task.state) !=
            amd64_multitask_scheduler::QueueResult::Ok ||
        !transition_descriptor(s_s22r32Tasks[initialSlot].task,
                               amd64_protected_task::TaskState::Running)) {
        if (amd64_multitask_scheduler::queue_contains(s_s22r32RunnableQueue, queuedHandle))
            (void)amd64_multitask_scheduler::remove(&s_s22r32RunnableQueue, queuedHandle);
        if (!reap_s22r32_task(&s_s22r32Tasks[1], platform) ||
            !reap_s22r32_task(&s_s22r32Tasks[0], platform)) halt_forever();
        serial::puts("[S22R33] failure=initial-queue-or-state\n");
        return false;
    }

    uint8_t previousMasterMask = 0u;
    uint8_t previousSlaveMask = 0u;
    interrupts::get_pic_masks(&previousMasterMask, &previousSlaveMask);
    interrupts::set_pic_masks(0xFFu, 0xFFu);
    initialize_s22r30_scheduler_stack();
    const uint64_t pitTicksBegin = pit::ticks();
    S22R32TaskSlot& initial = s_s22r32Tasks[initialSlot];
    initial.started = 1u;
    s_activeTask = &initial.task;
    s_s22r32CurrentSlot = initialSlot;
    s_s22r32MultitaskActive = true;
    s_s22r30PreemptionActive = true;
    arch::write_cr3(initial.context.cr3);
    if ((arch::read_cr3() & kCr3AddressMask) !=
        (initial.task.addressSpace.rootPhysicalAddress & kCr3AddressMask)) {
        s22r32_scheduler_fail("s22r33-initial-cr3", nullptr);
    }
    serial::puts(scenario == S22R33Scenario::Fault ?
        "[S22R33-FAULT] scenario=start A=page-fault B=bounded-sum initial=B\n" :
        "[S22R33-CANCEL] scenario=start A=noncooperative B=bounded-sum initial=A\n");
    serial::puts("[S22R33-TASKS] A=0x");
    serial::put_hex32(s_s22r32Tasks[0].task.identity);
    serial::puts(" A-generation=0x"); serial::put_hex32(s_s22r32Tasks[0].task.generation);
    serial::puts(" A-CR3=0x");
    serial::put_hex64(s_s22r32Tasks[0].task.addressSpace.rootPhysicalAddress & kCr3AddressMask);
    serial::puts(" B=0x"); serial::put_hex32(s_s22r32Tasks[1].task.identity);
    serial::puts(" B-generation=0x"); serial::put_hex32(s_s22r32Tasks[1].task.generation);
    serial::puts(" B-CR3=0x");
    serial::put_hex64(s_s22r32Tasks[1].task.addressSpace.rootPhysicalAddress & kCr3AddressMask);
    serial::puts(" separate-code-data-stack=1 cpu-state=integer-only vcpu-owner=boot-cpu\n");
    interrupts::set_pic_masks(0xFEu, 0xFFu);
    gxos_amd64_enter_user(memory::kTaskUserCodeAddress,
                           initial.task.expectedUserRsp, initial.task.expectedUserRflags);
    interrupts::set_pic_masks(0xFFu, 0xFFu);

    S22R32TaskSlot& taskA = s_s22r32Tasks[0];
    S22R32TaskSlot& survivor = s_s22r32Tasks[1];
    const uint64_t expectedKernelCr3 = taskA.task.kernelCr3 & kCr3AddressMask;
    const bool faultEvent = taskA.task.state == amd64_protected_task::TaskState::Faulted &&
                            s_s22r33FaultAccepted;
    const bool cancelEvent = taskA.task.state ==
            amd64_protected_task::TaskState::TerminationRequested &&
        s_s22r33CancelAccepted;
    const bool taskATerminalEventPending = faultEvent || cancelEvent;
    serial::puts("[S22R33-RETURN-PRECHECK] resume=");
    serial::put_hex8(s_s22r33SurvivorResumeIssued ? 1u : 0u);
    serial::puts(" pending=");
    serial::put_hex8(taskATerminalEventPending ? 1u : 0u);
    serial::puts(" A-state=");
    serial::put_hex8(static_cast<uint8_t>(taskA.task.state));
    serial::puts(" B-state=");
    serial::put_hex8(static_cast<uint8_t>(survivor.task.state));
    serial::puts(" queue=");
    serial::put_hex8(s_s22r32RunnableQueue.count);
    serial::puts(" CR3=0x");
    serial::put_hex64(arch::read_cr3() & kCr3AddressMask);
    serial::puts(" kernel-CR3=0x");
    serial::put_hex64(expectedKernelCr3);
    serial::puts(" completed=");
    serial::put_hex64(s_s22r32Counters.completedTasks);
    serial::puts(" return-valid=");
    serial::put_hex8(amd64_multitask_scheduler::valid_isolation_continuation_return(
        s_s22r33SurvivorResumeIssued, taskATerminalEventPending,
        taskA.task.state == amd64_protected_task::TaskState::Reaped,
        survivor.task.state == amd64_protected_task::TaskState::Exited,
        s_s22r32RunnableQueue.count == 0u,
        (arch::read_cr3() & kCr3AddressMask) == expectedKernelCr3) ? 1u : 0u);
    serial::putc('\n');
    if (taskATerminalEventPending && !s_s22r33SurvivorResumeIssued) {
        gxos_amd64_call_s22r33_cleanup_stack(
            &s22r33_reap_faulted_task_and_resume_survivor, nullptr);
        halt_forever();
    }
    const bool lifecycleReturnValid =
        amd64_multitask_scheduler::valid_isolation_continuation_return(
            s_s22r33SurvivorResumeIssued, taskATerminalEventPending,
            taskA.task.state == amd64_protected_task::TaskState::Reaped,
            survivor.task.state == amd64_protected_task::TaskState::Exited,
            s_s22r32RunnableQueue.count == 0u,
            (arch::read_cr3() & kCr3AddressMask) == expectedKernelCr3);
    if (!lifecycleReturnValid)
        s22r32_scheduler_fail("s22r33-fault-cancellation-path-separation", nullptr);
    if (taskATerminalEventPending) {
        if (!s22r33_lifecycle_context_valid() || s_s22r32MultitaskActive ||
            s_s22r30PreemptionActive || s_s22r32CurrentSlot != 0xFFu ||
            !s22r32_queue_valid() || s_s22r32RunnableQueue.count != 1u ||
            survivor.task.state != amd64_protected_task::TaskState::Ready ||
            survivor.lastIterations == 0u ||
            survivor.lastIterations >= kS22R32WorkloadIterations ||
            survivor.context.interrupt.rax != survivor.lastIterations ||
            survivor.savedInterrupts == 0u ||
            !s22r32_task_resources_owned(survivor.task) ||
            !amd64_multitask_scheduler::queue_contains(
                s_s22r32RunnableQueue, s22r32_handle_for(1u))) {
            s22r32_scheduler_fail("s22r33-lifecycle-survivor-precondition", nullptr);
        }
        if ((scenario == S22R33Scenario::Fault) != faultEvent ||
            (scenario == S22R33Scenario::Cancel) != cancelEvent) {
            s22r32_scheduler_fail("s22r33-fault-cancellation-path-separation", nullptr);
        }
        if (cancelEvent && (taskA.cancellationInterrupts != kS22R33CancellationIrqBudget ||
            taskA.cancellationProgressAtRequest == 0u ||
            taskA.resumedAfterPreemption == 0u || s_s22r33CancelExitDispatches != 0u ||
            taskA.context.valid != 0u)) {
            s22r32_scheduler_fail("s22r33-cancellation-proof", nullptr);
        }
        if (faultEvent && (taskA.task.savedFault.taskId != taskA.task.identity ||
            taskA.task.savedFault.frame.vector != 14u ||
            taskA.task.savedFault.frame.errorCode != kPageFaultError ||
            taskA.task.savedFault.cr2 != memory::kTaskUserStackGuardAddress ||
            (taskA.task.savedFault.taskCr3 & kCr3AddressMask) !=
                (taskA.task.addressSpace.rootPhysicalAddress & kCr3AddressMask))) {
            s22r32_scheduler_fail("s22r33-fault-record-proof", nullptr);
        }

        const amd64_multitask_scheduler::SavedTaskContext survivorContext = survivor.context;
        const uint64_t survivorProgressBefore = survivor.lastIterations;
        if (!transition_descriptor(taskA.task, amd64_protected_task::TaskState::Quiesced))
            s22r32_scheduler_fail("s22r33-quiesced-transition", nullptr);
        serial::puts("[S22R33-REAP] request task=0x");
        serial::put_hex32(taskA.task.identity);
        serial::puts(" generation=0x"); serial::put_hex32(taskA.task.generation);
        serial::puts(" state=Quiesced queue-depth=0x");
        serial::put_hex8(s_s22r32RunnableQueue.count);
        serial::puts(" survivor=0x"); serial::put_hex32(survivor.task.identity);
        serial::puts(" saved-RAX=0x");
        serial::put_hex64(survivorContext.interrupt.rax);
        serial::puts(" progress=0x"); serial::put_hex64(survivorProgressBefore);
        serial::puts(" active-CR3=kernel lifecycle-stack=active off-stack=1\n");
        if (!reap_s22r32_task(&taskA, platform, true) ||
            !s22r32_same_saved_context(survivorContext, survivor.context) ||
            survivor.task.state != amd64_protected_task::TaskState::Ready ||
            !s22r32_task_resources_owned(survivor.task) || !s22r32_queue_valid()) {
            s22r32_scheduler_fail("s22r33-selective-reap-survivor-preservation", nullptr);
        }
        memory::FrameAccounting afterRetireA{};
        memory::get_frame_accounting(&afterRetireA);
        if (!s22r33_one_task_accounting(s_s22r33InitialAccounting, afterRetireA))
            s22r32_scheduler_fail("s22r33-one-task-frame-accounting", nullptr);
        serial::puts("[S22R33-REAP] selective=PASS survivor-context-unchanged=1 ");
        serial::puts("survivor-code-data-stack=owned=1 remaining-data=0x");
        serial::put_hex32(afterRetireA.taskDataFrames);
        serial::puts(" remaining-code=0x"); serial::put_hex32(afterRetireA.taskCodeFrames);
        serial::puts(" remaining-stack=0x"); serial::put_hex32(afterRetireA.taskStackFrames);
        serial::puts(" page-tables=0x"); serial::put_hex32(afterRetireA.pageTableFrames);
        serial::puts(" free-before=0x"); serial::put_hex32(s_s22r33InitialAccounting.freeFrames);
        serial::puts(" free-after=0x"); serial::put_hex32(afterRetireA.freeFrames);
        serial::putc('\n');
        s22r33_resume_survivor();
    }

    serial::puts("[S22R33-RETURN] resume=");
    serial::put_hex8(s_s22r33SurvivorResumeIssued ? 1u : 0u);
    serial::puts(" A-state=");
    serial::put_hex8(static_cast<uint8_t>(taskA.task.state));
    serial::puts(" B-state=");
    serial::put_hex8(static_cast<uint8_t>(survivor.task.state));
    serial::puts(" B-terminal=");
    serial::put_hex8(static_cast<uint8_t>(survivor.task.terminalStatus));
    serial::puts(" completed=");
    serial::put_hex64(s_s22r32Counters.completedTasks);
    serial::puts(" queue=");
    serial::put_hex8(s_s22r32RunnableQueue.count);
    serial::puts(" multitask=");
    serial::put_hex8(s_s22r32MultitaskActive ? 1u : 0u);
    serial::puts(" preemption=");
    serial::put_hex8(s_s22r30PreemptionActive ? 1u : 0u);
    serial::puts(" current-slot=");
    serial::put_hex8(s_s22r32CurrentSlot);
    serial::puts(" CR3=0x");
    serial::put_hex64(arch::read_cr3() & kCr3AddressMask);
    serial::puts(" kernel-CR3=0x");
    serial::put_hex64(expectedKernelCr3);
    serial::putc('\n');
    if (!s_s22r33SurvivorResumeIssued ||
        taskA.task.state != amd64_protected_task::TaskState::Reaped ||
        survivor.task.state != amd64_protected_task::TaskState::Exited ||
        survivor.task.terminalStatus != TerminalStatus::Exited ||
        s_s22r32Counters.completedTasks != 1u ||
        s_s22r32RunnableQueue.count != 0u || s_s22r32MultitaskActive ||
        s_s22r30PreemptionActive || s_s22r32CurrentSlot != 0xFFu ||
        (arch::read_cr3() & kCr3AddressMask) != expectedKernelCr3) {
        s22r32_scheduler_fail("s22r33-fault-cancellation-path-separation", nullptr);
    }

    s_s22r30PreemptionActive = false;
    s_s22r32MultitaskActive = false;
    const uint64_t pitTicksEnd = pit::ticks();
    const uint64_t* survivorData = static_cast<const uint64_t*>(memory::task_frame_pointer(
        survivor.task.dataFrame, memory::FrameKind::TaskPrivateData, survivor.task.identity));
    const uint64_t expectedChecksum = s22r32_expected_checksum(1u);
    const bool completionValid = s22r33_lifecycle_context_valid() &&
        !s_s22r32MultitaskActive && !s_s22r30PreemptionActive &&
        s_s22r32RunnableQueue.count == 0u && s_s22r32Counters.completedTasks == 1u &&
        taskA.task.state == amd64_protected_task::TaskState::Reaped &&
        survivor.task.state == amd64_protected_task::TaskState::Exited &&
        survivor.task.terminalStatus == TerminalStatus::Exited &&
        survivor.lastIterations == kS22R32WorkloadIterations && survivorData &&
        survivorData[0] == kS22R32WorkloadIterations &&
        survivorData[1] == expectedChecksum && survivorData[2] == kS22R32DoneMarkerB &&
        survivor.context.valid == 1u &&
        survivor.context.identity == survivor.task.identity &&
        survivor.context.generation == survivor.task.generation &&
        (survivor.context.cr3 & kCr3AddressMask) ==
            (survivor.task.addressSpace.rootPhysicalAddress & kCr3AddressMask) &&
        survivor.context.interrupt.rip == survivor.task.expectedExitRip &&
        survivor.context.interrupt.rax == kS22R32WorkloadIterations &&
        survivor.context.interrupt.rbx == expectedChecksum &&
        survivor.resumedAfterPreemption != 0u &&
        s_s22r33SurvivorProgressAtRetirement != 0u &&
        survivor.lastIterations > s_s22r33SurvivorProgressAtRetirement &&
        s_s22r32Counters.taskSwitches != 0u &&
        s_s22r32Counters.invalidContexts == 0u && pitTicksEnd > pitTicksBegin;
    if (!completionValid) s22r32_scheduler_fail("s22r33-survivor-completion", nullptr);

    serial::puts("[S22R33-SURVIVOR] complete task=0x");
    serial::put_hex32(survivor.task.identity);
    serial::puts(" generation=0x"); serial::put_hex32(survivor.task.generation);
    serial::puts(" saved-progress=0x");
    serial::put_hex64(s_s22r33SurvivorProgressAtRetirement);
    serial::puts(" final-progress=0x"); serial::put_hex64(survivor.lastIterations);
    serial::puts(" resumed=0x"); serial::put_hex64(survivor.resumedAfterPreemption);
    serial::puts(" checksum=0x"); serial::put_hex64(survivorData[1]);
    serial::puts(" expected=0x"); serial::put_hex64(expectedChecksum);
    serial::puts(" context-continued=1 restarted=0 result=PASS\n");

    survivor.context.valid = 0u;
    if (!reap_s22r32_task(&survivor, platform, true))
        s22r32_scheduler_fail("s22r33-survivor-reap", nullptr);
    memory::FrameAccounting finalAccounting{};
    memory::get_frame_accounting(&finalAccounting);
    if (!same_accounting(s_s22r33InitialAccounting, finalAccounting))
        s22r32_scheduler_fail("s22r33-frame-accounting-baseline", nullptr);
    if (scenario == S22R33Scenario::Fault) {
        serial::puts("[S22R33] fault-isolation=PASS fault-class=#PF survivor-continued=1 ");
    } else {
        serial::puts("[S22R33] cancellation-isolation=PASS kernel-cancel=1 survivor-continued=1 ");
    }
    serial::puts("A-reaped=1 B-reaped=1 frames=baseline PIT-active=1\n");
    s_s22r33Scenario = S22R33Scenario::None;
    interrupts::set_pic_masks(previousMasterMask, previousSlaveMask);
    return true;
}
#endif

static void run_diagnostic_cycles(void*)
{
    s_cycleFailed = false;
    for (uint32_t cycle = 0u; cycle < kDiagnosticTaskCycles; ++cycle) {
        if (!run_one_cycle(cycle, kDiagnosticTaskIdBase,
                           DiagnosticKind::Normal)) {
            s_cycleFailed = true;
            break;
        }
    }
#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
    if (!s_cycleFailed &&
        !run_one_cycle(0u, 0x523000u, DiagnosticKind::TimerPreemption)) {
        s_cycleFailed = true;
    }
#endif
#if defined(GXOS_ENABLE_S22R31_CPL3_TERMINATION_DIAGNOSTIC)
    if (!s_cycleFailed) {
        serial::puts("[S22R31-GATE-A] mounts=PASS normal-cpl3-cycles=3 result-42=verified ");
        serial::puts("cr3-restoration=verified frame-accounting=baseline timer-preemption=verified status=PASS\n");
        if (!run_one_cycle(0u, 0x523100u, DiagnosticKind::TimerTermination)) {
            s_cycleFailed = true;
        }
    }
    if (!s_cycleFailed &&
        !run_one_cycle(0u, 0x523200u, DiagnosticKind::Normal)) {
        s_cycleFailed = true;
    }
    if (!s_cycleFailed && s_s22r31Termination.requestCommitted &&
        s_s22r31Termination.quiesced && s_s22r31Termination.reaped) {
        serial::puts("[S22R31] status=PASS cancellation=kernel-owned noncooperative=1");
        serial::puts(" request-count=1 reaped=1 fresh-task=0x523200 fresh-result=0x2A");
        serial::puts(" pre-cycles=3 post-task-cr3=restored frame-accounting=baseline\n");
    }
#endif
#if defined(GXOS_ENABLE_S22R32_MULTITASK_DIAGNOSTIC)
    if (!s_cycleFailed && !run_s22r32_multitask_diagnostic()) {
        s_cycleFailed = true;
    }
    if (!s_cycleFailed &&
        !run_one_cycle(0u, 0x523400u, DiagnosticKind::Normal)) {
        s_cycleFailed = true;
    }
    if (!s_cycleFailed) {
        serial::puts("[S22R32] post-task result-42=PASS kernel-cr3=restored\n");
    }
#endif
#if defined(GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC)
    if (!s_cycleFailed &&
        !run_s22r33_isolation_diagnostic(S22R33Scenario::Fault, 0x523500u)) {
        s_cycleFailed = true;
    }
    if (!s_cycleFailed && !run_one_cycle(0u, 0x523502u, DiagnosticKind::Normal)) {
        s_cycleFailed = true;
    }
    if (!s_cycleFailed)
        serial::puts("[S22R33-FAULT] post-task result-42=PASS frames=baseline\n");
    if (!s_cycleFailed &&
        !run_s22r33_isolation_diagnostic(S22R33Scenario::Cancel, 0x523510u)) {
        s_cycleFailed = true;
    }
    if (!s_cycleFailed && !run_one_cycle(0u, 0x523512u, DiagnosticKind::Normal)) {
        s_cycleFailed = true;
    }
    if (!s_cycleFailed) {
        serial::puts("[S22R33-CANCEL] post-task result-42=PASS frames=baseline\n");
        serial::puts("[S22R33] status=PASS fault=#PF cancellation=kernel-owned ");
        serial::puts("survivor-checksum=verified frames=baseline post-task=42\n");
    }
#endif
}

#if defined(GXOS_ENABLE_CPL3_FAULT_RECOVERY_DIAGNOSTIC)
static void run_fault_recovery_stage(void* context)
{
    static const DiagnosticKind faults[] = {
        DiagnosticKind::PageFault,
        DiagnosticKind::InvalidOpcode,
        DiagnosticKind::GeneralProtection,
        DiagnosticKind::PageFault
    };
    static_assert(sizeof(faults) / sizeof(faults[0]) ==
                      static_cast<uint8_t>(cpl3_fault_recovery_diagnostic::FaultStage::Complete),
                  "each stage must exercise one bounded fault");
    const uint32_t index = *static_cast<const uint8_t*>(context);
    const uint32_t cycle = 2u * index;
    s_cycleFailed = !run_one_cycle(cycle, 0x522900u, faults[index]) ||
                    !run_one_cycle(cycle + 1u, 0x522900u, DiagnosticKind::Normal);
}
#endif

} // namespace

void handle_s22r30_irq0(const amd64_timer_preemption::InterruptContext* context)
{
#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
#if defined(GXOS_ENABLE_S22R32_MULTITASK_DIAGNOSTIC)
    if (s_s22r32MultitaskActive) {
        s22r32_handle_irq0(context);
        return;
    }
#endif
    s22r30_handle_irq0(context);
#else
    (void)context;
#endif
}

bool s22r30_preemption_active()
{
#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
    return s_s22r30PreemptionActive;
#else
    return false;
#endif
}

extern "C" void gxos_amd64_user_exit_dispatch(
    const amd64_protected_task::UserExitFrame* frame)
{
#if defined(GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC)
    if (s_s22r32MultitaskActive && s_s22r33Scenario == S22R33Scenario::Cancel &&
        s_activeTask == &s_s22r32Tasks[0].task &&
        s_activeTask->diagnosticKind == DiagnosticKind::TimerTermination) {
        ++s_s22r33CancelExitDispatches;
        serial::puts("[S22R33-CANCEL] failure=noncooperative-task-reached-exit-gate\n");
        halt_forever();
    }
#endif
#if defined(GXOS_ENABLE_S22R31_CPL3_TERMINATION_DIAGNOSTIC)
    if (s_task.diagnosticKind == DiagnosticKind::TimerTermination) {
        if (s_s22r31ExitDispatchCount != ~static_cast<uint64_t>(0u))
            ++s_s22r31ExitDispatchCount;
        serial::puts("[S22R31-CANCEL] failure=diagnostic-reached-voluntary-exit-gate\n");
        halt_forever();
    }
#endif
    ProtectedTaskDescriptor* task = s_activeTask;
    if (!frame || !task || task != &s_task ||
        task->state != amd64_protected_task::TaskState::Running ||
        task->terminalStatus != TerminalStatus::None ||
        (arch::read_cr3() & kCr3AddressMask) !=
            (task->addressSpace.rootPhysicalAddress & kCr3AddressMask) ||
        !amd64_protected_task::valid_exit_request(
            *frame, task->expectedExitRip, task->expectedUserRsp,
            task->expectedUserRflags)) {
        serial::puts("[CPL3] exit trap rejected; kernel halted\n");
        halt_forever();
    }

    uint64_t* data = static_cast<uint64_t*>(memory::task_frame_pointer(
        task->dataFrame, memory::FrameKind::TaskPrivateData, task->identity));
    bool taskResultValid = data && data[0] == kExpectedUserDataValue;
#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
    if (taskResultValid && task->diagnosticKind == DiagnosticKind::TimerPreemption) {
        taskResultValid = data[1] == kS22R30WorkloadIterations &&
                          data[2] == xor_1_to_n(kS22R30WorkloadIterations);
    } else
#endif
    if (taskResultValid) {
        taskResultValid = data[1] == kExpectedUserCodeSelector;
    }
    if (!taskResultValid) {
        serial::puts("[CPL3] task result rejected; kernel halted\n");
        halt_forever();
    }

    task->observedExitRip = frame->rip;
    task->observedExitCs = frame->cs;
    task->savedExitFrame = *frame;
    task->userResult = data[0];
    task->terminalStatus = TerminalStatus::Exited;
    if (!transition_task(amd64_protected_task::TaskState::Exited)) {
        serial::puts("[CPL3] exit lifecycle transition rejected; kernel halted\n");
        halt_forever();
    }
    s_activeTask = nullptr;

    arch::write_cr3(task->kernelCr3);
    if (arch::read_cr3() != task->kernelCr3) {
        serial::puts("[CPL3] kernel CR3 restore failed; kernel halted\n");
        halt_forever();
    }
    serial::puts("[CPL3] trap origin=CPL3 vector=0x80 kernel-stack=verified CR3=restored\n");
}

static uint32_t reject_user_fault(const char* reason)
{
    serial::puts("[CPL3-FAULT] recovery-rejected check=");
    serial::puts(reason);
    serial::putc('\n');
    return 0u;
}

#if defined(GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC)
static uint32_t s22r33_record_multitask_fault(
    const amd64_exception::NormalizedFrame* frame,
    uint64_t cr2, uint64_t taskCr3)
{
    ProtectedTaskDescriptor* task = s_activeTask;
    if (s_s22r33Scenario != S22R33Scenario::Fault ||
        task != &s_s22r32Tasks[0].task || !frame ||
        task->diagnosticKind != DiagnosticKind::PageFault ||
        task->terminalStatus != TerminalStatus::None ||
        task->state != amd64_protected_task::TaskState::Running ||
        s_s22r32SchedulerBusy || !s_s22r32MultitaskActive ||
        !s22r32_queue_valid()) return reject_user_fault("multitask-owner-or-scheduler-state");

    S22R32TaskSlot& faulting = s_s22r32Tasks[0];
    S22R32TaskSlot& survivor = s_s22r32Tasks[1];
    const amd64_multitask_scheduler::TaskHandle faultHandle = s22r32_handle_for(0u);
    const amd64_multitask_scheduler::TaskHandle survivorHandle = s22r32_handle_for(1u);
    const bool survivorReady = survivor.task.state == amd64_protected_task::TaskState::Ready &&
        survivor.task.terminalStatus == TerminalStatus::None &&
        amd64_multitask_scheduler::queue_contains(s_s22r32RunnableQueue, survivorHandle) &&
        survivor.lastIterations != 0u &&
        survivor.lastIterations < kS22R32WorkloadIterations &&
        survivor.progressObservations != 0u && s22r32_task_resources_owned(survivor.task) &&
        amd64_multitask_scheduler::valid_saved_context({
            &survivor.context, survivor.task.identity, survivor.task.generation,
            survivor.task.state, survivor.task.addressSpace.rootPhysicalAddress,
            memory::kTaskUserCodeAddress, memory::kOwnedFrameBytes,
            memory::kTaskUserStackAddress, memory::kOwnedFrameBytes});
    if (amd64_multitask_scheduler::queue_contains(s_s22r32RunnableQueue, faultHandle) ||
        !survivorReady || !s22r32_task_resources_owned(*task)) {
        return reject_user_fault("multitask-runnable-survivor-or-frame-ownership");
    }

    amd64_exception::RecoveryContract contract{};
    contract.frame = frame;
    contract.taskId = task->identity;
    contract.activeTaskId = s_activeTask->identity;
    contract.addressSpaceTaskId = task->addressSpace.taskId;
    contract.taskState = task->state;
    contract.activeCr3 = taskCr3;
    contract.taskRootCr3 = task->addressSpace.rootPhysicalAddress;
    contract.kernelCr3 = task->kernelCr3;
    contract.expectedFaultVector = task->expectedFaultVector;
    contract.expectedFaultErrorCode = task->expectedFaultError;
    contract.expectedUserRflags = task->expectedUserRflags;
    contract.expectedFaultCr2 = task->expectedFaultCr2;
    contract.cr2 = cr2;
    contract.continuationRsp = gxos_protected_task_kernel_resume_rsp;
    contract.lifecycleStackBase = reinterpret_cast<uintptr_t>(gxos_task_lifecycle_stack_bottom);
    contract.lifecycleStackTop = reinterpret_cast<uintptr_t>(gxos_task_lifecycle_stack_top);
    contract.continuationRip = gxos_protected_task_kernel_resume_rip;
    contract.expectedContinuationRip = reinterpret_cast<uintptr_t>(gxos_amd64_user_kernel_resume);
    contract.continuationRflags = gxos_protected_task_kernel_resume_rflags;
    contract.kernelFsBase = gxos_protected_task_kernel_fs_base;
    contract.kernelGsBase = gxos_protected_task_kernel_gs_base;
    contract.userCodeBase = memory::kTaskUserCodeAddress;
    contract.userCodeBytes = memory::kOwnedFrameBytes;
    contract.userStackBase = memory::kTaskUserStackAddress;
    contract.userStackBytes = memory::kOwnedFrameBytes;
    if (const char* reason = amd64_exception::diagnostic_recovery_rejection(contract))
        return reject_user_fault(reason);

    memory::FrameInfo root{};
    if (!task->addressSpace.initialized ||
        memory::query_frame(task->addressSpace.rootPhysicalAddress, &root) !=
            memory::FrameStatus::Ok || root.kind != memory::FrameKind::PageTableStorage ||
        root.taskId != task->identity ||
        !amd64_exception::preserve_fault_record(
            &task->savedFault, task->identity, *frame, cr2, taskCr3)) {
        return reject_user_fault("multitask-fault-frame-or-root-owner");
    }
    if (!transition_descriptor(faulting.task, amd64_protected_task::TaskState::Faulted))
        return reject_user_fault("multitask-faulted-transition");
    task->terminalStatus = TerminalStatus::Faulted;
    faulting.context.valid = 0u;
    s_s22r33FaultAccepted = true;
    s_s22r33SurvivorProgressAtRetirement = survivor.lastIterations;
    s_activeTask = nullptr;
    s_s22r32CurrentSlot = 0xFFu;
    s_s22r32MultitaskActive = false;
    s_s22r30PreemptionActive = false;
    arch::write_cr3(task->kernelCr3);
    if (arch::read_cr3() != task->kernelCr3) {
        serial::puts("[S22R33-FAULT] failure=kernel-cr3-restoration\n");
        halt_forever();
    }
    serial::puts("[S22R33-FAULT] accepted task=0x"); serial::put_hex32(task->identity);
    serial::puts(" generation=0x"); serial::put_hex32(task->generation);
    serial::puts(" vector=0x"); serial::put_hex64(frame->vector);
    serial::puts(" error=0x"); serial::put_hex64(frame->errorCode);
    serial::puts(" RIP=0x"); serial::put_hex64(frame->rip);
    serial::puts(" CR2=0x"); serial::put_hex64(cr2);
    serial::puts(" CR3=0x"); serial::put_hex64(taskCr3 & kCr3AddressMask);
    serial::puts(" survivor=0x"); serial::put_hex32(survivor.task.identity);
    serial::puts(" survivor-generation=0x"); serial::put_hex32(survivor.task.generation);
    serial::puts(" survivor-CR3=0x");
    serial::put_hex64(survivor.context.cr3 & kCr3AddressMask);
    serial::puts(" survivor-progress=0x");
    serial::put_hex64(s_s22r33SurvivorProgressAtRetirement);
    serial::puts(" saved-context=valid queue-retains-survivor=1 continuation=kernel-driver\n");
    return task->identity;
}
#endif

extern "C" uint32_t gxos_amd64_record_user_fault(
    const amd64_exception::NormalizedFrame* frame,
    uint64_t cr2, uint64_t taskCr3)
{
#if defined(GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC)
    if (s_s22r32MultitaskActive)
        return s22r33_record_multitask_fault(frame, cr2, taskCr3);
#endif
    ProtectedTaskDescriptor* task = s_activeTask;
    const bool activeTaskValid = frame && task && task == &s_task &&
        task->state == amd64_protected_task::TaskState::Running &&
        task->terminalStatus == TerminalStatus::None;
    if (!activeTaskValid) {
#if defined(GXOS_ENABLE_CPL3_FAULT_RECOVERY_DIAGNOSTIC)
        serial::puts("[CPL3-FAULT-REJECT] phase=active-task frame=");
        serial::putc(frame ? '1' : '0');
        serial::puts(" active=");
        serial::putc(task ? '1' : '0');
        serial::puts(" matches=");
        serial::putc(task == &s_task ? '1' : '0');
        serial::puts(" state=0x");
        serial::put_hex8(task ? static_cast<uint8_t>(task->state) : 0xFFu);
        serial::puts(" terminal=0x");
        serial::put_hex8(task ? static_cast<uint8_t>(task->terminalStatus) : 0xFFu);
        serial::putc('\n');
#endif
        const char* reason = !frame ? "null-frame" :
            (!task || task != &s_task) ? "active-task-slot" :
            task->state != amd64_protected_task::TaskState::Running ? "task-state" :
            "terminal-state";
        return reject_user_fault(reason);
    }

    amd64_exception::RecoveryContract contract{};
    contract.frame = frame;
    contract.taskId = task->identity;
    contract.activeTaskId = s_activeTask->identity;
    contract.addressSpaceTaskId = task->addressSpace.taskId;
    contract.taskState = task->state;
    contract.activeCr3 = taskCr3;
    contract.taskRootCr3 = task->addressSpace.rootPhysicalAddress;
    contract.kernelCr3 = task->kernelCr3;
    contract.expectedFaultVector = task->expectedFaultVector;
    contract.expectedFaultErrorCode = task->expectedFaultError;
    contract.expectedUserRflags = task->expectedUserRflags;
    contract.expectedFaultCr2 = task->expectedFaultCr2;
    contract.cr2 = cr2;
    contract.continuationRsp = gxos_protected_task_kernel_resume_rsp;
    contract.lifecycleStackBase = reinterpret_cast<uintptr_t>(
        gxos_task_lifecycle_stack_bottom);
    contract.lifecycleStackTop = reinterpret_cast<uintptr_t>(
        gxos_task_lifecycle_stack_top);
    contract.continuationRip = gxos_protected_task_kernel_resume_rip;
    contract.expectedContinuationRip = reinterpret_cast<uintptr_t>(
        gxos_amd64_user_kernel_resume);
    contract.continuationRflags = gxos_protected_task_kernel_resume_rflags;
    contract.kernelFsBase = gxos_protected_task_kernel_fs_base;
    contract.kernelGsBase = gxos_protected_task_kernel_gs_base;
    contract.userCodeBase = memory::kTaskUserCodeAddress;
    contract.userCodeBytes = memory::kOwnedFrameBytes;
    contract.userStackBase = memory::kTaskUserStackAddress;
    contract.userStackBytes = memory::kOwnedFrameBytes;
    if (const char* reason = amd64_exception::diagnostic_recovery_rejection(contract))
        return reject_user_fault(reason);
    memory::FrameInfo root{};
    if (!task->addressSpace.initialized ||
        memory::query_frame(task->addressSpace.rootPhysicalAddress, &root) !=
            memory::FrameStatus::Ok ||
        root.kind != memory::FrameKind::PageTableStorage || root.taskId != task->identity)
        return reject_user_fault("page-table-root-owner");
    if (!amd64_exception::preserve_fault_record(
            &task->savedFault, task->identity, *frame, cr2, taskCr3)) {
        return reject_user_fault("preserve-fault-record");
    }

    task->terminalStatus = TerminalStatus::Faulted;
    if (!transition_task(amd64_protected_task::TaskState::Faulted))
        return reject_user_fault("faulted-transition");
    s_activeTask = nullptr;
    arch::write_cr3(task->kernelCr3);
    if (arch::read_cr3() != task->kernelCr3) {
        serial::puts("[CPL3-FAULT] kernel CR3 restoration failed; kernel halted\n");
        halt_forever();
    }
    return task->identity;
}

extern "C" uint32_t gxos_amd64_protected_task_context_active()
{
    return s_activeTask != nullptr ? 1u : 0u;
}

bool run_cpl3_diagnostic()
{
#if defined(GXOS_ENABLE_CPL3_DIAGNOSTIC)
    if (!memory::frame_owner_initialized()) {
        serial::puts("[CPL3] status=frame-owner-unavailable skipped=1\n");
        return false;
    }
    if (!interrupts::user_selectors_valid()) {
        serial::puts("[CPL3] status=user-selectors-invalid skipped=1\n");
        return false;
    }
    gxos_amd64_call_on_lifecycle_stack(&run_diagnostic_cycles, nullptr);
    if (s_cycleFailed) {
        serial::puts("[CPL3] status=failed cycles=bounded\n");
        return false;
    }
#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
    serial::puts("[CPL3] status=passed cycles=3 nonfaulting=1 preemption=verified\n");
#else
    serial::puts("[CPL3] status=passed cycles=3 nonfaulting=1 preemption=0\n");
#endif
    return true;
#else
    serial::puts("[CPL3] status=disabled\n");
    return false;
#endif
}

bool run_cpl3_fault_recovery_diagnostic(cpl3_fault_recovery_diagnostic::FaultStage stage)
{
#if defined(GXOS_ENABLE_CPL3_DIAGNOSTIC) && \
    defined(GXOS_ENABLE_CPL3_FAULT_RECOVERY_DIAGNOSTIC)
    uint8_t index = static_cast<uint8_t>(stage);
    if (index >= static_cast<uint8_t>(cpl3_fault_recovery_diagnostic::FaultStage::Complete) ||
        !memory::frame_owner_initialized() ||
        !interrupts::user_selectors_valid()) {
        serial::puts("[CPL3-FAULT] status=prerequisite-unavailable skipped=1\n");
        return false;
    }
    gxos_amd64_call_on_lifecycle_stack(&run_fault_recovery_stage, &index);
    if (s_cycleFailed) {
        serial::puts("[CPL3-FAULT] status=failed sequence=bounded\n");
        return false;
    }
    serial::puts("[CPL3-FAULT] status=passed normal-after-fault=1 preemption=0\n");
    return true;
#else
    (void)stage;
    return false;
#endif
}

#else

bool run_cpl3_diagnostic()
{
    return false;
}

bool run_cpl3_fault_recovery_diagnostic(cpl3_fault_recovery_diagnostic::FaultStage)
{
    return false;
}

void handle_s22r30_irq0(const amd64_timer_preemption::InterruptContext*)
{
}

bool s22r30_preemption_active()
{
    return false;
}

#endif

} // namespace protected_task
} // namespace kernel
