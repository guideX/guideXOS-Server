// .NET Support adapter for the shared frame owner and private task address
// space (RECOVERY3-R3A). Hostable: no inline assembly and no kernel globals.
// The kernel-only glue is dotnet_task_memory_platform.cpp.

#include "include/kernel/dotnet_task_memory.h"

namespace kernel {
namespace memory {
namespace dotnet_task_memory {
namespace {

static const uint64_t kPresent = 1ull << 0;
static const uint64_t kWritable = 1ull << 1;
static const uint64_t kUser = 1ull << 2;
static const uint64_t kLargePage = 1ull << 7;
static const uint64_t kNoExecute = 1ull << 63;
static const uint32_t kEntries = 512u;
static const uint64_t kPhysicalLimit = 1ull << 52;

struct Slot {
    bool live;
    bool retired;
    uint32_t generation;
    uint32_t taskId;
    TaskAddressSpace space;
};

struct DomainState {
    bool initialized;
    bool identityExhausted;
    uint32_t nextIdentity;
    TaskMemoryEnvironment environment;
    Slot slots[kMaxTaskMemorySlots];
    FrameStatus lastFrameStatus;
    AddressSpaceStatus lastAddressStatus;
};

static DomainState s_domain;
static uint64_t s_rootSnapshot[kEntries];

static bool add_overflows(uint64_t left, uint64_t right)
{
    return left > UINT64_MAX - right;
}

static bool ranges_overlap(uint64_t firstBase, uint64_t firstBytes,
                           uint64_t secondBase, uint64_t secondBytes)
{
    if (firstBytes == 0u || secondBytes == 0u) return false;
    if (add_overflows(firstBase, firstBytes) || add_overflows(secondBase, secondBytes)) {
        return true;
    }
    return firstBase < secondBase + secondBytes && secondBase < firstBase + firstBytes;
}

static bool page_aligned(uint64_t value)
{
    return (value & kArenaPageOffsetMask) == 0u;
}

static bool accounting_equal(const FrameAccounting& a, const FrameAccounting& b)
{
    return a.capacityFrames == b.capacityFrames && a.freeFrames == b.freeFrames &&
           a.reservedFrames == b.reservedFrames && a.kernelOwnedFrames == b.kernelOwnedFrames &&
           a.sharedKernelFrames == b.sharedKernelFrames && a.taskDataFrames == b.taskDataFrames &&
           a.taskCodeFrames == b.taskCodeFrames && a.taskStackFrames == b.taskStackFrames &&
           a.pageTableFrames == b.pageTableFrames && a.mappedTaskFrames == b.mappedTaskFrames;
}

static bool task_leaf_kind(FrameKind kind)
{
    return kind == FrameKind::TaskPrivateCode || kind == FrameKind::TaskPrivateData ||
           kind == FrameKind::TaskPrivateStack;
}

// A page-table page is read through its identity address in the live kernel.
// That address is unusable when the kernel image overlays it.
static LayoutFault check_table_location(const ArenaLayoutInput& input,
                                        uint64_t tablePhysical,
                                        uint64_t arenaPhysical)
{
    if (tablePhysical == 0u || !page_aligned(tablePhysical) ||
        (tablePhysical & ~kPageTableAddressMask) != 0u) {
        return LayoutFault::PageTableUnreadable;
    }
    if (ranges_overlap(tablePhysical, kArenaPageBytes, input.kernelVirtualStart,
                       input.kernelVirtualEnd - input.kernelVirtualStart)) {
        return LayoutFault::PageTableInKernelImageSpan;
    }
    if (ranges_overlap(tablePhysical, kArenaPageBytes, arenaPhysical, input.arenaBytes)) {
        return LayoutFault::PageTableInArena;
    }
    return LayoutFault::None;
}

static LayoutFault check_translation(const ArenaLayoutInput& input,
                                     const uint64_t* root,
                                     uint64_t virtualAddress,
                                     uint64_t expectedPhysical,
                                     uint64_t arenaPhysical,
                                     uint32_t* tableReads)
{
    const uint64_t indices[4] = {(virtualAddress >> 39) & 0x1FFu,
                                 (virtualAddress >> 30) & 0x1FFu,
                                 (virtualAddress >> 21) & 0x1FFu,
                                 (virtualAddress >> 12) & 0x1FFu};
    const uint64_t* table = root;
    for (uint32_t level = 0; level < 4u; ++level) {
        const uint64_t entry = table[indices[level]];
        if ((entry & kPresent) == 0u) return LayoutFault::TranslationMissing;
        if ((entry & kUser) != 0u) return LayoutFault::TranslationUserAccessible;
        if ((entry & kWritable) == 0u) return LayoutFault::TranslationNotWritable;
        const uint64_t next = entry & kPageTableAddressMask;
        if (level == 3u) {
            return next == expectedPhysical ? LayoutFault::None
                                            : LayoutFault::TranslationNotLinear;
        }
        if ((entry & kLargePage) != 0u) return LayoutFault::TranslationLargePage;
        const LayoutFault location = check_table_location(input, next, arenaPhysical);
        if (location != LayoutFault::None) return location;
        table = input.readTable(input.context, next);
        if (!table) return LayoutFault::PageTableUnreadable;
        ++*tableReads;
    }
    return LayoutFault::TranslationMissing;
}

static bool resolve(TaskMemoryHandle handle, Slot** outSlot)
{
    if (!s_domain.initialized || handle.slot >= kMaxTaskMemorySlots ||
        handle.generation == 0u) {
        return false;
    }
    Slot& slot = s_domain.slots[handle.slot];
    if (!slot.live || slot.generation != handle.generation || slot.taskId == 0u ||
        !slot.space.initialized) {
        return false;
    }
    *outSlot = &slot;
    return true;
}

static const AddressSpacePlatform& platform()
{
    return s_domain.environment.platform;
}

static uint64_t* kernel_root_pointer()
{
    return static_cast<uint64_t*>(platform().mapPhysicalAddress(
        platform().context, s_domain.environment.layout.kernelRootPhysical));
}

static TaskMemoryStatus verify_slot_kernel_half(const Slot& slot)
{
    const uint64_t* kernelRoot = kernel_root_pointer();
    const uint64_t* taskRoot = static_cast<const uint64_t*>(task_frame_pointer(
        slot.space.rootPhysicalAddress, FrameKind::PageTableStorage, slot.taskId));
    if (!kernelRoot || !taskRoot || kernelRoot == taskRoot) {
        return TaskMemoryStatus::KernelHalfMismatch;
    }
    if (kernelRoot[kTaskUserPml4Index] != 0u) return TaskMemoryStatus::KernelHalfMismatch;
    for (uint32_t i = 0; i < kEntries; ++i) {
        const uint64_t entry = taskRoot[i];
        if (i == kTaskUserPml4Index) {
            if (entry == 0u) continue;
            if ((entry & (kPresent | kUser | kWritable)) != (kPresent | kUser | kWritable) ||
                (entry & (kLargePage | kNoExecute)) != 0u) {
                return TaskMemoryStatus::KernelHalfMismatch;
            }
            FrameInfo info{};
            if (query_frame(entry & kPageTableAddressMask, &info) != FrameStatus::Ok ||
                info.kind != FrameKind::PageTableStorage || info.taskId != slot.taskId ||
                info.mapped) {
                return TaskMemoryStatus::KernelHalfMismatch;
            }
            continue;
        }
        // An entry with U/S=0 makes its whole 512 GiB slot supervisor-only,
        // whatever the shared lower levels say (effective U/S is the AND).
        if (entry != kernelRoot[i] ||
            ((entry & kPresent) != 0u && (entry & kUser) != 0u)) {
            return TaskMemoryStatus::KernelHalfMismatch;
        }
    }
    return TaskMemoryStatus::Ok;
}

static void consume_identity()
{
    if (s_domain.nextIdentity == UINT32_MAX) {
        s_domain.identityExhausted = true;
        s_domain.nextIdentity = 0u;
        return;
    }
    ++s_domain.nextIdentity;
}

static void snapshot_root(const uint64_t* root)
{
    for (uint32_t i = 0; i < kEntries; ++i) s_rootSnapshot[i] = root[i];
}

static bool root_matches_snapshot(const uint64_t* root)
{
    for (uint32_t i = 0; i < kEntries; ++i) {
        if (root[i] != s_rootSnapshot[i]) return false;
    }
    return true;
}

} // namespace

LayoutFault validate_arena_layout(const ArenaLayoutInput& input, ArenaLayout* outLayout)
{
    if (!outLayout) return LayoutFault::InvalidInput;
    *outLayout = ArenaLayout{};
    if (!input.readTable || !input.inGeneralAllocator ||
        input.protectedRangeCount > kMaxProtectedRanges ||
        (input.protectedRangeCount != 0u && !input.protectedRanges) ||
        input.kernelVirtualStart == 0u || input.kernelVirtualEnd <= input.kernelVirtualStart ||
        !page_aligned(input.kernelVirtualStart) ||
        input.kernelPhysicalBase == 0u || !page_aligned(input.kernelPhysicalBase) ||
        input.accessWindowEnd <= input.accessWindowBase ||
        !page_aligned(input.accessWindowBase) || !page_aligned(input.accessWindowEnd)) {
        return LayoutFault::InvalidInput;
    }
    if (!page_aligned(input.arenaVirtualBase) || !page_aligned(input.arenaBytes)) {
        return LayoutFault::ArenaMisaligned;
    }
    const uint64_t frames = input.arenaBytes / kArenaPageBytes;
    if (frames < kMinimumArenaFrames || frames > kMaxTaskArenaFrames) {
        return LayoutFault::ArenaSizeInvalid;
    }
    if (add_overflows(input.arenaVirtualBase, input.arenaBytes) ||
        input.arenaVirtualBase < input.kernelVirtualStart ||
        input.arenaVirtualBase + input.arenaBytes > input.kernelVirtualEnd) {
        return LayoutFault::ArenaOutsideKernelImage;
    }
    if (ranges_overlap(input.arenaVirtualBase, input.arenaBytes, input.accessWindowBase,
                       input.accessWindowEnd - input.accessWindowBase)) {
        return LayoutFault::ArenaOverlapsAccessWindow;
    }
    const uint64_t offset = input.arenaVirtualBase - input.kernelVirtualStart;
    if (add_overflows(input.kernelPhysicalBase, offset)) return LayoutFault::PhysicalOverflow;
    const uint64_t arenaPhysical = input.kernelPhysicalBase + offset;
    if (arenaPhysical >= kPhysicalLimit || input.arenaBytes > kPhysicalLimit - arenaPhysical) {
        return LayoutFault::PhysicalOverflow;
    }
    for (uint32_t i = 0; i < input.protectedRangeCount; ++i) {
        if (ranges_overlap(arenaPhysical, input.arenaBytes, input.protectedRanges[i].base,
                           input.protectedRanges[i].bytes)) {
            return LayoutFault::ArenaOverlapsProtectedRange;
        }
    }
    for (uint64_t i = 0; i < frames; ++i) {
        if (input.inGeneralAllocator(input.context, arenaPhysical + i * kArenaPageBytes)) {
            return LayoutFault::ArenaInGeneralAllocator;
        }
    }

    const uint64_t rootPhysical = input.kernelRootPhysical;
    if (rootPhysical == 0u || !page_aligned(rootPhysical) ||
        (rootPhysical & ~kPageTableAddressMask) != 0u) {
        return LayoutFault::KernelRootInvalid;
    }
    LayoutFault fault = check_table_location(input, rootPhysical, arenaPhysical);
    if (fault != LayoutFault::None) return fault;
    const uint64_t* root = input.readTable(input.context, rootPhysical);
    if (!root || !page_aligned(reinterpret_cast<uintptr_t>(root))) {
        return LayoutFault::PageTableUnreadable;
    }
    for (uint32_t i = 0; i < kEntries; ++i) {
        if ((root[i] & kPresent) != 0u && (root[i] & kUser) != 0u) {
            return LayoutFault::KernelRootUserEntry;
        }
    }
    if (root[kTaskUserPml4Index] != 0u) return LayoutFault::KernelRootWindowOccupied;

    uint32_t tableReads = 0u;
    for (uint64_t i = 0; i < frames; ++i) {
        fault = check_translation(input, root, input.arenaVirtualBase + i * kArenaPageBytes,
                                  arenaPhysical + i * kArenaPageBytes, arenaPhysical,
                                  &tableReads);
        if (fault != LayoutFault::None) return fault;
    }

    outLayout->virtualBase = input.arenaVirtualBase;
    outLayout->physicalBase = arenaPhysical;
    outLayout->bytes = input.arenaBytes;
    outLayout->frames = static_cast<uint32_t>(frames);
    outLayout->kernelRootPhysical = rootPhysical;
    outLayout->kernelRootPointer = const_cast<uint64_t*>(root);
    outLayout->tablePagesChecked = tableReads;
    return LayoutFault::None;
}

void* map_arena_or_kernel_root(void* context, uint64_t physicalAddress)
{
    const ArenaLayout* layout = static_cast<const ArenaLayout*>(context);
    if (!layout || layout->frames == 0u || !page_aligned(physicalAddress)) return nullptr;
    if (physicalAddress >= layout->physicalBase &&
        physicalAddress - layout->physicalBase < layout->bytes) {
        return reinterpret_cast<void*>(static_cast<uintptr_t>(
            layout->virtualBase + (physicalAddress - layout->physicalBase)));
    }
    if (physicalAddress == layout->kernelRootPhysical) return layout->kernelRootPointer;
    return nullptr;
}

TaskMemoryStatus initialize_task_memory(const TaskMemoryEnvironment& environment)
{
    if (s_domain.initialized) return TaskMemoryStatus::AlreadyInitialized;
    const ArenaLayout& layout = environment.layout;
    const AddressSpacePlatform& p = environment.platform;
    if (layout.frames < kMinimumArenaFrames || layout.frames > kMaxTaskArenaFrames ||
        layout.bytes != static_cast<uint64_t>(layout.frames) * kArenaPageBytes ||
        !page_aligned(layout.virtualBase) || !page_aligned(layout.physicalBase) ||
        !layout.kernelRootPointer || layout.kernelRootPhysical == 0u ||
        !environment.memoryMapBytes ||
        !p.mapPhysicalAddress || !p.readCurrentCr3 || !p.ensureNxEnabled ||
        !p.supportsSafeTlbInvalidation || !p.invalidatePage ||
        !p.enterCriticalSection || !p.leaveCriticalSection) {
        return TaskMemoryStatus::InvalidArgument;
    }
    // One owner per arena: refuse a frame owner bound by someone else.
    if (frame_owner_initialized()) return TaskMemoryStatus::AlreadyInitialized;

    s_domain = DomainState{};
    s_domain.environment = environment;
    s_domain.environment.platform.context = &s_domain.environment.layout;

    FrameOwnerConfig config{};
    config.memoryMapBytes = environment.memoryMapBytes;
    config.memoryMapPhysicalAddress = environment.memoryMapPhysicalAddress;
    config.memoryMapEntryCount = environment.memoryMapEntryCount;
    config.memoryMapDescriptorSize = environment.memoryMapDescriptorSize;
    config.taskArenaPhysicalBase = layout.physicalBase;
    config.taskArenaBytes = layout.bytes;
    config.mapPhysicalAddress = p.mapPhysicalAddress;
    config.mapperContext = &s_domain.environment.layout;
    config.enterCriticalSection = p.enterCriticalSection;
    config.leaveCriticalSection = p.leaveCriticalSection;
    const FrameStatus status = initialize_frame_owner(config);
    s_domain.lastFrameStatus = status;
    if (status != FrameStatus::Ok) {
        const FrameStatus keep = status;
        s_domain = DomainState{};
        s_domain.lastFrameStatus = keep;
        return TaskMemoryStatus::FrameOwnerRejected;
    }

    FrameAccounting accounting{};
    get_frame_accounting(&accounting);
    if (accounting.capacityFrames != layout.frames || accounting.freeFrames != layout.frames) {
        // The owner is bound but the domain stays closed.
        return TaskMemoryStatus::AccountingMismatch;
    }
    s_domain.nextIdentity = kFirstTaskIdentity;
    s_domain.initialized = true;
    return TaskMemoryStatus::Ok;
}

bool task_memory_initialized()
{
    return s_domain.initialized;
}

const AddressSpacePlatform* task_memory_platform()
{
    return s_domain.initialized ? &s_domain.environment.platform : nullptr;
}

TaskMemoryStatus create_task_memory(TaskMemoryHandle* outHandle)
{
    if (!s_domain.initialized) return TaskMemoryStatus::NotInitialized;
    if (!outHandle) return TaskMemoryStatus::InvalidArgument;
    outHandle->slot = 0u;
    outHandle->generation = 0u;
    if (s_domain.identityExhausted) return TaskMemoryStatus::IdentityExhausted;

    uint32_t chosen = kMaxTaskMemorySlots;
    bool anyUsable = false;
    for (uint32_t i = 0; i < kMaxTaskMemorySlots; ++i) {
        Slot& slot = s_domain.slots[i];
        if (!slot.retired && slot.generation == UINT32_MAX && !slot.live) slot.retired = true;
        if (slot.retired) continue;
        anyUsable = true;
        if (!slot.live && chosen == kMaxTaskMemorySlots) chosen = i;
    }
    if (!anyUsable) return TaskMemoryStatus::GenerationExhausted;
    if (chosen == kMaxTaskMemorySlots) return TaskMemoryStatus::NoFreeSlot;

    const uint64_t root = platform().readCurrentCr3(platform().context) & kPageTableAddressMask;
    if (root != s_domain.environment.layout.kernelRootPhysical) {
        return TaskMemoryStatus::KernelRootChanged;
    }

    FrameAccounting before{};
    get_frame_accounting(&before);
    const uint32_t taskId = s_domain.nextIdentity;
    consume_identity(); // Identities are never reused, even after a failure.

    Slot& slot = s_domain.slots[chosen];
    TaskAddressSpace space{};
    const AddressSpaceStatus status = create_task_address_space(&space, taskId, root, platform());
    s_domain.lastAddressStatus = status;
    if (status != AddressSpaceStatus::Ok) {
        FrameAccounting after{};
        get_frame_accounting(&after);
        return accounting_equal(before, after) ? TaskMemoryStatus::AddressSpaceFailure
                                               : TaskMemoryStatus::AccountingMismatch;
    }
    slot.space = space;
    slot.taskId = taskId;
    ++slot.generation;
    slot.live = true;

    const TaskMemoryStatus kernelHalf = verify_slot_kernel_half(slot);
    if (kernelHalf != TaskMemoryStatus::Ok) {
        if (destroy_task_address_space(&slot.space, platform()) == AddressSpaceStatus::Ok) {
            slot.live = false;
            slot.taskId = 0u;
        }
        return kernelHalf;
    }
    outHandle->slot = chosen;
    outHandle->generation = slot.generation;
    return TaskMemoryStatus::Ok;
}

TaskMemoryStatus map_task_page(TaskMemoryHandle handle, uint64_t virtualAddress,
                               FrameKind kind, uint64_t* outPhysicalAddress)
{
    if (outPhysicalAddress) *outPhysicalAddress = 0u;
    if (!s_domain.initialized) return TaskMemoryStatus::NotInitialized;
    Slot* slot = nullptr;
    if (!resolve(handle, &slot)) return TaskMemoryStatus::StaleHandle;
    if (!task_leaf_kind(kind)) return TaskMemoryStatus::InvalidArgument;

    uint64_t physical = 0u;
    const FrameStatus frameStatus = allocate_task_frame(kind, slot->taskId, &physical);
    s_domain.lastFrameStatus = frameStatus;
    if (frameStatus != FrameStatus::Ok) return TaskMemoryStatus::FrameAllocationFailure;

    const AddressSpaceStatus status = map_task_frame(&slot->space, virtualAddress,
                                                     physical, platform());
    s_domain.lastAddressStatus = status;
    if (status != AddressSpaceStatus::Ok) {
        const FrameStatus release = release_task_frame(physical, kind, slot->taskId);
        s_domain.lastFrameStatus = release;
        return release == FrameStatus::Ok ? TaskMemoryStatus::MappingFailure
                                          : TaskMemoryStatus::TeardownFailure;
    }
    if (outPhysicalAddress) *outPhysicalAddress = physical;
    return TaskMemoryStatus::Ok;
}

TaskMemoryStatus query_task_page(TaskMemoryHandle handle, uint64_t virtualAddress,
                                 MappingPermissions* outPermissions)
{
    if (!s_domain.initialized) return TaskMemoryStatus::NotInitialized;
    Slot* slot = nullptr;
    if (!resolve(handle, &slot)) return TaskMemoryStatus::StaleHandle;
    if (!outPermissions) return TaskMemoryStatus::InvalidArgument;
    const AddressSpaceStatus status = query_task_mapping(&slot->space, virtualAddress,
                                                         outPermissions, platform());
    s_domain.lastAddressStatus = status;
    return status == AddressSpaceStatus::Ok ? TaskMemoryStatus::Ok
                                            : TaskMemoryStatus::AddressSpaceFailure;
}

TaskMemoryStatus verify_task_page_access(TaskMemoryHandle handle, uint64_t virtualAddress,
                                         UserAccess access)
{
    if (!s_domain.initialized) return TaskMemoryStatus::NotInitialized;
    Slot* slot = nullptr;
    if (!resolve(handle, &slot)) return TaskMemoryStatus::StaleHandle;
    const AddressSpaceStatus status = verify_task_access(&slot->space, virtualAddress,
                                                         access, platform());
    s_domain.lastAddressStatus = status;
    return status == AddressSpaceStatus::Ok ? TaskMemoryStatus::Ok
                                            : TaskMemoryStatus::AddressSpaceFailure;
}

TaskMemoryStatus verify_kernel_half(TaskMemoryHandle handle)
{
    if (!s_domain.initialized) return TaskMemoryStatus::NotInitialized;
    Slot* slot = nullptr;
    if (!resolve(handle, &slot)) return TaskMemoryStatus::StaleHandle;
    return verify_slot_kernel_half(*slot);
}

TaskMemoryStatus task_identity(TaskMemoryHandle handle, uint32_t* outTaskId,
                               uint64_t* outRootPhysical)
{
    if (!s_domain.initialized) return TaskMemoryStatus::NotInitialized;
    Slot* slot = nullptr;
    if (!resolve(handle, &slot)) return TaskMemoryStatus::StaleHandle;
    if (outTaskId) *outTaskId = slot->taskId;
    if (outRootPhysical) *outRootPhysical = slot->space.rootPhysicalAddress;
    return TaskMemoryStatus::Ok;
}

TaskMemoryStatus destroy_task_memory(TaskMemoryHandle handle)
{
    if (!s_domain.initialized) return TaskMemoryStatus::NotInitialized;
    Slot* slot = nullptr;
    if (!resolve(handle, &slot)) return TaskMemoryStatus::StaleHandle;
    const AddressSpaceStatus status = destroy_task_address_space(&slot->space, platform());
    s_domain.lastAddressStatus = status;
    if (status != AddressSpaceStatus::Ok) return TaskMemoryStatus::TeardownFailure;
    slot->live = false;
    slot->taskId = 0u;
    slot->space = TaskAddressSpace{};
    return TaskMemoryStatus::Ok;
}

void get_task_memory_diagnostics(TaskMemoryDiagnostics* outDiagnostics)
{
    if (!outDiagnostics) return;
    *outDiagnostics = TaskMemoryDiagnostics{};
    outDiagnostics->lastFrameStatus = s_domain.lastFrameStatus;
    outDiagnostics->lastAddressStatus = s_domain.lastAddressStatus;
    outDiagnostics->nextIdentity = s_domain.nextIdentity;
    for (uint32_t i = 0; i < kMaxTaskMemorySlots; ++i) {
        if (s_domain.slots[i].live) ++outDiagnostics->liveTasks;
    }
}

TaskMemoryStatus run_task_memory_fixture(uint32_t cycles, TaskMemoryFixtureReport* outReport)
{
    if (!outReport) return TaskMemoryStatus::InvalidArgument;
    *outReport = TaskMemoryFixtureReport{};
    outReport->status = TaskMemoryStatus::NotInitialized;
    if (!s_domain.initialized) return outReport->status;
    if (cycles == 0u) {
        outReport->status = TaskMemoryStatus::InvalidArgument;
        return outReport->status;
    }
    const uint64_t* kernelRoot = kernel_root_pointer();
    if (!kernelRoot) {
        outReport->status = TaskMemoryStatus::KernelHalfMismatch;
        return outReport->status;
    }
    snapshot_root(kernelRoot);
    FrameAccounting baseline{};
    get_frame_accounting(&baseline);

    outReport->codeReadExecuteOnly = true;
    outReport->dataReadWriteNoExecute = true;
    outReport->stackReadWriteNoExecute = true;
    outReport->guardPageAbsent = true;
    outReport->kernelHalfSupervisor = true;
    outReport->accountingReturnedToBaseline = true;
    TaskMemoryStatus status = TaskMemoryStatus::Ok;

    for (uint32_t cycle = 0; cycle < cycles && status == TaskMemoryStatus::Ok; ++cycle) {
        TaskMemoryHandle handle{};
        status = create_task_memory(&handle);
        if (status != TaskMemoryStatus::Ok) break;
        status = map_task_page(handle, kTaskUserCodeAddress, FrameKind::TaskPrivateCode, nullptr);
        if (status == TaskMemoryStatus::Ok) {
            status = map_task_page(handle, kTaskUserDataAddress, FrameKind::TaskPrivateData, nullptr);
        }
        if (status == TaskMemoryStatus::Ok) {
            status = map_task_page(handle, kTaskUserStackAddress, FrameKind::TaskPrivateStack, nullptr);
        }
        if (status == TaskMemoryStatus::Ok) {
            outReport->mappingsCreated += 3u;
            const bool code =
                verify_task_page_access(handle, kTaskUserCodeAddress, UserAccess::Read) == TaskMemoryStatus::Ok &&
                verify_task_page_access(handle, kTaskUserCodeAddress, UserAccess::Execute) == TaskMemoryStatus::Ok &&
                verify_task_page_access(handle, kTaskUserCodeAddress, UserAccess::Write) == TaskMemoryStatus::AddressSpaceFailure &&
                s_domain.lastAddressStatus == AddressSpaceStatus::AccessDenied;
            const bool data =
                verify_task_page_access(handle, kTaskUserDataAddress, UserAccess::Read) == TaskMemoryStatus::Ok &&
                verify_task_page_access(handle, kTaskUserDataAddress, UserAccess::Write) == TaskMemoryStatus::Ok &&
                verify_task_page_access(handle, kTaskUserDataAddress, UserAccess::Execute) == TaskMemoryStatus::AddressSpaceFailure &&
                s_domain.lastAddressStatus == AddressSpaceStatus::AccessDenied;
            const bool stack =
                verify_task_page_access(handle, kTaskUserStackAddress, UserAccess::Read) == TaskMemoryStatus::Ok &&
                verify_task_page_access(handle, kTaskUserStackAddress, UserAccess::Write) == TaskMemoryStatus::Ok &&
                verify_task_page_access(handle, kTaskUserStackAddress, UserAccess::Execute) == TaskMemoryStatus::AddressSpaceFailure &&
                s_domain.lastAddressStatus == AddressSpaceStatus::AccessDenied;
            MappingPermissions guard{};
            const bool guardAbsent =
                query_task_page(handle, kTaskUserStackGuardAddress, &guard) == TaskMemoryStatus::AddressSpaceFailure &&
                s_domain.lastAddressStatus == AddressSpaceStatus::MappingNotFound && !guard.present;
            const bool kernelHalf = verify_kernel_half(handle) == TaskMemoryStatus::Ok;
            FrameAccounting during{};
            get_frame_accounting(&during);
            if (during.pageTableFrames > outReport->pageTableFramesPeak) {
                outReport->pageTableFramesPeak = during.pageTableFrames;
            }
            outReport->codeReadExecuteOnly = outReport->codeReadExecuteOnly && code;
            outReport->dataReadWriteNoExecute = outReport->dataReadWriteNoExecute && data;
            outReport->stackReadWriteNoExecute = outReport->stackReadWriteNoExecute && stack;
            outReport->guardPageAbsent = outReport->guardPageAbsent && guardAbsent;
            outReport->kernelHalfSupervisor = outReport->kernelHalfSupervisor && kernelHalf;
            if (!code || !data || !stack || !guardAbsent) status = TaskMemoryStatus::AddressSpaceFailure;
            if (!kernelHalf) status = TaskMemoryStatus::KernelHalfMismatch;
        }
        const TaskMemoryStatus teardown = destroy_task_memory(handle);
        if (teardown != TaskMemoryStatus::Ok && status == TaskMemoryStatus::Ok) status = teardown;
        FrameAccounting after{};
        get_frame_accounting(&after);
        if (!accounting_equal(baseline, after)) {
            outReport->accountingReturnedToBaseline = false;
            if (status == TaskMemoryStatus::Ok) status = TaskMemoryStatus::AccountingMismatch;
        }
        if (status == TaskMemoryStatus::Ok) ++outReport->cyclesCompleted;
    }
    outReport->kernelRootUnchanged = root_matches_snapshot(kernelRoot);
    if (!outReport->kernelRootUnchanged && status == TaskMemoryStatus::Ok) {
        status = TaskMemoryStatus::KernelRootChanged;
    }
    outReport->status = status;
    return status;
}

#if defined(GXOS_DOTNET_TASK_MEMORY_HOSTED_TEST)
void test_set_slot_generation(uint32_t slot, uint32_t generation)
{
    if (slot < kMaxTaskMemorySlots && !s_domain.slots[slot].live) {
        s_domain.slots[slot].generation = generation;
        s_domain.slots[slot].retired = false;
    }
}

void test_abandon_slot(uint32_t slot)
{
    if (slot < kMaxTaskMemorySlots) {
        s_domain.slots[slot].live = false;
        s_domain.slots[slot].taskId = 0u;
        s_domain.slots[slot].space = TaskAddressSpace{};
    }
}

void test_set_next_identity(uint32_t identity)
{
    s_domain.nextIdentity = identity;
    s_domain.identityExhausted = identity == 0u;
}
#endif

const char* layout_fault_name(LayoutFault fault)
{
    switch (fault) {
    case LayoutFault::None: return "none";
    case LayoutFault::InvalidInput: return "invalid-input";
    case LayoutFault::ArenaMisaligned: return "arena-misaligned";
    case LayoutFault::ArenaSizeInvalid: return "arena-size-invalid";
    case LayoutFault::ArenaOutsideKernelImage: return "arena-outside-kernel-image";
    case LayoutFault::ArenaOverlapsAccessWindow: return "arena-overlaps-access-window";
    case LayoutFault::PhysicalOverflow: return "physical-overflow";
    case LayoutFault::ArenaOverlapsProtectedRange: return "arena-overlaps-protected-range";
    case LayoutFault::ArenaInGeneralAllocator: return "arena-in-general-allocator";
    case LayoutFault::TranslationMissing: return "translation-missing";
    case LayoutFault::TranslationLargePage: return "translation-large-page";
    case LayoutFault::TranslationNotLinear: return "translation-not-linear";
    case LayoutFault::TranslationUserAccessible: return "translation-user-accessible";
    case LayoutFault::TranslationNotWritable: return "translation-not-writable";
    case LayoutFault::PageTableUnreadable: return "page-table-unreadable";
    case LayoutFault::PageTableInKernelImageSpan: return "page-table-in-kernel-image-span";
    case LayoutFault::PageTableInArena: return "page-table-in-arena";
    case LayoutFault::KernelRootInvalid: return "kernel-root-invalid";
    case LayoutFault::KernelRootUserEntry: return "kernel-root-user-entry";
    case LayoutFault::KernelRootWindowOccupied: return "kernel-root-window-occupied";
    default: return "unknown";
    }
}

const char* task_memory_status_name(TaskMemoryStatus status)
{
    switch (status) {
    case TaskMemoryStatus::Ok: return "ok";
    case TaskMemoryStatus::NotInitialized: return "not-initialized";
    case TaskMemoryStatus::AlreadyInitialized: return "already-initialized";
    case TaskMemoryStatus::InvalidArgument: return "invalid-argument";
    case TaskMemoryStatus::FrameOwnerRejected: return "frame-owner-rejected";
    case TaskMemoryStatus::StaleHandle: return "stale-handle";
    case TaskMemoryStatus::NoFreeSlot: return "no-free-slot";
    case TaskMemoryStatus::IdentityExhausted: return "identity-exhausted";
    case TaskMemoryStatus::GenerationExhausted: return "generation-exhausted";
    case TaskMemoryStatus::AddressSpaceFailure: return "address-space-failure";
    case TaskMemoryStatus::FrameAllocationFailure: return "frame-allocation-failure";
    case TaskMemoryStatus::MappingFailure: return "mapping-failure";
    case TaskMemoryStatus::TeardownFailure: return "teardown-failure";
    case TaskMemoryStatus::AccountingMismatch: return "accounting-mismatch";
    case TaskMemoryStatus::KernelHalfMismatch: return "kernel-half-mismatch";
    case TaskMemoryStatus::KernelRootChanged: return "kernel-root-changed";
    default: return "unknown";
    }
}

} // namespace dotnet_task_memory
} // namespace memory
} // namespace kernel
