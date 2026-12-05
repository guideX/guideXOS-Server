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
// address_space.cpp rewrites the PTEs of this kernel virtual range as its
// short-lived physical-page access window. Arena pages must not live there.
static const uint64_t kPhysicalAccessWindowBase = 0x07F00000ull;
static const uint64_t kPhysicalAccessWindowEnd = 0x08000000ull;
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
    uint64_t accessWindowBase;
    uint64_t accessWindowEnd;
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
    KernelRootChanged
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
const char* task_memory_status_name(TaskMemoryStatus status);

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
#endif

} // namespace dotnet_task_memory
} // namespace memory
} // namespace kernel
