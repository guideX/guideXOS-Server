#pragma once

// .NET Support adapter for the shared S22R27 frame owner and private task
// address space (RECOVERY3-R3A).
//
// Main Integration and CPU Improvements own physical_frame_owner.{h,cpp} and
// task_address_space.{h,cpp}; this tree carries them byte-for-byte. This file
// owns only what differs on the recovered .NET kernel:
//
//  * The task-frame arena. BootInfo v1 has no TaskFrameArena fields, and the
//    production kernel image (0x00100000-__kernel_end) overlays the bootloader
//    identity window at 0x04000000-0x08000000, so allocator-owned frames have
//    no stable kernel mapping. The arena is therefore a page-aligned block of
//    the kernel image. The bootloader allocates the image as one EfiLoaderData
//    range and maps it linearly, so the block has a fixed supervisor mapping,
//    it is LoaderData in the real firmware map (the shared owner checks this
//    unchanged), and it is outside the .NET general frame ledger.
//  * The address-space platform: arena frames and the active kernel root are
//    the only physical pages it maps. It never writes EFER, CR3 or CR4.
//  * Task identity and generation. Frame-owner task identities are never
//    reused, and every handle carries a per-slot generation, so a stale handle
//    or a stale TaskAddressSpace copy cannot reach a later task's tables.
//
// No function here loads CR3, enters CPL3, installs a gate or arms TSS.RSP0.

#include <stdint.h>

#include "dotnet_task_arena_contract.h"
#include "physical_frame_owner.h"
#include "task_address_space.h"

namespace kernel {
namespace memory {
namespace dotnet_task_memory {

static const uint64_t kArenaPageBytes = 4096u;
static const uint64_t kArenaPageOffsetMask = kArenaPageBytes - 1u;
static const uint64_t kPageTableAddressMask = 0x000FFFFFFFFFF000ull;
// One task needs a root, three private tables, and code, data and stack.
static const uint32_t kMinimumArenaFrames = 8u;
// The port profile links a 2 MiB arena (512 frames).
static const uint32_t kPortArenaFrames = 512u;
static const uint32_t kMaxTaskMemorySlots = 4u;
// Frame-owner identities used by this adapter. They are monotonic and never
// reused; the range is distinct from Main's diagnostic task identities.
static const uint32_t kFirstTaskIdentity = 0x4E000001u;
static const uint32_t kMaxProtectedRanges = 16u;

enum class LayoutFault : uint8_t {
    None = 0,
    InvalidInput,
    ArenaMisaligned,
    ArenaSizeInvalid,
    ArenaOutsideKernelImage,
    ArenaOverlapsAccessWindow,
    PhysicalOverflow,
    ArenaOverlapsProtectedRange,
    ArenaInGeneralAllocator,
    TranslationMissing,
    TranslationLargePage,
    TranslationNotLinear,
    TranslationUserAccessible,
    TranslationNotWritable,
    PageTableUnreadable,
    PageTableInKernelImageSpan,
    PageTableInArena,
    KernelRootInvalid,
    KernelRootUserEntry,
    KernelRootWindowOccupied
};

struct ProtectedRange {
    uint64_t base;
    uint64_t bytes;
};

typedef const uint64_t* (*PageTableReader)(void* context, uint64_t physicalAddress);
typedef bool (*GeneralAllocatorMembership)(void* context, uint64_t physicalAddress);

struct ArenaLayoutInput {
    uint64_t kernelVirtualStart;      // __kernel_start
    uint64_t kernelVirtualEnd;        // __kernel_end
    uint64_t kernelPhysicalBase;      // BootInfo v1 KernelPhysicalBase
    uint64_t arenaVirtualBase;
    uint64_t arenaBytes;
    uint64_t accessWindowBase;        // address_space::physicalAccessWindowBase()
    uint64_t accessWindowEnd;         // whose leaf PTEs are rewritten at run time
    const ProtectedRange* protectedRanges; // physical ranges the arena must avoid
    uint32_t protectedRangeCount;
    uint64_t kernelRootPhysical;      // CR3 & address mask
    PageTableReader readTable;        // live kernel: identity, as address_space.cpp
    GeneralAllocatorMembership inGeneralAllocator;
    void* context;
};

struct ArenaLayout {
    uint64_t virtualBase;
    uint64_t physicalBase;
    uint64_t bytes;
    uint32_t frames;
    uint64_t kernelRootPhysical;
    uint64_t* kernelRootPointer;
    uint32_t tablePagesChecked;
};

LayoutFault validate_arena_layout(const ArenaLayoutInput& input, ArenaLayout* outLayout);
const char* layout_fault_name(LayoutFault fault);

// The platform mapper. Context is a const ArenaLayout*. Arena frames map to
// their kernel-image addresses; the kernel root maps to the pointer recorded
// at validation; every other physical address is refused (nullptr). Shared
// kernel-half tables are therefore never dereferenced: their protection is
// proven at the PML4 entry (U/S=0), see verify_kernel_half().
void* map_arena_or_kernel_root(void* context, uint64_t physicalAddress);

enum class TaskMemoryStatus : uint8_t {
    Ok = 0,
    NotInitialized,
    AlreadyInitialized,
    InvalidArgument,
    FrameOwnerRejected,
    StaleHandle,
    NoFreeSlot,
    IdentityExhausted,
    GenerationExhausted,
    AddressSpaceFailure,
    FrameAllocationFailure,
    MappingFailure,
    TeardownFailure,
    AccountingMismatch,
    KernelHalfMismatch,
    KernelRootChanged,
    // RECOVERY3-R3B1: appended so earlier values keep their numbers.
    BudgetExceeded,
    LifecycleMismatch,
    // RECOVERY3-R3B2: task-owned managed arena.
    ArenaInvalid,
    ArenaOwnerMismatch,
    ArenaNotContiguous,
    ArenaNotZero,
    ArenaInUse,
    ArenaLeaseMismatch,
    ArenaReferenced
};

struct TaskMemoryHandle {
    uint32_t slot;
    uint32_t generation;
};

struct TaskMemoryEnvironment {
    ArenaLayout layout;               // from validate_arena_layout()
    const void* memoryMapBytes;       // real firmware map (BootInfo v1)
    uint64_t memoryMapPhysicalAddress;
    uint64_t memoryMapEntryCount;
    uint64_t memoryMapDescriptorSize;
    AddressSpacePlatform platform;    // context must point at 'layout' storage
};

struct TaskMemoryDiagnostics {
    FrameStatus lastFrameStatus;
    AddressSpaceStatus lastAddressStatus;
    uint32_t liveTasks;
    uint32_t nextIdentity;
};

// Binds the validated arena to the shared frame owner exactly once. The
// environment is copied; the platform context is re-pointed at the copy.
TaskMemoryStatus initialize_task_memory(const TaskMemoryEnvironment& environment);
bool task_memory_initialized();
const AddressSpacePlatform* task_memory_platform();

TaskMemoryStatus create_task_memory(TaskMemoryHandle* outHandle);
TaskMemoryStatus map_task_page(TaskMemoryHandle handle, uint64_t virtualAddress,
                               FrameKind kind, uint64_t* outPhysicalAddress);
TaskMemoryStatus query_task_page(TaskMemoryHandle handle, uint64_t virtualAddress,
                                 MappingPermissions* outPermissions);
TaskMemoryStatus verify_task_page_access(TaskMemoryHandle handle, uint64_t virtualAddress,
                                         UserAccess access);
// Every PML4 entry except the private window equals the kernel root's and is
// supervisor-only; the private window entry is absent or a task-owned table.
TaskMemoryStatus verify_kernel_half(TaskMemoryHandle handle);
TaskMemoryStatus task_identity(TaskMemoryHandle handle, uint32_t* outTaskId,
                               uint64_t* outRootPhysical);
TaskMemoryStatus destroy_task_memory(TaskMemoryHandle handle);
void get_task_memory_diagnostics(TaskMemoryDiagnostics* outDiagnostics);

// RECOVERY3-R3B1 per-task frame budget. Every frame a task owns (its root,
// its private page tables and its leaf pages) counts against one budget of
// arena frames / kMaxTaskMemorySlots, fixed at initialization, so one task can
// never take the frames another slot needs. map_task_page() computes the exact
// frames a mapping needs (one leaf plus each missing private table) before it
// allocates anything and refuses with BudgetExceeded, allocating nothing.
TaskMemoryStatus task_memory_usage(TaskMemoryHandle handle, uint32_t* outOwnedFrames,
                                   uint32_t* outBudgetFrames);
uint32_t task_frame_budget();

struct TaskMemoryFixtureReport {
    TaskMemoryStatus status;
    uint32_t cyclesCompleted;
    uint32_t mappingsCreated;
    uint32_t pageTableFramesPeak;
    bool codeReadExecuteOnly;
    bool dataReadWriteNoExecute;
    bool stackReadWriteNoExecute;
    bool guardPageAbsent;
    bool kernelHalfSupervisor;
    bool kernelRootUnchanged;
    bool accountingReturnedToBaseline;
};

// Builds, checks and destroys code/data/guard/stack task roots 'cycles'
// times. It never activates a root.
TaskMemoryStatus run_task_memory_fixture(uint32_t cycles, TaskMemoryFixtureReport* outReport);

// RECOVERY3-R3B1 lifecycle fixture. A sentinel task S stays live for the whole
// run. Each cycle creates task A, maps code, data and stack, writes a
// deterministic pattern through the frame owner's kernel mapping and reads it
// back, proves A's root is not the active CR3, destroys A, proves every frame
// A owned is Free and all-zero (read through the arena mapping, not counted),
// proves every A handle and frame-owner lookup is refused, then creates task
// B, proves its pages are fresh (zero) and B-owned, that A's old frames are
// reused under B's identity where the allocator chose them, and that S's
// pattern and ownership are unchanged. Cycle 0 also fills B to its budget and
// proves the next mapping is refused with nothing allocated, and builds an
// incomplete task (startup stopped after the code page) and reclaims it.
// Memory is written by the kernel through the arena mapping; no task root is
// ever loaded and nothing executes at CPL3.
struct TaskLifecycleReport {
    TaskMemoryStatus status;
    uint32_t cyclesCompleted;
    uint32_t failedCycle;           // valid when status != Ok
    uint32_t failedCheck;           // 1-based check number within the cycle
    uint32_t firstTaskA;            // identities of cycle 0
    uint32_t firstTaskB;
    uint32_t sentinelTask;
    uint32_t budgetFrames;
    uint32_t budgetFilledFrames;    // frames B owned when refused (cycle 0)
    uint32_t patternWordsVerified;
    uint32_t reclaimedFramesScrubbed;
    uint32_t framesReusedByB;       // A frames handed to B (reuse evidence)
    uint32_t staleRefusals;
    bool ownershipVerified;         // M3/M9
    bool contentsVerified;          // M4
    bool quiescedBeforeReclaim;     // M6
    bool reclaimed;                 // M7
    bool staleRejected;             // M10
    bool budgetEnforced;
    bool incompleteStartupReclaimed;
    bool sentinelIntact;
    bool kernelRootUnchanged;
    bool accountingReturnedToBaseline;
};

TaskMemoryStatus run_task_lifecycle_fixture(uint32_t cycles, TaskLifecycleReport* outReport);
const char* task_memory_status_name(TaskMemoryStatus status);

// RECOVERY3-R3B2 task-owned arena. An arena is a run of the owning task's own
// private data frames: allocated by map_task_page(), charged to the task's
// budget, mapped read/write no-execute in the task's private window, and
// returned (zeroed) by destroy_task_memory() like every other leaf. There is
// no second allocator. A runtime that executes under the kernel root uses the
// frames through the supervisor mapping, so they must also be contiguous
// there; a fragmented run is refused, never patched up.
//
// Ownership and use are separate. 'Bound' means a runtime holds raw pointers
// into the arena under a lease. While bound, the owner cannot be destroyed:
// losing the native owner does not prove the runtime stopped using the memory.
// unbind_task_arena() needs positive evidence on every ArenaQuiescence field.
static const uint64_t kTaskArenaVirtualBase = kTaskUserWindowBase + 0x100000u;
static const uint64_t kManagedArenaBytes = 64u * 1024u;

enum class TaskArenaState : uint8_t {
    None = 0,
    Incomplete, // allocation stopped part way; reclaimable, never bindable
    Allocated,
    Bound
};

struct TaskArenaDescriptor {
    TaskMemoryHandle owner;
    uint32_t taskId;
    TaskArenaState state;
    uint32_t lease;             // nonzero only while Bound; never reused
    uint32_t alignment;
    uint32_t pageBytes;
    uint32_t pageCount;         // bytes / kArenaPageBytes
    uint64_t bytes;
    uint64_t taskVirtualBase;   // in the owner's private window
    uint64_t kernelVirtualBase; // supervisor alias of the same frames
    uint64_t physicalBase;
};

struct ArenaQuiescence {
    bool managedReturned;            // no managed frame is on any stack
    bool transitionFramesBalanced;   // reverse-P/Invoke frames are unwound
    bool runtimeShutdownCompleted;   // the runtime was shut down or detached
    bool referenceCensusComplete;    // every place a pointer may live was read
    uint32_t outstandingReferences;  // pointers into the arena still found
};

// 'bytes' is a whole number of pages, 'taskVirtualBase' is page aligned and
// the run lies in one private page table. 'alignment' is a power of two of at
// most a page. The full frame cost is checked against the budget first.
TaskMemoryStatus allocate_task_arena(TaskMemoryHandle handle, uint64_t taskVirtualBase,
                                     uint64_t bytes, uint32_t alignment,
                                     TaskArenaDescriptor* outDescriptor);
TaskMemoryStatus query_task_arena(TaskMemoryHandle handle, TaskArenaDescriptor* outDescriptor);
// Every page: frame owned by the task as mapped private data, translated by
// the task root to the expected frame, read/write and not executable.
TaskMemoryStatus verify_task_arena(TaskMemoryHandle handle);
TaskMemoryStatus verify_task_arena_zero(TaskMemoryHandle handle);
TaskMemoryStatus bind_task_arena(TaskMemoryHandle handle, uint32_t taskId,
                                 uint64_t kernelVirtualBase, uint64_t bytes,
                                 uint32_t alignment, uint32_t* outLease);
TaskMemoryStatus unbind_task_arena(TaskMemoryHandle handle, uint32_t lease,
                                   const ArenaQuiescence& evidence);
// Counts aligned 64-bit words in [words, words+count) whose value lies in the
// arena or equals its end (an allocation limit is a reference to the arena).
TaskMemoryStatus count_arena_references(TaskMemoryHandle handle, const uint64_t* words,
                                        uint64_t count, uint32_t* inOutReferences);

// RECOVERY3-R3B2 managed-arena session: the native half of one managed
// fixture run. begin() builds sentinel S and task A, A's record page and
// arena, and binds the arena. finish() checks what managed code left behind
// through A's own frames, evaluates teardown, and, with A retained, proves
// native arena reuse on a separate never-bound arena and a fresh task B.
struct TaskArenaSession {
    bool active;
    TaskMemoryHandle sentinel;
    uint32_t sentinelTask;
    uint64_t sentinelData;
    TaskMemoryHandle taskA;
    uint32_t taskAId;
    uint64_t recordPhysical;
    void* record;               // supervisor alias of A's record page
    TaskArenaDescriptor arena;  // A's arena, bound
    uint32_t ownedFrames;
    uint32_t budgetFrames;
};

struct TaskArenaExecution {
    int32_t managedReturn;
    bool managedReturned;
    bool transitionFramesBalanced;
    uint64_t allocationCursor;  // runtime allocation context after return
    uint64_t allocationLimit;
    uint64_t imageBase;         // managed image span (type descriptors)
    uint64_t imageBytes;
    uint32_t outstandingReferences;
};

struct TaskArenaSessionReport {
    TaskMemoryStatus status;
    uint32_t failedCheck;       // 1-based, 0 on success
    bool managedVerified;       // M6-M9
    uint32_t objectsVerified;
    uint32_t consumedBytes;
    uint32_t checksum;
    TaskMemoryStatus unbindDecision;   // M10: expected ArenaReferenced
    TaskMemoryStatus destroyDecision;  // M10: expected ArenaInUse
    bool arenaReclaimed;        // M11: only ever true after an accepted unbind
    uint32_t nativeTask;
    bool nativeArenaReclaimed;  // free and zero, never runtime-bound
    uint32_t taskB;
    uint32_t framesReusedByB;
    bool taskBFresh;            // M12
    uint32_t staleRefusals;     // M13
    bool budgetEnforced;
    bool sentinelIntact;
    bool arenaRetained;         // A still live, bound, contents unchanged
    uint32_t retainedFrames;
    bool kernelRootUnchanged;
};

TaskMemoryStatus begin_task_arena_session(TaskArenaSession* outSession);
// The runtime-side binding for a begun session (dotnet_task_arena_contract.h).
void make_task_arena_binding(const TaskArenaSession& session,
                             guidexos_nativeaot_task_arena_binding* outBinding);
TaskMemoryStatus finish_task_arena_session(TaskArenaSession* session,
                                           const TaskArenaExecution& execution,
                                           TaskArenaSessionReport* outReport);
// Failure before managed code was entered: nothing holds a pointer, so A and
// S are destroyed. Refused (ArenaInUse) once 'managedEntered' is true.
TaskMemoryStatus abandon_task_arena_session(TaskArenaSession* session, bool managedEntered);

#if defined(GXOS_DOTNET_TASK_MEMORY_HOSTED_TEST)
// Hosted regression only: reach the exhaustion paths without 2^32 cycles.
void test_set_slot_generation(uint32_t slot, uint32_t generation);
void test_set_next_identity(uint32_t identity);
// Drops a slot the regression stranded on purpose (its frames recovered).
void test_abandon_slot(uint32_t slot);
#endif

#if defined(GXOS_ENABLE_TASK_ADDRESS_SPACE_PORT)
// Port-profile boot hook (dotnet_task_memory_platform.cpp). Validates the
// linked arena against BootInfo v1, the firmware map, the live kernel page
// tables and the general frame ledger, binds the shared frame owner, runs the
// fixture and reports. A failure disables the port; nothing halts.
bool initialize_task_memory_port(const void* bootInfo);
// RECOVERY3-R3B2 serial evidence for one session.
void report_task_arena_begin(TaskMemoryStatus status, const TaskArenaSession& session);
void report_task_arena_finish(const TaskArenaSession& session,
                              const TaskArenaExecution& execution,
                              const TaskArenaSessionReport& report);
#endif

} // namespace dotnet_task_memory
} // namespace memory
} // namespace kernel
