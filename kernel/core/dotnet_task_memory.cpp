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
};

struct DomainState {
    bool initialized;
    bool identityExhausted;
    uint32_t nextIdentity;
    uint32_t taskFrameBudget;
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
    const AddressSpaceStatus status = destroy_task_address_space(&slot->space, platform());
    s_domain.lastAddressStatus = status;
    if (status != AddressSpaceStatus::Ok) return TaskMemoryStatus::TeardownFailure;
    slot->live = false;
    slot->taskId = 0u;
    slot->space = TaskAddressSpace{};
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
    default: return "unknown";
    }
}

} // namespace dotnet_task_memory
} // namespace memory
} // namespace kernel
