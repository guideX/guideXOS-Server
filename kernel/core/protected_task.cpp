#include "include/kernel/protected_task.h"
#if defined(GXOS_S22R40_MANIFEST_VIEWER)
#include "include/kernel/native_elf_baremetal.h"
#include "include/kernel/protected_launch_policy.h"
#endif
#if defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
#include "include/kernel/protected_elf_loader.h"
#include "include/kernel/protected_elf_execution_contract.h"
extern "C" uint32_t gxos_s22r38_active = 0u;
#if defined(GXOS_ENABLE_S22R42_PROTECTED_WINDOWS)
extern "C" { uint64_t gxos_s22r42_resume_frame = 0u; }
#endif
#endif
#include "include/kernel/amd64_exception_contract.h"
#include "include/kernel/amd64_protected_task_contract.h"
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
#include "include/kernel/amd64_extended_state_contract.h"
#endif
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
#include "include/kernel/amd64_protected_resource_syscall_contract.h"
#include "include/kernel/protected_resource_service.h"
#endif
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
#include "include/kernel/protected_window_service.h"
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
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
extern uint8_t gxos_s22r36_resource_payload_begin[];
extern uint8_t gxos_s22r36_resource_payload_end[];
extern uint8_t gxos_s22r36_resource_payload_spin[];
extern uint8_t gxos_s22r36_resource_payload_workload_begin[];
extern uint8_t gxos_s22r36_resource_payload_workload_end[];
#endif
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
uint32_t gxos_s22r34_state_format = 0u;
uint64_t gxos_s22r34_state_mask = 0u;
uint32_t gxos_s22r34_state_initialized = 0u;
alignas(64) uint8_t gxos_s22r34_kernel_state_buffer[1024u] = {};
uint64_t gxos_s22r34_user_fs_base = 0u;
uint64_t gxos_s22r34_user_gs_base = 0u;
void gxos_amd64_s22r34_save_state(void* area);
void gxos_amd64_s22r34_restore_state(void* area);
void gxos_amd64_s22r34_initialize_fxsave_state(void* area);
void gxos_amd64_s22r34_restore_kernel_state();
#endif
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
bool set_kernel_fallback_entry_stack();
bool current_user_entry_stack(uint64_t* stackBase, uint64_t* stackBytes,
                              uint64_t* rsp0, uint32_t* identity,
                              uint32_t* generation);
bool user_selectors_valid();
bool user_exit_gate_valid();
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
bool set_user_entry_stack_for_task(uint64_t stackBase, uint64_t stackBytes,
                                   uint32_t identity, uint32_t generation);
bool user_entry_probe_gate_valid();
#endif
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
    TimerMultitaskB,
#if defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
    AuthenticatedElf,
#endif
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
    ProtectedResourceA,
    ProtectedResourceB,
    ProtectedResourceFault,
    ProtectedResourceCancel,
    ProtectedResourceSurvivor,
#endif
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    TimerExtendedStateA,
    TimerExtendedStateB
#endif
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
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
static const uint64_t kS22R36DoneMarkerA = 0xA236000000000001ull;
static const uint64_t kS22R36DoneMarkerB = 0xB236000000000002ull;
static const uint64_t kS22R36FailureMarker = 0xE236000000000001ull;
static const uint64_t kS22R36ExpectedManifestBytes = 956u;
static const uint32_t kS22R36ExpectedChunks = 4u;
static uint64_t s_s22r36SyscallCount = 0u;
static uint64_t s_s22r36OpenCount = 0u;
static uint64_t s_s22r36ReadCount = 0u;
static uint64_t s_s22r36CloseCount = 0u;
static uint64_t s_s22r36CrossOwnerRejectCount = 0u;
static uint64_t s_s22r36LifecycleExpectedHandle = 0u;
static bool s_s22r36ResourceLifecycleActive = false;
#if defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
enum class ElfScenario : uint8_t { Normal, Fault, Cancel };
static ElfScenario s_elfScenario = ElfScenario::Normal;
#if defined(GXOS_S22R40_MANIFEST_VIEWER)
static uint32_t s_pilotCrossRejectCount = 0u;
#endif
static bool s_elfFaultArmed = false;
static bool s_elfHandoff = false;
#endif
#endif
static const uint8_t kS22R32SequenceCapacity = 64u;

struct S22R32TaskSlot {
    ProtectedTaskDescriptor task;
    amd64_multitask_scheduler::SavedTaskContext context;
    memory::FrameAccounting baselineBefore;
    uint64_t workloadLoopStartRip;
    uint64_t workloadLoopEndRip;
    uint64_t lastIterations;
    uint64_t progressObservations;
    uint64_t savedInterrupts;
    uint64_t resumedAfterPreemption;
    uint64_t cancellationInterrupts;
    uint64_t cancellationProgressAtRequest;
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    amd64_extended_state::TaskStorage processorState;
    amd64_extended_state::KernelEntryStack kernelEntryStack;
    amd64_extended_state::UserBaseState userBases;
    uint64_t stateSaveCount;
    uint64_t stateRestoreCount;
    uint64_t kernelEntryCount;
    bool processorStateSaved;
#endif
    uint8_t started;
    bool cancellationCommitted;
#if defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
    bool elfExitPending;
    bool elfResultValid;
    uint32_t elfExitTicks;
#if defined(GXOS_S22R40_MANIFEST_VIEWER)
    uint64_t pilotHandle;
    protected_launch::Process process;
    bool grantDenialChecked;
#if defined(GXOS_ENABLE_S22R43R2_SECURITY_DIAGNOSTIC)
    bool diagnosticGrantWithdrawn;
    uint32_t diagnosticStep;
    uint64_t diagnosticPeer;
#endif
#endif
#endif
};

#if defined(GXOS_ENABLE_S22R42_PROTECTED_WINDOWS)
static bool s_s22r42Slice = false;
static bool s_s22r42Live[2]{};
static bool s_s22r42Started[2]{};
static uint32_t s_s22r42NextIdentity = 0x524200u;


#endif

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
#if defined(GXOS_ENABLE_S22R43R2_SECURITY_DIAGNOSTIC) || defined(GXOS_S22R45_VIEWER_QUALIFICATION) || (defined(GXOS_S22R47_CALCULATOR_QUALIFICATION) || defined(GXOS_S22R49_PAINT_QUALIFICATION))
extern "C" void gxos_s22r43r2_heap_accounting(uint64_t*,uint64_t*,uint64_t*);
struct WindowAccounting {
    uint64_t heapBlocks, heapBytes, invalidFrees;
    memory::FrameAccounting frames;
    protected_window_service::Accounting windows;
    uint32_t processes, tasks, handles, mappings, stacks, stateBytes;
};
static WindowAccounting s_windowBaseline{};
static bool s_windowBaselineValid=false;
static WindowAccounting window_accounting() {
    WindowAccounting a{};
    gxos_s22r43r2_heap_accounting(&a.heapBlocks,&a.heapBytes,&a.invalidFrees);
    memory::get_frame_accounting(&a.frames);
    a.windows=protected_window_service::accounting();
    a.handles=protected_resource_service::open_handle_count();
    for (unsigned i=0;i<2;++i) {
        const auto& slot=s_s22r32Tasks[i];
        if (s_s22r42Live[i]) ++a.processes;
        if (slot.task.addressSpace.initialized) {
            ++a.tasks; a.mappings+=slot.task.addressSpace.mappingCount;
        }
        if (slot.kernelEntryStack.ownerIdentity) ++a.stacks;
        if (slot.processorState.initialized) a.stateBytes+=slot.processorState.allocatedBytes;
    }
    return a;
}
static void log_window_accounting(const char* label,const WindowAccounting& a) {
    serial::puts("[S22R43R2-ACCOUNT] "); serial::puts(label);
    serial::puts(" processes="); serial::put_hex32(a.processes);
    serial::puts(" tasks="); serial::put_hex32(a.tasks);
    serial::puts(" windows="); serial::put_hex32(a.windows.windows);
    serial::puts(" surfaces="); serial::put_hex32(a.windows.surfaces);
    serial::puts(" queues="); serial::put_hex32(a.windows.queues);
    serial::puts(" events="); serial::put_hex32(a.windows.events);
    serial::puts(" surfaceBytes="); serial::put_hex64(a.windows.surfaceBytes);
    serial::puts(" handles="); serial::put_hex32(a.handles);
    serial::puts(" mappings="); serial::put_hex32(a.mappings);
    serial::puts(" stacks="); serial::put_hex32(a.stacks);
    serial::puts(" stateBytes="); serial::put_hex32(a.stateBytes);
    serial::puts(" heapBlocks="); serial::put_hex64(a.heapBlocks);
    serial::puts(" heapBytes="); serial::put_hex64(a.heapBytes);
    serial::puts(" invalidFrees="); serial::put_hex64(a.invalidFrees);
    serial::puts(" freeFrames="); serial::put_hex32(a.frames.freeFrames);
    serial::puts(" data="); serial::put_hex32(a.frames.taskDataFrames);
    serial::puts(" code="); serial::put_hex32(a.frames.taskCodeFrames);
    serial::puts(" stackFrames="); serial::put_hex32(a.frames.taskStackFrames);
    serial::puts(" tables="); serial::put_hex32(a.frames.pageTableFrames);
    serial::puts(" mappedFrames="); serial::put_hex32(a.frames.mappedTaskFrames);
    serial::putc('\n');
}
static bool same_window_accounting(const WindowAccounting& a,const WindowAccounting& b) {
    return a.heapBlocks==b.heapBlocks && a.heapBytes==b.heapBytes &&
        a.invalidFrees==b.invalidFrees && a.processes==b.processes &&
        a.tasks==b.tasks && a.handles==b.handles &&
        a.mappings==b.mappings && a.stacks==b.stacks && a.stateBytes==b.stateBytes &&
        a.windows.windows==b.windows.windows && a.windows.surfaces==b.windows.surfaces &&
        a.windows.queues==b.windows.queues && a.windows.events==b.windows.events &&
        a.windows.surfaceBytes==b.windows.surfaceBytes &&
        a.frames.freeFrames==b.frames.freeFrames && a.frames.taskDataFrames==b.frames.taskDataFrames &&
        a.frames.taskCodeFrames==b.frames.taskCodeFrames &&
        a.frames.taskStackFrames==b.frames.taskStackFrames &&
        a.frames.pageTableFrames==b.frames.pageTableFrames &&
        a.frames.mappedTaskFrames==b.frames.mappedTaskFrames;
}
#endif
static amd64_multitask_scheduler::RunnableQueue s_s22r32RunnableQueue{};
static S22R32Counters s_s22r32Counters{};
static volatile bool s_s22r32MultitaskActive = false;
static volatile bool s_s22r32SchedulerBusy = false;
static uint8_t s_s22r32CurrentSlot = 0xFFu;

#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
static const uint32_t kS22R34StateBufferCapacity = 1024u;
static const uint32_t kS22R34EntryStackBytes = 16u * 1024u;
static const uint32_t kS22R34EntryStackCanaryBytes = 64u;
static const uint64_t kS22R34EntryStackCanary = 0x5332325233345354ull;
static const uint32_t kMsrFsBase = 0xC0000100u;
static const uint32_t kMsrGsBase = 0xC0000101u;
alignas(64) static uint8_t s_s22r34InitialState[kS22R34StateBufferCapacity]{};
alignas(64) static uint8_t s_s22r34TaskState[2][kS22R34StateBufferCapacity]{};
#if defined(GXOS_ENABLE_S22R34_RESUME_TRACE_DIAGNOSTIC)
alignas(64) static uint8_t s_s22r34ResumeProbe[kS22R34StateBufferCapacity]{};
#endif
alignas(16) static uint8_t s_s22r34EntryStacks[2][kS22R34EntryStackBytes]{};
static amd64_extended_state::StatePlan s_s22r34StatePlan{};
static amd64_extended_state::CpuFeatures s_s22r34CpuFeatures{};
static uint32_t s_s22r34MxcsrReportedMask = 0u;
static uint32_t s_s22r34MxcsrMask = amd64_extended_state::kDefaultMxcsrMask;
static uint32_t s_s22r34TaskMxcsrA = amd64_extended_state::kDefaultMxcsr;
static uint32_t s_s22r34TaskMxcsrB = 0x00003F80u;
static bool s_s22r34StateInitialized = false;
static bool s_s22r34CpuSupported = false;
static volatile bool s_s22r34ExtendedActive = false;
static uint64_t s_s22r34KernelFsBase = 0u;
static uint64_t s_s22r34KernelGsBase = 0u;
static uint64_t s_s22r34KernelEntryCount = 0u;
static uint64_t s_s22r34StateLeakCount = 0u;
static bool s22r34_restore_user_bases(const S22R32TaskSlot& slot);
static bool s22r34_select_user_bases_for_entry(const S22R32TaskSlot& slot);
#endif
[[noreturn]] static void s22r32_scheduler_fail(
    const char* reason, const amd64_timer_preemption::InterruptContext* context);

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
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
    if (!protected_window_service::close_task(s_task.identity, s_task.generation)) return false;
    if (!protected_resource_service::close_task(s_task.identity, s_task.generation)) {
        serial::puts("[S22R36-RESOURCE] lifecycle cleanup failed\n");
        return false;
    }
#endif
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

#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
static uint32_t s22r34_emit_user_processor_state(uint8_t* code, uint32_t cursor)
{
    code[cursor++] = 0x48u; code[cursor++] = 0xBAu; // movabs rdx,user data
    write_u64(code + cursor, memory::kTaskUserDataAddress); cursor += 8u;
    code[cursor++] = 0xDDu; code[cursor++] = 0x42u; code[cursor++] = 0x18u; // fld [rdx+24]
    code[cursor++] = 0xD9u; code[cursor++] = 0x6Au; code[cursor++] = 0x28u; // fldcw [rdx+40]
    code[cursor++] = 0xF3u; code[cursor++] = 0x0Fu; code[cursor++] = 0x6Fu;
    code[cursor++] = 0x42u; code[cursor++] = 0x40u; // movdqu xmm0,[rdx+64]
    code[cursor++] = 0x0Fu; code[cursor++] = 0xAEu; code[cursor++] = 0x52u;
    code[cursor++] = 0x60u; // ldmxcsr [rdx+96]
    if (s_s22r34StatePlan.avxEnabled) {
        code[cursor++] = 0x48u; code[cursor++] = 0x8Du; code[cursor++] = 0x72u;
        code[cursor++] = 0x70u; // lea rsi,[rdx+112]
        code[cursor++] = 0xC5u; code[cursor++] = 0xFEu; code[cursor++] = 0x6Fu;
        code[cursor++] = 0x0Eu; // vmovdqu ymm1,[rsi]
    }
    code[cursor++] = 0xCDu; code[cursor++] = 0x81u; // actual TSS.RSP0 entry probe
    return cursor;
}
#endif

#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
static uint64_t s22r36_emit_resource_lifecycle_payload(
    uint8_t* code, DiagnosticKind kind,
    uint64_t* workloadLoopStartRip, uint64_t* workloadLoopEndRip)
{
    if (!code || (kind != DiagnosticKind::ProtectedResourceFault &&
                  kind != DiagnosticKind::ProtectedResourceCancel)) return 0u;
    uint32_t cursor = 0u;
    code[cursor++] = 0x49u; code[cursor++] = 0xBEu; // movabs r14,user data
    write_u64(code + cursor, memory::kTaskUserDataAddress); cursor += 8u;
    code[cursor++] = 0xB8u; // mov eax,RESOURCE_OPEN
    code[cursor++] = 0x01u; code[cursor++] = 0x10u;
    code[cursor++] = 0u; code[cursor++] = 0u;
    code[cursor++] = 0xBFu; code[cursor++] = 1u; // version=1
    code[cursor++] = 0u; code[cursor++] = 0u; code[cursor++] = 0u;
    code[cursor++] = 0xBEu; code[cursor++] = 1u; // resource=1
    code[cursor++] = 0u; code[cursor++] = 0u; code[cursor++] = 0u;
    code[cursor++] = 0x31u; code[cursor++] = 0xD2u; // xor edx,edx
    code[cursor++] = 0x31u; code[cursor++] = 0xC9u; // xor ecx,ecx
    code[cursor++] = 0xCDu; code[cursor++] = 0x80u; // int 0x80
    code[cursor++] = 0x49u; code[cursor++] = 0x89u; code[cursor++] = 0x46u;
    code[cursor++] = 0x08u; // mov [r14+8],rax

    // Exercise one successful VFS read before either a genuine fault or the
    // non-cooperative cancellation loop. A failed read takes #UD and cannot
    // be mistaken for the expected guard-page fault.
    code[cursor++] = 0x48u; code[cursor++] = 0x89u; code[cursor++] = 0xC3u;
    code[cursor++] = 0xB8u; code[cursor++] = 0x02u; code[cursor++] = 0x10u;
    code[cursor++] = 0u; code[cursor++] = 0u; // mov eax,RESOURCE_READ
    code[cursor++] = 0xBFu; code[cursor++] = 1u;
    code[cursor++] = 0u; code[cursor++] = 0u; code[cursor++] = 0u;
    code[cursor++] = 0x48u; code[cursor++] = 0x89u; code[cursor++] = 0xDEu;
    code[cursor++] = 0x48u; code[cursor++] = 0xBAu;
    write_u64(code + cursor, memory::kTaskUserDataAddress + 0x100u); cursor += 8u;
    code[cursor++] = 0xB9u; code[cursor++] = 32u;
    code[cursor++] = 0u; code[cursor++] = 0u; code[cursor++] = 0u;
    code[cursor++] = 0xCDu; code[cursor++] = 0x80u;
    code[cursor++] = 0x49u; code[cursor++] = 0x89u; code[cursor++] = 0x46u;
    code[cursor++] = 0x10u; // mov [r14+16],rax
    code[cursor++] = 0x48u; code[cursor++] = 0x83u; code[cursor++] = 0xF8u;
    code[cursor++] = 32u; // cmp rax,32
    code[cursor++] = 0x75u; code[cursor++] = 0x02u; // jne fail-to-match
    code[cursor++] = 0xEBu; code[cursor++] = 0x02u; // jmp match
    code[cursor++] = 0x0Fu; code[cursor++] = 0x0Bu; // unexpected result: #UD

    if (kind == DiagnosticKind::ProtectedResourceFault) {
        // Wait for the kernel to observe the survivor's workload before
        // provoking the fault. A timer may interrupt the survivor during
        // its initial syscalls, before it reaches the workload.
        static const uint8_t waitForSurvivor[] = {
            0xB9u, 0x00u, 0xE1u, 0xF5u, 0x05u, // mov ecx,100000000
            0x49u, 0x83u, 0x7Eu, 0x20u, 0x00u, // cmp qword [r14+32],0
            0x75u, 0x06u, 0xFFu, 0xC9u, 0x75u, 0xF5u,
            0x0Fu, 0x0Bu // timeout: unexpected #UD
        };
        for (uint32_t i = 0; i < sizeof(waitForSurvivor); ++i)
            code[cursor++] = waitForSurvivor[i];
        // Match the diagnostic's expected user flags before the deliberate
        // page fault. The preceding comparison changed arithmetic flags.
        code[cursor++] = 0x68u; code[cursor++] = 0x02u;
        code[cursor++] = 0x02u; code[cursor++] = 0u;
        code[cursor++] = 0u; code[cursor++] = 0x9Du; // push 0x202; popfq
        code[cursor++] = 0x48u; code[cursor++] = 0xBBu; // movabs rbx,guard
        write_u64(code + cursor, memory::kTaskUserStackGuardAddress); cursor += 8u;
        code[cursor++] = 0x48u; code[cursor++] = 0x8Bu; code[cursor++] = 0x03u;
        code[cursor++] = 0x0Fu; code[cursor++] = 0x0Bu; // expected #PF; no return
        return 0u;
    }

    code[cursor++] = 0x31u; code[cursor++] = 0xC0u; // xor eax,eax
    const uint32_t loopOffset = cursor;
    if (workloadLoopStartRip)
        *workloadLoopStartRip = memory::kTaskUserCodeAddress + loopOffset;
    code[cursor++] = 0x48u; code[cursor++] = 0xFFu; code[cursor++] = 0xC0u;
    code[cursor++] = 0x49u; code[cursor++] = 0x89u; code[cursor++] = 0x06u;
    code[cursor++] = 0xEBu;
    const int32_t loopDisplacement = static_cast<int32_t>(loopOffset) -
        static_cast<int32_t>(cursor + 1u);
    code[cursor++] = static_cast<uint8_t>(loopDisplacement);
    if (workloadLoopEndRip)
        *workloadLoopEndRip = memory::kTaskUserCodeAddress + cursor;
    return 0u;
}
#endif

static uint64_t fill_diagnostic_payload(uint8_t* code, DiagnosticKind kind,
                                        uint64_t* workloadLoopStartRip = nullptr,
                                        uint64_t* workloadLoopEndRip = nullptr)
{
    if (workloadLoopStartRip) *workloadLoopStartRip = 0u;
    if (workloadLoopEndRip) *workloadLoopEndRip = 0u;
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
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
    if (kind == DiagnosticKind::ProtectedResourceFault ||
        kind == DiagnosticKind::ProtectedResourceCancel) {
        return s22r36_emit_resource_lifecycle_payload(
            code, kind, workloadLoopStartRip, workloadLoopEndRip);
    }
    if (kind == DiagnosticKind::ProtectedResourceA ||
        kind == DiagnosticKind::ProtectedResourceB) {
        const uintptr_t payloadBegin = reinterpret_cast<uintptr_t>(
            gxos_s22r36_resource_payload_begin);
        const uintptr_t payloadEnd = reinterpret_cast<uintptr_t>(
            gxos_s22r36_resource_payload_end);
        const uintptr_t payloadSpin = reinterpret_cast<uintptr_t>(
            gxos_s22r36_resource_payload_spin);
        const uintptr_t workloadBegin = reinterpret_cast<uintptr_t>(
            gxos_s22r36_resource_payload_workload_begin);
        const uintptr_t workloadEnd = reinterpret_cast<uintptr_t>(
            gxos_s22r36_resource_payload_workload_end);
        if (!code || payloadEnd <= payloadBegin || payloadEnd - payloadBegin >
                memory::kOwnedFrameBytes || payloadSpin < payloadBegin ||
            workloadBegin < payloadBegin || workloadEnd <= workloadBegin ||
            workloadEnd > payloadEnd) return 0u;
        for (uintptr_t offset = 0u; offset < payloadEnd - payloadBegin; ++offset)
            code[offset] = *reinterpret_cast<const uint8_t*>(payloadBegin + offset);
        if (workloadLoopStartRip)
            *workloadLoopStartRip = memory::kTaskUserCodeAddress +
                (workloadBegin - payloadBegin);
        if (workloadLoopEndRip)
            *workloadLoopEndRip = memory::kTaskUserCodeAddress +
                (workloadEnd - payloadBegin);
        return memory::kTaskUserCodeAddress + (payloadSpin - payloadBegin);
    }
#endif
    if (kind == DiagnosticKind::PageFault) {
        // Read the explicitly unmapped CPL3 guard page. The following UD2 is
        // an unexpected-path sentinel: eligibility requires the expected
        // #PF, so a successful read cannot be misreported as recovery.
        uint32_t cursor = 0u;
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
        if (s_s22r34ExtendedActive)
            cursor = s22r34_emit_user_processor_state(code, cursor);
#if defined(GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC)
        if (s_s22r34ExtendedActive && s_s22r33Scenario == S22R33Scenario::Fault) {
            // Wait for the kernel to observe progress in the other task. A
            // timeout traps with #UD and cannot pass the expected #PF check.
            static const uint8_t waitForSurvivor[] = {
                0xB9u, 0x00u, 0xE1u, 0xF5u, 0x05u, // mov ecx,100000000
                0x48u, 0x83u, 0x7Au, 0x20u, 0x00u, // cmp qword [rdx+32],0
                0x75u, 0x06u, 0xFFu, 0xC9u, 0x75u, 0xF5u, 0x0Fu, 0x0Bu,
                0x68u, 0x02u, 0x02u, 0x00u, 0x00u, 0x9Du // restore user flags
            };
            for (uint32_t i = 0u; i < sizeof(waitForSurvivor); ++i)
                code[cursor++] = waitForSurvivor[i];
        }
#endif
#endif
        code[cursor++] = 0x48u; code[cursor++] = 0xBBu; // movabs rbx, imm64
        write_u64(code + cursor, memory::kTaskUserStackGuardAddress); cursor += 8u;
        code[cursor++] = 0x48u; code[cursor++] = 0x8Bu; code[cursor++] = 0x03u; // mov rax,[rbx]
        code[cursor++] = 0x0Fu; code[cursor++] = 0x0Bu;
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
    if (kind == DiagnosticKind::TimerExtendedStateA ||
        kind == DiagnosticKind::TimerExtendedStateB) {
        uint32_t cursor = 0u;
        // Establish task-specific x87, control-word, MXCSR and XMM contents.
        code[cursor++] = 0x48u; code[cursor++] = 0xBAu; // movabs rdx,user data
        write_u64(code + cursor, memory::kTaskUserDataAddress); cursor += 8u;
        code[cursor++] = 0xDDu; code[cursor++] = 0x42u; code[cursor++] = 0x18u; // fld [rdx+24]
        code[cursor++] = 0xD9u; code[cursor++] = 0x6Au; code[cursor++] = 0x28u; // fldcw [rdx+40]
        code[cursor++] = 0xF3u; code[cursor++] = 0x0Fu; code[cursor++] = 0x6Fu;
        code[cursor++] = 0x42u; code[cursor++] = 0x40u; // movdqu xmm0,[rdx+64]
        code[cursor++] = 0x0Fu; code[cursor++] = 0xAEu; code[cursor++] = 0x52u;
        code[cursor++] = 0x60u; // ldmxcsr [rdx+96]

        if (s_s22r34StatePlan.avxEnabled) {
            code[cursor++] = 0x48u; code[cursor++] = 0x8Du; code[cursor++] = 0x72u;
            code[cursor++] = 0x70u; // lea rsi,[rdx+112]
            code[cursor++] = 0xC5u; code[cursor++] = 0xFEu; code[cursor++] = 0x6Fu;
            code[cursor++] = 0x0Eu; // vmovdqu ymm1,[rsi]
        }

        code[cursor++] = 0x31u; code[cursor++] = 0xC0u; // xor eax,eax
        code[cursor++] = 0x31u; code[cursor++] = 0xDBu; // xor ebx,ebx
        code[cursor++] = 0xB9u; // mov ecx,iterations
        code[cursor++] = static_cast<uint8_t>(kS22R32WorkloadIterations);
        code[cursor++] = static_cast<uint8_t>(kS22R32WorkloadIterations >> 8);
        code[cursor++] = static_cast<uint8_t>(kS22R32WorkloadIterations >> 16);
        code[cursor++] = static_cast<uint8_t>(kS22R32WorkloadIterations >> 24);
        const uint32_t loopOffset = cursor;
        if (workloadLoopStartRip)
            *workloadLoopStartRip = memory::kTaskUserCodeAddress + loopOffset;
        code[cursor++] = 0x48u; code[cursor++] = 0xFFu; code[cursor++] = 0xC0u; // inc rax
        if (kind == DiagnosticKind::TimerExtendedStateA) {
            code[cursor++] = 0x48u; code[cursor++] = 0x31u; code[cursor++] = 0xC3u;
        } else {
            code[cursor++] = 0x48u; code[cursor++] = 0x01u; code[cursor++] = 0xC3u;
        }
        code[cursor++] = 0x48u; code[cursor++] = 0x39u; code[cursor++] = 0xC8u;
        code[cursor++] = 0x72u;
        const int32_t loopDisplacement = static_cast<int32_t>(loopOffset) -
                                         static_cast<int32_t>(cursor + 1u);
        code[cursor++] = static_cast<uint8_t>(loopDisplacement);
        if (workloadLoopEndRip)
            *workloadLoopEndRip = memory::kTaskUserCodeAddress + cursor;

        code[cursor++] = 0x48u; code[cursor++] = 0x89u; code[cursor++] = 0x02u; // [rdx]=rax
        code[cursor++] = 0x48u; code[cursor++] = 0x89u; code[cursor++] = 0x5Au;
        code[cursor++] = 0x08u; // [rdx+8]=rbx
        code[cursor++] = 0x49u; code[cursor++] = 0xBAu; // movabs r10,done marker
        write_u64(code + cursor, kind == DiagnosticKind::TimerExtendedStateA ?
            kS22R32DoneMarkerA : kS22R32DoneMarkerB); cursor += 8u;
        code[cursor++] = 0x4Cu; code[cursor++] = 0x89u; code[cursor++] = 0x52u;
        code[cursor++] = 0x10u; // [rdx+16]=r10
        code[cursor++] = 0xCDu; code[cursor++] = 0x81u; // actual TSS.RSP0 entry probe
        code[cursor++] = 0xDDu; code[cursor++] = 0x52u; code[cursor++] = 0x20u; // fst [rdx+32]
        code[cursor++] = 0xD9u; code[cursor++] = 0x7Au; code[cursor++] = 0x30u; // fnstcw [rdx+48]
        code[cursor++] = 0xDDu; code[cursor++] = 0x7Au;
        code[cursor++] = 0x38u; // fnstsw [rdx+56] without clobbering RAX
        code[cursor++] = 0xF3u; code[cursor++] = 0x0Fu; code[cursor++] = 0x7Fu;
        code[cursor++] = 0x42u; code[cursor++] = 0x50u; // movdqu [rdx+80],xmm0
        code[cursor++] = 0x0Fu; code[cursor++] = 0xAEu; code[cursor++] = 0x5Au;
        code[cursor++] = 0x68u; // stmxcsr [rdx+104]
        if (s_s22r34StatePlan.avxEnabled) {
            code[cursor++] = 0xC5u; code[cursor++] = 0xFEu; code[cursor++] = 0x7Fu;
            code[cursor++] = 0x4Eu; code[cursor++] = 0x20u; // vmovdqu [rsi+32],ymm1
        }
        const uint64_t spinAddress = memory::kTaskUserCodeAddress + cursor;
        code[cursor++] = 0xEBu; code[cursor++] = 0xFEu; // bounded completion spin
        return spinAddress;
    }

    if (kind == DiagnosticKind::TimerMultitaskA ||
        kind == DiagnosticKind::TimerMultitaskB
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
        || kind == DiagnosticKind::ProtectedResourceSurvivor
#endif
        ) {
        // Both loops are bounded, integer-only, and do not yield. Task A
        // accumulates XOR(1..RAX); task B accumulates SUM(1..RAX). A private
        // completion marker is written only after the bounded loop finishes,
        // then the task spins until the kernel retires it on a later IRQ0.
        uint32_t cursor = 0u;
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
        if (kind == DiagnosticKind::ProtectedResourceSurvivor) {
            code[cursor++] = 0x49u; code[cursor++] = 0xBEu; // movabs r14,data
            write_u64(code + cursor, memory::kTaskUserDataAddress); cursor += 8u;
            code[cursor++] = 0xB8u; code[cursor++] = 0x01u; code[cursor++] = 0x10u;
            code[cursor++] = 0u; code[cursor++] = 0u; // mov eax,RESOURCE_OPEN
            code[cursor++] = 0xBFu; code[cursor++] = 1u;
            code[cursor++] = 0u; code[cursor++] = 0u; code[cursor++] = 0u;
            code[cursor++] = 0xBEu; code[cursor++] = 1u;
            code[cursor++] = 0u; code[cursor++] = 0u; code[cursor++] = 0u;
            code[cursor++] = 0x31u; code[cursor++] = 0xD2u;
            code[cursor++] = 0x31u; code[cursor++] = 0xC9u;
            code[cursor++] = 0xCDu; code[cursor++] = 0x80u;
            code[cursor++] = 0x49u; code[cursor++] = 0x89u; code[cursor++] = 0x46u;
            code[cursor++] = 0x28u; // mov [r14+40],rax (survivor-owned handle)
        }
#endif
        code[cursor++] = 0x31u; code[cursor++] = 0xC0u; // xor eax,eax
        code[cursor++] = 0x31u; code[cursor++] = 0xDBu; // xor ebx,ebx
        code[cursor++] = 0xB9u;                         // mov ecx,iterations
        code[cursor++] = static_cast<uint8_t>(kS22R32WorkloadIterations);
        code[cursor++] = static_cast<uint8_t>(kS22R32WorkloadIterations >> 8);
        code[cursor++] = static_cast<uint8_t>(kS22R32WorkloadIterations >> 16);
        code[cursor++] = static_cast<uint8_t>(kS22R32WorkloadIterations >> 24);
        const uint32_t loopOffset = cursor;
        if (workloadLoopStartRip)
            *workloadLoopStartRip = memory::kTaskUserCodeAddress + loopOffset;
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
        if (workloadLoopEndRip)
            *workloadLoopEndRip = memory::kTaskUserCodeAddress + cursor;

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
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
        if (kind == DiagnosticKind::ProtectedResourceSurvivor) {
            code[cursor++] = 0x49u; code[cursor++] = 0xBEu; // movabs r14,data
            write_u64(code + cursor, memory::kTaskUserDataAddress); cursor += 8u;
            code[cursor++] = 0xB8u; code[cursor++] = 0x02u; code[cursor++] = 0x10u;
            code[cursor++] = 0u; code[cursor++] = 0u; // mov eax,RESOURCE_READ
            code[cursor++] = 0xBFu; code[cursor++] = 1u;
            code[cursor++] = 0u; code[cursor++] = 0u; code[cursor++] = 0u;
            code[cursor++] = 0x49u; code[cursor++] = 0x8Bu; code[cursor++] = 0x76u;
            code[cursor++] = 0x20u; // mov rsi,[r14+32] (retired task handle)
            code[cursor++] = 0x48u; code[cursor++] = 0x8Du; code[cursor++] = 0x94u;
            code[cursor++] = 0x24u; // lea rdx,[rsp-1024]
            code[cursor++] = 0x00u; code[cursor++] = 0xFCu;
            code[cursor++] = 0xFFu; code[cursor++] = 0xFFu;
            code[cursor++] = 0xB9u; code[cursor++] = 16u;
            code[cursor++] = 0u; code[cursor++] = 0u; code[cursor++] = 0u;
            code[cursor++] = 0xCDu; code[cursor++] = 0x80u;
            code[cursor++] = 0x48u; code[cursor++] = 0x83u; code[cursor++] = 0xF8u;
            code[cursor++] = 0xF7u; // cmp rax,-EBADF
            code[cursor++] = 0x74u; code[cursor++] = 0x0Au; // je stale-handle-pass
            code[cursor++] = 0x49u; code[cursor++] = 0xC7u; code[cursor++] = 0x46u;
            code[cursor++] = 0x18u; code[cursor++] = 0u; code[cursor++] = 0u;
            code[cursor++] = 0u; code[cursor++] = 0u; // [r14+24]=0
            code[cursor++] = 0xEBu; code[cursor++] = 0x08u; // skip pass store
            code[cursor++] = 0x49u; code[cursor++] = 0xC7u; code[cursor++] = 0x46u;
            code[cursor++] = 0x18u; code[cursor++] = 1u; code[cursor++] = 0u;
            code[cursor++] = 0u; code[cursor++] = 0u; // [r14+24]=1
            code[cursor++] = 0xB8u; code[cursor++] = 0x02u; code[cursor++] = 0x10u;
            code[cursor++] = 0u; code[cursor++] = 0u; // mov eax,RESOURCE_READ
            code[cursor++] = 0xBFu; code[cursor++] = 1u;
            code[cursor++] = 0u; code[cursor++] = 0u; code[cursor++] = 0u;
            code[cursor++] = 0x49u; code[cursor++] = 0x8Bu; code[cursor++] = 0x76u;
            code[cursor++] = 0x28u; // mov rsi,[r14+40]
            code[cursor++] = 0x48u; code[cursor++] = 0x8Du; code[cursor++] = 0x94u;
            code[cursor++] = 0x24u; code[cursor++] = 0x00u; code[cursor++] = 0xFCu;
            code[cursor++] = 0xFFu; code[cursor++] = 0xFFu; // lea rdx,[rsp-1024]
            code[cursor++] = 0xB9u; code[cursor++] = 64u;
            code[cursor++] = 0u; code[cursor++] = 0u; code[cursor++] = 0u;
            code[cursor++] = 0xCDu; code[cursor++] = 0x80u;
            code[cursor++] = 0x49u; code[cursor++] = 0x89u; code[cursor++] = 0x46u;
            code[cursor++] = 0x30u; // mov [r14+48],rax (owned read result)
            code[cursor++] = 0xB8u; code[cursor++] = 0x03u; code[cursor++] = 0x10u;
            code[cursor++] = 0u; code[cursor++] = 0u; // mov eax,RESOURCE_CLOSE
            code[cursor++] = 0xBFu; code[cursor++] = 1u;
            code[cursor++] = 0u; code[cursor++] = 0u; code[cursor++] = 0u;
            code[cursor++] = 0x49u; code[cursor++] = 0x8Bu; code[cursor++] = 0x76u;
            code[cursor++] = 0x28u; // mov rsi,[r14+40]
            code[cursor++] = 0x31u; code[cursor++] = 0xD2u;
            code[cursor++] = 0x31u; code[cursor++] = 0xC9u;
            code[cursor++] = 0xCDu; code[cursor++] = 0x80u;
            code[cursor++] = 0x49u; code[cursor++] = 0x89u; code[cursor++] = 0x46u;
            code[cursor++] = 0x38u; // mov [r14+56],rax (owned close result)
            code[cursor++] = 0x49u; code[cursor++] = 0x8Bu; code[cursor++] = 0x06u;
            // Restore the completed workload count in RAX for the scheduler.
        }
#endif
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
        code[cursor++] = 0xCDu; code[cursor++] = 0x81u; // TSS.RSP0 probe
#endif
        const uint64_t spinAddress = memory::kTaskUserCodeAddress + cursor;
        code[cursor++] = 0xEBu; code[cursor++] = 0xFEu; // jmp $ (kernel retires on IRQ0)
        return spinAddress;
    }
#endif

#if defined(GXOS_ENABLE_S22R31_CPL3_TERMINATION_DIAGNOSTIC)
    if (kind == DiagnosticKind::TimerTermination) {
        // Non-cooperative loop. S22R34 adds a distinct processor-state prefix
        // only for the explicitly extended-state isolation scenario.
        uint32_t cursor = 0u;
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
        if (s_s22r34ExtendedActive)
            cursor = s22r34_emit_user_processor_state(code, cursor);
#endif
        code[cursor++] = 0x48u; code[cursor++] = 0xB8u; // movabs rax,userData
        write_u64(code + cursor, memory::kTaskUserDataAddress); cursor += 8u;
        const uint64_t loopRip = memory::kTaskUserCodeAddress + cursor;
        if (workloadLoopStartRip) *workloadLoopStartRip = loopRip;
        code[cursor++] = 0x48u; code[cursor++] = 0xFFu; code[cursor++] = 0x00u;
        code[cursor++] = 0xEBu; code[cursor++] = 0xFBu; // jmp loop
        if (workloadLoopEndRip)
            *workloadLoopEndRip = memory::kTaskUserCodeAddress + cursor;
        return loopRip;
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
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
    if (!protected_window_service::close_task(s_task.identity, s_task.generation)) return false;
    if (!protected_resource_service::close_task(s_task.identity, s_task.generation)) {
        serial::puts("[S22R36-RESOURCE] lifecycle cleanup failed\n");
        return false;
    }
#endif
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
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
    case DiagnosticKind::ProtectedResourceA: return "protected-resource-A";
    case DiagnosticKind::ProtectedResourceB: return "protected-resource-B";
    case DiagnosticKind::ProtectedResourceFault: return "protected-resource-fault";
    case DiagnosticKind::ProtectedResourceCancel: return "protected-resource-cancel";
    case DiagnosticKind::ProtectedResourceSurvivor: return "protected-resource-survivor";
#endif
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    case DiagnosticKind::TimerExtendedStateA: return "timer-extended-state-A";
    case DiagnosticKind::TimerExtendedStateB: return "timer-extended-state-B";
#endif
    default: return "normal-exit";
    }
}

static bool is_fault_kind(DiagnosticKind kind)
{
    return kind == DiagnosticKind::PageFault
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
           || kind == DiagnosticKind::ProtectedResourceFault
#endif
           ||
           kind == DiagnosticKind::InvalidOpcode ||
           kind == DiagnosticKind::GeneralProtection;
}

static uint64_t expected_vector(DiagnosticKind kind)
{
    switch (kind) {
    case DiagnosticKind::PageFault: return 14u;
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
    case DiagnosticKind::ProtectedResourceFault: return 14u;
#endif
    case DiagnosticKind::InvalidOpcode: return 6u;
    case DiagnosticKind::GeneralProtection: return 13u;
    default: return 0u;
    }
}

static uint64_t expected_error(DiagnosticKind kind)
{
    switch (kind) {
    case DiagnosticKind::PageFault: return kPageFaultError;
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
    case DiagnosticKind::ProtectedResourceFault: return kPageFaultError;
#endif
    case DiagnosticKind::GeneralProtection: return kGeneralProtectionError;
    default: return 0u;
    }
}

static uint64_t expected_cr2(DiagnosticKind kind)
{
    return (kind == DiagnosticKind::PageFault
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
            || kind == DiagnosticKind::ProtectedResourceFault
#endif
            ) ?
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

#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
static void s22r34_cpuid(uint32_t leaf, uint32_t subleaf,
                         uint32_t* eaxOut, uint32_t* ebxOut,
                         uint32_t* ecxOut, uint32_t* edxOut)
{
    uint32_t eax = leaf;
    uint32_t ebx = 0u;
    uint32_t ecx = subleaf;
    uint32_t edx = 0u;
    asm volatile("cpuid" : "+a"(eax), "=b"(ebx), "+c"(ecx), "=d"(edx));
    if (eaxOut) *eaxOut = eax;
    if (ebxOut) *ebxOut = ebx;
    if (ecxOut) *ecxOut = ecx;
    if (edxOut) *edxOut = edx;
}

static uint64_t s22r34_read_xcr0()
{
    uint32_t low = 0u;
    uint32_t high = 0u;
    asm volatile("xgetbv" : "=a"(low), "=d"(high) : "c"(0u));
    return (static_cast<uint64_t>(high) << 32) | low;
}

static void s22r34_write_xcr0(uint64_t value)
{
    const uint32_t low = static_cast<uint32_t>(value);
    const uint32_t high = static_cast<uint32_t>(value >> 32);
    asm volatile("xsetbv" : : "c"(0u), "a"(low), "d"(high) : "memory");
}

static void s22r34_zero_bytes(uint8_t* destination, uint32_t bytes)
{
    if (!destination) return;
    for (uint32_t i = 0u; i < bytes; ++i) destination[i] = 0u;
}

static void s22r34_copy_bytes(uint8_t* destination, const uint8_t* source,
                              uint32_t bytes)
{
    if (!destination || !source) return;
    for (uint32_t i = 0u; i < bytes; ++i) destination[i] = source[i];
}

static bool s22r34_initialize_processor_state()
{
    if (s_s22r34StateInitialized) return s_s22r34CpuSupported;
    const uint64_t savedFlags = s22r32_mask_interrupts();
    uint32_t maxLeaf = 0u;
    s22r34_cpuid(0u, 0u, &maxLeaf, nullptr, nullptr, nullptr);
    s_s22r34CpuFeatures = amd64_extended_state::CpuFeatures{};
    s_s22r34CpuFeatures.maxBasicLeaf = maxLeaf;
    if (maxLeaf >= 1u) {
        s22r34_cpuid(1u, 0u, nullptr, nullptr,
                     &s_s22r34CpuFeatures.leaf1Ecx,
                     &s_s22r34CpuFeatures.leaf1Edx);
    }

    uint64_t cr0 = arch::read_cr0();
    cr0 |= (1ull << 1) | (1ull << 5); // CR0.MP and CR0.NE
    cr0 &= ~(amd64_extended_state::kCr0Em | amd64_extended_state::kCr0Ts);
    arch::write_cr0(cr0);
    uint64_t cr4 = arch::read_cr4() | amd64_extended_state::kCr4OsFxsr;
    if (amd64_extended_state::cpuid_has_sse(s_s22r34CpuFeatures))
        cr4 |= (1ull << 10); // CR4.OSXMMEXCPT

    uint64_t desiredXcr0 = amd64_extended_state::kLegacyStateMask;
    uint32_t supportedLow = 0u;
    uint32_t supportedHigh = 0u;
    uint32_t xsaveVariants = 0u;
    const bool xsaveCandidate =
        amd64_extended_state::cpuid_has_xsave(s_s22r34CpuFeatures) && maxLeaf >= 0xDu;
    if (xsaveCandidate) {
        uint32_t sizeCurrent = 0u;
        uint32_t sizeMaximum = 0u;
        s22r34_cpuid(0xDu, 0u, &supportedLow, &sizeCurrent,
                     &sizeMaximum, &supportedHigh);
        s_s22r34CpuFeatures.leafDEax = supportedLow;
        s_s22r34CpuFeatures.leafDEbx = sizeCurrent;
        s_s22r34CpuFeatures.leafDEcx = sizeMaximum;
        s_s22r34CpuFeatures.leafDEdx = supportedHigh;
        const uint64_t supportedMask =
            (static_cast<uint64_t>(supportedHigh) << 32) | supportedLow;
        if ((supportedMask & amd64_extended_state::kLegacyStateMask) ==
            amd64_extended_state::kLegacyStateMask) {
            cr4 |= amd64_extended_state::kCr4OsXsave;
            arch::write_cr4(cr4);
            if (amd64_extended_state::cpuid_has_avx(s_s22r34CpuFeatures) &&
                (supportedMask & amd64_extended_state::kAvxStateMask) ==
                    amd64_extended_state::kAvxStateMask) {
                desiredXcr0 = amd64_extended_state::kAvxStateMask;
            }
            if (!amd64_extended_state::valid_xcr0_mask(
                    s_s22r34CpuFeatures, desiredXcr0)) {
                serial::puts("[S22R34-CPU] status=UNSUPPORTED reason=invalid-xcr0-components\n");
                s22r32_restore_interrupts(savedFlags);
                return false;
            }
            s22r34_write_xcr0(desiredXcr0);
            s_s22r34CpuFeatures.xcr0 = s22r34_read_xcr0();
            s22r34_cpuid(1u, 0u, nullptr, nullptr,
                         &s_s22r34CpuFeatures.leaf1Ecx,
                         &s_s22r34CpuFeatures.leaf1Edx);
            s22r34_cpuid(0xDu, 0u, &s_s22r34CpuFeatures.leafDEax,
                         &s_s22r34CpuFeatures.leafDEbx,
                         &s_s22r34CpuFeatures.leafDEcx,
                         &s_s22r34CpuFeatures.leafDEdx);
            s22r34_cpuid(0xDu, 1u, &xsaveVariants, nullptr, nullptr, nullptr);
        }
    }
    s_s22r34CpuFeatures.cr0 = arch::read_cr0();
    s_s22r34CpuFeatures.cr4 = arch::read_cr4();
    if (!amd64_extended_state::choose_state_plan(
            s_s22r34CpuFeatures, &s_s22r34StatePlan) ||
        s_s22r34StatePlan.requiredBytes > kS22R34StateBufferCapacity) {
        serial::puts("[S22R34-CPU] status=UNSUPPORTED reason=processor-state-policy-unavailable");
        serial::puts(" cpuid.FXSR=");
        serial::puts(amd64_extended_state::cpuid_has_fxsr(s_s22r34CpuFeatures) ? "1" : "0");
        serial::puts(" cpuid.SSE=");
        serial::puts(amd64_extended_state::cpuid_has_sse(s_s22r34CpuFeatures) ? "1" : "0");
        serial::puts(" required-bytes=0x"); serial::put_hex32(s_s22r34StatePlan.requiredBytes);
        serial::puts(" capacity=0x"); serial::put_hex32(kS22R34StateBufferCapacity);
        serial::putc('\n');
        s22r32_restore_interrupts(savedFlags);
        return false;
    }

    gxos_s22r34_state_format = static_cast<uint32_t>(s_s22r34StatePlan.format);
    gxos_s22r34_state_mask = s_s22r34StatePlan.enabledMask;
    s22r34_zero_bytes(gxos_s22r34_kernel_state_buffer, kS22R34StateBufferCapacity);
    s22r34_zero_bytes(s_s22r34InitialState, kS22R34StateBufferCapacity);
    gxos_amd64_s22r34_save_state(gxos_s22r34_kernel_state_buffer);
    s_s22r34MxcsrReportedMask = *reinterpret_cast<const uint32_t*>(
        gxos_s22r34_kernel_state_buffer + 28u);
    s_s22r34MxcsrMask = amd64_extended_state::effective_mxcsr_mask(
        s_s22r34MxcsrReportedMask);
    if (!amd64_extended_state::choose_legacy_mxcsr_patterns(
            s_s22r34MxcsrReportedMask, &s_s22r34TaskMxcsrA,
            &s_s22r34TaskMxcsrB)) {
        gxos_amd64_s22r34_restore_state(gxos_s22r34_kernel_state_buffer);
        serial::puts("[S22R34-CPU] status=UNSUPPORTED reason=no-distinct-legal-mxcsr-patterns\n");
        s22r32_restore_interrupts(savedFlags);
        return false;
    }
    if (s_s22r34StatePlan.format == amd64_extended_state::StateFormat::Fxsave) {
        gxos_amd64_s22r34_initialize_fxsave_state(s_s22r34InitialState);
        gxos_amd64_s22r34_restore_state(gxos_s22r34_kernel_state_buffer);
    }
    s_s22r34KernelFsBase = arch::read_msr(kMsrFsBase);
    s_s22r34KernelGsBase = arch::read_msr(kMsrGsBase);
    if (!amd64_extended_state::canonical_address(s_s22r34KernelFsBase) ||
        !amd64_extended_state::canonical_address(s_s22r34KernelGsBase)) {
        gxos_amd64_s22r34_restore_state(gxos_s22r34_kernel_state_buffer);
        serial::puts("[S22R34-CPU] status=UNSUPPORTED reason=noncanonical-kernel-fs-gs-base\n");
        s22r32_restore_interrupts(savedFlags);
        return false;
    }

    s_s22r34StateInitialized = true;
    s_s22r34CpuSupported = true;
    gxos_s22r34_state_initialized = 1u;
    serial::puts("[S22R34-CPU] status=READY max-basic-leaf=0x");
    serial::put_hex32(maxLeaf);
    serial::puts(" CR0=0x"); serial::put_hex64(s_s22r34CpuFeatures.cr0);
    serial::puts(" CR0.EM="); serial::puts((s_s22r34CpuFeatures.cr0 & amd64_extended_state::kCr0Em) ? "1" : "0");
    serial::puts(" CR0.TS="); serial::puts((s_s22r34CpuFeatures.cr0 & amd64_extended_state::kCr0Ts) ? "1" : "0");
    serial::puts(" CR4=0x"); serial::put_hex64(s_s22r34CpuFeatures.cr4);
    serial::puts(" CR4.OSFXSR="); serial::puts((s_s22r34CpuFeatures.cr4 & amd64_extended_state::kCr4OsFxsr) ? "1" : "0");
    serial::puts(" CR4.OSXMMEXCPT="); serial::puts((s_s22r34CpuFeatures.cr4 & (1ull << 10)) ? "1" : "0");
    serial::puts(" CR4.OSXSAVE="); serial::puts((s_s22r34CpuFeatures.cr4 & amd64_extended_state::kCr4OsXsave) ? "1" : "0");
    serial::puts(" CPUID.FXSR="); serial::puts(amd64_extended_state::cpuid_has_fxsr(s_s22r34CpuFeatures) ? "1" : "0");
    serial::puts(" CPUID.SSE="); serial::puts(amd64_extended_state::cpuid_has_sse(s_s22r34CpuFeatures) ? "1" : "0");
    serial::puts(" CPUID.SSE2="); serial::puts(amd64_extended_state::cpuid_has_sse2(s_s22r34CpuFeatures) ? "1" : "0");
    serial::puts(" CPUID.XSAVE="); serial::puts(amd64_extended_state::cpuid_has_xsave(s_s22r34CpuFeatures) ? "1" : "0");
    serial::puts(" CPUID.OSXSAVE="); serial::puts(amd64_extended_state::cpuid_has_osxsave(s_s22r34CpuFeatures) ? "1" : "0");
    serial::puts(" OSXSAVE=");
    serial::puts(amd64_extended_state::os_xsave_enabled(s_s22r34CpuFeatures) ? "1" : "0");
    serial::puts(" XGETBV=");
    serial::puts(amd64_extended_state::xgetbv_is_legal(s_s22r34CpuFeatures) ? "legal" : "blocked");
    serial::puts(" XCR0=0x"); serial::put_hex64(s_s22r34CpuFeatures.xcr0);
    serial::puts(" XCR0-components=0x");
    serial::put_hex64(amd64_extended_state::supported_xcr0_mask(s_s22r34CpuFeatures));
    serial::puts(" format=");
    serial::puts(s_s22r34StatePlan.format == amd64_extended_state::StateFormat::Xsave ?
        "XSAVE" : "FXSAVE");
    serial::puts(" enabled-mask=0x"); serial::put_hex64(s_s22r34StatePlan.enabledMask);
    serial::puts(" size=0x"); serial::put_hex32(s_s22r34StatePlan.requiredBytes);
    serial::puts(" alignment=0x"); serial::put_hex32(s_s22r34StatePlan.alignment);
    serial::puts(" AVX="); serial::puts(s_s22r34StatePlan.avxEnabled ? "enabled" : "unavailable");
    serial::puts(" MXCSR_MASK-reported=0x"); serial::put_hex32(s_s22r34MxcsrReportedMask);
    serial::puts(" MXCSR_MASK-effective=0x"); serial::put_hex32(s_s22r34MxcsrMask);
    serial::puts(" MXCSR-task-A=0x"); serial::put_hex32(s_s22r34TaskMxcsrA);
    serial::puts(" MXCSR-task-B=0x"); serial::put_hex32(s_s22r34TaskMxcsrB);
    serial::puts(" XSAVEOPT="); serial::puts((xsaveVariants & 1u) ? "supported-unused" : "absent");
    serial::puts(" XSAVEC="); serial::puts((xsaveVariants & 2u) ? "supported-unused" : "absent");
    serial::puts(" compiler-simd=disabled kernel-state=preserved\n");
    s22r32_restore_interrupts(savedFlags);
    return true;
}

static bool s22r34_entry_stack_intact(const S22R32TaskSlot& slot)
{
    const uint8_t index = &slot == &s_s22r32Tasks[0] ? 0u :
                          &slot == &s_s22r32Tasks[1] ? 1u : 0xFFu;
    if (index >= 2u) return false;
    const uint64_t* canary = reinterpret_cast<const uint64_t*>(s_s22r34EntryStacks[index]);
    for (uint32_t i = 0u; i < kS22R34EntryStackCanaryBytes / sizeof(uint64_t); ++i) {
        if (canary[i] != (kS22R34EntryStackCanary ^ i ^ slot.task.generation)) return false;
    }
    return true;
}

static bool s22r34_entry_stack_mapped(const S22R32TaskSlot& slot,
                                     const memory::AddressSpacePlatform& platform)
{
    memory::MappingPermissions low{};
    memory::MappingPermissions high{};
    const uint64_t first = slot.kernelEntryStack.base + kS22R34EntryStackCanaryBytes;
    const uint64_t last = slot.kernelEntryStack.base + slot.kernelEntryStack.bytes - 1u;
    return memory::query_task_mapping(&slot.task.addressSpace, first, &low, platform) ==
               memory::AddressSpaceStatus::Ok && low.present && !low.userAccessible &&
           memory::query_task_mapping(&slot.task.addressSpace, last, &high, platform) ==
               memory::AddressSpaceStatus::Ok && high.present && !high.userAccessible &&
           low.writable && high.writable;
}

static bool s22r34_state_storage_mapped(const S22R32TaskSlot& slot,
                                        const memory::AddressSpacePlatform& platform)
{
    if (!s_s22r34StateInitialized) return true;
    memory::MappingPermissions first{};
    memory::MappingPermissions last{};
    const uint64_t address = slot.processorState.address;
    const uint64_t end = address + slot.processorState.allocatedBytes - 1u;
    return memory::query_task_mapping(&slot.task.addressSpace, address, &first, platform) ==
               memory::AddressSpaceStatus::Ok && first.present && !first.userAccessible &&
           memory::query_task_mapping(&slot.task.addressSpace, end, &last, platform) ==
               memory::AddressSpaceStatus::Ok && last.present && !last.userAccessible &&
           first.writable && last.writable;
}

static bool s22r34_initialize_task_resources(
    S22R32TaskSlot* slot, uint8_t index,
    const memory::AddressSpacePlatform& platform)
{
    if (!slot || index >= 2u || slot->task.identity == 0u || slot->task.generation == 0u)
        return false;
    uint8_t* stackBytes = s_s22r34EntryStacks[index];
    s22r34_zero_bytes(stackBytes, kS22R34EntryStackBytes);
    uint64_t* canary = reinterpret_cast<uint64_t*>(stackBytes);
    for (uint32_t i = 0u; i < kS22R34EntryStackCanaryBytes / sizeof(uint64_t); ++i)
        canary[i] = kS22R34EntryStackCanary ^ i ^ slot->task.generation;
    slot->kernelEntryStack.base = reinterpret_cast<uintptr_t>(stackBytes);
    slot->kernelEntryStack.bytes = kS22R34EntryStackBytes;
    slot->kernelEntryStack.ownerIdentity = slot->task.identity;
    slot->kernelEntryStack.ownerGeneration = slot->task.generation;
    slot->userBases.identity = slot->task.identity;
    slot->userBases.generation = slot->task.generation;
    slot->userBases.fsBase = index == 0u ?
        memory::kTaskUserDataAddress + 0x100u :
        memory::kTaskUserStackAddress + 0x100u;
    slot->userBases.gsBase = index == 0u ?
        memory::kTaskUserStackAddress + 0x100u :
        memory::kTaskUserDataAddress + 0x100u;
    slot->userBases.initialized = true;
    if (!amd64_extended_state::valid_kernel_entry_stack(
            slot->kernelEntryStack, slot->task.identity, slot->task.generation) ||
        !s22r34_entry_stack_mapped(*slot, platform)) return false;

    if (s_s22r34StateInitialized) {
        s22r34_zero_bytes(s_s22r34TaskState[index], kS22R34StateBufferCapacity);
        if (s_s22r34StatePlan.format == amd64_extended_state::StateFormat::Fxsave) {
            s22r34_copy_bytes(s_s22r34TaskState[index], s_s22r34InitialState,
                              s_s22r34StatePlan.requiredBytes);
        }
        slot->processorState.address = reinterpret_cast<uintptr_t>(s_s22r34TaskState[index]);
        slot->processorState.allocatedBytes = s_s22r34StatePlan.requiredBytes;
        slot->processorState.capacityBytes = kS22R34StateBufferCapacity;
        slot->processorState.identity = slot->task.identity;
        slot->processorState.generation = slot->task.generation;
        slot->processorState.enabledMask = s_s22r34StatePlan.enabledMask;
        slot->processorState.format = s_s22r34StatePlan.format;
        slot->processorState.initialized = true;
        slot->processorStateSaved = true; // The legal architectural init image is valid.
        if (!amd64_extended_state::valid_task_storage(
                slot->processorState, slot->task.identity, slot->task.generation,
                s_s22r34StatePlan) || !s22r34_state_storage_mapped(*slot, platform)) {
            return false;
        }
    }
    return true;
}

static bool s22r34_install_task_stack(const S22R32TaskSlot& slot)
{
    return amd64_extended_state::valid_kernel_entry_stack(
               slot.kernelEntryStack, slot.task.identity, slot.task.generation) &&
           s22r34_entry_stack_intact(slot) &&
           interrupts::set_user_entry_stack_for_task(
               slot.kernelEntryStack.base, slot.kernelEntryStack.bytes,
               slot.task.identity, slot.task.generation);
}

static bool s22r34_restore_user_bases(const S22R32TaskSlot& slot)
{
    if (!amd64_extended_state::valid_user_bases(
            slot.userBases, slot.task.identity, slot.task.generation)) return false;
    gxos_s22r34_user_fs_base = slot.userBases.fsBase;
    gxos_s22r34_user_gs_base = slot.userBases.gsBase;
    arch::write_msr(kMsrFsBase, slot.userBases.fsBase);
    arch::write_msr(kMsrGsBase, slot.userBases.gsBase);
    return arch::read_msr(kMsrFsBase) == slot.userBases.fsBase &&
           arch::read_msr(kMsrGsBase) == slot.userBases.gsBase;
}

static bool s22r34_select_user_bases_for_entry(const S22R32TaskSlot& slot)
{
    if (!amd64_extended_state::valid_user_bases(
            slot.userBases, slot.task.identity, slot.task.generation)) return false;
    gxos_s22r34_user_fs_base = slot.userBases.fsBase;
    gxos_s22r34_user_gs_base = slot.userBases.gsBase;
    return true;
}

static bool s22r34_task_state_valid(const S22R32TaskSlot& slot)
{
    return s_s22r34StateInitialized &&
           amd64_extended_state::valid_task_storage(
               slot.processorState, slot.task.identity, slot.task.generation,
               s_s22r34StatePlan) && slot.processorStateSaved;
}

static uint64_t s22r34_state_checksum(const S22R32TaskSlot& slot)
{
    if (!slot.processorState.initialized ||
        slot.processorState.allocatedBytes > slot.processorState.capacityBytes)
        return 0u;
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(
        static_cast<uintptr_t>(slot.processorState.address));
    uint64_t hash = 1469598103934665603ull;
    for (uint32_t i = 0u; i < slot.processorState.allocatedBytes; ++i) {
        hash ^= bytes[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

static void s22r34_clear_task_resources(S22R32TaskSlot& slot)
{
    const uint8_t index = &slot == &s_s22r32Tasks[0] ? 0u :
                          &slot == &s_s22r32Tasks[1] ? 1u : 0xFFu;
    if (index >= 2u) return;
    uint64_t base = 0u;
    uint64_t bytes = 0u;
    uint64_t rsp0 = 0u;
    uint32_t owner = 0u;
    uint32_t generation = 0u;
    if (!interrupts::current_user_entry_stack(&base, &bytes, &rsp0, &owner, &generation) ||
        owner == slot.task.identity || generation == slot.task.generation) {
        s22r32_scheduler_fail("retire-active-kernel-entry-stack", nullptr);
    }
    if (slot.processorState.initialized) {
        if (!s22r34_task_state_valid(slot))
            s22r32_scheduler_fail("retire-invalid-extended-state", nullptr);
        s22r34_zero_bytes(s_s22r34TaskState[index], slot.processorState.allocatedBytes);
        slot.processorState = amd64_extended_state::TaskStorage{};
        slot.processorStateSaved = false;
    }
    s22r34_zero_bytes(s_s22r34EntryStacks[index], kS22R34EntryStackBytes);
    slot.kernelEntryStack = amd64_extended_state::KernelEntryStack{};
    slot.userBases = amd64_extended_state::UserBaseState{};
}
#endif

static bool initialize_s22r32_task(S22R32TaskSlot* slot,
                                   uint32_t identity,
                                   DiagnosticKind kind,
                                   const memory::AddressSpacePlatform& platform
#if defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
                                   , const uint8_t* elfBytes = nullptr
#endif
                                   )
{
    const bool boundedMultitaskKind = kind == DiagnosticKind::TimerMultitaskA ||
                                      kind == DiagnosticKind::TimerMultitaskB
#if defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
                                      || (kind == DiagnosticKind::AuthenticatedElf && elfBytes)
#endif
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
                                      || kind == DiagnosticKind::ProtectedResourceA ||
                                         kind == DiagnosticKind::ProtectedResourceB ||
                                         kind == DiagnosticKind::ProtectedResourceFault ||
                                         kind == DiagnosticKind::ProtectedResourceCancel ||
                                         kind == DiagnosticKind::ProtectedResourceSurvivor
#endif
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
                                      || kind == DiagnosticKind::TimerExtendedStateA ||
                                         kind == DiagnosticKind::TimerExtendedStateB
#endif
                                      ;
#if defined(GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC)
    const bool isolatedTerminalKind = slot == &s_s22r32Tasks[0] &&
        (kind == DiagnosticKind::PageFault || kind == DiagnosticKind::TimerTermination
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
         || kind == DiagnosticKind::ProtectedResourceFault ||
            kind == DiagnosticKind::ProtectedResourceCancel
#endif
        );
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
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
        if (slot->kernelEntryStack.ownerIdentity == slot->task.identity &&
            slot->kernelEntryStack.ownerGeneration == slot->task.generation)
            s22r34_clear_task_resources(*slot);
#endif
        *slot = S22R32TaskSlot{};
        s_task = previousTask;
        s22r32_restore_interrupts(savedFlags);
        return false;
    };

    uint64_t* data = nullptr;
#if defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
    if (kind == DiagnosticKind::AuthenticatedElf) {
        protected_elf::Image image{};
        protected_elf::LoadPlan plan{};
        if (!elfBytes || protected_elf::plan(elfBytes, protected_elf::kFileBytes, &plan) !=
                protected_elf::Error::Ok ||
            !protected_elf::map_image(&image, elfBytes, protected_elf::kFileBytes,
                s_task.identity, s_task.kernelCr3 & kCr3AddressMask, platform)) {
            return failAndRestore();
        }
        s_task.addressSpace = image.space;
        memory::MappingPermissions code{}, data{}, stack{};
        if (memory::query_task_mapping(&s_task.addressSpace, protected_elf::kCode, &code, platform) != memory::AddressSpaceStatus::Ok ||
            memory::query_task_mapping(&s_task.addressSpace, protected_elf::kData, &data, platform) != memory::AddressSpaceStatus::Ok ||
            memory::query_task_mapping(&s_task.addressSpace, protected_elf::kStack, &stack, platform) != memory::AddressSpaceStatus::Ok)
            return failAndRestore();
        s_task.codeFrame = code.physicalAddress & ~0xfffull;
        s_task.dataFrame = data.physicalAddress & ~0xfffull;
        s_task.stackFrame = stack.physicalAddress & ~0xfffull;
        // The pinned fixture issues EXIT at offset 0xd6 and leaves its result at data+16.
        s_task.expectedExitRip = protected_elf::kCode + protected_elf::kExitInstructionOffset + 2u;
        slot->workloadLoopStartRip = slot->workloadLoopEndRip = 0u;
    } else
#endif
    {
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
    data = static_cast<uint64_t*>(memory::task_frame_pointer(
        s_task.dataFrame, memory::FrameKind::TaskPrivateData, s_task.identity));
    if (!code || !data) {
        serial::puts("[S22R32-CREATE] failure=owned-frame-map-unavailable\n");
        return failAndRestore();
    }
    s_task.expectedExitRip = fill_diagnostic_payload(
        code, kind, &slot->workloadLoopStartRip, &slot->workloadLoopEndRip);
    const bool hasWorkloadLoop = kind == DiagnosticKind::TimerTermination ||
        kind == DiagnosticKind::TimerMultitaskA ||
        kind == DiagnosticKind::TimerMultitaskB
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
        || kind == DiagnosticKind::ProtectedResourceA ||
           kind == DiagnosticKind::ProtectedResourceB ||
           kind == DiagnosticKind::ProtectedResourceCancel ||
           kind == DiagnosticKind::ProtectedResourceSurvivor
#endif
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
        || kind == DiagnosticKind::TimerExtendedStateA ||
           kind == DiagnosticKind::TimerExtendedStateB
#endif
        ;
    if (hasWorkloadLoop &&
        !amd64_multitask_scheduler::valid_workload_loop_bounds(
            slot->workloadLoopStartRip, slot->workloadLoopEndRip,
            memory::kTaskUserCodeAddress, memory::kOwnedFrameBytes)) {
        serial::puts("[S22R32-CREATE] failure=workload-loop-bounds\n");
        return failAndRestore();
    }
    for (uint32_t dataIndex = 0u; dataIndex < memory::kOwnedFrameBytes / sizeof(uint64_t);
         ++dataIndex) data[dataIndex] = 0u;
    }
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    const bool extendedTaskA = s_s22r34ExtendedActive &&
        (kind == DiagnosticKind::PageFault || kind == DiagnosticKind::TimerTermination);
    if (kind == DiagnosticKind::TimerExtendedStateA ||
        kind == DiagnosticKind::TimerExtendedStateB || extendedTaskA) {
        const bool taskA = kind == DiagnosticKind::TimerExtendedStateA || extendedTaskA;
        data[3] = taskA ? 0x3FF8000000000000ull : 0xC002000000000000ull;
        if (kind == DiagnosticKind::PageFault) data[4] = 0u;
        data[5] = taskA ? 0x037Full : 0x027Full;
        data[8] = taskA ? 0x1122334455667788ull : 0x0123456789ABCDEFull;
        data[9] = taskA ? 0x99AABBCCDDEEFF00ull : 0xFEDCBA9876543210ull;
        data[12] = taskA ? s_s22r34TaskMxcsrA : s_s22r34TaskMxcsrB;
        data[14] = taskA ? 0x1021324354657687ull : 0x89ABCDEF01234567ull;
        data[15] = taskA ? 0x98A9BACBDCEDFE0Full : 0x76543210FEDCBA98ull;
        data[16] = taskA ? 0x1122334455667788ull : 0x0F1E2D3C4B5A6978ull;
        data[17] = taskA ? 0x99AABBCCDDEEFF00ull : 0x8796A5B4C3D2E1F0ull;
    }
#endif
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
    bool entryContractReady = interrupts::user_selectors_valid() &&
                              interrupts::user_exit_gate_valid();
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    entryContractReady = entryContractReady && interrupts::user_entry_probe_gate_valid();
#else
    const uint64_t entryStackBase =
        reinterpret_cast<uintptr_t>(gxos_amd64_user_entry_stack_bottom);
    const uint64_t entryStackTop =
        reinterpret_cast<uintptr_t>(gxos_amd64_user_entry_stack_top);
    entryContractReady = entryContractReady &&
        interrupts::set_user_entry_stack(entryStackBase,
                                         entryStackTop - entryStackBase);
#endif
    if (!entryContractReady ||
        !transition_task(amd64_protected_task::TaskState::Ready)) {
        serial::puts("[S22R32-CREATE] failure=tss-selector-or-ready-state\n");
        return failAndRestore();
    }

    slot->task = s_task;
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    const uint8_t slotIndex = slot == &s_s22r32Tasks[0] ? 0u :
                              slot == &s_s22r32Tasks[1] ? 1u : 0xFFu;
    if (slotIndex >= 2u || !s22r34_initialize_task_resources(slot, slotIndex, platform)) {
        serial::puts("[S22R34-CREATE] failure=task-state-or-entry-stack-owner\n");
        return failAndRestore();
    }
#endif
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
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    serial::puts(" RSP0-stack=0x"); serial::put_hex64(slot->kernelEntryStack.base);
    serial::puts(" RSP0-top=0x");
    serial::put_hex64(slot->kernelEntryStack.base + slot->kernelEntryStack.bytes);
    serial::puts(" RSP0-owner=task-generation canary=ready");
    if (slot->processorState.initialized) {
        serial::puts(" xstate=0x"); serial::put_hex64(slot->processorState.address);
        serial::puts(" xstate-bytes=0x"); serial::put_hex32(slot->processorState.allocatedBytes);
        serial::puts(" xstate-format=");
        serial::puts(slot->processorState.format == amd64_extended_state::StateFormat::Xsave ?
            "XSAVE" : "FXSAVE");
    }
#endif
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

#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
static bool s22r34_slot_resources_valid(const S22R32TaskSlot& slot)
{
    const memory::AddressSpacePlatform platform = memory::amd64_address_space_platform();
    if (!amd64_extended_state::valid_kernel_entry_stack(
            slot.kernelEntryStack, slot.task.identity, slot.task.generation) ||
        !s22r34_entry_stack_intact(slot) ||
        !s22r34_entry_stack_mapped(slot, platform) ||
        !amd64_extended_state::valid_user_bases(
            slot.userBases, slot.task.identity, slot.task.generation)) return false;
    if (s_s22r34StateInitialized &&
        (!s22r34_task_state_valid(slot) || !s22r34_state_storage_mapped(slot, platform))) {
        return false;
    }
    return !s_s22r34ExtendedActive || s22r34_task_state_valid(slot);
}
#endif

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

#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
static bool s22r36_resource_task_kind(DiagnosticKind kind)
{
    return kind == DiagnosticKind::ProtectedResourceA ||
           kind == DiagnosticKind::ProtectedResourceB;
}

static bool s22r36_resource_lifecycle_terminal_kind(DiagnosticKind kind)
{
    return kind == DiagnosticKind::ProtectedResourceFault ||
           kind == DiagnosticKind::ProtectedResourceCancel;
}

static bool s22r36_resource_capability_kind(DiagnosticKind kind)
{
    return s22r36_resource_task_kind(kind) ||
           s22r36_resource_lifecycle_terminal_kind(kind) ||
           kind == DiagnosticKind::ProtectedResourceSurvivor;
}

static bool s22r36_resource_output_valid(
    uint8_t index, const amd64_timer_preemption::InterruptContext& context)
{
    if (index >= amd64_multitask_scheduler::kRunnableQueueCapacity) return false;
    const ProtectedTaskDescriptor& task = s_s22r32Tasks[index].task;
    const uint64_t* data = static_cast<const uint64_t*>(memory::task_frame_pointer(
        task.dataFrame, memory::FrameKind::TaskPrivateData, task.identity));
    const uint64_t expectedMarker = index == 0u ?
        kS22R36DoneMarkerA : kS22R36DoneMarkerB;
    return data && s22r36_resource_task_kind(task.diagnosticKind) &&
        context.rip == task.expectedExitRip && data[0] == kExpectedUserDataValue &&
        data[2] == expectedMarker && data[3] == kS22R36ExpectedChunks &&
        data[5] == index && data[6] == (index == 1u ? 1u : 0u) &&
        data[7] == 1u && data[8] == 1u &&
        data[9] == 1u && data[10] == kS22R36ExpectedManifestBytes &&
        data[11] == 1u &&
        data[1] != 0u && (index == 0u ? data[4] == 0u :
            (data[4] != 0u && data[1] != data[4]));
}
#endif

#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
static bool s22r34_state_output_valid(uint8_t index);
#endif

static bool s22r32_workload_completed(uint8_t index,
                                      const amd64_timer_preemption::InterruptContext& context)
{
    if (index >= amd64_multitask_scheduler::kRunnableQueueCapacity) return false;
    const ProtectedTaskDescriptor& task = s_s22r32Tasks[index].task;
#if defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
    if (task.diagnosticKind == DiagnosticKind::AuthenticatedElf)
        return (s_elfScenario == ElfScenario::Normal || s_elfHandoff) &&
               s_s22r32Tasks[index].elfExitPending &&
               s_s22r32Tasks[index].elfExitTicks >= 2u;
#endif
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
    if (s22r36_resource_lifecycle_terminal_kind(task.diagnosticKind))
        return false;
    if (s22r36_resource_task_kind(task.diagnosticKind))
        return s22r36_resource_output_valid(index, context);
#endif
    const bool integerTask = task.diagnosticKind == DiagnosticKind::TimerMultitaskA ||
                             task.diagnosticKind == DiagnosticKind::TimerMultitaskB
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
                             || task.diagnosticKind == DiagnosticKind::ProtectedResourceSurvivor
#endif
                             ;
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    const bool extendedTask = task.diagnosticKind == DiagnosticKind::TimerExtendedStateA ||
                              task.diagnosticKind == DiagnosticKind::TimerExtendedStateB;
#else
    const bool extendedTask = false;
#endif
    if (!integerTask && !extendedTask) return false;
    const uint64_t* data = static_cast<const uint64_t*>(memory::task_frame_pointer(
        task.dataFrame, memory::FrameKind::TaskPrivateData, task.identity));
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
    const bool resourceSurvivorOutputValid =
        task.diagnosticKind != DiagnosticKind::ProtectedResourceSurvivor ||
        (data && data[3] == 1u && data[4] == s_s22r36LifecycleExpectedHandle &&
         data[5] != 0u && data[6] == 64u && data[7] == 0u);
#else
    const bool resourceSurvivorOutputValid = true;
#endif
    const bool commonOutputValid = data && context.rip == task.expectedExitRip &&
        data[0] == kS22R32WorkloadIterations &&
        data[1] == s22r32_expected_checksum(index) &&
        data[2] == s22r32_done_marker(index) &&
        resourceSurvivorOutputValid &&
        context.rax == kS22R32WorkloadIterations && context.rbx == data[1];
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    if (!commonOutputValid && extendedTask && context.rip == task.expectedExitRip) {
        uint64_t failedChecks = 0u;
        if (!data) failedChecks |= 1ull << 0;
        if (context.rip != task.expectedExitRip) failedChecks |= 1ull << 1;
        if (data && data[0] != kS22R32WorkloadIterations) failedChecks |= 1ull << 2;
        if (data && data[1] != s22r32_expected_checksum(index)) failedChecks |= 1ull << 3;
        if (data && data[2] != s22r32_done_marker(index)) failedChecks |= 1ull << 4;
        if (context.rax != kS22R32WorkloadIterations) failedChecks |= 1ull << 5;
        if (data && context.rbx != data[1]) failedChecks |= 1ull << 6;
        serial::puts("[S22R34-WORK-CHECK] task=0x");
        serial::put_hex32(task.identity);
        serial::puts(" flags=0x"); serial::put_hex64(failedChecks);
        serial::puts(" expected-RIP=0x"); serial::put_hex64(task.expectedExitRip);
        serial::puts(" RIP=0x"); serial::put_hex64(context.rip);
        serial::puts(" data=0x"); serial::put_hex64(reinterpret_cast<uintptr_t>(data));
        serial::puts(" RAX=0x"); serial::put_hex64(context.rax);
        serial::puts(" RBX=0x"); serial::put_hex64(context.rbx);
        if (data) {
            serial::puts(" outputs=0x"); serial::put_hex64(data[0]); serial::putc('/');
            serial::put_hex64(data[1]); serial::putc('/'); serial::put_hex64(data[2]);
        }
        serial::putc('\n');
        (void)s22r34_state_output_valid(index);
    }
#endif
    return commonOutputValid
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
           && (!extendedTask || s22r34_state_output_valid(index))
#endif
           ;
}

#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
static bool s22r34_state_output_valid(uint8_t index)
{
    if (index >= 2u) return false;
    const S22R32TaskSlot& slot = s_s22r32Tasks[index];
    const uint64_t* data = static_cast<const uint64_t*>(memory::task_frame_pointer(
        slot.task.dataFrame, memory::FrameKind::TaskPrivateData, slot.task.identity));
    const bool taskA = slot.task.diagnosticKind == DiagnosticKind::TimerExtendedStateA;
    if (!taskA && slot.task.diagnosticKind != DiagnosticKind::TimerExtendedStateB)
        return false;
    const uint64_t expectedFsBase = taskA ?
        memory::kTaskUserDataAddress + 0x100u :
        memory::kTaskUserStackAddress + 0x100u;
    const uint64_t expectedGsBase = taskA ?
        memory::kTaskUserStackAddress + 0x100u :
        memory::kTaskUserDataAddress + 0x100u;
    uint64_t failedChecks = 0u;
    if (!data) failedChecks |= 1ull << 0;
    if (!s22r34_task_state_valid(slot)) failedChecks |= 1ull << 1;
    if (slot.stateSaveCount == 0u) failedChecks |= 1ull << 2;
    if (slot.stateRestoreCount == 0u) failedChecks |= 1ull << 3;
    if (slot.kernelEntryCount == 0u) failedChecks |= 1ull << 4;
    if (slot.userBases.fsBase != expectedFsBase) failedChecks |= 1ull << 5;
    if (slot.userBases.gsBase != expectedGsBase) failedChecks |= 1ull << 6;
    if (data && data[4] != data[3]) failedChecks |= 1ull << 7;
    if (data && static_cast<uint16_t>(data[6]) != static_cast<uint16_t>(data[5]))
        failedChecks |= 1ull << 8;
    if (data && (data[7] & 0x3Fu) != 0u) failedChecks |= 1ull << 9;
    if (data && (data[10] != data[8] || data[11] != data[9]))
        failedChecks |= 1ull << 10;
    if (data && static_cast<uint32_t>(data[13]) != static_cast<uint32_t>(data[12]))
        failedChecks |= 1ull << 11;
    if (data && data[12] != (taskA ? s_s22r34TaskMxcsrA : s_s22r34TaskMxcsrB))
        failedChecks |= 1ull << 12;
    if (data && s_s22r34StatePlan.avxEnabled) {
        for (uint32_t i = 0u; i < 4u; ++i) {
            if (data[18u + i] != data[14u + i]) failedChecks |= 1ull << 13;
        }
    }
    if (failedChecks != 0u) {
        serial::puts("[S22R34-STATE-CHECK] task=0x");
        serial::put_hex32(slot.task.identity);
        serial::puts(" flags=0x"); serial::put_hex64(failedChecks);
        serial::puts(" state-saves=0x"); serial::put_hex64(slot.stateSaveCount);
        serial::puts(" state-restores=0x"); serial::put_hex64(slot.stateRestoreCount);
        serial::puts(" entries=0x"); serial::put_hex64(slot.kernelEntryCount);
        serial::puts(" FS=0x"); serial::put_hex64(slot.userBases.fsBase);
        serial::puts(" GS=0x"); serial::put_hex64(slot.userBases.gsBase);
        if (data) {
            serial::puts(" x87="); serial::put_hex64(data[3]); serial::putc('/');
            serial::put_hex64(data[4]);
            serial::puts(" cw="); serial::put_hex16(static_cast<uint16_t>(data[5]));
            serial::putc('/'); serial::put_hex16(static_cast<uint16_t>(data[6]));
            serial::puts(" sw="); serial::put_hex64(data[7]);
            serial::puts(" xmm="); serial::put_hex64(data[8]); serial::putc('/');
            serial::put_hex64(data[9]); serial::putc('/');
            serial::put_hex64(data[10]); serial::putc('/');
            serial::put_hex64(data[11]);
            serial::puts(" mxcsr="); serial::put_hex32(static_cast<uint32_t>(data[12]));
            serial::putc('/'); serial::put_hex32(static_cast<uint32_t>(data[13]));
            if (s_s22r34StatePlan.avxEnabled) {
                serial::puts(" ymm=");
                for (uint32_t i = 0u; i < 4u; ++i) {
                    if (i != 0u) serial::putc('/');
                    serial::put_hex64(data[14u + i]);
                }
                serial::puts(" out=");
                for (uint32_t i = 0u; i < 4u; ++i) {
                    if (i != 0u) serial::putc('/');
                    serial::put_hex64(data[18u + i]);
                }
            }
        }
        serial::putc('\n');
        ++s_s22r34StateLeakCount;
        return false;
    }
    return true;
}
#endif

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
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
            !s22r34_slot_resources_valid(*slot) ||
#endif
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
    const bool resourceLifecycleCancel =
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
        s_s22r36ResourceLifecycleActive &&
        current.task.diagnosticKind == DiagnosticKind::ProtectedResourceCancel;
#else
        false;
#endif
    eligibility.diagnosticClassEligible =
        (current.task.diagnosticKind == DiagnosticKind::TimerTermination ||
         resourceLifecycleCancel) && survivorReady;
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
        !amd64_multitask_scheduler::workload_loop_contains_rip(
            context->rip, current.workloadLoopStartRip, current.workloadLoopEndRip) ||
        currentData[0] < current.lastIterations ||
        current.resumedAfterPreemption == 0u || !s22r31_saved_lifecycle_continuation_valid()) {
        serial::puts("[S22R33-CANCEL] decision=REJECTED predicate=");
        serial::puts(amd64_task_termination::cancellation_rejection_name(rejection));
        serial::puts(" survivor-state=invalid progress-A=0x");
        serial::put_hex64(currentData ? currentData[0] : 0u);
        serial::putc('\n');
        s22r32_scheduler_fail("cancellation-eligibility", context);
    }
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
    if (resourceLifecycleCancel &&
        (currentData[1] == 0u || currentData[1] != s_s22r36LifecycleExpectedHandle ||
         protected_resource_service::open_handle_count() != 2u)) {
        s22r32_scheduler_fail("resource-cancellation-handle-precondition", context);
    }
#endif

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
    if (!interrupts::set_kernel_fallback_entry_stack())
        s22r32_scheduler_fail("cancellation-kernel-fallback-rsp0", context);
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

#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
    if (s22r36_resource_task_kind(current.task.diagnosticKind)) {
        const uint64_t* data = static_cast<const uint64_t*>(memory::task_frame_pointer(
            current.task.dataFrame, memory::FrameKind::TaskPrivateData,
            current.task.identity));
        if (!data || data[7] == kS22R36FailureMarker) {
            serial::puts("[S22R36] failure=user-resource-payload task=0x");
            serial::put_hex32(current.task.identity);
            serial::puts(" generation=0x"); serial::put_hex32(current.task.generation);
            serial::puts(" error=0x"); serial::put_hex64(data ? data[7] : 0u);
            serial::puts(" RIP=0x"); serial::put_hex64(context->rip);
            serial::putc('\n');
            s22r32_scheduler_fail("protected-resource-user-payload", context);
        }
    }
#endif

#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    if (s_s22r34ExtendedActive) {
        if (!s22r34_task_state_valid(current) || !current.processorStateSaved ||
            current.stateSaveCount == 0u || !s22r34_slot_resources_valid(current)) {
            s22r32_scheduler_fail("outgoing-extended-state-ownership", context);
        }
    }
#endif

    current.context.interrupt = *context;
    current.context.cr3 = activeCr3;
    current.context.identity = current.task.identity;
    current.context.generation = current.task.generation;
    current.context.valid = 1u;
    ++current.savedInterrupts;
    ++s_s22r32Counters.irqEntries;

#if defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
    if (currentIndex == 0u && current.task.diagnosticKind == DiagnosticKind::AuthenticatedElf &&
#if defined(GXOS_S22R40_MANIFEST_VIEWER)
        (s_elfScenario == ElfScenario::Fault || current.process.cancelRequested) &&
#else
        s_elfScenario != ElfScenario::Normal &&
#endif
        !s_elfHandoff && !s_elfFaultArmed &&
        current.elfExitPending && s_s22r32Tasks[1].elfExitPending &&
        s_s22r32Tasks[1].savedInterrupts != 0u &&
        s_s22r32Tasks[1].task.state == amd64_protected_task::TaskState::Ready &&
        amd64_multitask_scheduler::queue_contains(s_s22r32RunnableQueue, s22r32_handle_for(1u))) {
        const protected_resource_service::Caller caller{current.task.identity,
            current.task.generation, &current.task.addressSpace,
            protected_resource_service::Capability::S22R36ReadOnlyDiagnostic};
        const int64_t handle = protected_resource_service::open(caller, 1u);
        if (handle <= 0 || protected_resource_service::open_handle_count() != 1u)
            s22r32_scheduler_fail("elf-lifecycle-handle", context);
        if (s_elfScenario == ElfScenario::Fault) {
            const uint8_t* code = static_cast<const uint8_t*>(memory::task_frame_pointer(
                current.task.codeFrame, memory::FrameKind::TaskPrivateCode, current.task.identity));
            if (!protected_elf::valid_guard_read_instruction(code))
                s22r32_scheduler_fail("elf-fault-instruction", context);
            // Exercise a real CPL3 read of the unmapped guard through the
            // authenticated fixture's REPE CMPSB instruction.
            current.context.interrupt.rip = protected_elf::kCode + protected_elf::kGuardReadInstructionOffset;
            current.context.interrupt.rsi = protected_elf::kGuard;
            current.context.interrupt.rdi = protected_elf::kData;
            current.context.interrupt.rcx = 1u;
            current.context.interrupt.rflags &= ~(1ull << 10);
            current.elfExitPending = false;
            s_elfFaultArmed = true;
        } else {
            if (!s22r31_saved_lifecycle_continuation_valid() ||
                !transition_descriptor(current.task, amd64_protected_task::TaskState::TerminationRequested))
                s22r32_scheduler_fail("elf-cancel-transition", context);
            current.task.terminalStatus = TerminalStatus::Terminated;
            current.context.valid = 0u;
            current.cancellationCommitted = true;
            s_elfHandoff = true;
            s_activeTask = nullptr;
            s_s22r32CurrentSlot = 0xffu;
            s_s22r32SchedulerBusy = false;
            s_s22r32MultitaskActive = false;
            s_s22r30PreemptionActive = false;
            if (!interrupts::set_kernel_fallback_entry_stack())
                s22r32_scheduler_fail("elf-cancel-rsp0", context);
            serial::puts("[S22R38-CANCEL] task=0x"); serial::put_hex32(current.task.identity);
            serial::puts(" request=kernel-owned handle=retained-for-reap\n");
            gxos_amd64_abandon_irq0_to_kernel_continuation(current.task.kernelCr3);
        }
    }
#endif

#if defined(GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC)
    if (s_s22r33Scenario == S22R33Scenario::Cancel && currentIndex == 0u &&
        (current.task.diagnosticKind == DiagnosticKind::TimerTermination
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
         || (s_s22r36ResourceLifecycleActive &&
             current.task.diagnosticKind == DiagnosticKind::ProtectedResourceCancel)
#endif
        )) {
        uint64_t* data = static_cast<uint64_t*>(memory::task_frame_pointer(
            current.task.dataFrame, memory::FrameKind::TaskPrivateData,
            current.task.identity));
        const bool noProgressObserved = current.lastIterations == 0u && data &&
                                        data[0] == 0u;
        if (!data || !amd64_multitask_scheduler::workload_or_initialization_contains_rip(
                context->rip, memory::kTaskUserCodeAddress,
                current.workloadLoopStartRip, current.workloadLoopEndRip,
                noProgressObserved) || data[0] < current.lastIterations) {
            s22r32_scheduler_fail("noncooperative-progress-context", context);
        }
        if (data[0] > current.lastIterations) {
            current.lastIterations = data[0];
            ++current.progressObservations;
        }
        if (current.lastIterations != 0u) {
            ++current.cancellationInterrupts;
            if (current.cancellationInterrupts == kS22R33CancellationIrqBudget)
                s22r33_commit_cancellation(currentIndex, context);
            if (current.cancellationInterrupts > kS22R33CancellationIrqBudget)
                s22r32_scheduler_fail("cancellation-budget-overrun", context);
        } else {
            serial::puts("[S22R33-CANCEL] progress=0 decision=defer-until-first-loop-iteration\n");
        }
    } else
#endif
    if (current.task.diagnosticKind != DiagnosticKind::TimerTermination &&
        amd64_multitask_scheduler::workload_loop_contains_rip(
            context->rip, current.workloadLoopStartRip,
            current.workloadLoopEndRip)) {
        if (context->rax > kS22R32WorkloadIterations ||
            context->rax < current.lastIterations) {
            s22r32_scheduler_fail("task-progress-range-or-regression", context);
        }
        if (context->rax > current.lastIterations) {
            current.lastIterations = context->rax;
            ++current.progressObservations;
        }
    }

#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC) && defined(GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC)
    if (s_s22r34ExtendedActive && s_s22r33Scenario == S22R33Scenario::Fault &&
        !s_s22r33FaultAccepted && !s_s22r33SurvivorResumeIssued &&
        currentIndex == 1u && current.task.diagnosticKind == DiagnosticKind::TimerExtendedStateB &&
        amd64_multitask_scheduler::valid_survivor_progress(
            current.lastIterations, current.progressObservations, kS22R32WorkloadIterations)) {
        S22R32TaskSlot& faulting = s_s22r32Tasks[0];
        if (faulting.task.diagnosticKind != DiagnosticKind::PageFault ||
            faulting.task.state != amd64_protected_task::TaskState::Ready ||
            faulting.task.terminalStatus != TerminalStatus::None ||
            !amd64_multitask_scheduler::queue_contains(s_s22r32RunnableQueue, s22r32_handle_for(0u)) ||
            !s22r32_task_resources_owned(faulting.task))
            s22r32_scheduler_fail("fault-publication-owner", context);
        uint64_t* data = static_cast<uint64_t*>(memory::task_frame_pointer(
            faulting.task.dataFrame, memory::FrameKind::TaskPrivateData, faulting.task.identity));
        if (!data) s22r32_scheduler_fail("fault-publication-data", context);
        data[4] = 1u;
    }
#endif

#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
    if (s_s22r36ResourceLifecycleActive &&
        s_s22r33Scenario == S22R33Scenario::Fault && currentIndex == 1u &&
        current.task.diagnosticKind == DiagnosticKind::ProtectedResourceSurvivor &&
        s_s22r32Tasks[0].task.state == amd64_protected_task::TaskState::Ready &&
        s_s22r32Tasks[0].task.terminalStatus == TerminalStatus::None &&
        amd64_multitask_scheduler::valid_survivor_progress(
            current.lastIterations, current.progressObservations, kS22R32WorkloadIterations)) {
        S22R32TaskSlot& faulting = s_s22r32Tasks[0];
        if (!amd64_multitask_scheduler::queue_contains(s_s22r32RunnableQueue, s22r32_handle_for(0u)) ||
            !s22r32_task_resources_owned(faulting.task))
            s22r32_scheduler_fail("resource-fault-publication-owner", context);
        uint64_t* data = static_cast<uint64_t*>(memory::task_frame_pointer(
            faulting.task.dataFrame, memory::FrameKind::TaskPrivateData,
            faulting.task.identity));
        if (!data) s22r32_scheduler_fail("resource-fault-publication", context);
        data[4] = 1u;
    }
#endif
#if defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
    if (current.task.diagnosticKind == DiagnosticKind::AuthenticatedElf &&
        current.elfExitPending && current.elfExitTicks < 2u) ++current.elfExitTicks;
#endif
    const bool completed = s22r32_workload_completed(currentIndex, *context);
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
    if ((s22r36_resource_task_kind(current.task.diagnosticKind) ||
         current.task.diagnosticKind == DiagnosticKind::ProtectedResourceSurvivor) &&
        context->rip == current.task.expectedExitRip && !completed) {
        s22r32_scheduler_fail("protected-resource-result-or-cleanup", context);
    }
#endif
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    if (!completed && context->rip == current.task.expectedExitRip &&
        (current.task.diagnosticKind == DiagnosticKind::TimerExtendedStateA ||
         current.task.diagnosticKind == DiagnosticKind::TimerExtendedStateB)) {
        s22r32_scheduler_fail("extended-state-output-or-context", context);
    }
#endif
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
#if defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
        if (current.task.diagnosticKind == DiagnosticKind::AuthenticatedElf) {
            serial::puts("[S22R38-RETIRE] task=0x"); serial::put_hex32(current.task.identity);
            serial::puts(" generation=0x"); serial::put_hex32(current.task.generation);
            serial::puts(" state=Exited off-user-stack=1\n");
        } else
#endif
        {
        serial::puts("[S22R32-COMPLETE] task=0x"); serial::put_hex32(current.task.identity);
        serial::puts(" generation=0x"); serial::put_hex32(current.task.generation);
        serial::puts(" iterations=0x"); serial::put_hex64(data ? data[0] : 0u);
        serial::puts(" checksum=0x"); serial::put_hex64(data ? data[1] : 0u);
        serial::puts(" marker=0x"); serial::put_hex64(data ? data[2] : 0u);
        serial::puts(" decision=RETIRE-on-IRQ0\n");
        }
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
#if defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
        if (s_elfScenario != ElfScenario::Normal && s_elfHandoff) expectedCompletions = 1u;
#endif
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
        if (!interrupts::set_kernel_fallback_entry_stack())
            s22r32_scheduler_fail("kernel-fallback-rsp0-before-lifecycle", context);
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
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
        !s22r34_slot_resources_valid(*next) ||
#endif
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
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    if (!s22r34_install_task_stack(*next))
        s22r32_scheduler_fail("incoming-task-rsp0-stack-identity", context);
#endif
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
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    if (s_s22r34ExtendedActive) {
        if (!s22r34_task_state_valid(*next))
            s22r32_scheduler_fail("incoming-extended-state-invalid", context);
        gxos_amd64_s22r34_restore_state(
            reinterpret_cast<void*>(static_cast<uintptr_t>(next->processorState.address)));
        ++next->stateRestoreCount;
    }
#endif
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
#if defined(GXOS_S22R40_MANIFEST_VIEWER)
    if (slot->process.state!=protected_launch::State::Empty) {
        slot->process.ownedHandles=protected_resource_service::owned_handle_count(slot->task.identity,slot->task.generation)
            + protected_window_service::owned_count(slot->task.identity,slot->task.generation);
        if (slot->task.terminalStatus==TerminalStatus::Faulted) {
            slot->process.state=protected_launch::State::Faulted;
            slot->process.reason=slot->task.savedFault.frame.vector;
        } else if (slot->task.terminalStatus==TerminalStatus::Terminated) {
            slot->process.state=protected_launch::State::Cancelled;
            slot->process.reason=1u;
        } else {
            slot->process.state=protected_launch::State::Exited;
            slot->process.reason=slot->task.userResult;
        }
    }
#endif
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
#if defined(GXOS_S22R40_MANIFEST_VIEWER)
    if (slot->process.state!=protected_launch::State::Empty) {
        slot->process.ownedHandles=protected_resource_service::owned_handle_count(slot->task.identity,slot->task.generation)
            + protected_window_service::owned_count(slot->task.identity,slot->task.generation);
        if (!protected_launch::finish_cleanup(slot->process) ||
            !protected_launch::finish_cleanup(slot->process)) return false;
        protected_launch::Process check{};
        protected_launch::ProcessId stale=slot->process.id;
        stale.generation ^= 0x80000000u;
        if (protected_launch::query(slot->process,stale,protected_launch::KernelOwner,&check) ||
            protected_launch::request_cancel(slot->process,slot->process.id,protected_launch::KernelOwner))
            return false;
        serial::puts("[S22R41] stale-and-repeat-cleanup=PASS\n");
    }
#endif
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    s22r34_clear_task_resources(*slot);
#endif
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

static bool run_s22r32_multitask_diagnostic(
    bool extendedState = false, uint32_t identityBase = 0x523300u,
    bool protectedResourceService = false)
{
    const memory::AddressSpacePlatform platform = memory::amd64_address_space_platform();
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
    if (protectedResourceService) {
        if (protected_resource_service::open_handle_count() != 0u) return false;
        s_s22r36SyscallCount = s_s22r36OpenCount = s_s22r36ReadCount = 0u;
        s_s22r36CloseCount = s_s22r36CrossOwnerRejectCount = 0u;
    }
#else
    if (protectedResourceService) return false;
#endif
    memory::FrameAccounting initialAccounting{};
    memory::get_frame_accounting(&initialAccounting);
    s_s22r32Tasks[0] = S22R32TaskSlot{};
    s_s22r32Tasks[1] = S22R32TaskSlot{};
    s_s22r32RunnableQueue = amd64_multitask_scheduler::RunnableQueue{};
    s_s22r32Counters = S22R32Counters{};
    s_s22r32CurrentSlot = 0xFFu;
    s_s22r32SchedulerBusy = false;
    s_activeTask = nullptr;

    const DiagnosticKind taskAKind =
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
        protectedResourceService ? DiagnosticKind::ProtectedResourceA :
#endif
        extendedState ? DiagnosticKind::TimerExtendedStateA :
                        DiagnosticKind::TimerMultitaskA;
    const DiagnosticKind taskBKind =
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
        protectedResourceService ? DiagnosticKind::ProtectedResourceB :
#endif
        extendedState ? DiagnosticKind::TimerExtendedStateB :
                        DiagnosticKind::TimerMultitaskB;
    if (!initialize_s22r32_task(&s_s22r32Tasks[0], identityBase,
                                taskAKind, platform)) {
        return false;
    }
    if (!initialize_s22r32_task(&s_s22r32Tasks[1], identityBase + 1u,
                                taskBKind, platform)) {
        if (!reap_s22r32_task(&s_s22r32Tasks[0], platform)) {
            serial::puts("[S22R32] failure=cleanup-after-second-task-create\n");
            halt_forever();
        }
        return false;
    }
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
    if (protectedResourceService) {
        uint64_t* taskAData = static_cast<uint64_t*>(memory::task_frame_pointer(
            s_s22r32Tasks[0].task.dataFrame, memory::FrameKind::TaskPrivateData,
            s_s22r32Tasks[0].task.identity));
        uint64_t* taskBData = static_cast<uint64_t*>(memory::task_frame_pointer(
            s_s22r32Tasks[1].task.dataFrame, memory::FrameKind::TaskPrivateData,
            s_s22r32Tasks[1].task.identity));
        if (!taskAData || !taskBData) {
            if (!reap_s22r32_task(&s_s22r32Tasks[1], platform) ||
                !reap_s22r32_task(&s_s22r32Tasks[0], platform)) halt_forever();
            return false;
        }
        taskAData[5] = 0u;
        taskBData[4] = 0u; // Published when A opens its handle.
        taskBData[5] = 1u;
        serial::puts("[S22R36-GRANT] resource=1 path=/Apps/PacMan/app.json bytes=956 ");
        serial::puts("sha256=3f3592e6c76053e323f16d48073e98c67d7f5702b8e47f0b507d6bfb3d126449 ");
        serial::puts("A=0x"); serial::put_hex32(s_s22r32Tasks[0].task.identity);
        serial::puts("/0x"); serial::put_hex32(s_s22r32Tasks[0].task.generation);
        serial::puts(" B=0x"); serial::put_hex32(s_s22r32Tasks[1].task.identity);
        serial::puts("/0x"); serial::put_hex32(s_s22r32Tasks[1].task.generation);
        serial::puts(" handle-publication=on-open");
        serial::putc('\n');
    }
#endif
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
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    s_s22r34ExtendedActive = extendedState;
    if (!s22r34_install_task_stack(s_s22r32Tasks[0]) ||
        (extendedState && !s22r34_task_state_valid(s_s22r32Tasks[0]))) {
        s22r32_scheduler_fail("initial-task-rsp0-fs-gs-or-processor-state", nullptr);
    }
#endif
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

    serial::puts(protectedResourceService ?
        "[S22R36] workload=A:read-then-hold,B:cross-owner-read-then-read policy=round-robin " :
        "[S22R32] workload=A:xor-100m,B:sum-100m policy=round-robin ");
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    serial::puts(extendedState ?
        "queue=2 user-yield=0 cpu-state=per-task-extended cpu-owner=boot-cpu\n" :
        "queue=2 user-yield=0 cpu-state=integer-only cpu-owner=boot-cpu\n");
#else
    serial::puts("queue=2 user-yield=0 cpu-state=integer-only cpu-owner=boot-cpu\n");
#endif
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    if (!s22r34_select_user_bases_for_entry(s_s22r32Tasks[0]))
        s22r32_scheduler_fail("initial-task-fs-gs-owner", nullptr);
    if (extendedState) {
        gxos_amd64_s22r34_restore_state(reinterpret_cast<void*>(
            static_cast<uintptr_t>(s_s22r32Tasks[0].processorState.address)));
        ++s_s22r32Tasks[0].stateRestoreCount;
    }
#endif
    gxos_amd64_enter_user(memory::kTaskUserCodeAddress,
                           s_s22r32Tasks[0].task.expectedUserRsp,
                           s_s22r32Tasks[0].task.expectedUserRflags);

#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    s_s22r34ExtendedActive = false;
#endif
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
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
        const bool resourceTask = protectedResourceService;
#else
        const bool resourceTask = false;
#endif
        const uint64_t expected = s22r32_expected_checksum(i);
        const bool regularTaskValid = data &&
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
            slot.task.terminalStatus == TerminalStatus::Exited
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
            && (!extendedState || s22r34_state_output_valid(i))
#endif
            ;
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
        const bool resourceTaskValid = resourceTask && data &&
            s22r36_resource_output_valid(i, slot.context.interrupt) &&
            data[1] != 0u && slot.lastIterations == kS22R32WorkloadIterations &&
            slot.progressObservations != 0u && slot.savedInterrupts != 0u &&
            slot.resumedAfterPreemption != 0u && slot.context.valid == 1u &&
            slot.context.identity == slot.task.identity &&
            slot.context.generation == slot.task.generation &&
            (slot.context.cr3 & kCr3AddressMask) ==
                (slot.task.addressSpace.rootPhysicalAddress & kCr3AddressMask) &&
            slot.context.interrupt.cs == amd64_protected_task::kUserCodeSelector &&
            slot.context.interrupt.ss == amd64_protected_task::kUserDataSelector &&
            slot.context.interrupt.rsp == slot.task.expectedUserRsp &&
            slot.task.state == amd64_protected_task::TaskState::Exited &&
            slot.task.terminalStatus == TerminalStatus::Exited;
        const bool taskValid = resourceTask ? resourceTaskValid : regularTaskValid;
#else
        const bool taskValid = regularTaskValid;
#endif
        progressAndContextValid = progressAndContextValid && taskValid;
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
        if (resourceTask) {
            serial::puts("[S22R36-RESULT] task=0x"); serial::put_hex32(slot.task.identity);
            serial::puts(" generation=0x"); serial::put_hex32(slot.task.generation);
            serial::puts(" bytes=0x"); serial::put_hex64(data ? data[10] : 0u);
            serial::puts(" chunks=0x"); serial::put_hex64(data ? data[3] : 0u);
            serial::puts(" eof=0x"); serial::put_hex64(data ? data[8] : 0u);
            serial::puts(" cross-denied=0x"); serial::put_hex64(data ? data[6] : 0u);
            serial::puts(" negative-cases=");
            serial::puts(data && data[11] == 1u ? "PASS" : "FAIL");
            serial::puts(" close=0x"); serial::put_hex64(data ? data[9] : 0u);
            serial::puts(" handle=0x"); serial::put_hex64(data ? data[1] : 0u);
            serial::puts(" result="); serial::puts(taskValid ? "PASS" : "FAIL");
            serial::putc('\n');
        }
#endif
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
        if (extendedState) {
            serial::puts("[S22R34-RESULT] task=0x"); serial::put_hex32(slot.task.identity);
            serial::puts(" state-saves=0x"); serial::put_hex64(slot.stateSaveCount);
            serial::puts(" state-restores=0x"); serial::put_hex64(slot.stateRestoreCount);
            serial::puts(" kernel-entries=0x"); serial::put_hex64(slot.kernelEntryCount);
            serial::puts(" FS.base=0x"); serial::put_hex64(slot.userBases.fsBase);
            serial::puts(" GS.base=0x"); serial::put_hex64(slot.userBases.gsBase);
            serial::puts(" FPU/SSE/AVX=");
            serial::puts(s22r34_state_output_valid(i) ? "PASS" : "FAIL");
            serial::putc('\n');
        }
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
    if (!same_accounting(initialAccounting, finalAccounting)
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
        || (protectedResourceService &&
            protected_resource_service::open_handle_count() != 0u)
#endif
        ) {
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
    if (extendedState) {
        serial::puts("[S22R34] status=PASS per-task-state=verified TSS.RSP0=verified ");
        serial::puts("FS/GS=verified x87/SSE=verified AVX=");
        serial::puts(s_s22r34StatePlan.avxEnabled ? "verified" : "unavailable");
        serial::puts(" kernel-state=restored resources=reaped\n");
    }
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
    if (protectedResourceService) {
        serial::puts("[S22R36] status=");
        serial::puts(progressAndContextValid && schedulingContractValid &&
            s_s22r36OpenCount == 2u && s_s22r36CloseCount == 2u &&
            s_s22r36CrossOwnerRejectCount == 1u &&
            protected_resource_service::open_handle_count() == 0u ? "PASS" : "FAIL");
        serial::puts(" ABI=1 CPL3-int80=verified IRETQ=verified VFS=read-only ");
        serial::puts("opens=0x"); serial::put_hex64(s_s22r36OpenCount);
        serial::puts(" reads=0x"); serial::put_hex64(s_s22r36ReadCount);
        serial::puts(" closes=0x"); serial::put_hex64(s_s22r36CloseCount);
        serial::puts(" syscalls=0x"); serial::put_hex64(s_s22r36SyscallCount);
        serial::puts(" cross-owner-rejects=0x");
        serial::put_hex64(s_s22r36CrossOwnerRejectCount);
        serial::puts(" open-handles=0 frames=baseline\n");
    }
#endif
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
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
#if defined(GXOS_ENABLE_S22R34_RESUME_TRACE_DIAGNOSTIC)
    serial::puts("[S22R34-RESUME-TRACE] active=");
    serial::put_hex8(s_s22r34ExtendedActive ? 1u : 0u);
    serial::puts(" restores="); serial::put_hex64(survivor.stateRestoreCount);
    serial::puts(" saves="); serial::put_hex64(survivor.stateSaveCount);
    serial::puts(" format="); serial::put_hex8(static_cast<uint8_t>(survivor.processorState.format));
    serial::puts(" mask="); serial::put_hex64(survivor.processorState.enabledMask);
    if (survivor.processorState.address != 0u &&
        survivor.processorState.allocatedBytes >= 512u) {
        const auto* saved = reinterpret_cast<const uint8_t*>(
            static_cast<uintptr_t>(survivor.processorState.address));
        serial::puts(" saved-fcw=");
        serial::put_hex16(*reinterpret_cast<const uint16_t*>(saved));
        serial::puts(" saved-mxcsr=");
        serial::put_hex32(*reinterpret_cast<const uint32_t*>(saved + 24u));
        serial::puts(" saved-xmm0=");
        serial::put_hex64(*reinterpret_cast<const uint64_t*>(saved + 160u));
        serial::putc('/');
        serial::put_hex64(*reinterpret_cast<const uint64_t*>(saved + 168u));
    }
    serial::putc('\n');
#endif
    if (!s22r34_install_task_stack(survivor) ||
        !s22r34_restore_user_bases(survivor))
        s22r32_scheduler_fail("survivor-rsp0-or-fs-gs", nullptr);
    if (s_s22r34ExtendedActive) {
        if (!s22r34_task_state_valid(survivor))
            s22r32_scheduler_fail("survivor-extended-state-invalid", nullptr);
        gxos_amd64_s22r34_restore_state(reinterpret_cast<void*>(
            static_cast<uintptr_t>(survivor.processorState.address)));
        ++survivor.stateRestoreCount;
#if defined(GXOS_ENABLE_S22R34_RESUME_TRACE_DIAGNOSTIC)
        gxos_amd64_s22r34_save_state(s_s22r34ResumeProbe);
        serial::puts("[S22R34-RESTORE-TRACE] restores=");
        serial::put_hex64(survivor.stateRestoreCount);
        serial::puts(" cpu-fcw=");
        serial::put_hex16(*reinterpret_cast<const uint16_t*>(s_s22r34ResumeProbe));
        serial::puts(" cpu-mxcsr=");
        serial::put_hex32(*reinterpret_cast<const uint32_t*>(s_s22r34ResumeProbe + 24u));
        serial::puts(" cpu-xmm0=");
        serial::put_hex64(*reinterpret_cast<const uint64_t*>(s_s22r34ResumeProbe + 160u));
        serial::putc('/');
        serial::put_hex64(*reinterpret_cast<const uint64_t*>(s_s22r34ResumeProbe + 168u));
        serial::putc('\n');
#endif
    }
#endif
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
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
    if (s_s22r36ResourceLifecycleActive &&
        (s_s22r36LifecycleExpectedHandle == 0u ||
         protected_resource_service::open_handle_count() != 1u)) {
        s22r32_scheduler_fail("resource-fault-cancel-selective-close", nullptr);
    }
#endif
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
                                            uint32_t identityBase,
                                            bool extendedState = false,
                                            bool protectedResourceLifecycle = false)
{
    if (scenario != S22R33Scenario::Fault && scenario != S22R33Scenario::Cancel)
        return false;
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
    if (protectedResourceLifecycle && (extendedState ||
        protected_resource_service::open_handle_count() != 0u)) return false;
    s_s22r36ResourceLifecycleActive = false;
    if (protectedResourceLifecycle) {
        s_s22r36LifecycleExpectedHandle = 0u;
        s_s22r36SyscallCount = s_s22r36OpenCount = s_s22r36ReadCount = 0u;
        s_s22r36CloseCount = s_s22r36CrossOwnerRejectCount = 0u;
    }
#else
    if (protectedResourceLifecycle) return false;
#endif
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    if (extendedState && !s_s22r34StateInitialized) return false;
    s_s22r34ExtendedActive = extendedState;
#else
    if (extendedState) return false;
#endif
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

    const DiagnosticKind taskAKind =
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
        protectedResourceLifecycle ?
            (scenario == S22R33Scenario::Fault ?
                DiagnosticKind::ProtectedResourceFault :
                DiagnosticKind::ProtectedResourceCancel) :
#endif
        scenario == S22R33Scenario::Fault ?
            DiagnosticKind::PageFault : DiagnosticKind::TimerTermination;
    if (!initialize_s22r32_task(&s_s22r32Tasks[0], identityBase, taskAKind, platform)) {
        serial::puts("[S22R33] failure=task-creation\n");
        return false;
    }
    const DiagnosticKind taskBKind =
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
        protectedResourceLifecycle ? DiagnosticKind::ProtectedResourceSurvivor :
#endif
        extendedState ? DiagnosticKind::TimerExtendedStateB : DiagnosticKind::TimerMultitaskB;
    if (!initialize_s22r32_task(&s_s22r32Tasks[1], identityBase + 1u,
                                 taskBKind, platform)) {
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

#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
    s_s22r36ResourceLifecycleActive = protectedResourceLifecycle;
#endif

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
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    if (!s22r34_install_task_stack(initial))
        s22r32_scheduler_fail("s22r33-initial-task-rsp0", nullptr);
#endif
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
    if (protectedResourceLifecycle) {
        serial::puts(scenario == S22R33Scenario::Fault ?
            "[S22R36-LIFECYCLE] scenario=start A=open-read-then-guard-PF B=resource-survivor initial=B\n" :
            "[S22R36-LIFECYCLE] scenario=start A=open-read-noncooperative B=resource-survivor initial=A\n");
    } else if (scenario == S22R33Scenario::Fault) {
        serial::puts(extendedState ?
            "[S22R34-FAULT] scenario=start A=page-fault-stateful B=extended-sum initial=B\n" :
            "[S22R33-FAULT] scenario=start A=page-fault B=bounded-sum initial=B\n");
    } else {
        serial::puts(extendedState ?
            "[S22R34-CANCEL] scenario=start A=stateful-noncooperative B=extended-sum initial=A\n" :
            "[S22R33-CANCEL] scenario=start A=noncooperative B=bounded-sum initial=A\n");
    }
    serial::puts("[S22R33-TASKS] A=0x");
    serial::put_hex32(s_s22r32Tasks[0].task.identity);
    serial::puts(" A-generation=0x"); serial::put_hex32(s_s22r32Tasks[0].task.generation);
    serial::puts(" A-CR3=0x");
    serial::put_hex64(s_s22r32Tasks[0].task.addressSpace.rootPhysicalAddress & kCr3AddressMask);
    serial::puts(" B=0x"); serial::put_hex32(s_s22r32Tasks[1].task.identity);
    serial::puts(" B-generation=0x"); serial::put_hex32(s_s22r32Tasks[1].task.generation);
    serial::puts(" B-CR3=0x");
    serial::put_hex64(s_s22r32Tasks[1].task.addressSpace.rootPhysicalAddress & kCr3AddressMask);
    serial::puts(extendedState ?
        " separate-code-data-stack=1 cpu-state=per-task-extended vcpu-owner=boot-cpu\n" :
        " separate-code-data-stack=1 cpu-state=integer-only vcpu-owner=boot-cpu\n");
    interrupts::set_pic_masks(0xFEu, 0xFFu);
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    if (!s22r34_select_user_bases_for_entry(initial))
        s22r32_scheduler_fail("s22r33-initial-user-fs-gs", nullptr);
    if (extendedState) {
        if (!s22r34_task_state_valid(initial))
            s22r32_scheduler_fail("s22r33-initial-extended-state", nullptr);
        gxos_amd64_s22r34_restore_state(reinterpret_cast<void*>(
            static_cast<uintptr_t>(initial.processorState.address)));
        ++initial.stateRestoreCount;
    }
#endif
    gxos_amd64_enter_user(memory::kTaskUserCodeAddress,
                           initial.task.expectedUserRsp, initial.task.expectedUserRflags);
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    s_s22r34ExtendedActive =
        amd64_extended_state::extended_state_active_after_isolation_handoff(
            extendedState, s_s22r33SurvivorResumeIssued);
#endif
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
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
        const uint64_t survivorStateBefore = extendedState ?
            s22r34_state_checksum(survivor) : 0u;
        if (extendedState && survivorStateBefore == 0u)
            s22r32_scheduler_fail("s22r34-survivor-state-checksum-unavailable", nullptr);
#endif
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
        !s22r32_task_resources_owned(survivor.task) || !s22r32_queue_valid()
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
        || (extendedState && s22r34_state_checksum(survivor) != survivorStateBefore)
#endif
        ) {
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
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
        if (extendedState) {
            serial::puts(" survivor-xstate=0x"); serial::put_hex64(survivorStateBefore);
            serial::puts(" preserved=1");
        }
#endif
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
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
        (!extendedState || s22r34_state_output_valid(1u)) &&
#endif
        s_s22r33SurvivorProgressAtRetirement != 0u &&
        survivor.lastIterations > s_s22r33SurvivorProgressAtRetirement &&
        s_s22r32Counters.taskSwitches != 0u &&
        s_s22r32Counters.invalidContexts == 0u && pitTicksEnd > pitTicksBegin;
    if (!completionValid) s22r32_scheduler_fail("s22r33-survivor-completion", nullptr);

#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
    if (s_s22r36ResourceLifecycleActive) {
        const bool resourceLifecycleValid = survivorData &&
            s_s22r36LifecycleExpectedHandle != 0u &&
            survivorData[3] == 1u && survivorData[4] == s_s22r36LifecycleExpectedHandle &&
            survivorData[5] != 0u && survivorData[5] != survivorData[4] &&
            survivorData[6] == 64u && survivorData[7] == 0u &&
            s_s22r36SyscallCount == 6u && s_s22r36OpenCount == 2u &&
            s_s22r36ReadCount == 2u && s_s22r36CloseCount == 1u &&
            s_s22r36CrossOwnerRejectCount == 0u &&
            protected_resource_service::open_handle_count() == 0u;
        if (!resourceLifecycleValid)
            s22r32_scheduler_fail("resource-fault-cancel-survivor-output-or-accounting", nullptr);
        serial::puts("[S22R36-LIFECYCLE] scenario=");
        serial::puts(scenario == S22R33Scenario::Fault ? "FAULT" : "CANCEL");
        serial::puts(" status=PASS A-handle=kernel-reaped B-handle=read-after-reap ");
        serial::puts("stale-access=EBADF handles=0 reads=2 closes=1\n");
    }
#endif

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
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    if (extendedState) {
        serial::puts(scenario == S22R33Scenario::Fault ?
            "[S22R34-FAULT] status=PASS A-state-reaped=1 B-state-preserved=1 " :
            "[S22R34-CANCEL] status=PASS A-state-reaped=1 B-state-preserved=1 ");
        serial::puts("B-state-saves=0x"); serial::put_hex64(survivor.stateSaveCount);
        serial::puts(" B-state-restores=0x"); serial::put_hex64(survivor.stateRestoreCount);
        serial::puts(" B-kernel-entries=0x"); serial::put_hex64(survivor.kernelEntryCount);
        serial::puts(" state-leaks=0 frames=baseline\n");
    }
#endif
    s_s22r33Scenario = S22R33Scenario::None;
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
    s_s22r36ResourceLifecycleActive = false;
#endif
    interrupts::set_pic_masks(previousMasterMask, previousSlaveMask);
    return true;
}
#endif

#if defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
#if defined(GXOS_S22R40_MANIFEST_VIEWER)
static protected_launch::Policy manifest_viewer_policy()
{
    protected_launch::Policy p{};
#if defined(GXOS_S22R49_PAINT)
    const char id[] = "com.guidexos.paint";
#elif defined(GXOS_S22R47_CALCULATOR)
    const char id[] = "com.guidexos.calculator";
#elif defined(GXOS_ENABLE_S22R43_TALLY_COUNTER)
    const char id[] = "com.guidexos.tallycounter";
#else
    const char id[] = "com.guidexos.manifestviewer";
#endif
    for (unsigned i=0; i<sizeof(id); ++i) p.manifest.application[i]=id[i];
    for (unsigned i=0; i<32; ++i) p.manifest.imageDigest[i]=protected_elf::kDigest[i];
    p.manifest.imageBytes=protected_elf::kFileBytes;
#if defined(GXOS_ENABLE_S22R43_TALLY_COUNTER) || defined(GXOS_S22R47_CALCULATOR) || defined(GXOS_S22R49_PAINT)
    p.manifest.declarations=protected_launch::WindowAccess;
#else
    p.manifest.declarations=protected_launch::ResourceRead | protected_launch::DiagnosticWrite
#if defined(GXOS_ENABLE_S22R42_PROTECTED_WINDOWS)
        | protected_launch::WindowAccess
#endif
        ;
#endif
#if defined(GXOS_S22R47_CALCULATOR) || defined(GXOS_S22R49_PAINT)
    p.manifest.limits={1u,512u,1u,1u,1u,1u};
#else
    p.manifest.limits={3u,512u,128u,1u,1u,1u};
#endif
    p.allowed=p.manifest.declarations;
    return p;
}

// Exercise rejection before allocating any task or mapping. These mutations
// are kernel-owned test inputs and never become a launch manifest.
static bool verify_launch_rejections(const protected_launch::Policy& policy,
                                     const uint8_t* digest)
{
    using namespace protected_launch;
    Grant grant{};
    Manifest candidate=policy.manifest;
    if (authorize(nullptr,&candidate,digest,candidate.imageBytes,&grant)!=Result::Identity)
        return false;
    candidate.application[0]='x';
    if (authorize(&policy,&candidate,digest,policy.manifest.imageBytes,&grant)!=Result::Identity)
        return false;
    candidate=policy.manifest;
    candidate.imageDigest[0]^=1u;
    if (authorize(&policy,&candidate,digest,policy.manifest.imageBytes,&grant)!=Result::ManifestMismatch)
        return false;
    candidate=policy.manifest;
    candidate.declarations|=0x80000000u;
    if (authorize(&policy,&candidate,digest,policy.manifest.imageBytes,&grant)!=Result::UnknownCapability)
        return false;
    Policy restricted=policy;
    restricted.allowed=ResourceRead;
    if (authorize(&restricted,&policy.manifest,digest,policy.manifest.imageBytes,&grant)!=Result::Denied ||
        grant.capabilities!=0u) return false;
    serial::puts("[S22R41] identity-manifest-grant-rejection=PASS\n");
    return true;
}

static protected_launch::ProcessId process_id(const S22R32TaskSlot& slot)
{
    return {slot.task.identity, slot.task.generation};
}

static bool query_process(const S22R32TaskSlot& slot, protected_launch::ProcessId id,
                          uint32_t owner, protected_launch::Process* out)
{
    if (!protected_launch::query(slot.process,id,owner,out)) return false;
    out->ownedHandles=protected_resource_service::owned_handle_count(id.identity,id.generation)
        + protected_window_service::owned_count(id.identity,id.generation);
    return true;
}
#endif

// Only the authenticated, read-only RAMDISK snapshot can reach this driver.
static bool run_s22r38_execution(ElfScenario scenario)
{
    s_elfScenario = scenario;
#if defined(GXOS_S22R40_MANIFEST_VIEWER)
    s_pilotCrossRejectCount = 0u;
#endif
    s_elfFaultArmed = false;
    s_elfHandoff = false;
    s_s22r33SurvivorResumeIssued = false;
    const memory::AddressSpacePlatform platform = memory::amd64_address_space_platform();
    static uint8_t snapshot[protected_elf::kFileBytes];
    memory::FrameAccounting baseline{}, after{};
    memory::get_frame_accounting(&baseline);
    if (!s_s22r34StateInitialized || s_activeTask || s_s22r32MultitaskActive ||
        protected_resource_service::open_handle_count() != 0u ||
        !protected_elf::read_s22r37_image(snapshot, sizeof(snapshot))) {
        serial::puts("[S22R38] admission=FAIL\n");
        return false;
    }
#if defined(GXOS_S22R40_MANIFEST_VIEWER)
    const protected_launch::Policy policy=manifest_viewer_policy();
    protected_launch::Grant grant{};
    uint8_t digest[32]{};
    if (!native_elf::protected_snapshot_digest(snapshot,sizeof(snapshot),digest) ||
        !verify_launch_rejections(policy,digest) ||
        protected_launch::authorize(&policy,&policy.manifest,digest,sizeof(snapshot),&grant)
            != protected_launch::Result::Ok) {
        s22r34_zero_bytes(snapshot,sizeof(snapshot));
        serial::puts("[S22R41] admission=DENIED\n");
        return false;
    }
#endif
    s_s22r32Tasks[0] = S22R32TaskSlot{};
    s_s22r32Tasks[1] = S22R32TaskSlot{};
    s_s22r32RunnableQueue = amd64_multitask_scheduler::RunnableQueue{};
    s_s22r32Counters = S22R32Counters{};
    bool first = initialize_s22r32_task(&s_s22r32Tasks[0], 0x523800u,
                                       DiagnosticKind::AuthenticatedElf, platform, snapshot);
    bool second = first && initialize_s22r32_task(&s_s22r32Tasks[1], 0x523801u,
                                       DiagnosticKind::AuthenticatedElf, platform, snapshot);
    s22r34_zero_bytes(snapshot, sizeof(snapshot));
    if (!second) {
        if (first && !reap_s22r32_task(&s_s22r32Tasks[0], platform)) halt_forever();
        return false;
    }
    S22R32TaskSlot& a = s_s22r32Tasks[0];
    S22R32TaskSlot& b = s_s22r32Tasks[1];
#if defined(GXOS_S22R40_MANIFEST_VIEWER)
    protected_launch::Process check{};
    const bool records=protected_launch::initialize(a.process,process_id(a),protected_launch::KernelOwner,policy.manifest,grant) &&
        protected_launch::initialize(b.process,process_id(b),protected_launch::KernelOwner,policy.manifest,grant) &&
        query_process(a,process_id(a),protected_launch::KernelOwner,&check) &&
        !query_process(a,process_id(a),0u,&check) &&
        !query_process(a,process_id(b),protected_launch::KernelOwner,&check) &&
        !protected_launch::request_cancel(b.process,process_id(b),0u);
    if (!records) {
        if (!reap_s22r32_task(&b,platform) || !reap_s22r32_task(&a,platform)) halt_forever();
        return false;
    }
    a.process.state=protected_launch::State::Running;
    b.process.state=protected_launch::State::Running;
    if (scenario==ElfScenario::Cancel &&
        (!protected_launch::request_cancel(a.process,process_id(a),protected_launch::KernelOwner) ||
         protected_launch::request_cancel(a.process,process_id(a),protected_launch::KernelOwner)))
        halt_forever();
#endif
    const bool isolated = a.task.addressSpace.rootPhysicalAddress != b.task.addressSpace.rootPhysicalAddress &&
        a.task.codeFrame != b.task.codeFrame && a.task.dataFrame != b.task.dataFrame &&
        a.task.stackFrame != b.task.stackFrame;
    const auto handleB = s22r32_handle_for(1u);
    const bool queued = isolated && amd64_multitask_scheduler::enqueue_ready(
        &s_s22r32RunnableQueue, handleB, b.task.state) == amd64_multitask_scheduler::QueueResult::Ok;
    if (!queued || !s22r34_install_task_stack(a) ||
        !transition_descriptor(a.task, amd64_protected_task::TaskState::Running)) {
        if (queued && amd64_multitask_scheduler::remove(&s_s22r32RunnableQueue, handleB) !=
                amd64_multitask_scheduler::QueueResult::Ok) halt_forever();
        if (!interrupts::set_kernel_fallback_entry_stack() ||
            !reap_s22r32_task(&b, platform) || !reap_s22r32_task(&a, platform)) halt_forever();
        return false;
    }
    uint8_t master = 0u, slave = 0u;
    interrupts::get_pic_masks(&master, &slave);
    interrupts::set_pic_masks(0xFEu, 0xFFu);
    initialize_s22r30_scheduler_stack();
    const uint64_t ticks = pit::ticks();
    s_s22r34ExtendedActive = true;
    s_s22r32CurrentSlot = 0u;
    s_activeTask = &a.task;
    s_s22r32MultitaskActive = true;
    s_s22r30PreemptionActive = true;
    gxos_s22r38_active = 1u;
    arch::write_cr3(a.context.cr3);
    if ((arch::read_cr3() & kCr3AddressMask) !=
            (a.task.addressSpace.rootPhysicalAddress & kCr3AddressMask) ||
        !s22r34_select_user_bases_for_entry(a)) halt_forever();
    gxos_amd64_s22r34_restore_state(reinterpret_cast<void*>(static_cast<uintptr_t>(a.processorState.address)));
    ++a.stateRestoreCount;
    serial::puts("[S22R38] authenticated=PASS private-mappings=PASS entry=0x7f8000000000\n");
    gxos_amd64_enter_user(protected_elf::kCode, a.task.expectedUserRsp, a.task.expectedUserRflags);
    if (s_elfHandoff && !s_s22r33SurvivorResumeIssued) {
        const bool terminalValid = scenario == ElfScenario::Fault ?
            a.task.state == amd64_protected_task::TaskState::Faulted &&
            a.task.savedFault.frame.vector == 14u && a.task.savedFault.cr2 == protected_elf::kGuard :
            a.task.state == amd64_protected_task::TaskState::TerminationRequested && a.cancellationCommitted;
        if (!terminalValid || !s22r33_lifecycle_context_valid() ||
            !s22r32_queue_valid() || protected_resource_service::open_handle_count() != 1u ||
            !transition_descriptor(a.task, amd64_protected_task::TaskState::Quiesced) ||
            !reap_s22r32_task(&a, platform, true) ||
            protected_resource_service::open_handle_count() != 0u ||
            !s22r32_task_resources_owned(b.task))
            s22r32_scheduler_fail("elf-selective-reap", nullptr);
        serial::puts("[S22R38-REAP] offender=Reaped survivor=owned handles=0\n");
        s22r33_resume_survivor();
    }
    gxos_s22r38_active = 0u;
    s_s22r34ExtendedActive = false;
    s_s22r32MultitaskActive = false;
    s_s22r30PreemptionActive = false;
    interrupts::set_pic_masks(master, slave);
    const bool completed = !s_activeTask && !s_s22r32SchedulerBusy &&
        !s_s22r32RunnableQueue.count && arch::read_cr3() == a.task.kernelCr3 &&
        a.task.state == (scenario == ElfScenario::Normal ? amd64_protected_task::TaskState::Exited :
                          amd64_protected_task::TaskState::Reaped) &&
        b.task.state == amd64_protected_task::TaskState::Exited &&
        a.elfResultValid && b.elfResultValid &&
        s_s22r32Counters.completedTasks == (scenario == ElfScenario::Normal ? 2u : 1u) &&
        s_s22r32Counters.taskSwitches >= 2u && pit::ticks() > ticks &&
        a.kernelEntryCount != 0u && b.kernelEntryCount != 0u &&
        a.stateSaveCount != 0u && b.stateSaveCount != 0u;
    if (s_activeTask || arch::read_cr3() != a.task.kernelCr3) halt_forever();
    if (scenario == ElfScenario::Normal) {
        if (!reap_s22r32_task(&b, platform) || !reap_s22r32_task(&a, platform)) halt_forever();
    } else {
        b.context.valid = 0u;
        if (!reap_s22r32_task(&b, platform, true)) halt_forever();
    }
    memory::get_frame_accounting(&after);
    const bool clean = same_accounting(baseline, after) &&
        protected_resource_service::open_handle_count() == 0u
#if defined(GXOS_S22R40_MANIFEST_VIEWER)
        && s_pilotCrossRejectCount != 0u
#endif
        ;
    serial::puts("[S22R38] execution="); serial::puts(completed && clean ? "PASS" : "FAIL");
    serial::puts(" cleanup="); serial::puts(clean ? "PASS" : "FAIL");
    serial::puts(" switches=0x"); serial::put_hex64(s_s22r32Counters.taskSwitches);
    serial::puts(" scenario=");
    serial::puts(scenario == ElfScenario::Normal ? "normal" : scenario == ElfScenario::Fault ? "fault" : "cancel");
    serial::puts(" processor="); serial::puts(s_s22r34StatePlan.format ==
        amd64_extended_state::StateFormat::Xsave ? "XSAVE" : "FXSAVE");
    serial::putc('\n');
    return completed && clean;
}
#endif

static void run_diagnostic_cycles(void*)
{
    s_cycleFailed = false;
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    const bool s22r34CpuSupported = s22r34_initialize_processor_state();
#endif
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
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    // Defer S22R34 tasks until the S22R33 fault and cancellation baseline passes.
    if (!s_cycleFailed && s22r34CpuSupported) {
        if (!run_s22r32_multitask_diagnostic(true, 0x523600u) ||
            !run_one_cycle(0u, 0x523602u, DiagnosticKind::Normal)) {
            s_cycleFailed = true;
        } else {
            serial::puts("[S22R34] post-task result-42=PASS kernel-state=restored ");
            serial::puts("frames=baseline\n");
        }
    } else if (!s_cycleFailed) {
        serial::puts("[S22R34] status=UNSUPPORTED extended-state=skipped ");
        serial::puts("entry-stack-diagnostic=covered-by-S22R32-baseline\n");
    }
    if (!s_cycleFailed && s22r34CpuSupported &&
        !run_s22r33_isolation_diagnostic(S22R33Scenario::Fault, 0x523620u, true)) {
        s_cycleFailed = true;
    }
    if (!s_cycleFailed && s22r34CpuSupported &&
        !run_one_cycle(0u, 0x523622u, DiagnosticKind::Normal)) {
        s_cycleFailed = true;
    }
    if (!s_cycleFailed && s22r34CpuSupported &&
        !run_s22r33_isolation_diagnostic(S22R33Scenario::Cancel, 0x523630u, true)) {
        s_cycleFailed = true;
    }
    if (!s_cycleFailed && s22r34CpuSupported &&
        !run_one_cycle(0u, 0x523632u, DiagnosticKind::Normal)) {
        s_cycleFailed = true;
    }
    if (!s_cycleFailed && s22r34CpuSupported) {
        serial::puts("[S22R34] fault-and-cancellation-state-isolation=PASS ");
        serial::puts("post-task=42 frames=baseline\n");
    }
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
    if (!s_cycleFailed && s22r34CpuSupported &&
        (!run_s22r32_multitask_diagnostic(false, 0x523640u, true) ||
         !run_one_cycle(0u, 0x523642u, DiagnosticKind::Normal))) {
        s_cycleFailed = true;
    }
    if (!s_cycleFailed && s22r34CpuSupported) {
        serial::puts("[S22R36] post-task-result-42=PASS frame-accounting=baseline ");
        serial::puts("legacy-EXIT=preserved public-preview=default-off\n");
    }
    if (!s_cycleFailed && s22r34CpuSupported &&
        (!run_s22r33_isolation_diagnostic(
             S22R33Scenario::Fault, 0x523650u, false, true) ||
         !run_one_cycle(0u, 0x523652u, DiagnosticKind::Normal))) {
        s_cycleFailed = true;
    }
    if (!s_cycleFailed && s22r34CpuSupported &&
        (!run_s22r33_isolation_diagnostic(
             S22R33Scenario::Cancel, 0x523660u, false, true) ||
         !run_one_cycle(0u, 0x523662u, DiagnosticKind::Normal))) {
        s_cycleFailed = true;
    }
    if (!s_cycleFailed && s22r34CpuSupported) {
        serial::puts("[S22R36] fault-and-cancel-resource-cleanup=PASS ");
        serial::puts("survivor-handle=preserved post-task=42 frames=baseline\n");
    }
#endif
#endif
#if defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
#if defined(GXOS_S22R40_MANIFEST_VIEWER) && defined(GXOS_ENABLE_S22R42_PROTECTED_WINDOWS)
    // The graphical pilot is launched from the desktop after boot.
#elif defined(GXOS_S22R40_MANIFEST_VIEWER)
    if (!s_cycleFailed && (!native_elf::launch("com.guidexos.manifestviewer") ||
        !run_s22r38_execution(ElfScenario::Fault) ||
        !run_s22r38_execution(ElfScenario::Cancel) ||
        !native_elf::launch("com.guidexos.manifestviewer"))) s_cycleFailed = true;
#else
    if (!s_cycleFailed && (!run_s22r38_execution(ElfScenario::Normal) ||
        !run_s22r38_execution(ElfScenario::Fault) ||
        !run_s22r38_execution(ElfScenario::Cancel))) s_cycleFailed = true;
#endif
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

#if defined(GXOS_ENABLE_S22R42_PROTECTED_WINDOWS) && defined(GXOS_S22R40_MANIFEST_VIEWER) && defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
static bool s22r42_launch()
{
    const uint64_t flags=s22r32_mask_interrupts();
    unsigned i=0;
    while (i<2 && s_s22r42Live[i]) ++i;
    if (i==2 || s_s22r42NextIdentity==UINT32_MAX || !s_s22r34StateInitialized ||
        s_activeTask || s_s22r32MultitaskActive) {
        s22r32_restore_interrupts(flags); return false;
    }
#if defined(GXOS_ENABLE_S22R43R2_SECURITY_DIAGNOSTIC) || defined(GXOS_S22R45_VIEWER_QUALIFICATION) || (defined(GXOS_S22R47_CALCULATOR_QUALIFICATION) || defined(GXOS_S22R49_PAINT_QUALIFICATION))
    if (!s_s22r42Live[0] && !s_s22r42Live[1]) {
        s_windowBaseline=window_accounting();
        s_windowBaselineValid=true;
        log_window_accounting("baseline",s_windowBaseline);
    }
#endif
    static uint8_t snapshot[protected_elf::kFileBytes];
    uint8_t digest[32]{};
    const auto policy=manifest_viewer_policy();
    protected_launch::Grant grant{};
    const auto platform=memory::amd64_address_space_platform();
    bool ok=protected_elf::read_s22r37_image(snapshot,sizeof(snapshot)) &&
        native_elf::protected_snapshot_digest(snapshot,sizeof(snapshot),digest) &&
        protected_launch::authorize(&policy,&policy.manifest,digest,sizeof(snapshot),&grant)==
            protected_launch::Result::Ok &&
        initialize_s22r32_task(&s_s22r32Tasks[i],s_s22r42NextIdentity++,
            DiagnosticKind::AuthenticatedElf,platform,snapshot);
    s22r34_zero_bytes(snapshot,sizeof(snapshot));
    if (ok) {
        auto& slot=s_s22r32Tasks[i];
        ok=protected_launch::initialize(slot.process,process_id(slot),
            protected_launch::KernelOwner,policy.manifest,grant);
        if (!ok) halt_forever();
        slot.process.state=protected_launch::State::Running;
        s_s22r42Live[i]=true; s_s22r42Started[i]=false;
        serial::puts("[S22R42] launch=authorized task=0x");
        serial::put_hex32(slot.task.identity); serial::putc('\n');
    }
    s22r32_restore_interrupts(flags);
    return ok;
}

struct WindowReap { S22R32TaskSlot* slot; bool ok; };
static void s22r42_reap_on_stack(void* arg)
{
    auto& request=*static_cast<WindowReap*>(arg);
    auto& slot=*request.slot;
    const auto old=s_task;
    s_task=slot.task;
    request.ok=cleanup_task_selective(memory::amd64_address_space_platform());
    slot.task=s_task; s_task=old;
    if (!request.ok) return;
    slot.process.ownedHandles=protected_resource_service::owned_handle_count(
        slot.task.identity,slot.task.generation)+protected_window_service::owned_count(
        slot.task.identity,slot.task.generation);
    request.ok=protected_launch::finish_cleanup(slot.process);
    if (request.ok) s22r34_clear_task_resources(slot);
}

static void s22r42_suspend(const amd64_timer_preemption::InterruptContext* context)
{
    if (s_s22r32CurrentSlot>=2) halt_forever();
    auto& slot=s_s22r32Tasks[s_s22r32CurrentSlot];
    if (!context || s_activeTask!=&slot.task ||
        !amd64_timer_preemption::valid_user_irq0_context({context,slot.task.identity,
            s_activeTask->identity,slot.task.state,slot.task.addressSpace.rootPhysicalAddress,
            arch::read_cr3(),memory::kTaskUserCodeAddress,memory::kOwnedFrameBytes,
            memory::kTaskUserStackAddress,memory::kOwnedFrameBytes}) ||
        !transition_descriptor(slot.task,amd64_protected_task::TaskState::Ready))
        s22r32_scheduler_fail("window-slice-context",context);
    slot.context.interrupt=*context;
    slot.context.cr3=arch::read_cr3();
    slot.context.identity=slot.task.identity;
    slot.context.generation=slot.task.generation;
    slot.context.valid=1;
    s_activeTask=nullptr;
    s_s22r42Slice=false;
    s_s22r32MultitaskActive=false;
    s_s22r30PreemptionActive=false;
    if (!interrupts::set_kernel_fallback_entry_stack()) halt_forever();
    gxos_amd64_abandon_irq0_to_kernel_continuation(slot.task.kernelCr3);
}
#endif

} // namespace

#if defined(GXOS_S22R40_MANIFEST_VIEWER) && defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
#if defined(GXOS_ENABLE_S22R42_PROTECTED_WINDOWS) && defined(GXOS_S22R40_MANIFEST_VIEWER) && defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
bool cancel_window_pilot(uint32_t id,uint32_t generation)
{
    const uint64_t flags=s22r32_mask_interrupts();
    bool ok=false;
    for (unsigned i=0;i<2;++i) if (s_s22r42Live[i]) {
        auto& slot=s_s22r32Tasks[i];
        if (slot.task.identity==id && slot.task.generation==generation)
            ok=protected_launch::request_cancel(slot.process,{id,generation},protected_launch::KernelOwner);
    }
    s22r32_restore_interrupts(flags);
    return ok;
}

void window_pilot_tick()
{
    const uint64_t flags=s22r32_mask_interrupts();
    if (s_activeTask || s_s22r32MultitaskActive) {
        s22r32_restore_interrupts(flags); return;
    }
    for (unsigned i=0;i<2;++i) {
        if (!s_s22r42Live[i]) continue;
        auto& slot=s_s22r32Tasks[i];
        if (slot.process.cancelRequested) {
            slot.process.state=protected_launch::State::Cancelled;
            slot.task.terminalStatus=TerminalStatus::Terminated;
        } else if (slot.task.state==amd64_protected_task::TaskState::Ready) {
            if (!s22r34_task_state_valid(slot) || !s22r34_install_task_stack(slot) ||
                !s22r34_select_user_bases_for_entry(slot) ||
                !transition_descriptor(slot.task,amd64_protected_task::TaskState::Running))
                halt_forever();
            s_activeTask=&slot.task;
            s_s22r32CurrentSlot=static_cast<uint8_t>(i);
            s_s22r32MultitaskActive=true;
            s_s22r30PreemptionActive=true;
            s_s22r34ExtendedActive=true;
            s_s22r42Slice=true;
            gxos_s22r38_active=1;
            gxos_s22r42_resume_frame=s_s22r42Started[i] ?
                reinterpret_cast<uintptr_t>(&slot.context.interrupt) : 0;
            s_s22r42Started[i]=true;
            gxos_amd64_s22r34_save_state(gxos_s22r34_kernel_state_buffer);
            arch::write_cr3(slot.context.cr3);
            gxos_amd64_s22r34_restore_state(reinterpret_cast<void*>(
                static_cast<uintptr_t>(slot.processorState.address)));
            gxos_amd64_enter_user(protected_elf::kCode,slot.task.expectedUserRsp,
                                  slot.task.expectedUserRflags);
            gxos_s22r42_resume_frame=0;
            gxos_s22r38_active=0;
            s_s22r34ExtendedActive=false;
            s_s22r42Slice=false;
            s_s22r32MultitaskActive=false;
            s_s22r30PreemptionActive=false;
        }
        if (slot.process.cancelRequested ||
            slot.task.state==amd64_protected_task::TaskState::Exited ||
            slot.task.state==amd64_protected_task::TaskState::Faulted) {
            if (slot.task.state==amd64_protected_task::TaskState::Exited)
                slot.process.state=protected_launch::State::Exited;
            if (slot.task.state==amd64_protected_task::TaskState::Faulted) {
                slot.process.state=protected_launch::State::Faulted;
                slot.process.reason=slot.task.savedFault.frame.vector;
            }
            WindowReap request{&slot,false};
            gxos_amd64_call_on_lifecycle_stack(&s22r42_reap_on_stack,&request);
            if (!request.ok) halt_forever();
            s_s22r42Live[i]=false;
#if defined(GXOS_ENABLE_S22R43R2_SECURITY_DIAGNOSTIC) || defined(GXOS_S22R45_VIEWER_QUALIFICATION) || (defined(GXOS_S22R47_CALCULATOR_QUALIFICATION) || defined(GXOS_S22R49_PAINT_QUALIFICATION))
            const auto after=window_accounting();
            log_window_accounting("reaped",after);
            if (!s_s22r42Live[0] && !s_s22r42Live[1] && s_windowBaselineValid) {
                const bool equal=same_window_accounting(s_windowBaseline,after);
                serial::puts(equal ? "[S22R43R2-ACCOUNT] baseline-restored=PASS\n" :
                                     "[S22R43R2-ACCOUNT] baseline-restored=FAIL\n");
                s_windowBaselineValid=false;
            }
#endif
            serial::puts("[S22R42] cleanup=complete task=0x");
            serial::put_hex32(slot.task.identity); serial::putc('\n');
        }
    }
    s22r32_restore_interrupts(flags);
}
#endif

bool launch_manifest_viewer()
{
#if defined(GXOS_ENABLE_S22R42_PROTECTED_WINDOWS)
    return s22r42_launch();
#else
    serial::puts("[S22R41] launch=com.guidexos.manifestviewer policy=kernel-owned\n");
    const bool okay = run_s22r38_execution(ElfScenario::Normal);
    serial::puts(okay ? "[S22R40] launch-result=PASS\n" : "[S22R40] launch-result=FAIL\n");
    return okay;
#endif
}
#endif

#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
static S22R32TaskSlot* s22r34_current_slot()
{
    if (!s_s22r32MultitaskActive || s_s22r32CurrentSlot >= 2u) return nullptr;
    S22R32TaskSlot* slot = &s_s22r32Tasks[s_s22r32CurrentSlot];
    return s_activeTask == &slot->task &&
           slot->task.state == amd64_protected_task::TaskState::Running ? slot : nullptr;
}

static bool s22r34_capture_user_bases(S22R32TaskSlot& slot)
{
    slot.userBases.fsBase = arch::read_msr(kMsrFsBase);
    slot.userBases.gsBase = arch::read_msr(kMsrGsBase);
    if (!amd64_extended_state::valid_user_bases(
            slot.userBases, slot.task.identity, slot.task.generation)) return false;
    arch::write_msr(kMsrFsBase, gxos_protected_task_kernel_fs_base);
    arch::write_msr(kMsrGsBase, gxos_protected_task_kernel_gs_base);
    return arch::read_msr(kMsrFsBase) == gxos_protected_task_kernel_fs_base &&
           arch::read_msr(kMsrGsBase) == gxos_protected_task_kernel_gs_base;
}

void handle_s22r34_irq0_entry(const amd64_timer_preemption::InterruptContext* context)
{
    if (!context || !amd64_protected_task::is_user_origin(context->cs)) return;
    S22R32TaskSlot* slot = s22r34_current_slot();
    if (!slot) {
        if (s_s22r34ExtendedActive)
            s22r32_scheduler_fail("irq0-entry-has-no-task-owner", context);
        return;
    }
    if (s_s22r34ExtendedActive) {
        if (!s22r34_task_state_valid(*slot))
            s22r32_scheduler_fail("irq0-outgoing-state-invalid", context);
        gxos_amd64_s22r34_save_state(
            reinterpret_cast<void*>(static_cast<uintptr_t>(slot->processorState.address)));
        slot->processorStateSaved = true;
        ++slot->stateSaveCount;
    }
    if (!s22r34_capture_user_bases(*slot))
        s22r32_scheduler_fail("irq0-user-fs-gs-owner", context);
}

void prepare_s22r34_user_return(const amd64_timer_preemption::InterruptContext* context)
{
    if (!context || !amd64_protected_task::is_user_origin(context->cs) ||
        !s_s22r32MultitaskActive) return;
    S22R32TaskSlot* slot = s22r34_current_slot();
    uint64_t stackBase = 0u;
    uint64_t stackBytes = 0u;
    uint64_t rsp0 = 0u;
    uint32_t identity = 0u;
    uint32_t generation = 0u;
    if (!slot || !s22r34_slot_resources_valid(*slot) ||
        !interrupts::current_user_entry_stack(&stackBase, &stackBytes, &rsp0,
                                               &identity, &generation) ||
        identity != slot->task.identity || generation != slot->task.generation ||
        rsp0 != slot->kernelEntryStack.base + slot->kernelEntryStack.bytes ||
        !s22r34_restore_user_bases(*slot)) {
        s22r32_scheduler_fail("user-return-fs-gs-or-rsp0-owner", context);
    }
}

void handle_s22r34_exception_entry(uint64_t codeSelector)
{
    if (!amd64_protected_task::is_user_origin(codeSelector) ||
        !s_s22r32MultitaskActive) return;
    S22R32TaskSlot* slot = s22r34_current_slot();
    if (!slot) s22r32_scheduler_fail("exception-entry-has-no-task-owner", nullptr);
    if (s_s22r34ExtendedActive) {
        if (!s22r34_task_state_valid(*slot))
            s22r32_scheduler_fail("exception-outgoing-state-invalid", nullptr);
        gxos_amd64_s22r34_save_state(
            reinterpret_cast<void*>(static_cast<uintptr_t>(slot->processorState.address)));
        slot->processorStateSaved = true;
        ++slot->stateSaveCount;
    }
    if (!s22r34_capture_user_bases(*slot))
        s22r32_scheduler_fail("exception-user-fs-gs-owner", nullptr);
}

extern "C" void gxos_amd64_entry_probe_dispatch(
    const amd64_extended_state::UserEntryProbeFrame* frame)
{
    S22R32TaskSlot* slot = s22r34_current_slot();
    if (!slot || !frame || !s22r34_capture_user_bases(*slot))
        s22r32_scheduler_fail("entry-probe-task-or-fs-gs-owner", nullptr);

    uint64_t stackBase = 0u;
    uint64_t stackBytes = 0u;
    uint64_t rsp0 = 0u;
    uint32_t identity = 0u;
    uint32_t generation = 0u;
    if (!interrupts::current_user_entry_stack(&stackBase, &stackBytes, &rsp0,
                                               &identity, &generation))
        s22r32_scheduler_fail("entry-probe-missing-tss-rsp0", nullptr);
    const uint64_t taskCr3 = slot->task.addressSpace.rootPhysicalAddress & kCr3AddressMask;
    const uint64_t actualFrame = reinterpret_cast<uintptr_t>(frame);
    const amd64_extended_state::KernelEntryObservation observation{
        identity, generation, arch::read_cr3(), taskCr3, rsp0, stackBase,
        stackBytes, actualFrame, 0x81u, frame->cs, 0u};
    const uint64_t currentRsp = s22r31_current_rsp();
    const bool currentRspOwned = currentRsp >= stackBase + kS22R34EntryStackCanaryBytes &&
        currentRsp < stackBase + stackBytes;
    const uint64_t userStackTop = memory::kTaskUserStackAddress + memory::kOwnedFrameBytes;
    if (!amd64_extended_state::valid_kernel_entry_observation(observation) ||
        identity != slot->task.identity || generation != slot->task.generation ||
        !currentRspOwned || !s22r34_entry_stack_intact(*slot) ||
        !s22r34_entry_stack_mapped(*slot, memory::amd64_address_space_platform()) ||
        (arch::read_cr3() & kCr3AddressMask) != taskCr3 ||
        frame->cs != amd64_protected_task::kUserCodeSelector ||
        frame->userSs != amd64_protected_task::kUserDataSelector ||
        (frame->rflags & amd64_timer_preemption::kInterruptEnableFlag) == 0u ||
        frame->rip < memory::kTaskUserCodeAddress ||
        frame->rip >= memory::kTaskUserCodeAddress + memory::kOwnedFrameBytes ||
        frame->userRsp < memory::kTaskUserStackAddress ||
        frame->userRsp > userStackTop) {
        s22r32_scheduler_fail("hardware-entry-stack-observation", nullptr);
    }

    ++slot->kernelEntryCount;
    ++s_s22r34KernelEntryCount;
    serial::puts("[S22R34-ENTRY] task=0x"); serial::put_hex32(slot->task.identity);
    serial::puts(" generation=0x"); serial::put_hex32(slot->task.generation);
    serial::puts(" CR3=0x"); serial::put_hex64(arch::read_cr3() & kCr3AddressMask);
    serial::puts(" vector=0x81 IST=0 TSS.RSP0=0x"); serial::put_hex64(rsp0);
    serial::puts(" actual-frame=0x"); serial::put_hex64(actualFrame);
    serial::puts(" active-RSP=0x"); serial::put_hex64(currentRsp);
    serial::puts(" stack-owner=match supervisor-mapping=valid canary=valid return=IRETQ\n");
    if (!s22r34_restore_user_bases(*slot))
        s22r32_scheduler_fail("entry-probe-user-fs-gs-return", nullptr);
}

static bool s22r34_validate_user_exit_entry(
    const amd64_protected_task::UserExitFrame* frame)
{
    static_assert(sizeof(amd64_protected_task::UserExitFrame) == 160u,
                  "int 0x80 entry frame must match the TSS.RSP0 hardware frame");
    S22R32TaskSlot* slot = s22r34_current_slot();
    if (!slot || !frame) return false;

    uint64_t stackBase = 0u;
    uint64_t stackBytes = 0u;
    uint64_t rsp0 = 0u;
    uint32_t identity = 0u;
    uint32_t generation = 0u;
    if (!interrupts::current_user_entry_stack(&stackBase, &stackBytes, &rsp0,
                                               &identity, &generation)) return false;

    const uint64_t taskCr3 = slot->task.addressSpace.rootPhysicalAddress & kCr3AddressMask;
    const uint64_t actualFrame = reinterpret_cast<uintptr_t>(frame);
    const amd64_extended_state::KernelEntryObservation observation{
        identity, generation, arch::read_cr3(), taskCr3, rsp0, stackBase,
        stackBytes, actualFrame, 0x80u, frame->cs, 0u};
    const uint64_t currentRsp = s22r31_current_rsp();
    const uint64_t userStackTop = memory::kTaskUserStackAddress + memory::kOwnedFrameBytes;
    return amd64_extended_state::valid_kernel_entry_observation(observation) &&
        identity == slot->task.identity && generation == slot->task.generation &&
        currentRsp >= stackBase + kS22R34EntryStackCanaryBytes &&
        currentRsp < stackBase + stackBytes && actualFrame == rsp0 - sizeof(*frame) &&
        s22r34_entry_stack_intact(*slot) &&
        s22r34_entry_stack_mapped(*slot, memory::amd64_address_space_platform()) &&
        (arch::read_cr3() & kCr3AddressMask) == taskCr3 &&
        frame->cs == amd64_protected_task::kUserCodeSelector &&
        frame->userSs == amd64_protected_task::kUserDataSelector &&
        (frame->rflags & amd64_timer_preemption::kInterruptEnableFlag) != 0u &&
        frame->rip == slot->task.expectedExitRip &&
        frame->rip >= memory::kTaskUserCodeAddress &&
        frame->rip < memory::kTaskUserCodeAddress + memory::kOwnedFrameBytes &&
        frame->userRsp >= memory::kTaskUserStackAddress &&
        frame->userRsp <= userStackTop;
}

#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
static bool s22r36_validate_user_service_entry(
    const amd64_protected_task::UserExitFrame* frame,
    const S22R32TaskSlot& slot)
{
    static_assert(sizeof(amd64_protected_task::UserExitFrame) == 160u,
                  "S22R36 frame must match the int 0x80 hardware frame");
    uint64_t stackBase = 0u;
    uint64_t stackBytes = 0u;
    uint64_t rsp0 = 0u;
    uint32_t identity = 0u;
    uint32_t generation = 0u;
    if (!frame || !interrupts::current_user_entry_stack(
            &stackBase, &stackBytes, &rsp0, &identity, &generation)) return false;
    const uint64_t taskCr3 =
        slot.task.addressSpace.rootPhysicalAddress & kCr3AddressMask;
    const uint64_t frameAddress = reinterpret_cast<uintptr_t>(frame);
    const amd64_extended_state::KernelEntryObservation observation{
        identity, generation, arch::read_cr3(), taskCr3, rsp0, stackBase,
        stackBytes, frameAddress, 0x80u, frame->cs, 0u};
    const uint64_t activeRsp = s22r31_current_rsp();
    const uint64_t stackTop =
        memory::kTaskUserStackAddress + memory::kOwnedFrameBytes;
    return slot.task.state == amd64_protected_task::TaskState::Running &&
        s_activeTask == &slot.task &&
        amd64_extended_state::valid_kernel_entry_observation(observation) &&
        identity == slot.task.identity && generation == slot.task.generation &&
        frameAddress == rsp0 - sizeof(*frame) &&
        activeRsp >= stackBase + kS22R34EntryStackCanaryBytes &&
        activeRsp < stackBase + stackBytes &&
        s22r34_entry_stack_intact(slot) &&
        s22r34_entry_stack_mapped(slot, memory::amd64_address_space_platform()) &&
        (arch::read_cr3() & kCr3AddressMask) == taskCr3 &&
        amd64_protected_resource_syscall::valid_entry_origin(
            frame->cs, frame->userSs, frame->rip, frame->userRsp, frame->rflags) &&
        frame->rip >= memory::kTaskUserCodeAddress &&
        frame->rip < memory::kTaskUserCodeAddress + memory::kOwnedFrameBytes &&
        frame->userRsp == slot.task.expectedUserRsp &&
        frame->userRsp >= memory::kTaskUserStackAddress &&
        frame->userRsp <= stackTop;
}

static bool s22r36_validate_unscoped_user_service_entry(
    const amd64_protected_task::UserExitFrame* frame)
{
    if (!frame || s_activeTask != &s_task ||
        s_task.state != amd64_protected_task::TaskState::Running ||
        (arch::read_cr3() & kCr3AddressMask) !=
            (s_task.addressSpace.rootPhysicalAddress & kCr3AddressMask)) return false;
    uint64_t stackBase = 0u;
    uint64_t stackBytes = 0u;
    uint64_t rsp0 = 0u;
    uint32_t identity = 0u;
    uint32_t generation = 0u;
    if (!interrupts::current_user_entry_stack(
            &stackBase, &stackBytes, &rsp0, &identity, &generation)) return false;
    const uint64_t activeRsp = s22r31_current_rsp();
    const uint64_t frameAddress = reinterpret_cast<uintptr_t>(frame);
    const uint64_t stackTop =
        memory::kTaskUserStackAddress + memory::kOwnedFrameBytes;
    return identity == 0u && generation == 0u &&
        frameAddress == rsp0 - sizeof(*frame) &&
        activeRsp >= stackBase && activeRsp < stackBase + stackBytes &&
        amd64_protected_resource_syscall::valid_entry_origin(
            frame->cs, frame->userSs, frame->rip, frame->userRsp, frame->rflags) &&
        frame->rip >= memory::kTaskUserCodeAddress &&
        frame->rip < memory::kTaskUserCodeAddress + memory::kOwnedFrameBytes &&
        frame->userRsp == s_task.expectedUserRsp &&
        frame->userRsp >= memory::kTaskUserStackAddress &&
        frame->userRsp <= stackTop;
}
#endif
#endif

void handle_s22r30_irq0(const amd64_timer_preemption::InterruptContext* context)
{
#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
#if defined(GXOS_ENABLE_S22R32_MULTITASK_DIAGNOSTIC)
#if defined(GXOS_ENABLE_S22R42_PROTECTED_WINDOWS)
    if (s_s22r42Slice) {
        s22r42_suspend(context);
        return;
    }
#endif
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

extern "C" uint64_t gxos_amd64_user_exit_dispatch(
    amd64_protected_task::UserExitFrame* frame)
{
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
    if (!frame || frame->cs != amd64_protected_task::kUserCodeSelector ||
        frame->userSs != amd64_protected_task::kUserDataSelector) {
        serial::puts("[S22R36] failure=int80-non-CPL3-origin kernel-entry=rejected\n");
        halt_forever();
    }
#if defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
#if defined(GXOS_ENABLE_S22R42_PROTECTED_WINDOWS)
    if (s_s22r42Slice && frame->rax==amd64_protected_resource_syscall::kExit) {
        S22R32TaskSlot* slot=s22r34_current_slot();
        const uint8_t* code=slot ? static_cast<const uint8_t*>(memory::task_frame_pointer(
            slot->task.codeFrame,memory::FrameKind::TaskPrivateCode,slot->task.identity)) : nullptr;
        if (!slot || !s22r36_validate_user_service_entry(frame,*slot) ||
            !protected_elf::valid_fixture_exit(*frame,code,slot->task.expectedUserRsp) ||
            !s22r34_capture_user_bases(*slot) ||
            !transition_descriptor(slot->task,amd64_protected_task::TaskState::Exited))
            s22r32_scheduler_fail("window-exit-contract",nullptr);
        slot->task.terminalStatus=TerminalStatus::Exited;
        s_activeTask=nullptr;
        s_s22r42Slice=false;
        s_s22r32MultitaskActive=false;
        s_s22r30PreemptionActive=false;
        if (!interrupts::set_kernel_fallback_entry_stack()) halt_forever();
        arch::write_cr3(slot->task.kernelCr3);
        return 0u;
    }
#endif
    S22R32TaskSlot* elfSlot = s22r34_current_slot();
    if (elfSlot && elfSlot->task.diagnosticKind == DiagnosticKind::AuthenticatedElf &&
        frame->rax == amd64_protected_resource_syscall::kExit) {
        if (!s22r36_validate_user_service_entry(frame, *elfSlot) ||
            !s22r34_capture_user_bases(*elfSlot))
            s22r32_scheduler_fail("elf-exit-entry-owner", nullptr);
        const uint8_t* code = static_cast<const uint8_t*>(memory::task_frame_pointer(
            elfSlot->task.codeFrame, memory::FrameKind::TaskPrivateCode, elfSlot->task.identity));
        const uint8_t* data = static_cast<const uint8_t*>(memory::task_frame_pointer(
            elfSlot->task.dataFrame, memory::FrameKind::TaskPrivateData, elfSlot->task.identity));
        if (!data || frame->rip != elfSlot->task.expectedExitRip ||
            !protected_elf::valid_fixture_exit(*frame, code, elfSlot->task.expectedUserRsp))
            s22r32_scheduler_fail("elf-exit-contract", nullptr);
        if (!elfSlot->elfExitPending) {
            elfSlot->elfExitPending = true;
            elfSlot->elfResultValid = protected_elf::valid_fixture_result(data);
            serial::puts("[S22R38-EXIT] task=0x"); serial::put_hex32(elfSlot->task.identity);
            serial::puts(" generation=0x"); serial::put_hex32(elfSlot->task.generation);
            serial::puts(" CPL=3 RSP0=task-owned result=");
            serial::puts(elfSlot->elfResultValid ? "PASS\n" : "FAIL\n");
        }
        ++elfSlot->kernelEntryCount;
        ++s_s22r34KernelEntryCount;
        // Remain in the authenticated EXIT instruction until IRQ0 retires the
        // task on the scheduler stack. No user instruction follows EXIT.
        frame->rip -= 2u;
        if (!s22r34_restore_user_bases(*elfSlot))
            s22r32_scheduler_fail("elf-exit-user-bases", nullptr);
        return 1u;
    }
#endif
    if (frame->rax != amd64_protected_resource_syscall::kExit) {
        S22R32TaskSlot* slot = s22r34_current_slot();
        const bool scopedValid = slot &&
            s22r36_validate_user_service_entry(frame, *slot);
        const bool unscopedValid = !slot &&
            s22r36_validate_unscoped_user_service_entry(frame);
        if (!scopedValid && !unscopedValid) {
            serial::puts("[S22R36] failure=int80-frame-stack-CR3-or-owner-invalid\n");
            halt_forever();
        }

        bool capturedBases = false;
        if (slot) {
            if (!s22r34_capture_user_bases(*slot))
                s22r32_scheduler_fail("int80-user-fs-gs-owner", nullptr);
            capturedBases = true;
            ++slot->kernelEntryCount;
            ++s_s22r34KernelEntryCount;
        }

        const bool resourceCaller = slot &&
            (s22r36_resource_capability_kind(slot->task.diagnosticKind)
#if defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
             || slot->task.diagnosticKind == DiagnosticKind::AuthenticatedElf
#endif
            );
        protected_resource_service::Caller caller{
            slot ? slot->task.identity : s_task.identity,
            slot ? slot->task.generation : s_task.generation,
            slot ? &slot->task.addressSpace : &s_task.addressSpace,
#if defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
            slot && slot->task.diagnosticKind == DiagnosticKind::AuthenticatedElf ?
#if defined(GXOS_S22R40_MANIFEST_VIEWER)
#if defined(GXOS_S22R49_PAINT)
                protected_resource_service::Capability::S22R49Paint :
#elif defined(GXOS_S22R47_CALCULATOR)
                protected_resource_service::Capability::S22R47Calculator :
#elif defined(GXOS_ENABLE_S22R43_TALLY_COUNTER)
                protected_resource_service::Capability::S22R43TallyCounter :
#else
                protected_resource_service::Capability::S22R40ManifestViewer :
#endif
#else
                protected_resource_service::Capability::S22R39AuthenticatedElf :
#endif
#endif
            resourceCaller ?
                protected_resource_service::Capability::S22R36ReadOnlyDiagnostic :
                protected_resource_service::Capability::None
        };
#if defined(GXOS_S22R40_MANIFEST_VIEWER)
        caller.grants=slot ? slot->process.grant.capabilities : 0u;
        caller.handleLimit=slot ? slot->process.grant.limits.handles : 0u;
        caller.transferLimit=slot ? slot->process.grant.limits.transferBytes : 0u;
        caller.outputLimit=slot ? slot->process.grant.limits.outputBytes : 0u;
        if (slot && caller.capability==protected_resource_service::Capability::S22R40ManifestViewer &&
            !slot->grantDenialChecked && frame->rax==amd64_protected_resource_syscall::kResourceOpen) {
            protected_resource_service::Caller denied=caller;
            denied.grants=0u;
            const uint32_t before=protected_resource_service::owned_handle_count(caller.identity,caller.generation);
            if (protected_resource_service::open(denied,1u)!=amd64_protected_resource_syscall::kPermissionDenied ||
                protected_resource_service::read(denied,0u,0u,1u)!=amd64_protected_resource_syscall::kPermissionDenied ||
                protected_resource_service::diagnostic_write(denied,0u,1u)!=amd64_protected_resource_syscall::kPermissionDenied ||
                before!=protected_resource_service::owned_handle_count(caller.identity,caller.generation))
                s22r32_scheduler_fail("launch-grant-denial",nullptr);
            slot->grantDenialChecked=true;
            serial::puts("[S22R41] undeclared-services=PASS\n");
        }
#endif
#if defined(GXOS_S22R39_SERVICE_FIXTURE) && defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
        // The pinned two-task fixture exchanges live tokens through private
        // BSS. This hook is absent from normal and S22R38 builds.
        const auto publishPeer = [&](uint64_t token, bool acknowledge) {
            if (!slot || slot->task.diagnosticKind != DiagnosticKind::AuthenticatedElf ||
                (slot != &s_s22r32Tasks[0] && slot != &s_s22r32Tasks[1])) return;
            S22R32TaskSlot& peer = slot == &s_s22r32Tasks[0] ? s_s22r32Tasks[1] : s_s22r32Tasks[0];
            if (peer.task.diagnosticKind != DiagnosticKind::AuthenticatedElf) return;
            uint64_t* ownData = static_cast<uint64_t*>(memory::task_frame_pointer(
                slot->task.dataFrame, memory::FrameKind::TaskPrivateData, slot->task.identity));
            uint64_t* peerData = static_cast<uint64_t*>(memory::task_frame_pointer(
                peer.task.dataFrame, memory::FrameKind::TaskPrivateData, peer.task.identity));
            if (!ownData || !peerData) s22r32_scheduler_fail("service-fixture-peer", nullptr);
            if (acknowledge) {
                if (ownData[96] == token && token != 0u) peerData[97] = 1u;
            } else if (peerData[96] == 0u) {
                peerData[96] = token;
            }
        };
#endif
#if defined(GXOS_ENABLE_S22R43R2_SECURITY_DIAGNOSTIC)
        // Only the authenticated fixture in the managed window scheduler can
        // request a temporary denial or obtain a peer token for this test.
        // Control commands have no user buffer and never dereference RDX/RCX.
        if (slot && s_s22r42Slice && frame->rax==0x11f0 && frame->rdi==1) {
            int64_t answer=-22;
            if (frame->rsi==3 && !slot->diagnosticGrantWithdrawn) {
                answer=static_cast<int64_t>(protected_window_service::diagnostic_peer_token(
                    caller.identity,caller.generation));
            } else if (frame->rsi==1 && !slot->diagnosticGrantWithdrawn) {
                slot->diagnosticPeer=protected_window_service::diagnostic_peer_token(caller.identity,caller.generation);
                if (slot->diagnosticPeer) {
                    slot->diagnosticGrantWithdrawn=true; slot->diagnosticStep=0; answer=0;
                }
            } else if (frame->rsi==2 && slot->diagnosticGrantWithdrawn) {
                slot->diagnosticGrantWithdrawn=false; answer=slot->diagnosticStep==2 ? 0 : -1;
            } else if (frame->rsi==4 && !slot->diagnosticGrantWithdrawn) {
                answer=slot->diagnosticStep==6 ? 0 : -1;
                serial::puts(answer==0 ? "[S22R43R2-SECURITY] fixture=PASS\n" :
                                         "[S22R43R2-SECURITY] fixture=FAIL\n");
                slot->diagnosticStep=0;
            } else if (frame->rsi==5) {
                slot->diagnosticGrantWithdrawn=false; slot->diagnosticStep=0;
                serial::puts("[S22R43R2-SECURITY] fixture=FAIL\n"); answer=0;
            }
            frame->rax=static_cast<uint64_t>(answer);
            if (capturedBases && !s22r34_restore_user_bases(*slot))
                s22r32_scheduler_fail("security-user-bases-return",nullptr);
            return 1u;
        }
#endif
        using namespace amd64_protected_resource_syscall;
        const bool knownOperation = frame->rax == kResourceOpen ||
            frame->rax == kResourceRead || frame->rax == kResourceClose ||
            frame->rax == kDiagnosticWrite;
        Request request{};
        int64_t result = kNotImplemented;
#if defined(GXOS_ENABLE_S22R42_PROTECTED_WINDOWS)
        if (protected_window_service::operation(frame->rax)) {
#if defined(GXOS_ENABLE_S22R43R2_SECURITY_DIAGNOSTIC)
            if (slot && slot->diagnosticGrantWithdrawn) caller.grants &= ~protected_launch::WindowAccess;
            const bool auditing=slot && (slot->diagnosticGrantWithdrawn || slot->diagnosticStep>=2);
            const uint64_t before=auditing ? protected_window_service::diagnostic_fingerprint() : 0;
#endif
            result = protected_window_service::dispatch(caller,frame->rax,frame->rdi,
                                                       frame->rsi,frame->rdx,frame->rcx);
#if defined(GXOS_ENABLE_S22R43R2_SECURITY_DIAGNOSTIC)
            if (auditing) {
                const bool unchanged=before==protected_window_service::diagnostic_fingerprint();
                bool expected=false;
                switch (slot->diagnosticStep) {
                case 0: expected=frame->rax==0x1101 && result==-1; break;
                case 1: expected=frame->rax==0x1104 && result==-1; break;
                case 2: expected=frame->rax==0x1104 && result==-9; break;
                case 3: expected=frame->rax==0x1104 && frame->rsi==slot->diagnosticPeer && result==-1; break;
                case 4: expected=frame->rax==0x1105 && frame->rsi==slot->diagnosticPeer && result==-1; break;
                case 5: expected=frame->rax==0x1104 && result==-9; break;
                default: break;
                }
                // The owner's successful close and recreation are allowed
                // between peer denial and stale-token denial.
                if (expected && unchanged) {
                    serial::puts("[S22R43R2-SECURITY] step="); serial::put_hex32(slot->diagnosticStep);
                    serial::puts(" result="); serial::put_hex64(static_cast<uint64_t>(result));
                    serial::puts(" windows-unchanged=1 CPL=3\n");
                    ++slot->diagnosticStep;
                } else if (result<0) {
                    serial::puts("[S22R43R2-SECURITY] unexpected-denial=FAIL\n");
                    slot->diagnosticStep=0xffffffffu;
                }
            }
#endif
            frame->rax=static_cast<uint64_t>(result);
            if (capturedBases && !s22r34_restore_user_bases(*slot))
                s22r32_scheduler_fail("window-user-bases-return",nullptr);
            return 1u;
        } else
#endif
        if (knownOperation && !decode_request(*frame, &request)) {
            result = kInvalidArgument;
        } else if (knownOperation && !resourceCaller) {
            result = kPermissionDenied;
        } else if (knownOperation && request.number == kDiagnosticWrite) {
            result = protected_resource_service::diagnostic_write(
                caller, request.userBuffer, static_cast<uint32_t>(request.length));
        } else if (knownOperation && request.number == kResourceOpen) {
            result = protected_resource_service::open(
                caller, static_cast<uint32_t>(request.object));
            if (result >= 0) {
#if defined(GXOS_S22R40_MANIFEST_VIEWER) && defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
                if (slot && slot->task.diagnosticKind == DiagnosticKind::AuthenticatedElf) {
                    slot->pilotHandle = static_cast<uint64_t>(result);
                    S22R32TaskSlot& peer = slot == &s_s22r32Tasks[0] ?
                        s_s22r32Tasks[1] : s_s22r32Tasks[0];
                    if (peer.pilotHandle) {
                        const int64_t rejected = protected_resource_service::read(caller,
                            peer.pilotHandle, protected_elf::kData + 32u, 1u);
                        if (rejected != amd64_protected_resource_syscall::kPermissionDenied)
                            s22r32_scheduler_fail("pilot-cross-owner", nullptr);
                        ++s_pilotCrossRejectCount;
                        serial::puts("[S22R40] cross-owner=PASS\n");
                    }
                }
#endif
#if defined(GXOS_S22R39_SERVICE_FIXTURE) && defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
                publishPeer(static_cast<uint64_t>(result), false);
#endif
                ++s_s22r36OpenCount;
                if (!s_s22r36ResourceLifecycleActive &&
                    slot == &s_s22r32Tasks[0] &&
                    slot->task.diagnosticKind == DiagnosticKind::ProtectedResourceA) {
                    uint64_t* peerData = static_cast<uint64_t*>(memory::task_frame_pointer(
                        s_s22r32Tasks[1].task.dataFrame,
                        memory::FrameKind::TaskPrivateData,
                        s_s22r32Tasks[1].task.identity));
                    if (result == 0 || !peerData || peerData[4] != 0u)
                        s22r32_scheduler_fail("resource-peer-handle-publication", nullptr);
                    peerData[4] = static_cast<uint64_t>(result);
                }
                if (s_s22r36ResourceLifecycleActive && slot == &s_s22r32Tasks[0] &&
                    s22r36_resource_lifecycle_terminal_kind(slot->task.diagnosticKind)) {
                    uint64_t* survivorData = static_cast<uint64_t*>(memory::task_frame_pointer(
                        s_s22r32Tasks[1].task.dataFrame,
                        memory::FrameKind::TaskPrivateData,
                        s_s22r32Tasks[1].task.identity));
                    if (result == 0 || !survivorData ||
                        s_s22r36LifecycleExpectedHandle != 0u) {
                        s22r32_scheduler_fail("resource-lifecycle-handle-publication", nullptr);
                    }
                    s_s22r36LifecycleExpectedHandle = static_cast<uint64_t>(result);
                    survivorData[4] = s_s22r36LifecycleExpectedHandle;
                }
            }
        } else if (knownOperation && request.number == kResourceRead) {
            result = protected_resource_service::read(
                caller, request.object, request.userBuffer,
                static_cast<uint32_t>(request.length));
            if (result >= 0) ++s_s22r36ReadCount;
            if (result == kPermissionDenied) {
                ++s_s22r36CrossOwnerRejectCount;
#if defined(GXOS_S22R39_SERVICE_FIXTURE) && defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
                publishPeer(request.object, true);
#endif
            }
        } else if (knownOperation && request.number == kResourceClose) {
            result = protected_resource_service::close(caller, request.object);
            if (result == 0) {
                ++s_s22r36CloseCount;
#if defined(GXOS_S22R40_MANIFEST_VIEWER) && defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
                if (slot && slot->task.diagnosticKind == DiagnosticKind::AuthenticatedElf &&
                    slot->pilotHandle == request.object) slot->pilotHandle = 0u;
#endif
            }
        }
        ++s_s22r36SyscallCount;
        serial::puts("[S22R36-SYSCALL] task=0x");
        serial::put_hex32(caller.identity);
        serial::puts(" generation=0x"); serial::put_hex32(caller.generation);
        serial::puts(" number=0x"); serial::put_hex64(frame->rax);
        serial::puts(" version=0x"); serial::put_hex64(frame->rdi);
        serial::puts(" object=0x"); serial::put_hex64(frame->rsi);
        serial::puts(" buffer=0x"); serial::put_hex64(frame->rdx);
        serial::puts(" length=0x"); serial::put_hex64(frame->rcx);
        serial::puts(" result=0x"); serial::put_hex64(static_cast<uint64_t>(result));
        serial::puts(" RSP0-owner=");
        serial::puts(slot ? "task-generation" : "single-task");
        serial::puts(" return=IRETQ\n");
        frame->rax = static_cast<uint64_t>(result);

        if (capturedBases && !s22r34_restore_user_bases(*slot))
            s22r32_scheduler_fail("int80-user-fs-gs-return", nullptr);
        return 1u;
    }
#endif
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    S22R32TaskSlot* entrySlot = s22r34_current_slot();
    if (s_s22r34ExtendedActive && s_s22r32MultitaskActive && entrySlot &&
        (entrySlot->task.diagnosticKind == DiagnosticKind::TimerExtendedStateA ||
         entrySlot->task.diagnosticKind == DiagnosticKind::TimerExtendedStateB)) {
        if (!s22r34_validate_user_exit_entry(frame))
            s22r32_scheduler_fail("hardware-int80-entry-stack-observation", nullptr);
        ++entrySlot->kernelEntryCount;
        ++s_s22r34KernelEntryCount;
        serial::puts("[S22R34-ENTRY] task=0x"); serial::put_hex32(entrySlot->task.identity);
        serial::puts(" generation=0x"); serial::put_hex32(entrySlot->task.generation);
        serial::puts(" CR3=0x"); serial::put_hex64(arch::read_cr3() & kCr3AddressMask);
        serial::puts(" vector=0x80 IST=0 TSS.RSP0=0x");
        uint64_t stackBase = 0u, stackBytes = 0u, rsp0 = 0u;
        uint32_t identity = 0u, generation = 0u;
        if (!interrupts::current_user_entry_stack(&stackBase, &stackBytes, &rsp0,
                                                   &identity, &generation))
            s22r32_scheduler_fail("hardware-int80-entry-stack-lost", nullptr);
        serial::put_hex64(rsp0);
        serial::puts(" actual-frame=0x");
        serial::put_hex64(reinterpret_cast<uintptr_t>(frame));
        serial::puts(" active-RSP=0x"); serial::put_hex64(s22r31_current_rsp());
        serial::puts(" stack-owner=match supervisor-mapping=valid canary=valid ");
        serial::puts("return=KERNEL-CONTINUATION\n");
    }
#endif
#if defined(GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC)
    if (s_s22r32MultitaskActive && s_s22r33Scenario == S22R33Scenario::Cancel &&
        s_activeTask == &s_s22r32Tasks[0].task &&
        (s_activeTask->diagnosticKind == DiagnosticKind::TimerTermination
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
         || (s_s22r36ResourceLifecycleActive &&
             s_activeTask->diagnosticKind == DiagnosticKind::ProtectedResourceCancel)
#endif
        )) {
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
    return 0u;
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
    const bool protectedResourceFault =
#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
        s_s22r36ResourceLifecycleActive && task &&
        task->diagnosticKind == DiagnosticKind::ProtectedResourceFault;
#else
        false;
#endif
    if (s_s22r33Scenario != S22R33Scenario::Fault ||
        task != &s_s22r32Tasks[0].task || !frame ||
        (task->diagnosticKind != DiagnosticKind::PageFault &&
         !protectedResourceFault) ||
        task->terminalStatus != TerminalStatus::None ||
        task->state != amd64_protected_task::TaskState::Running ||
        s_s22r32SchedulerBusy || !s_s22r32MultitaskActive ||
        !s22r32_queue_valid()) return reject_user_fault("multitask-owner-or-scheduler-state");

#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
    if (protectedResourceFault) {
        const uint64_t* faultData = static_cast<const uint64_t*>(memory::task_frame_pointer(
            task->dataFrame, memory::FrameKind::TaskPrivateData, task->identity));
        if (!faultData || s_s22r36LifecycleExpectedHandle == 0u ||
            faultData[1] != s_s22r36LifecycleExpectedHandle || faultData[2] != 32u ||
            protected_resource_service::open_handle_count() != 2u) {
            return reject_user_fault("resource-fault-open-read-handle-state");
        }
    }
#endif

    S22R32TaskSlot& faulting = s_s22r32Tasks[0];
    S22R32TaskSlot& survivor = s_s22r32Tasks[1];
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    if (s_s22r34ExtendedActive &&
        (!s22r34_task_state_valid(faulting) || !faulting.processorStateSaved ||
         faulting.stateSaveCount == 0u || !s22r34_slot_resources_valid(faulting) ||
         !s22r34_task_state_valid(survivor))) {
        return reject_user_fault("multitask-fault-extended-state-or-stack-owner");
    }
#endif
    const amd64_multitask_scheduler::TaskHandle faultHandle = s22r32_handle_for(0u);
    const amd64_multitask_scheduler::TaskHandle survivorHandle = s22r32_handle_for(1u);
    const bool survivorReady = survivor.task.state == amd64_protected_task::TaskState::Ready &&
        survivor.task.terminalStatus == TerminalStatus::None &&
        amd64_multitask_scheduler::queue_contains(s_s22r32RunnableQueue, survivorHandle) &&
        amd64_multitask_scheduler::valid_survivor_progress(
            survivor.lastIterations, survivor.progressObservations, kS22R32WorkloadIterations) &&
        s22r32_task_resources_owned(survivor.task) &&
        amd64_multitask_scheduler::valid_saved_context({
            &survivor.context, survivor.task.identity, survivor.task.generation,
            survivor.task.state, survivor.task.addressSpace.rootPhysicalAddress,
            memory::kTaskUserCodeAddress, memory::kOwnedFrameBytes,
            memory::kTaskUserStackAddress, memory::kOwnedFrameBytes});
    if (amd64_multitask_scheduler::queue_contains(s_s22r32RunnableQueue, faultHandle) ||
        !survivorReady || !s22r32_task_resources_owned(*task)) {
        // Report only on rejection. Preserve the original fail-closed checks.
        const char* reason =
            amd64_multitask_scheduler::queue_contains(s_s22r32RunnableQueue, faultHandle) ? "fault-in-queue" :
            survivor.task.state != amd64_protected_task::TaskState::Ready ? "survivor-state" :
            survivor.task.terminalStatus != TerminalStatus::None ? "survivor-terminal" :
            !amd64_multitask_scheduler::queue_contains(s_s22r32RunnableQueue, survivorHandle) ? "survivor-queue" :
            survivor.lastIterations == 0u ? "survivor-no-progress" :
            survivor.lastIterations >= kS22R32WorkloadIterations ? "survivor-progress-range" :
            survivor.progressObservations == 0u ? "survivor-no-observations" :
            !s22r32_task_resources_owned(survivor.task) ? "survivor-resources" :
            !amd64_multitask_scheduler::valid_saved_context({
                &survivor.context, survivor.task.identity, survivor.task.generation,
                survivor.task.state, survivor.task.addressSpace.rootPhysicalAddress,
                memory::kTaskUserCodeAddress, memory::kOwnedFrameBytes,
                memory::kTaskUserStackAddress, memory::kOwnedFrameBytes}) ? "survivor-context" :
            "fault-resources";
        serial::puts("[CPL3-FAULT] predicate="); serial::puts(reason);
        serial::puts(" fault-id=0x"); serial::put_hex32(task->identity);
        serial::puts(" fault-generation=0x"); serial::put_hex32(task->generation);
        serial::puts(" survivor-id=0x"); serial::put_hex32(survivor.task.identity);
        serial::puts(" survivor-generation=0x"); serial::put_hex32(survivor.task.generation);
        serial::puts(" survivor-state=0x"); serial::put_hex8(static_cast<uint8_t>(survivor.task.state));
        serial::puts(" progress=0x"); serial::put_hex64(survivor.lastIterations);
        serial::puts(" observations=0x"); serial::put_hex64(survivor.progressObservations);
        serial::puts(" saved-rip=0x"); serial::put_hex64(survivor.context.interrupt.rip);
        serial::puts(" saved-cr3=0x"); serial::put_hex64(survivor.context.cr3);
        serial::putc('\n');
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
    if (!interrupts::set_kernel_fallback_entry_stack()) {
        serial::puts("[S22R33-FAULT] failure=kernel-fallback-rsp0\n");
        halt_forever();
    }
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
#if defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
#if defined(GXOS_ENABLE_S22R42_PROTECTED_WINDOWS)
    if (s_s22r42Slice) {
        S22R32TaskSlot* slot=s22r34_current_slot();
        if (!slot || !frame || !amd64_exception::normalized_frame_valid(*frame) ||
            (taskCr3 & kCr3AddressMask)!=(slot->task.addressSpace.rootPhysicalAddress & kCr3AddressMask) ||
            !amd64_protected_task::is_user_origin(frame->cs) ||
            !amd64_exception::preserve_fault_record(&slot->task.savedFault,slot->task.identity,
                                                   *frame,cr2,taskCr3) ||
            !transition_descriptor(slot->task,amd64_protected_task::TaskState::Faulted))
            return reject_user_fault("window-fault-ownership");
        slot->task.terminalStatus=TerminalStatus::Faulted;
        s_activeTask=nullptr;
        s_s22r42Slice=false;
        s_s22r32MultitaskActive=false;
        s_s22r30PreemptionActive=false;
        if (!interrupts::set_kernel_fallback_entry_stack()) halt_forever();
        arch::write_cr3(slot->task.kernelCr3);
        return slot->task.identity;
    }
#endif
    if (s_elfScenario == ElfScenario::Fault && s_elfFaultArmed && s_s22r32MultitaskActive) {
        S22R32TaskSlot& a = s_s22r32Tasks[0];
        S22R32TaskSlot& b = s_s22r32Tasks[1];
        if (!frame || s_activeTask != &a.task || s_s22r32CurrentSlot != 0u ||
            a.task.state != amd64_protected_task::TaskState::Running ||
            a.task.terminalStatus != TerminalStatus::None ||
            !amd64_exception::normalized_frame_valid(*frame) || frame->vector != 14u ||
            frame->errorCode != 4u || frame->rip != protected_elf::kCode + protected_elf::kGuardReadInstructionOffset ||
            frame->rsi != protected_elf::kGuard || frame->rcx != 1u ||
            cr2 != protected_elf::kGuard ||
            !amd64_protected_resource_syscall::valid_entry_origin(
                frame->cs, frame->userSs, frame->rip, frame->userRsp, frame->rflags & ~(1ull << 16)) ||
            frame->userRsp != a.task.expectedUserRsp ||
            (taskCr3 & kCr3AddressMask) != (a.task.addressSpace.rootPhysicalAddress & kCr3AddressMask) ||
            !s22r32_task_resources_owned(a.task) || !s22r32_task_resources_owned(b.task) ||
            b.task.state != amd64_protected_task::TaskState::Ready ||
            !amd64_multitask_scheduler::queue_contains(s_s22r32RunnableQueue, s22r32_handle_for(1u)) ||
            !s22r31_saved_lifecycle_continuation_valid() ||
            !amd64_exception::preserve_fault_record(&a.task.savedFault, a.task.identity, *frame, cr2, taskCr3))
            return reject_user_fault("elf-fault-ownership");
        a.task.terminalStatus = TerminalStatus::Faulted;
        if (!transition_descriptor(a.task, amd64_protected_task::TaskState::Faulted))
            return reject_user_fault("elf-fault-transition");
        a.context.valid = 0u;
        s_elfHandoff = true;
        s_activeTask = nullptr;
        s_s22r32CurrentSlot = 0xffu;
        s_s22r32MultitaskActive = false;
        s_s22r30PreemptionActive = false;
        if (!interrupts::set_kernel_fallback_entry_stack()) halt_forever();
        arch::write_cr3(a.task.kernelCr3);
        if (arch::read_cr3() != a.task.kernelCr3) halt_forever();
        serial::puts("[S22R38-FAULT] guard-read=verified task=0x"); serial::put_hex32(a.task.identity);
        serial::puts(" survivor=queued\n");
        return a.task.identity;
    }
#endif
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
