#include "include/kernel/guarded_supervisor_stack.h"
#include "include/kernel/physical_frame_owner.h"

namespace kernel {
namespace memory {
namespace {

static const uint64_t kPageMask = kSupervisorStackPageBytes - 1u;
static const uint64_t kAddressMask = 0x000FFFFFFFFFF000ull;
static const uint64_t kPresent = 1ull;
static const uint64_t kWritable = 1ull << 1;
static const uint64_t kUser = 1ull << 2;
static const uint64_t kLargePage = 1ull << 7;
static const uint64_t kNoExecute = 1ull << 63;
static const uint32_t kPml4Index = 0u;
static const uint32_t kPdptIndex = 508u;
static const uint32_t kPdIndex = 0u;
static const uint8_t kUnusedPattern = 0xA5u;

struct ReservationState {
    uint64_t rootPhysical;
    uint64_t pdPhysical;
    uint64_t ptPhysical;
    uint64_t stackFrames[kRexxGuardedStackPages];
    uint32_t ownerId;
    bool active;
    bool busy;
    bool parentPublished;
    bool needsTlbInvalidation;
};

static ReservationState s_reservation;

struct PlatformGuard {
    const AddressSpacePlatform& platform;
    uint64_t savedState;
    explicit PlatformGuard(const AddressSpacePlatform& value)
        : platform(value), savedState(value.enterCriticalSection(value.context)) {}
    ~PlatformGuard() { platform.leaveCriticalSection(platform.context, savedState); }
};

static bool valid_platform(const AddressSpacePlatform& platform)
{
    return platform.mapPhysicalAddress && platform.readCurrentCr3 &&
           platform.ensureNxEnabled && platform.supportsSafeTlbInvalidation &&
           platform.invalidatePage && platform.enterCriticalSection &&
           platform.leaveCriticalSection;
}

static uint64_t pml4_index(uint64_t address) { return (address >> 39u) & 0x1FFu; }
static uint64_t pdpt_index(uint64_t address) { return (address >> 30u) & 0x1FFu; }
static uint64_t pd_index(uint64_t address) { return (address >> 21u) & 0x1FFu; }
static uint64_t pt_index(uint64_t address) { return (address >> 12u) & 0x1FFu; }

static uint64_t* map_table(uint64_t physical, const AddressSpacePlatform& platform)
{
    if ((physical & kPageMask) != 0u) return nullptr;
    uint64_t* table = static_cast<uint64_t*>(
        platform.mapPhysicalAddress(platform.context, physical & kAddressMask));
    if (!table || (reinterpret_cast<uintptr_t>(table) & kPageMask) != 0u) return nullptr;
    return table;
}

static uint64_t* map_kernel_pdpt(uint64_t rootPhysical,
                                 const AddressSpacePlatform& platform)
{
    uint64_t* root = map_table(rootPhysical, platform);
    if (!root) return nullptr;
    const uint64_t rootEntry = root[kPml4Index];
    if ((rootEntry & (kPresent | kWritable)) != (kPresent | kWritable) ||
        (rootEntry & (kUser | kLargePage)) != 0u) return nullptr;
    return map_table(rootEntry & kAddressMask, platform);
}

static bool invalidate_reservation(const AddressSpacePlatform& platform)
{
    const uint64_t end = kRexxGuardedStackWindowBase +
                         kSupervisorStackPageBytes + kRexxGuardedStackUsableBytes;
    for (uint64_t address = kRexxGuardedStackWindowBase; address < end;
         address += kSupervisorStackPageBytes) {
        if (!platform.invalidatePage(platform.context, address)) return false;
    }
    return true;
}

static bool free_unmapped_frames(uint32_t ownerId)
{
    bool okay = true;
    for (uint32_t i = 0; i < kRexxGuardedStackPages; ++i) {
        const uint64_t physical = s_reservation.stackFrames[i];
        if (physical == 0u) continue;
        FrameInfo info{};
        if (query_frame(physical, &info) != FrameStatus::Ok ||
            info.kind != FrameKind::KernelSupervisorStack || info.taskId != ownerId) {
            okay = false;
            continue;
        }
        if (info.mapped &&
            set_task_frame_mapped(physical, FrameKind::KernelSupervisorStack,
                                  ownerId, false) != FrameStatus::Ok) {
            okay = false;
            continue;
        }
        if (release_task_frame(physical, FrameKind::KernelSupervisorStack,
                               ownerId) != FrameStatus::Ok) {
            okay = false;
            continue;
        }
        s_reservation.stackFrames[i] = 0u;
    }
    if (s_reservation.ptPhysical != 0u) {
        if (release_task_frame(s_reservation.ptPhysical, FrameKind::PageTableStorage,
                               ownerId) != FrameStatus::Ok) okay = false;
        else s_reservation.ptPhysical = 0u;
    }
    if (s_reservation.pdPhysical != 0u) {
        if (release_task_frame(s_reservation.pdPhysical, FrameKind::PageTableStorage,
                               ownerId) != FrameStatus::Ok) okay = false;
        else s_reservation.pdPhysical = 0u;
    }
    return okay;
}

static void fill_handle(uint32_t ownerId, GuardedSupervisorStack* outStack)
{
    outStack->guardBase = kRexxGuardedStackWindowBase;
    outStack->usableBase = kRexxGuardedStackWindowBase + kSupervisorStackPageBytes;
    outStack->usableTop = outStack->usableBase + kRexxGuardedStackUsableBytes;
    outStack->usableBytes = kRexxGuardedStackUsableBytes;
    outStack->ownerId = ownerId;
    outStack->mappedPages = kRexxGuardedStackPages;
    outStack->active = true;
}

static void reset_state()
{
    s_reservation = ReservationState{};
}

static void leave_retryable(const AddressSpacePlatform& platform)
{
    PlatformGuard guard(platform);
    s_reservation.active = true;
    s_reservation.busy = false;
}

} // namespace

GuardedStackStatus reserve_rexx_supervisor_stack(
    uint32_t ownerId, const AddressSpacePlatform& platform,
    GuardedSupervisorStack* outStack)
{
    if (!outStack || ownerId == 0u || !valid_platform(platform) ||
        pml4_index(kRexxGuardedStackWindowBase) != kPml4Index ||
        pdpt_index(kRexxGuardedStackWindowBase) != kPdptIndex ||
        pd_index(kRexxGuardedStackWindowBase) != kPdIndex ||
        pt_index(kRexxGuardedStackWindowBase) != 0u) {
        return GuardedStackStatus::InvalidArgument;
    }
    *outStack = GuardedSupervisorStack{};
    if (!frame_owner_initialized()) return GuardedStackStatus::FrameOwnerUnavailable;
    if (!platform.ensureNxEnabled(platform.context) ||
        !platform.supportsSafeTlbInvalidation(platform.context)) {
        return GuardedStackStatus::UnsupportedConfiguration;
    }
    {
        PlatformGuard guard(platform);
        if (s_reservation.active || s_reservation.busy)
            return GuardedStackStatus::AlreadyActive;
        reset_state();
        s_reservation.busy = true;
        s_reservation.ownerId = ownerId;
        s_reservation.rootPhysical =
            platform.readCurrentCr3(platform.context) & kAddressMask;
    }
    if (s_reservation.rootPhysical == 0u ||
        (s_reservation.rootPhysical & kPageMask) != 0u) {
        reset_state();
        return GuardedStackStatus::PhysicalMappingUnavailable;
    }

    GuardedStackStatus failure = GuardedStackStatus::OutOfFrames;
    for (uint32_t page = 0; page < kRexxGuardedStackPages; ++page) {
        const FrameStatus allocation = allocate_task_frame(
            FrameKind::KernelSupervisorStack, ownerId,
            &s_reservation.stackFrames[page]);
        if (allocation != FrameStatus::Ok) {
            if (allocation == FrameStatus::PhysicalMappingUnavailable)
                failure = GuardedStackStatus::PhysicalMappingUnavailable;
            goto rollback_unpublished;
        }
        void* pointer = task_frame_pointer(s_reservation.stackFrames[page],
                                            FrameKind::KernelSupervisorStack, ownerId);
        if (!pointer) {
            failure = GuardedStackStatus::PhysicalMappingUnavailable;
            goto rollback_unpublished;
        }
        uint8_t* bytes = static_cast<uint8_t*>(pointer);
        for (uint32_t offset = 0; offset < kSupervisorStackPageBytes; ++offset)
            bytes[offset] = kUnusedPattern;
    }

    {
        FrameStatus tableAllocation = allocate_task_frame(
            FrameKind::PageTableStorage, ownerId, &s_reservation.pdPhysical);
        if (tableAllocation != FrameStatus::Ok) {
            if (tableAllocation == FrameStatus::PhysicalMappingUnavailable)
                failure = GuardedStackStatus::PhysicalMappingUnavailable;
            goto rollback_unpublished;
        }
        tableAllocation = allocate_task_frame(FrameKind::PageTableStorage, ownerId,
                                              &s_reservation.ptPhysical);
        if (tableAllocation != FrameStatus::Ok) {
            if (tableAllocation == FrameStatus::PhysicalMappingUnavailable)
                failure = GuardedStackStatus::PhysicalMappingUnavailable;
            goto rollback_unpublished;
        }
    }

    {
        uint64_t* pdpt = map_kernel_pdpt(s_reservation.rootPhysical, platform);
        if (!pdpt) {
            failure = GuardedStackStatus::PhysicalMappingUnavailable;
            goto rollback_unpublished;
        }
        if (pdpt[kPdptIndex] != 0u) {
            failure = GuardedStackStatus::VirtualRangeCollision;
            goto rollback_unpublished;
        }

        uint64_t* pt = static_cast<uint64_t*>(task_frame_pointer(
            s_reservation.ptPhysical, FrameKind::PageTableStorage, ownerId));
        uint64_t* pd = static_cast<uint64_t*>(task_frame_pointer(
            s_reservation.pdPhysical, FrameKind::PageTableStorage, ownerId));
        if (!pt || !pd) {
            failure = GuardedStackStatus::PhysicalMappingUnavailable;
            goto rollback_unpublished;
        }
        for (uint32_t entry = 0u; entry < 512u; ++entry) {
            pt[entry] = 0u;
            pd[entry] = 0u;
        }
        pd[kPdIndex] = s_reservation.ptPhysical | kPresent | kWritable;

        for (uint32_t page = 0; page < kRexxGuardedStackPages; ++page) {
            if (set_task_frame_mapped(s_reservation.stackFrames[page],
                                      FrameKind::KernelSupervisorStack,
                                      ownerId, true) != FrameStatus::Ok) {
                failure = GuardedStackStatus::OwnershipMismatch;
                goto rollback_unpublished;
            }
            pt[1u + page] = s_reservation.stackFrames[page] |
                            kPresent | kWritable | kNoExecute;
        }

        // Publish the complete subtree only after every leaf and ownership bit
        // is ready. The fixed window is shared through PML4[0].
        {
            PlatformGuard guard(platform);
            if (pdpt[kPdptIndex] != 0u) {
                failure = GuardedStackStatus::VirtualRangeCollision;
                goto rollback_unpublished;
            }
            pdpt[kPdptIndex] = s_reservation.pdPhysical | kPresent | kWritable;
            s_reservation.parentPublished = true;
            s_reservation.needsTlbInvalidation = true;
        }
    }

    if (!invalidate_reservation(platform)) {
        leave_retryable(platform);
        fill_handle(ownerId, outStack);
        return GuardedStackStatus::TlbInvalidationFailure;
    }
    {
        PlatformGuard guard(platform);
        s_reservation.active = true;
        s_reservation.busy = false;
        s_reservation.needsTlbInvalidation = false;
        fill_handle(ownerId, outStack);
    }
    return GuardedStackStatus::Ok;

rollback_unpublished:
    // The parent entry is still absent, so these leaf entries were never
    // reachable. Clearing them lets frame accounting unwind safely.
    if (s_reservation.ptPhysical != 0u) {
        uint64_t* pt = static_cast<uint64_t*>(task_frame_pointer(
            s_reservation.ptPhysical, FrameKind::PageTableStorage, ownerId));
        if (pt) {
            for (uint32_t page = 1; page <= kRexxGuardedStackPages; ++page)
                pt[page] = 0u;
        }
    }
    if (!free_unmapped_frames(ownerId)) {
        leave_retryable(platform);
        fill_handle(ownerId, outStack);
        return GuardedStackStatus::OwnershipMismatch;
    }
    reset_state();
    return failure;
}

GuardedStackStatus release_rexx_supervisor_stack(
    GuardedSupervisorStack* stack, const AddressSpacePlatform& platform)
{
    if (!stack || !stack->active || !valid_platform(platform))
        return GuardedStackStatus::InvalidArgument;
    if (!platform.supportsSafeTlbInvalidation(platform.context))
        return GuardedStackStatus::UnsupportedConfiguration;

    {
        PlatformGuard guard(platform);
        if (!s_reservation.active || s_reservation.busy ||
            s_reservation.ownerId != stack->ownerId ||
            stack->guardBase != kRexxGuardedStackWindowBase ||
            stack->usableBase != kRexxGuardedStackWindowBase + kSupervisorStackPageBytes ||
            stack->usableTop != stack->usableBase + kRexxGuardedStackUsableBytes ||
            stack->usableBytes != kRexxGuardedStackUsableBytes ||
            stack->mappedPages != kRexxGuardedStackPages) {
            return GuardedStackStatus::OwnershipMismatch;
        }
        if ((platform.readCurrentCr3(platform.context) & kAddressMask) !=
            s_reservation.rootPhysical) {
            return GuardedStackStatus::ActiveAddressSpaceMismatch;
        }
        s_reservation.busy = true;
    }

    if (s_reservation.parentPublished) {
        uint64_t* pdpt = map_kernel_pdpt(s_reservation.rootPhysical, platform);
        uint64_t* pd = static_cast<uint64_t*>(task_frame_pointer(
            s_reservation.pdPhysical, FrameKind::PageTableStorage, stack->ownerId));
        uint64_t* pt = static_cast<uint64_t*>(task_frame_pointer(
            s_reservation.ptPhysical, FrameKind::PageTableStorage, stack->ownerId));
        if (!pdpt || !pd || !pt) {
            leave_retryable(platform);
            return GuardedStackStatus::PhysicalMappingUnavailable;
        }
        const uint64_t expectedParent = s_reservation.pdPhysical | kPresent | kWritable;
        const uint64_t expectedChild = s_reservation.ptPhysical | kPresent | kWritable;
        if (pdpt[kPdptIndex] != expectedParent || pd[kPdIndex] != expectedChild) {
            leave_retryable(platform);
            return GuardedStackStatus::OwnershipMismatch;
        }

        for (uint32_t page = 1; page <= kRexxGuardedStackPages; ++page)
            pt[page] = 0u;
        s_reservation.needsTlbInvalidation = true;
        if (!invalidate_reservation(platform)) {
            leave_retryable(platform);
            return GuardedStackStatus::TlbInvalidationFailure;
        }

        // First remove the child link, then the parent link. If the second
        // invalidation cannot complete, the owned tables remain detached and
        // the next release call retries the range before freeing their frames.
        pd[kPdIndex] = 0u;
        pdpt[kPdptIndex] = 0u;
        s_reservation.parentPublished = false;
        if (!invalidate_reservation(platform)) {
            leave_retryable(platform);
            return GuardedStackStatus::TlbInvalidationFailure;
        }
        s_reservation.needsTlbInvalidation = false;
    } else if (s_reservation.needsTlbInvalidation) {
        if (!invalidate_reservation(platform)) {
            leave_retryable(platform);
            return GuardedStackStatus::TlbInvalidationFailure;
        }
        s_reservation.needsTlbInvalidation = false;
    }

    if (!free_unmapped_frames(stack->ownerId)) {
        leave_retryable(platform);
        return GuardedStackStatus::OwnershipMismatch;
    }
    reset_state();
    *stack = GuardedSupervisorStack{};
    return GuardedStackStatus::Ok;
}

const char* guarded_stack_status_name(GuardedStackStatus status)
{
    switch (status) {
    case GuardedStackStatus::Ok: return "ok";
    case GuardedStackStatus::InvalidArgument: return "invalid-argument";
    case GuardedStackStatus::FrameOwnerUnavailable: return "frame-owner-unavailable";
    case GuardedStackStatus::UnsupportedConfiguration: return "unsupported-configuration";
    case GuardedStackStatus::AlreadyActive: return "already-active";
    case GuardedStackStatus::OutOfFrames: return "out-of-frames";
    case GuardedStackStatus::PhysicalMappingUnavailable: return "physical-mapping-unavailable";
    case GuardedStackStatus::VirtualRangeCollision: return "virtual-range-collision";
    case GuardedStackStatus::OwnershipMismatch: return "ownership-mismatch";
    case GuardedStackStatus::TlbInvalidationFailure: return "tlb-invalidation-failure";
    case GuardedStackStatus::ActiveAddressSpaceMismatch: return "active-address-space-mismatch";
    }
    return "unknown";
}

} // namespace memory
} // namespace kernel
