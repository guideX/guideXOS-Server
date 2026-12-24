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
    uint32_t ownedFrames; // root + private tables + leaves (R3B1 budget)
    TaskAddressSpace space;
    TaskArenaDescriptor arena; // RECOVERY3-R3B2; state None when absent
};

struct DomainState {
    bool initialized;
    bool identityExhausted;
    uint32_t nextIdentity;
    uint32_t taskFrameBudget;
    uint32_t nextLease; // RECOVERY3-R3B2; monotonic, 0 = exhausted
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

static uint32_t free_frames()
{
    FrameAccounting accounting{};
    get_frame_accounting(&accounting);
    return accounting.freeFrames;
}

// Private table one level below 'entry', or nullptr when it is absent or not
// a page-table frame of this task.
static const uint64_t* private_child(uint64_t entry, uint32_t taskId)
{
    if ((entry & kPresent) == 0u) return nullptr;
    return static_cast<const uint64_t*>(task_frame_pointer(
        entry & kPageTableAddressMask, FrameKind::PageTableStorage, taskId));
}

// Exact frames map_task_page() will take for 'virtualAddress': one leaf plus
// every private table still missing on the walk. A corrupt or foreign table
// on the walk is left for the shared builder to refuse; it allocates nothing
// then, so the budget assumes the worst case.
static uint32_t frames_needed(const Slot& slot, uint64_t virtualAddress)
{
    static const uint32_t kWorstCase = 4u;
    if (((virtualAddress >> 39) & 0x1FFu) != kTaskUserPml4Index) return 1u;
    const uint64_t* root = static_cast<const uint64_t*>(task_frame_pointer(
        slot.space.rootPhysicalAddress, FrameKind::PageTableStorage, slot.taskId));
    if (!root) return kWorstCase;
    const uint64_t rootEntry = root[kTaskUserPml4Index];
    if ((rootEntry & kPresent) == 0u) return 4u;
    const uint64_t* pdpt = private_child(rootEntry, slot.taskId);
    if (!pdpt) return kWorstCase;
    const uint64_t pdptEntry = pdpt[(virtualAddress >> 30) & 0x1FFu];
    if ((pdptEntry & kPresent) == 0u) return 3u;
    const uint64_t* pd = private_child(pdptEntry, slot.taskId);
    if (!pd) return kWorstCase;
    const uint64_t pdEntry = pd[(virtualAddress >> 21) & 0x1FFu];
    if ((pdEntry & kPresent) == 0u) return 2u;
    return private_child(pdEntry, slot.taskId) ? 1u : kWorstCase;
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
    s_domain.nextLease = 1u;
    // An equal share of the arena per slot, but never less than one minimal
    // task layout, so a small arena still builds a single task.
    s_domain.taskFrameBudget = layout.frames / kMaxTaskMemorySlots;
    if (s_domain.taskFrameBudget < kMinimumArenaFrames) {
        s_domain.taskFrameBudget = kMinimumArenaFrames;
    }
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
    slot.arena = TaskArenaDescriptor{};
    slot.taskId = taskId;
    slot.ownedFrames = before.freeFrames - free_frames(); // the root
    ++slot.generation;
    slot.live = true;

    const TaskMemoryStatus kernelHalf = verify_slot_kernel_half(slot);
    if (kernelHalf != TaskMemoryStatus::Ok) {
        if (destroy_task_address_space(&slot.space, platform()) == AddressSpaceStatus::Ok) {
            slot.live = false;
            slot.taskId = 0u;
            slot.ownedFrames = 0u;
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
    const uint32_t needed = frames_needed(*slot, virtualAddress);
    if (slot->ownedFrames > s_domain.taskFrameBudget ||
        needed > s_domain.taskFrameBudget - slot->ownedFrames) {
        return TaskMemoryStatus::BudgetExceeded; // nothing allocated
    }
    const uint32_t freeBefore = free_frames();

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
    slot->ownedFrames += freeBefore - free_frames();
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
    // RECOVERY3-R3B2: a runtime may still hold pointers into a bound arena.
    if (slot->arena.state == TaskArenaState::Bound) return TaskMemoryStatus::ArenaInUse;
    const AddressSpaceStatus status = destroy_task_address_space(&slot->space, platform());
    s_domain.lastAddressStatus = status;
    if (status != AddressSpaceStatus::Ok) return TaskMemoryStatus::TeardownFailure;
    slot->live = false;
    slot->taskId = 0u;
    slot->space = TaskAddressSpace{};
    slot->arena = TaskArenaDescriptor{};
    slot->ownedFrames = 0u;
    return TaskMemoryStatus::Ok;
}

TaskMemoryStatus task_memory_usage(TaskMemoryHandle handle, uint32_t* outOwnedFrames,
                                   uint32_t* outBudgetFrames)
{
    if (!s_domain.initialized) return TaskMemoryStatus::NotInitialized;
    Slot* slot = nullptr;
    if (!resolve(handle, &slot)) return TaskMemoryStatus::StaleHandle;
    if (outOwnedFrames) *outOwnedFrames = slot->ownedFrames;
    if (outBudgetFrames) *outBudgetFrames = s_domain.taskFrameBudget;
    return TaskMemoryStatus::Ok;
}

uint32_t task_frame_budget()
{
    return s_domain.initialized ? s_domain.taskFrameBudget : 0u;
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

// ---------------------------------------------------------------------------
// RECOVERY3-R3B1 lifecycle fixture
// ---------------------------------------------------------------------------
namespace {

static const uint32_t kWordsPerFrame = static_cast<uint32_t>(kArenaPageBytes / sizeof(uint64_t));
static const uint32_t kLeafCount = 3u;
static const uint32_t kTaskLayoutFrames = 7u; // root + 3 private tables + 3 leaves
static const uint64_t kBudgetFillBase = kTaskUserWindowBase + 0x10000u;
static const uint32_t kSentinelPage = 7u;

static const uint64_t kLeafAddresses[kLeafCount] = {kTaskUserCodeAddress, kTaskUserDataAddress,
                                                    kTaskUserStackAddress};
static const FrameKind kLeafKinds[kLeafCount] = {FrameKind::TaskPrivateCode, FrameKind::TaskPrivateData,
                                                 FrameKind::TaskPrivateStack};

struct TaskFrames {
    uint32_t taskId;
    uint64_t frames[kTaskLayoutFrames]; // root, pdpt, pd, pt, code, data, stack
};

struct LifecycleContext {
    TaskMemoryHandle live[3]; // A, B, scratch (budget probe / incomplete startup)
    bool isLive[3];
};

static uint64_t pattern_word(uint32_t taskId, uint32_t page, uint32_t index)
{
    uint64_t x = (static_cast<uint64_t>(taskId) << 32) ^ (static_cast<uint64_t>(page) << 20) ^
                 index ^ 0x9E3779B97F4A7C15ull;
    x ^= x >> 33;
    x *= 0xFF51AFD7ED558CCDull;
    x ^= x >> 33;
    return x | 1u; // never zero, so a scrubbed word can never pass as a pattern word
}

static bool write_pattern(uint64_t physical, FrameKind kind, uint32_t taskId, uint32_t page)
{
    uint64_t* words = static_cast<uint64_t*>(task_frame_pointer(physical, kind, taskId));
    if (!words) return false;
    for (uint32_t i = 0; i < kWordsPerFrame; ++i) words[i] = pattern_word(taskId, page, i);
    return true;
}

static bool verify_pattern(uint64_t physical, FrameKind kind, uint32_t taskId, uint32_t page)
{
    const volatile uint64_t* words =
        static_cast<const volatile uint64_t*>(task_frame_pointer(physical, kind, taskId));
    if (!words) return false;
    for (uint32_t i = 0; i < kWordsPerFrame; ++i) {
        if (words[i] != pattern_word(taskId, page, i)) return false;
    }
    return true;
}

// Reads the frame through the arena mapping itself, so a Free frame (which
// the frame owner no longer hands out a pointer for) can be inspected.
static bool frame_all_zero(uint64_t physical)
{
    const volatile uint64_t* words = static_cast<const volatile uint64_t*>(
        platform().mapPhysicalAddress(platform().context, physical));
    if (!words) return false;
    for (uint32_t i = 0; i < kWordsPerFrame; ++i) {
        if (words[i] != 0u) return false;
    }
    return true;
}

static bool frame_owned(uint64_t physical, FrameKind kind, uint32_t taskId, bool mapped)
{
    FrameInfo info{};
    return query_frame(physical, &info) == FrameStatus::Ok && info.kind == kind &&
           info.taskId == taskId && info.mapped == mapped;
}

static bool frame_free_and_zero(uint64_t physical)
{
    FrameInfo info{};
    return query_frame(physical, &info) == FrameStatus::Ok && info.kind == FrameKind::Free &&
           info.taskId == 0u && !info.mapped && frame_all_zero(physical);
}

// Builds the full code/data/stack layout and records every frame it owns.
static bool build_layout(TaskMemoryHandle handle, TaskFrames* out)
{
    *out = TaskFrames{};
    if (task_identity(handle, &out->taskId, &out->frames[0]) != TaskMemoryStatus::Ok) return false;
    for (uint32_t i = 0; i < kLeafCount; ++i) {
        if (map_task_page(handle, kLeafAddresses[i], kLeafKinds[i], &out->frames[4u + i]) !=
            TaskMemoryStatus::Ok) {
            return false;
        }
    }
    const uint64_t* root = static_cast<const uint64_t*>(
        task_frame_pointer(out->frames[0], FrameKind::PageTableStorage, out->taskId));
    if (!root) return false;
    const uint64_t* pdpt = private_child(root[kTaskUserPml4Index], out->taskId);
    if (!pdpt) return false;
    const uint64_t* pd = private_child(pdpt[0], out->taskId);
    if (!pd) return false;
    if (!private_child(pd[0], out->taskId)) return false;
    out->frames[1] = root[kTaskUserPml4Index] & kPageTableAddressMask;
    out->frames[2] = pdpt[0] & kPageTableAddressMask;
    out->frames[3] = pd[0] & kPageTableAddressMask;
    return true;
}

static bool layout_owned(const TaskFrames& t)
{
    for (uint32_t i = 0; i < 4u; ++i) {
        if (!frame_owned(t.frames[i], FrameKind::PageTableStorage, t.taskId, false)) return false;
    }
    for (uint32_t i = 0; i < kLeafCount; ++i) {
        if (!frame_owned(t.frames[4u + i], kLeafKinds[i], t.taskId, true)) return false;
    }
    return true;
}

static bool active_root_is_kernel()
{
    return (platform().readCurrentCr3(platform().context) & kPageTableAddressMask) ==
           s_domain.environment.layout.kernelRootPhysical;
}

static bool sentinel_intact(TaskMemoryHandle sentinel, uint32_t sentinelId, uint64_t sentinelData)
{
    uint32_t id = 0u;
    return task_identity(sentinel, &id, nullptr) == TaskMemoryStatus::Ok && id == sentinelId &&
           frame_owned(sentinelData, FrameKind::TaskPrivateData, sentinelId, true) &&
           verify_pattern(sentinelData, FrameKind::TaskPrivateData, sentinelId, kSentinelPage) &&
           verify_kernel_half(sentinel) == TaskMemoryStatus::Ok;
}

#define R3B1_CHECK(condition) \
    do {                      \
        ++check;              \
        if (!(condition)) return check; \
    } while (0)

// Returns 0 on success, else the 1-based number of the failed check.
static uint32_t lifecycle_cycle(uint32_t cycle, LifecycleContext& c, TaskMemoryHandle sentinel,
                                uint32_t sentinelId, uint64_t sentinelData,
                                TaskLifecycleReport* r)
{
    uint32_t check = 0u;
    const uint32_t budget = s_domain.taskFrameBudget;

    // M2: task A.
    R3B1_CHECK(create_task_memory(&c.live[0]) == TaskMemoryStatus::Ok);
    c.isLive[0] = true;
    TaskMemoryHandle a = c.live[0];
    TaskFrames fa{};
    R3B1_CHECK(build_layout(a, &fa) && fa.taskId != sentinelId);
    if (cycle == 0u) r->firstTaskA = fa.taskId;

    // M3: ownership metadata and budget accounting.
    R3B1_CHECK(layout_owned(fa));
    uint32_t owned = 0u;
    uint32_t reportedBudget = 0u;
    R3B1_CHECK(task_memory_usage(a, &owned, &reportedBudget) == TaskMemoryStatus::Ok &&
               owned == kTaskLayoutFrames && reportedBudget == budget);
    R3B1_CHECK(verify_kernel_half(a) == TaskMemoryStatus::Ok);

    // M4: deterministic contents.
    for (uint32_t i = 0; i < kLeafCount; ++i) {
        R3B1_CHECK(write_pattern(fa.frames[4u + i], kLeafKinds[i], fa.taskId, i));
    }
    for (uint32_t i = 0; i < kLeafCount; ++i) {
        R3B1_CHECK(verify_pattern(fa.frames[4u + i], kLeafKinds[i], fa.taskId, i));
        r->patternWordsVerified += kWordsPerFrame;
    }
    R3B1_CHECK(sentinel_intact(sentinel, sentinelId, sentinelData));

    // M5/M6: A is complete. It never ran; its root is not the active CR3, so
    // no CPU can be translating through it when it is reclaimed.
    R3B1_CHECK(active_root_is_kernel() && fa.frames[0] != s_domain.environment.layout.kernelRootPhysical);

    // M7: reclaim, proven frame by frame and byte by byte.
    R3B1_CHECK(destroy_task_memory(a) == TaskMemoryStatus::Ok);
    c.isLive[0] = false;
    for (uint32_t i = 0; i < kTaskLayoutFrames; ++i) {
        R3B1_CHECK(frame_free_and_zero(fa.frames[i]));
        ++r->reclaimedFramesScrubbed;
    }

    // M10: every A reference is refused (duplicate cleanup included).
    R3B1_CHECK(destroy_task_memory(a) == TaskMemoryStatus::StaleHandle);
    R3B1_CHECK(map_task_page(a, kTaskUserDataAddress, FrameKind::TaskPrivateData, nullptr) ==
               TaskMemoryStatus::StaleHandle);
    R3B1_CHECK(task_identity(a, nullptr, nullptr) == TaskMemoryStatus::StaleHandle);
    R3B1_CHECK(task_memory_usage(a, nullptr, nullptr) == TaskMemoryStatus::StaleHandle);
    R3B1_CHECK(task_frame_pointer(fa.frames[5], FrameKind::TaskPrivateData, fa.taskId) == nullptr);
    R3B1_CHECK(release_task_frame(fa.frames[5], FrameKind::TaskPrivateData, fa.taskId) ==
               FrameStatus::DoubleRelease);
    r->staleRefusals += 6u;
    R3B1_CHECK(sentinel_intact(sentinel, sentinelId, sentinelData));

    // M8: task B.
    R3B1_CHECK(create_task_memory(&c.live[1]) == TaskMemoryStatus::Ok);
    c.isLive[1] = true;
    TaskMemoryHandle b = c.live[1];
    TaskFrames fb{};
    R3B1_CHECK(build_layout(b, &fb));
    if (cycle == 0u) r->firstTaskB = fb.taskId;
    R3B1_CHECK(fb.taskId > fa.taskId && fb.taskId != sentinelId);
    R3B1_CHECK(b.slot != a.slot || b.generation != a.generation);
    R3B1_CHECK(task_identity(a, nullptr, nullptr) == TaskMemoryStatus::StaleHandle);

    // M9: B's allocation is valid, B-owned and fresh. Frames A owned that the
    // allocator handed to B are unreachable under A's identity.
    R3B1_CHECK(layout_owned(fb));
    R3B1_CHECK(task_memory_usage(b, &owned, nullptr) == TaskMemoryStatus::Ok && owned == kTaskLayoutFrames);
    for (uint32_t i = 0; i < kLeafCount; ++i) R3B1_CHECK(frame_all_zero(fb.frames[4u + i]));
    for (uint32_t i = 0; i < kTaskLayoutFrames; ++i) {
        for (uint32_t j = 0; j < kTaskLayoutFrames; ++j) {
            if (fb.frames[i] != fa.frames[j]) continue;
            ++r->framesReusedByB;
            const FrameKind kind = i < 4u ? FrameKind::PageTableStorage : kLeafKinds[i - 4u];
            R3B1_CHECK(task_frame_pointer(fb.frames[i], kind, fa.taskId) == nullptr);
        }
    }
    for (uint32_t i = 0; i < kLeafCount; ++i) {
        R3B1_CHECK(write_pattern(fb.frames[4u + i], kLeafKinds[i], fb.taskId, i));
        R3B1_CHECK(verify_pattern(fb.frames[4u + i], kLeafKinds[i], fb.taskId, i));
        r->patternWordsVerified += kWordsPerFrame;
    }

    if (cycle == 0u) {
        // Budget: fill B exactly to its budget; the next mapping is refused
        // and allocates nothing; another task still builds.
        uint32_t page = 0u;
        TaskMemoryStatus fill = TaskMemoryStatus::Ok;
        while (fill == TaskMemoryStatus::Ok && page <= budget) {
            fill = map_task_page(b, kBudgetFillBase + static_cast<uint64_t>(page) * kArenaPageBytes,
                                 FrameKind::TaskPrivateData, nullptr);
            ++page;
        }
        R3B1_CHECK(fill == TaskMemoryStatus::BudgetExceeded);
        R3B1_CHECK(task_memory_usage(b, &owned, nullptr) == TaskMemoryStatus::Ok && owned == budget);
        r->budgetFilledFrames = owned;
        FrameAccounting beforeRefusal{};
        get_frame_accounting(&beforeRefusal);
        R3B1_CHECK(map_task_page(b, kBudgetFillBase + static_cast<uint64_t>(page) * kArenaPageBytes,
                                 FrameKind::TaskPrivateData, nullptr) == TaskMemoryStatus::BudgetExceeded);
        FrameAccounting afterRefusal{};
        get_frame_accounting(&afterRefusal);
        R3B1_CHECK(accounting_equal(beforeRefusal, afterRefusal));

        R3B1_CHECK(create_task_memory(&c.live[2]) == TaskMemoryStatus::Ok);
        c.isLive[2] = true;
        TaskFrames fc{};
        R3B1_CHECK(build_layout(c.live[2], &fc) && layout_owned(fc));
        R3B1_CHECK(destroy_task_memory(c.live[2]) == TaskMemoryStatus::Ok);
        c.isLive[2] = false;
        for (uint32_t i = 0; i < kTaskLayoutFrames; ++i) R3B1_CHECK(frame_free_and_zero(fc.frames[i]));
        r->budgetEnforced = true;

        // Incomplete startup: creation succeeds, preparation stops after the
        // code page (as a failed later step would leave it); the partial task
        // is reclaimed like any other.
        R3B1_CHECK(create_task_memory(&c.live[2]) == TaskMemoryStatus::Ok);
        c.isLive[2] = true;
        uint32_t partialId = 0u;
        uint64_t partialRoot = 0u;
        uint64_t partialCode = 0u;
        R3B1_CHECK(task_identity(c.live[2], &partialId, &partialRoot) == TaskMemoryStatus::Ok);
        R3B1_CHECK(map_task_page(c.live[2], kTaskUserCodeAddress, FrameKind::TaskPrivateCode,
                                 &partialCode) == TaskMemoryStatus::Ok);
        R3B1_CHECK(write_pattern(partialCode, FrameKind::TaskPrivateCode, partialId, 9u));
        R3B1_CHECK(destroy_task_memory(c.live[2]) == TaskMemoryStatus::Ok);
        c.isLive[2] = false;
        R3B1_CHECK(frame_free_and_zero(partialRoot) && frame_free_and_zero(partialCode));
        r->incompleteStartupReclaimed = true;
    }

    R3B1_CHECK(sentinel_intact(sentinel, sentinelId, sentinelData));
    R3B1_CHECK(active_root_is_kernel());
    R3B1_CHECK(destroy_task_memory(b) == TaskMemoryStatus::Ok);
    c.isLive[1] = false;
    for (uint32_t i = 0; i < kTaskLayoutFrames; ++i) R3B1_CHECK(frame_free_and_zero(fb.frames[i]));
    R3B1_CHECK(destroy_task_memory(b) == TaskMemoryStatus::StaleHandle);
    R3B1_CHECK(sentinel_intact(sentinel, sentinelId, sentinelData));
    return 0u;
}

#undef R3B1_CHECK

} // namespace

TaskMemoryStatus run_task_lifecycle_fixture(uint32_t cycles, TaskLifecycleReport* outReport)
{
    if (!outReport) return TaskMemoryStatus::InvalidArgument;
    *outReport = TaskLifecycleReport{};
    outReport->status = TaskMemoryStatus::NotInitialized;
    if (!s_domain.initialized) return outReport->status;
    outReport->budgetFrames = s_domain.taskFrameBudget;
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

    TaskMemoryStatus status = TaskMemoryStatus::Ok;
    TaskMemoryHandle sentinel{};
    uint32_t sentinelId = 0u;
    uint64_t sentinelData = 0u;
    status = create_task_memory(&sentinel);
    if (status == TaskMemoryStatus::Ok) {
        (void)task_identity(sentinel, &sentinelId, nullptr);
        outReport->sentinelTask = sentinelId;
        status = map_task_page(sentinel, kTaskUserDataAddress, FrameKind::TaskPrivateData, &sentinelData);
        if (status == TaskMemoryStatus::Ok &&
            !write_pattern(sentinelData, FrameKind::TaskPrivateData, sentinelId, kSentinelPage)) {
            status = TaskMemoryStatus::LifecycleMismatch;
        }
        bool sentinelOk = status == TaskMemoryStatus::Ok;
        for (uint32_t cycle = 0; cycle < cycles && status == TaskMemoryStatus::Ok; ++cycle) {
            LifecycleContext context{};
            const uint32_t failed = lifecycle_cycle(cycle, context, sentinel, sentinelId,
                                                    sentinelData, outReport);
            for (uint32_t i = 0; i < 3u; ++i) {
                if (context.isLive[i]) (void)destroy_task_memory(context.live[i]);
            }
            if (failed != 0u) {
                outReport->failedCycle = cycle;
                outReport->failedCheck = failed;
                status = TaskMemoryStatus::LifecycleMismatch;
                break;
            }
            ++outReport->cyclesCompleted;
        }
        sentinelOk = sentinelOk && sentinel_intact(sentinel, sentinelId, sentinelData);
        outReport->sentinelIntact = sentinelOk;
        const TaskMemoryStatus teardown = destroy_task_memory(sentinel);
        if (teardown != TaskMemoryStatus::Ok && status == TaskMemoryStatus::Ok) status = teardown;
        if (sentinelData != 0u && !frame_free_and_zero(sentinelData) && status == TaskMemoryStatus::Ok) {
            status = TaskMemoryStatus::LifecycleMismatch;
        }
        if (!sentinelOk && status == TaskMemoryStatus::Ok) status = TaskMemoryStatus::LifecycleMismatch;
    }

    FrameAccounting after{};
    get_frame_accounting(&after);
    outReport->accountingReturnedToBaseline = accounting_equal(baseline, after);
    if (!outReport->accountingReturnedToBaseline && status == TaskMemoryStatus::Ok) {
        status = TaskMemoryStatus::AccountingMismatch;
    }
    outReport->kernelRootUnchanged = root_matches_snapshot(kernelRoot);
    if (!outReport->kernelRootUnchanged && status == TaskMemoryStatus::Ok) {
        status = TaskMemoryStatus::KernelRootChanged;
    }
    const bool ok = status == TaskMemoryStatus::Ok && outReport->cyclesCompleted == cycles;
    outReport->ownershipVerified = ok;
    outReport->contentsVerified = ok && outReport->patternWordsVerified != 0u;
    outReport->quiescedBeforeReclaim = ok;
    outReport->reclaimed = ok && outReport->reclaimedFramesScrubbed == cycles * kTaskLayoutFrames;
    outReport->staleRejected = ok && outReport->staleRefusals == cycles * 6u;
    if (!ok) {
        outReport->budgetEnforced = false;
        outReport->incompleteStartupReclaimed = false;
    }
    outReport->status = status;
    return status;
}

// ---------------------------------------------------------------------------
// RECOVERY3-R3B2 task-owned arena
// ---------------------------------------------------------------------------
namespace {

static uint64_t arena_page_physical(const TaskArenaDescriptor& arena, uint32_t page)
{
    return arena.physicalBase + static_cast<uint64_t>(page) * kArenaPageBytes;
}

static bool same_handle(TaskMemoryHandle a, TaskMemoryHandle b)
{
    return a.slot == b.slot && a.generation == b.generation;
}

static TaskMemoryStatus verify_slot_arena(const Slot& slot, TaskMemoryHandle handle)
{
    const TaskArenaDescriptor& arena = slot.arena;
    if (arena.state != TaskArenaState::Allocated && arena.state != TaskArenaState::Bound) {
        return TaskMemoryStatus::ArenaInvalid;
    }
    if (arena.taskId != slot.taskId || !same_handle(arena.owner, handle)) {
        return TaskMemoryStatus::ArenaOwnerMismatch;
    }
    for (uint32_t page = 0; page < arena.pageCount; ++page) {
        const uint64_t physical = arena_page_physical(arena, page);
        const uint64_t offset = static_cast<uint64_t>(page) * kArenaPageBytes;
        if (!frame_owned(physical, FrameKind::TaskPrivateData, slot.taskId, true)) {
            return TaskMemoryStatus::ArenaOwnerMismatch;
        }
        if (reinterpret_cast<uintptr_t>(task_frame_pointer(physical, FrameKind::TaskPrivateData,
                                                           slot.taskId)) !=
            arena.kernelVirtualBase + offset) {
            return TaskMemoryStatus::ArenaNotContiguous;
        }
        MappingPermissions permissions{};
        if (query_task_mapping(&slot.space, arena.taskVirtualBase + offset, &permissions,
                               platform()) != AddressSpaceStatus::Ok ||
            !permissions.present || permissions.physicalAddress != physical ||
            !permissions.writable || permissions.executable) {
            return TaskMemoryStatus::ArenaInvalid;
        }
    }
    return TaskMemoryStatus::Ok;
}

} // namespace

TaskMemoryStatus allocate_task_arena(TaskMemoryHandle handle, uint64_t taskVirtualBase,
                                     uint64_t bytes, uint32_t alignment,
                                     TaskArenaDescriptor* outDescriptor)
{
    if (outDescriptor) *outDescriptor = TaskArenaDescriptor{};
    if (!s_domain.initialized) return TaskMemoryStatus::NotInitialized;
    Slot* slot = nullptr;
    if (!resolve(handle, &slot)) return TaskMemoryStatus::StaleHandle;
    if (!outDescriptor || bytes == 0u || !page_aligned(bytes) || !page_aligned(taskVirtualBase) ||
        alignment == 0u || (alignment & (alignment - 1u)) != 0u || alignment > kArenaPageBytes) {
        return TaskMemoryStatus::InvalidArgument;
    }
    if (slot->arena.state != TaskArenaState::None) return TaskMemoryStatus::ArenaInUse;
    static const uint64_t kPageTableSpan = kEntries * kArenaPageBytes;
    const uint64_t spanOffset = taskVirtualBase & (kPageTableSpan - 1u);
    if (((taskVirtualBase >> 39) & 0x1FFu) != kTaskUserPml4Index ||
        bytes > kPageTableSpan || spanOffset > kPageTableSpan - bytes) {
        return TaskMemoryStatus::InvalidArgument;
    }
    const uint32_t pageCount = static_cast<uint32_t>(bytes / kArenaPageBytes);
    // frames_needed() is one leaf plus the missing tables; one page table
    // serves the whole run, so the remaining pages cost one frame each.
    const uint32_t needed = frames_needed(*slot, taskVirtualBase) + (pageCount - 1u);
    if (slot->ownedFrames > s_domain.taskFrameBudget ||
        needed > s_domain.taskFrameBudget - slot->ownedFrames) {
        return TaskMemoryStatus::BudgetExceeded; // nothing allocated
    }

    // Take the whole run of leaves first and map it afterwards, so page-table
    // frames cannot land between two arena pages. A run that is short or not
    // contiguous is released again and nothing was mapped.
    const uint32_t freeBefore = free_frames();
    uint64_t runBase = 0u;
    uint32_t allocated = 0u;
    TaskMemoryStatus failure = TaskMemoryStatus::Ok;
    uint64_t stray = 0u; // the frame that broke the run, if any
    for (; allocated < pageCount; ++allocated) {
        uint64_t physical = 0u;
        const FrameStatus frameStatus =
            allocate_task_frame(FrameKind::TaskPrivateData, slot->taskId, &physical);
        s_domain.lastFrameStatus = frameStatus;
        if (frameStatus != FrameStatus::Ok) {
            failure = TaskMemoryStatus::FrameAllocationFailure;
            break;
        }
        if (allocated == 0u) {
            runBase = physical;
        } else if (physical != runBase + static_cast<uint64_t>(allocated) * kArenaPageBytes) {
            stray = physical;
            failure = TaskMemoryStatus::ArenaNotContiguous;
            break;
        }
    }

    TaskArenaDescriptor arena{};
    arena.owner = handle;
    arena.taskId = slot->taskId;
    arena.state = TaskArenaState::Incomplete;
    arena.alignment = alignment;
    arena.pageBytes = static_cast<uint32_t>(kArenaPageBytes);
    arena.pageCount = pageCount;
    arena.bytes = bytes;
    arena.taskVirtualBase = taskVirtualBase;
    uint32_t mapped = 0u;
    if (failure == TaskMemoryStatus::Ok) {
        // From here a failure leaves an Incomplete arena: mapped pages stay
        // owned by the task and go back with it; it can never be bound.
        slot->arena = arena;
        for (; mapped < pageCount; ++mapped) {
            const AddressSpaceStatus status = map_task_frame(
                &slot->space, taskVirtualBase + static_cast<uint64_t>(mapped) * kArenaPageBytes,
                runBase + static_cast<uint64_t>(mapped) * kArenaPageBytes, platform());
            s_domain.lastAddressStatus = status;
            if (status != AddressSpaceStatus::Ok) {
                failure = TaskMemoryStatus::MappingFailure;
                break;
            }
        }
    }
    if (failure != TaskMemoryStatus::Ok) {
        for (uint32_t i = mapped; i < allocated + (stray != 0u ? 1u : 0u); ++i) {
            const uint64_t physical =
                i < allocated ? runBase + static_cast<uint64_t>(i) * kArenaPageBytes : stray;
            const FrameStatus release =
                release_task_frame(physical, FrameKind::TaskPrivateData, slot->taskId);
            if (release != FrameStatus::Ok) {
                s_domain.lastFrameStatus = release;
                failure = TaskMemoryStatus::TeardownFailure;
            }
        }
    }
    slot->ownedFrames += freeBefore - free_frames();
    if (failure != TaskMemoryStatus::Ok) return failure;
    arena.physicalBase = runBase;
    arena.kernelVirtualBase = reinterpret_cast<uintptr_t>(
        task_frame_pointer(runBase, FrameKind::TaskPrivateData, slot->taskId));
    if (arena.kernelVirtualBase == 0u ||
        (arena.kernelVirtualBase & (alignment - 1u)) != 0u) {
        return TaskMemoryStatus::ArenaInvalid;
    }
    arena.state = TaskArenaState::Allocated;
    slot->arena = arena;
    TaskMemoryStatus status = verify_slot_arena(*slot, handle);
    if (status == TaskMemoryStatus::Ok) status = verify_task_arena_zero(handle);
    if (status != TaskMemoryStatus::Ok) {
        slot->arena.state = TaskArenaState::Incomplete;
        return status;
    }
    *outDescriptor = arena;
    return TaskMemoryStatus::Ok;
}

TaskMemoryStatus query_task_arena(TaskMemoryHandle handle, TaskArenaDescriptor* outDescriptor)
{
    if (outDescriptor) *outDescriptor = TaskArenaDescriptor{};
    if (!s_domain.initialized) return TaskMemoryStatus::NotInitialized;
    Slot* slot = nullptr;
    if (!resolve(handle, &slot)) return TaskMemoryStatus::StaleHandle;
    if (!outDescriptor) return TaskMemoryStatus::InvalidArgument;
    if (slot->arena.state == TaskArenaState::None) return TaskMemoryStatus::ArenaInvalid;
    *outDescriptor = slot->arena;
    return TaskMemoryStatus::Ok;
}

TaskMemoryStatus verify_task_arena(TaskMemoryHandle handle)
{
    if (!s_domain.initialized) return TaskMemoryStatus::NotInitialized;
    Slot* slot = nullptr;
    if (!resolve(handle, &slot)) return TaskMemoryStatus::StaleHandle;
    return verify_slot_arena(*slot, handle);
}

TaskMemoryStatus verify_task_arena_zero(TaskMemoryHandle handle)
{
    if (!s_domain.initialized) return TaskMemoryStatus::NotInitialized;
    Slot* slot = nullptr;
    if (!resolve(handle, &slot)) return TaskMemoryStatus::StaleHandle;
    const TaskArenaDescriptor& arena = slot->arena;
    if (arena.state != TaskArenaState::Allocated && arena.state != TaskArenaState::Bound) {
        return TaskMemoryStatus::ArenaInvalid;
    }
    for (uint32_t page = 0; page < arena.pageCount; ++page) {
        if (!frame_all_zero(arena_page_physical(arena, page))) return TaskMemoryStatus::ArenaNotZero;
    }
    return TaskMemoryStatus::Ok;
}

TaskMemoryStatus bind_task_arena(TaskMemoryHandle handle, uint32_t taskId,
                                 uint64_t kernelVirtualBase, uint64_t bytes,
                                 uint32_t alignment, uint32_t* outLease)
{
    if (outLease) *outLease = 0u;
    if (!s_domain.initialized) return TaskMemoryStatus::NotInitialized;
    Slot* slot = nullptr;
    if (!resolve(handle, &slot)) return TaskMemoryStatus::StaleHandle;
    if (!outLease) return TaskMemoryStatus::InvalidArgument;
    TaskArenaDescriptor& arena = slot->arena;
    if (arena.state == TaskArenaState::Bound) return TaskMemoryStatus::ArenaInUse;
    if (arena.state != TaskArenaState::Allocated) return TaskMemoryStatus::ArenaInvalid;
    if (taskId == 0u || taskId != slot->taskId) return TaskMemoryStatus::ArenaOwnerMismatch;
    if (kernelVirtualBase != arena.kernelVirtualBase || bytes != arena.bytes ||
        alignment != arena.alignment) {
        return TaskMemoryStatus::ArenaInvalid;
    }
    TaskMemoryStatus status = verify_slot_arena(*slot, handle);
    if (status != TaskMemoryStatus::Ok) return status;
    status = verify_task_arena_zero(handle);
    if (status != TaskMemoryStatus::Ok) return status;
    if (s_domain.nextLease == 0u) return TaskMemoryStatus::GenerationExhausted;
    arena.lease = s_domain.nextLease;
    s_domain.nextLease = s_domain.nextLease == UINT32_MAX ? 0u : s_domain.nextLease + 1u;
    arena.state = TaskArenaState::Bound;
    *outLease = arena.lease;
    return TaskMemoryStatus::Ok;
}

TaskMemoryStatus unbind_task_arena(TaskMemoryHandle handle, uint32_t lease,
                                   const ArenaQuiescence& evidence)
{
    if (!s_domain.initialized) return TaskMemoryStatus::NotInitialized;
    Slot* slot = nullptr;
    if (!resolve(handle, &slot)) return TaskMemoryStatus::StaleHandle;
    TaskArenaDescriptor& arena = slot->arena;
    if (arena.state != TaskArenaState::Bound) return TaskMemoryStatus::ArenaInvalid;
    if (lease == 0u || lease != arena.lease) return TaskMemoryStatus::ArenaLeaseMismatch;
    if (!evidence.managedReturned || !evidence.transitionFramesBalanced ||
        !evidence.runtimeShutdownCompleted || !evidence.referenceCensusComplete ||
        evidence.outstandingReferences != 0u) {
        return TaskMemoryStatus::ArenaReferenced;
    }
    arena.state = TaskArenaState::Allocated;
    arena.lease = 0u;
    return TaskMemoryStatus::Ok;
}

TaskMemoryStatus count_arena_references(TaskMemoryHandle handle, const uint64_t* words,
                                        uint64_t count, uint32_t* inOutReferences)
{
    if (!s_domain.initialized) return TaskMemoryStatus::NotInitialized;
    Slot* slot = nullptr;
    if (!resolve(handle, &slot)) return TaskMemoryStatus::StaleHandle;
    if (!words || !inOutReferences ||
        (reinterpret_cast<uintptr_t>(words) & (sizeof(uint64_t) - 1u)) != 0u) {
        return TaskMemoryStatus::InvalidArgument;
    }
    const TaskArenaDescriptor& arena = slot->arena;
    if (arena.state != TaskArenaState::Allocated && arena.state != TaskArenaState::Bound) {
        return TaskMemoryStatus::ArenaInvalid;
    }
    const volatile uint64_t* source = words;
    for (uint64_t i = 0; i < count; ++i) {
        const uint64_t value = source[i];
        if (value >= arena.kernelVirtualBase && value - arena.kernelVirtualBase <= arena.bytes &&
            *inOutReferences != UINT32_MAX) {
            ++*inOutReferences;
        }
    }
    return TaskMemoryStatus::Ok;
}

namespace {

static bool span_in_arena(const TaskArenaDescriptor& arena, uint64_t address, uint64_t bytes)
{
    return address >= arena.kernelVirtualBase && bytes <= arena.bytes &&
           address - arena.kernelVirtualBase <= arena.bytes - bytes;
}

// FNV-1a, 64-bit, over the arena; proves A is untouched by later tasks.
static uint64_t arena_digest(const TaskArenaDescriptor& arena)
{
    const volatile uint64_t* words = reinterpret_cast<const volatile uint64_t*>(
        static_cast<uintptr_t>(arena.kernelVirtualBase));
    uint64_t digest = 0xCBF29CE484222325ull;
    for (uint64_t i = 0; i < arena.bytes / sizeof(uint64_t); ++i) {
        digest = (digest ^ words[i]) * 0x100000001B3ull;
    }
    return digest;
}

#define R3B2_CHECK(condition) \
    do {                      \
        ++*check;             \
        if (!(condition)) return false; \
    } while (0)

// Reads the managed result only through task A's own frames and recomputes
// everything managed code claimed.
static bool verify_managed_result(const TaskArenaSession& s, const TaskArenaExecution& e,
                                  uint32_t* check, TaskArenaSessionReport* r)
{
    const TaskArenaDescriptor& arena = s.arena;
    R3B2_CHECK(e.managedReturned && e.managedReturn == GUIDEXOS_TASK_ARENA_FIXTURE_RETURN);
    R3B2_CHECK(verify_task_arena(s.taskA) == TaskMemoryStatus::Ok);
    R3B2_CHECK(frame_owned(s.recordPhysical, FrameKind::TaskPrivateData, s.taskAId, true) &&
               task_frame_pointer(s.recordPhysical, FrameKind::TaskPrivateData, s.taskAId) == s.record);
    const guidexos_nativeaot_task_arena_record record =
        *static_cast<const guidexos_nativeaot_task_arena_record*>(s.record);
    R3B2_CHECK(record.magic == GUIDEXOS_TASK_ARENA_RECORD_MAGIC &&
               record.version == GUIDEXOS_TASK_ARENA_CONTRACT_VERSION &&
               record.task_id == s.taskAId && record.arena_base == arena.kernelVirtualBase &&
               record.arena_bytes == arena.bytes);
    R3B2_CHECK(record.entry_marker == GUIDEXOS_TASK_ARENA_ENTRY_MARKER &&
               record.completion_marker == GUIDEXOS_TASK_ARENA_COMPLETION_MARKER);
    // The runtime's allocation context is the arena, and it moved.
    R3B2_CHECK(e.allocationLimit == arena.kernelVirtualBase + arena.bytes);
    R3B2_CHECK(e.allocationCursor > arena.kernelVirtualBase && e.allocationCursor <= e.allocationLimit);
    r->consumedBytes = static_cast<uint32_t>(e.allocationCursor - arena.kernelVirtualBase);
    // byte[] : type descriptor, 32-bit length, data at +16.
    const uint64_t arrayBytes = 16u + GUIDEXOS_TASK_ARENA_FIXTURE_ELEMENTS;
    R3B2_CHECK((record.array_object & 7u) == 0u && span_in_arena(arena, record.array_object, arrayBytes) &&
               record.array_object + arrayBytes <= e.allocationCursor);
    R3B2_CHECK(record.array_data == record.array_object + 16u &&
               record.array_length == GUIDEXOS_TASK_ARENA_FIXTURE_ELEMENTS);
    const uint64_t* arrayHeader = reinterpret_cast<const uint64_t*>(static_cast<uintptr_t>(record.array_object));
    R3B2_CHECK(arrayHeader[0] >= e.imageBase && arrayHeader[0] - e.imageBase < e.imageBytes &&
               static_cast<uint32_t>(arrayHeader[1]) == GUIDEXOS_TASK_ARENA_FIXTURE_ELEMENTS);
    ++r->objectsVerified;
    const uint8_t* data = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(record.array_data));
    uint32_t checksum = GUIDEXOS_TASK_ARENA_CHECKSUM_SEED;
    bool pattern = true;
    for (uint32_t i = 0; i < GUIDEXOS_TASK_ARENA_FIXTURE_ELEMENTS; ++i) {
        const uint8_t expected = static_cast<uint8_t>(i * 7u + (s.taskAId & 0xFFu));
        if (data[i] != expected) pattern = false;
        checksum = (checksum ^ expected) * GUIDEXOS_TASK_ARENA_CHECKSUM_PRIME;
    }
    R3B2_CHECK(pattern);
    R3B2_CHECK(record.checksum == checksum);
    r->checksum = checksum;
    // Fixture node: type descriptor, uint value at +8.
    R3B2_CHECK((record.node_object & 7u) == 0u && record.node_object != record.array_object &&
               span_in_arena(arena, record.node_object, 16u) &&
               record.node_object + 16u <= e.allocationCursor);
    const uint64_t* node = reinterpret_cast<const uint64_t*>(static_cast<uintptr_t>(record.node_object));
    R3B2_CHECK(node[0] >= e.imageBase && node[0] - e.imageBase < e.imageBytes && node[0] != arrayHeader[0]);
    R3B2_CHECK(static_cast<uint32_t>(node[1]) == (checksum ^ s.taskAId) &&
               record.node_value == (checksum ^ s.taskAId));
    ++r->objectsVerified;
    r->managedVerified = true;
    return true;
}

struct ArenaScratch {
    TaskMemoryHandle handle;
    bool live;
};

static bool finish_session_checks(TaskArenaSession& s, const TaskArenaExecution& e, uint32_t* check,
                                  ArenaScratch* native, ArenaScratch* taskB, TaskArenaSessionReport* r)
{
    R3B2_CHECK(sentinel_intact(s.sentinel, s.sentinelTask, s.sentinelData));
    if (!verify_managed_result(s, e, check, r)) return false;
    const uint64_t digest = arena_digest(s.arena);

    // M10. The accepted NativeAOT runtime has no in-process shutdown, so two
    // fields are structurally false and the refusal does not depend on the
    // census. A must stay owned, bound and unreclaimed.
    ArenaQuiescence evidence{};
    evidence.managedReturned = e.managedReturned;
    evidence.transitionFramesBalanced = e.transitionFramesBalanced;
    evidence.runtimeShutdownCompleted = false;
    evidence.referenceCensusComplete = false;
    evidence.outstandingReferences = e.outstandingReferences;
    r->unbindDecision = unbind_task_arena(s.taskA, s.arena.lease, evidence);
    R3B2_CHECK(r->unbindDecision == TaskMemoryStatus::ArenaReferenced);
    r->destroyDecision = destroy_task_memory(s.taskA);
    R3B2_CHECK(r->destroyDecision == TaskMemoryStatus::ArenaInUse);
    R3B2_CHECK(verify_task_arena(s.taskA) == TaskMemoryStatus::Ok);

    // A native-only task N: same size arena, never handed to a runtime, so
    // the ordinary owner teardown may reclaim it.
    R3B2_CHECK(create_task_memory(&native->handle) == TaskMemoryStatus::Ok);
    native->live = true;
    R3B2_CHECK(task_identity(native->handle, &r->nativeTask, nullptr) == TaskMemoryStatus::Ok);
    TaskArenaDescriptor nativeArena{};
    R3B2_CHECK(allocate_task_arena(native->handle, kTaskArenaVirtualBase, kManagedArenaBytes,
                                   GUIDEXOS_TASK_ARENA_ALIGNMENT, &nativeArena) == TaskMemoryStatus::Ok);
    for (uint32_t page = 0; page < nativeArena.pageCount; ++page) {
        R3B2_CHECK(write_pattern(arena_page_physical(nativeArena, page), FrameKind::TaskPrivateData,
                                 r->nativeTask, page));
        R3B2_CHECK(verify_pattern(arena_page_physical(nativeArena, page), FrameKind::TaskPrivateData,
                                  r->nativeTask, page));
    }
    R3B2_CHECK(destroy_task_memory(native->handle) == TaskMemoryStatus::Ok);
    native->live = false;
    for (uint32_t page = 0; page < nativeArena.pageCount; ++page) {
        R3B2_CHECK(frame_free_and_zero(arena_page_physical(nativeArena, page)));
    }
    r->nativeArenaReclaimed = true;

    // M12: task B.
    R3B2_CHECK(create_task_memory(&taskB->handle) == TaskMemoryStatus::Ok);
    taskB->live = true;
    const TaskMemoryHandle b = taskB->handle;
    R3B2_CHECK(task_identity(b, &r->taskB, nullptr) == TaskMemoryStatus::Ok &&
               r->taskB > r->nativeTask && r->taskB > s.taskAId);
    // An arena one page beyond what is left of B's budget allocates nothing.
    uint32_t owned = 0u;
    uint32_t budget = 0u;
    R3B2_CHECK(task_memory_usage(b, &owned, &budget) == TaskMemoryStatus::Ok);
    const uint32_t freeBefore = free_frames();
    TaskArenaDescriptor arenaB{};
    // Root is owned; three tables are missing, so budget - owned pages is
    // three frames too many.
    R3B2_CHECK(allocate_task_arena(b, kTaskArenaVirtualBase,
                                   static_cast<uint64_t>(budget - owned) * kArenaPageBytes,
                                   GUIDEXOS_TASK_ARENA_ALIGNMENT, &arenaB) == TaskMemoryStatus::BudgetExceeded);
    uint32_t ownedAfter = 0u;
    R3B2_CHECK(task_memory_usage(b, &ownedAfter, nullptr) == TaskMemoryStatus::Ok &&
               ownedAfter == owned && free_frames() == freeBefore);
    r->budgetEnforced = true;
    R3B2_CHECK(allocate_task_arena(b, kTaskArenaVirtualBase, kManagedArenaBytes,
                                   GUIDEXOS_TASK_ARENA_ALIGNMENT, &arenaB) == TaskMemoryStatus::Ok);
    R3B2_CHECK(verify_task_arena(b) == TaskMemoryStatus::Ok &&
               verify_task_arena_zero(b) == TaskMemoryStatus::Ok);
    R3B2_CHECK(!ranges_overlap(arenaB.physicalBase, arenaB.bytes, s.arena.physicalBase, s.arena.bytes));
    for (uint32_t i = 0; i < arenaB.pageCount; ++i) {
        for (uint32_t j = 0; j < nativeArena.pageCount; ++j) {
            if (arena_page_physical(arenaB, i) == arena_page_physical(nativeArena, j)) ++r->framesReusedByB;
        }
    }
    r->taskBFresh = true;

    // M13: stale, forged and wrong-owner identities.
    const TaskMemoryHandle stale = native->handle;
    TaskMemoryHandle forged = s.taskA;
    forged.generation += 1u;
    uint32_t lease = 0u;
    R3B2_CHECK(destroy_task_memory(stale) == TaskMemoryStatus::StaleHandle);
    R3B2_CHECK(verify_task_arena(stale) == TaskMemoryStatus::StaleHandle);
    R3B2_CHECK(bind_task_arena(stale, r->nativeTask, nativeArena.kernelVirtualBase, nativeArena.bytes,
                               nativeArena.alignment, &lease) == TaskMemoryStatus::StaleHandle && lease == 0u);
    R3B2_CHECK(task_frame_pointer(nativeArena.physicalBase, FrameKind::TaskPrivateData,
                                  r->nativeTask) == nullptr);
    R3B2_CHECK(destroy_task_memory(forged) == TaskMemoryStatus::StaleHandle);
    R3B2_CHECK(unbind_task_arena(b, s.arena.lease, evidence) == TaskMemoryStatus::ArenaInvalid);
    R3B2_CHECK(bind_task_arena(b, s.taskAId, arenaB.kernelVirtualBase, arenaB.bytes,
                               arenaB.alignment, &lease) == TaskMemoryStatus::ArenaOwnerMismatch && lease == 0u);
    R3B2_CHECK(release_task_frame(s.arena.physicalBase, FrameKind::TaskPrivateData, r->taskB) !=
               FrameStatus::Ok);
    r->staleRefusals = 8u;

    R3B2_CHECK(destroy_task_memory(b) == TaskMemoryStatus::Ok);
    taskB->live = false;
    R3B2_CHECK(sentinel_intact(s.sentinel, s.sentinelTask, s.sentinelData));
    r->sentinelIntact = true;

    TaskArenaDescriptor retained{};
    R3B2_CHECK(query_task_arena(s.taskA, &retained) == TaskMemoryStatus::Ok &&
               retained.state == TaskArenaState::Bound && retained.lease == s.arena.lease &&
               retained.physicalBase == s.arena.physicalBase);
    R3B2_CHECK(verify_task_arena(s.taskA) == TaskMemoryStatus::Ok && arena_digest(s.arena) == digest);
    R3B2_CHECK(task_memory_usage(s.taskA, &r->retainedFrames, nullptr) == TaskMemoryStatus::Ok &&
               r->retainedFrames == s.ownedFrames);
    r->arenaRetained = true;
    R3B2_CHECK(active_root_is_kernel());
    return true;
}

#undef R3B2_CHECK

} // namespace

TaskMemoryStatus begin_task_arena_session(TaskArenaSession* outSession)
{
    if (!outSession) return TaskMemoryStatus::InvalidArgument;
    *outSession = TaskArenaSession{};
    if (!s_domain.initialized) return TaskMemoryStatus::NotInitialized;
    TaskArenaSession s{};
    bool haveSentinel = false;
    bool haveA = false;
    TaskMemoryStatus status = create_task_memory(&s.sentinel);
    if (status == TaskMemoryStatus::Ok) {
        haveSentinel = true;
        (void)task_identity(s.sentinel, &s.sentinelTask, nullptr);
        status = map_task_page(s.sentinel, kTaskUserDataAddress, FrameKind::TaskPrivateData, &s.sentinelData);
    }
    if (status == TaskMemoryStatus::Ok &&
        !write_pattern(s.sentinelData, FrameKind::TaskPrivateData, s.sentinelTask, kSentinelPage)) {
        status = TaskMemoryStatus::LifecycleMismatch;
    }
    if (status == TaskMemoryStatus::Ok) status = create_task_memory(&s.taskA);
    if (status == TaskMemoryStatus::Ok) {
        haveA = true;
        (void)task_identity(s.taskA, &s.taskAId, nullptr);
        status = map_task_page(s.taskA, kTaskUserDataAddress, FrameKind::TaskPrivateData, &s.recordPhysical);
    }
    if (status == TaskMemoryStatus::Ok) {
        status = allocate_task_arena(s.taskA, kTaskArenaVirtualBase, kManagedArenaBytes,
                                     GUIDEXOS_TASK_ARENA_ALIGNMENT, &s.arena);
    }
    if (status == TaskMemoryStatus::Ok) {
        s.record = task_frame_pointer(s.recordPhysical, FrameKind::TaskPrivateData, s.taskAId);
        if (!s.record) status = TaskMemoryStatus::LifecycleMismatch;
    }
    if (status == TaskMemoryStatus::Ok) {
        guidexos_nativeaot_task_arena_record* record =
            static_cast<guidexos_nativeaot_task_arena_record*>(s.record);
        record->magic = GUIDEXOS_TASK_ARENA_RECORD_MAGIC;
        record->version = GUIDEXOS_TASK_ARENA_CONTRACT_VERSION;
        record->task_id = s.taskAId;
        record->arena_base = s.arena.kernelVirtualBase;
        record->arena_bytes = s.arena.bytes;
        status = task_memory_usage(s.taskA, &s.ownedFrames, &s.budgetFrames);
    }
    if (status == TaskMemoryStatus::Ok) {
        // Last step: until here nothing outside this file can hold a pointer.
        uint32_t lease = 0u;
        status = bind_task_arena(s.taskA, s.taskAId, s.arena.kernelVirtualBase, s.arena.bytes,
                                 s.arena.alignment, &lease);
        if (status == TaskMemoryStatus::Ok) status = query_task_arena(s.taskA, &s.arena);
    }
    if (status != TaskMemoryStatus::Ok) {
        if (haveA) (void)destroy_task_memory(s.taskA);
        if (haveSentinel) (void)destroy_task_memory(s.sentinel);
        return status;
    }
    s.active = true;
    *outSession = s;
    return TaskMemoryStatus::Ok;
}

void make_task_arena_binding(const TaskArenaSession& session,
                             guidexos_nativeaot_task_arena_binding* outBinding)
{
    if (!outBinding) return;
    *outBinding = guidexos_nativeaot_task_arena_binding{};
    if (!session.active) return;
    outBinding->magic = GUIDEXOS_TASK_ARENA_BINDING_MAGIC;
    outBinding->version = GUIDEXOS_TASK_ARENA_CONTRACT_VERSION;
    outBinding->structure_size = sizeof(*outBinding);
    outBinding->task_id = session.taskAId;
    outBinding->owner_slot = session.taskA.slot;
    outBinding->owner_generation = session.taskA.generation;
    outBinding->lease = session.arena.lease;
    outBinding->base = session.arena.kernelVirtualBase;
    outBinding->bytes = session.arena.bytes;
    outBinding->alignment = session.arena.alignment;
}

TaskMemoryStatus finish_task_arena_session(TaskArenaSession* session, const TaskArenaExecution& execution,
                                           TaskArenaSessionReport* outReport)
{
    if (!session || !outReport) return TaskMemoryStatus::InvalidArgument;
    *outReport = TaskArenaSessionReport{};
    outReport->status = TaskMemoryStatus::InvalidArgument;
    if (!s_domain.initialized || !session->active) return outReport->status;
    session->active = false;
    const uint64_t* kernelRoot = kernel_root_pointer();
    if (!kernelRoot) {
        outReport->status = TaskMemoryStatus::KernelHalfMismatch;
        return outReport->status;
    }
    snapshot_root(kernelRoot);
    uint32_t check = 0u;
    ArenaScratch native{};
    ArenaScratch taskB{};
    const bool ok = finish_session_checks(*session, execution, &check, &native, &taskB, outReport);
    if (native.live) (void)destroy_task_memory(native.handle);
    if (taskB.live) (void)destroy_task_memory(taskB.handle);
    // S never touched the runtime. A is retained whatever the outcome.
    const TaskMemoryStatus sentinel = destroy_task_memory(session->sentinel);
    outReport->kernelRootUnchanged = root_matches_snapshot(kernelRoot);
    outReport->status = !ok ? TaskMemoryStatus::LifecycleMismatch
                      : sentinel != TaskMemoryStatus::Ok ? sentinel
                      : !outReport->kernelRootUnchanged ? TaskMemoryStatus::KernelRootChanged
                                                        : TaskMemoryStatus::Ok;
    outReport->failedCheck = ok ? 0u : check;
    return outReport->status;
}

TaskMemoryStatus abandon_task_arena_session(TaskArenaSession* session, bool managedEntered)
{
    if (!session || !session->active) return TaskMemoryStatus::InvalidArgument;
    if (managedEntered) return TaskMemoryStatus::ArenaInUse;
    // The runtime was never entered, so each field is true of a runtime that
    // does not exist: no frames, nothing to shut down, no pointers.
    ArenaQuiescence neverUsed{};
    neverUsed.managedReturned = true;
    neverUsed.transitionFramesBalanced = true;
    neverUsed.runtimeShutdownCompleted = true;
    neverUsed.referenceCensusComplete = true;
    TaskMemoryStatus status = unbind_task_arena(session->taskA, session->arena.lease, neverUsed);
    if (status == TaskMemoryStatus::Ok) status = destroy_task_memory(session->taskA);
    const TaskMemoryStatus sentinel = destroy_task_memory(session->sentinel);
    session->active = false;
    return status != TaskMemoryStatus::Ok ? status : sentinel;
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
        s_domain.slots[slot].arena = TaskArenaDescriptor{};
        s_domain.slots[slot].ownedFrames = 0u;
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
    case TaskMemoryStatus::BudgetExceeded: return "budget-exceeded";
    case TaskMemoryStatus::LifecycleMismatch: return "lifecycle-mismatch";
    case TaskMemoryStatus::ArenaInvalid: return "arena-invalid";
    case TaskMemoryStatus::ArenaOwnerMismatch: return "arena-owner-mismatch";
    case TaskMemoryStatus::ArenaNotContiguous: return "arena-not-contiguous";
    case TaskMemoryStatus::ArenaNotZero: return "arena-not-zero";
    case TaskMemoryStatus::ArenaInUse: return "arena-in-use";
    case TaskMemoryStatus::ArenaLeaseMismatch: return "arena-lease-mismatch";
    case TaskMemoryStatus::ArenaReferenced: return "arena-referenced";
    default: return "unknown";
    }
}

} // namespace dotnet_task_memory
} // namespace memory
} // namespace kernel
