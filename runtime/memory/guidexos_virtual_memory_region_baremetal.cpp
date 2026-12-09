#include "guidexos_virtual_memory_region.h"

#if defined(GXOS_BARE_METAL) && defined(GXOS_TRUE_VIRTUAL_MEMORY)

#include "kernel/address_space.h"
#if defined(GXOS_NATIVEAOT_C188R12R4R5R4R5R2R2_NATIVE_ALLOC)
#include "tools/dotnet/runtime-pack/src/platform/guidexos_nativeaot_native_alloc_record.h"
extern "C" void guideXosNativeAotNativeAllocBackendFailure(
    uint32_t operation, uint32_t branch, uint32_t status,
    uint32_t statusSource);
#endif

namespace gxos_vm_true_compat {
using size_t = ::size_t;
using uint8_t = ::uint8_t;
using uint32_t = ::uint32_t;
using uint64_t = ::uint64_t;
using uintptr_t = ::uintptr_t;
}
#define std gxos_vm_true_compat

namespace gxos {
namespace runtime {
namespace virtual_memory {

namespace detail {
struct RegionAccess {
    static void*& state(VirtualMemoryRegion& region) { return region.opaqueState; }
    static std::uint64_t& generation(VirtualMemoryRegion& region) {
        return region.generation;
    }
};
} // namespace detail

namespace {

using kernel::memory::address_space::AddressSpace;
using kernel::memory::address_space::FrameOwner;
using kernel::memory::address_space::FrameReleaseReason;
using kernel::memory::address_space::FrameAccounting;
using kernel::memory::address_space::MappingInfo;

#if defined(GUIDEXOS_NATIVEAOT_C011EC96_PHYSICAL_FRAME_PROVENANCE)
extern "C" void guideXosNativeAotC011EC96RollbackObserved(
    uint32_t stage, uint64_t firstPage, uint64_t pageCount,
    uint64_t newlyAllocatedPages);
#endif

constexpr std::size_t kPageSize = 4096;
constexpr std::uintptr_t kRuntimeRangeBase = 0x100000000ULL;
constexpr std::size_t kRuntimeRangeSize = 128 * 1024 * 1024;
#if defined(GXOS_NATIVEAOT_GC_STARTUP_QEMU_TEST) || defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
// NativeAOT startup keeps a bounded set of ordinary PAL allocations live
// while Workstation GC constructs its initial heap.  This is still the same
// production reservation backend, with a larger metadata bound for the
// application path.
constexpr std::size_t kMaxRegions = 128;
#else
constexpr std::size_t kMaxRegions = 32;
#endif
#if defined(GXOS_NATIVEAOT_GC_STARTUP_QEMU_TEST) || defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
// The Workstation GC reserves a larger initial region than the ordinary VM
// smoke tests.  The production NativeAOT application path uses the same
// normal reservation backend and needs this capacity without enabling any
// proof-mode launcher or diagnostic VM hook.
constexpr std::size_t kMaxRegionPages = 32768;
#else
constexpr std::size_t kMaxRegionPages = 1024;
#endif
constexpr std::size_t kMaxRegionSize = kMaxRegionPages * kPageSize;

constexpr std::uint64_t kPtePresent = 1ULL << 0;
constexpr std::uint64_t kPteWritable = 1ULL << 1;
constexpr std::uint64_t kPteNoExecute = 1ULL << 63;

struct PageRecord {
    bool committed;
    // Transient per-page marks used only inside one commit()/protect() call
    // and always cleared before it returns. They replace per-call scratch
    // arrays of kMaxRegionPages bytes (32 KiB each in the NativeAOT
    // production profile), which overflowed the 16 KiB kernel boot stack and
    // overwrote the BSS linked below it. They occupy padding after
    // `committed`, so PageRecord and g_regions keep their size.
    bool pendingNew;
    bool pendingProtection;
    std::uint64_t physicalAddress;
    MemoryProtection protection;
};
static_assert(sizeof(PageRecord) == 3 * sizeof(std::uint64_t),
              "pending marks must stay in PageRecord padding");

struct BareRegionState {
    bool active;
    AddressSpace* owner;
    std::uintptr_t base;
    std::size_t size;
    std::size_t pageCount;
    std::uint64_t generation;
    std::size_t committedPages;
    PageRecord pages[kMaxRegionPages];
};

BareRegionState g_regions[kMaxRegions] = {};
std::uint64_t g_nextGeneration = 1;
const char* g_diagnostic = "bare-metal true reservation backend: not initialized";

#if defined(GXOS_NATIVEAOT_C188R12R4R5R4R5R2R2_NATIVE_ALLOC)
void nativeAllocBackendFailure(uint32_t operation, uint32_t branch,
                               VmResult result) {
    guideXosNativeAotNativeAllocBackendFailure(
        operation, branch, static_cast<uint32_t>(result),
        GX_NATIVE_ALLOC_STATUS_VM_RESULT);
}
void nativeAllocBackendBooleanFailure(uint32_t operation, uint32_t branch) {
    guideXosNativeAotNativeAllocBackendFailure(
        operation, branch, 0u, GX_NATIVE_ALLOC_STATUS_KERNEL_BOOLEAN);
}
#endif

void diagnostic(const char* message) {
    g_diagnostic = message == nullptr ? "bare-metal VM diagnostic unavailable" : message;
}

bool isPowerOfTwo(std::size_t value) {
    return value != 0 && (value & (value - 1)) == 0;
}

bool checkedAdd(std::size_t left, std::size_t right, std::size_t* result) {
    if (result == nullptr || right > static_cast<std::size_t>(-1) - left) return false;
    *result = left + right;
    return true;
}

bool roundUp(std::size_t value, std::size_t alignment, std::size_t* result) {
    if (alignment == 0) return false;
    const std::size_t remainder = value % alignment;
    if (remainder == 0) {
        if (result != nullptr) *result = value;
        return result != nullptr;
    }
    return checkedAdd(value, alignment - remainder, result);
}

bool validPageRange(const BareRegionState& state, std::size_t offset,
                    std::size_t size, std::size_t* firstPage,
                    std::size_t* pageCount) {
    if (size == 0 || (offset % kPageSize) != 0 || (size % kPageSize) != 0 ||
        offset > state.size || size > state.size - offset) return false;
    if (firstPage != nullptr) *firstPage = offset / kPageSize;
    if (pageCount != nullptr) *pageCount = size / kPageSize;
    return true;
}

void clearRegion(VirtualMemoryRegion& region) {
    region.base = nullptr;
    region.reservedSize = 0;
    region.committedSize = 0;
    detail::RegionAccess::state(region) = nullptr;
    detail::RegionAccess::generation(region) = 0;
}

BareRegionState* stateFor(VirtualMemoryRegion& region) {
    if (detail::RegionAccess::state(region) == nullptr ||
        detail::RegionAccess::generation(region) == 0) return nullptr;
    BareRegionState* state = static_cast<BareRegionState*>(
        detail::RegionAccess::state(region));
    AddressSpace* owner = kernel::memory::address_space::current();
    for (std::size_t index = 0; index < kMaxRegions; ++index) {
        if (&g_regions[index] == state && state->active &&
            state->owner == owner && state->generation ==
                detail::RegionAccess::generation(region)) {
            return state;
        }
    }
    return nullptr;
}

BareRegionState* stateForAddress(const void* address, std::size_t* pageIndex) {
    const std::uintptr_t value = reinterpret_cast<std::uintptr_t>(address);
    AddressSpace* owner = kernel::memory::address_space::current();
    if (owner == nullptr || value < kRuntimeRangeBase ||
        value >= kRuntimeRangeBase + kRuntimeRangeSize) return nullptr;
    for (std::size_t index = 0; index < kMaxRegions; ++index) {
        BareRegionState& state = g_regions[index];
        if (!state.active || state.owner != owner) continue;
        if (value >= state.base && value < state.base + state.size) {
            if (pageIndex != nullptr) *pageIndex = (value - state.base) / kPageSize;
            return &state;
        }
    }
    return nullptr;
}

bool overlaps(const BareRegionState& state, std::uintptr_t base,
              std::size_t size) {
    return state.active && base < state.base + state.size &&
        state.base < base + size;
}

bool supportedProtection(MemoryProtection protection) {
    return protection == MemoryProtection::NoAccess ||
        protection == MemoryProtection::ReadOnly ||
        protection == MemoryProtection::ReadWrite;
}

std::uint64_t pageFlags(MemoryProtection protection) {
    switch (protection) {
    case MemoryProtection::NoAccess:
        // Retain the physical identity in the PTE but clear Present. This
        // keeps ownership intact while making the virtual page fault.
        return kPteNoExecute;
    case MemoryProtection::ReadOnly:
        return kPtePresent | kPteNoExecute;
    case MemoryProtection::ReadWrite:
        return kPtePresent | kPteWritable | kPteNoExecute;
    default:
        return 0;
    }
}

bool mappingMatches(const BareRegionState& state, std::size_t pageIndex,
                    MappingInfo* mapping) {
    const bool hasMapping = kernel::memory::address_space::queryPage(
        state.owner, state.base + pageIndex * kPageSize, mapping);
    const PageRecord& page = state.pages[pageIndex];
    // Reservation does not create a leaf PTE.  Accepting a stale non-present
    // entry here would hide disagreement between metadata and page tables.
    if (!page.committed) return !hasMapping;
    const std::uint64_t expectedFlags = pageFlags(page.protection);
    return hasMapping && mapping->hasEntry &&
        mapping->physicalAddress == page.physicalAddress &&
        mapping->present == (page.protection != MemoryProtection::NoAccess) &&
        (mapping->flags & (kPtePresent | kPteWritable | kPteNoExecute)) ==
            expectedFlags;
}

bool mapCommittedPage(BareRegionState& state, std::size_t pageIndex,
                      std::uint64_t physicalAddress,
                      MemoryProtection protection) {
    const std::uintptr_t address = state.base + pageIndex * kPageSize;
    return kernel::memory::address_space::mapPage(
        state.owner, address, physicalAddress, pageFlags(protection));
}

void clearPendingMarks(BareRegionState& state, std::size_t firstPage,
                       std::size_t pageCount) {
    for (std::size_t index = 0; index < pageCount; ++index) {
        state.pages[firstPage + index].pendingNew = false;
        state.pages[firstPage + index].pendingProtection = false;
    }
}

// Undoes the pages this commit() mapped (pendingNew) and clears every
// transient mark in the range.
void rollbackNewPages(BareRegionState& state, std::size_t firstPage,
                      std::size_t pageCount) {
    for (std::size_t index = 0; index < pageCount; ++index) {
        const std::size_t pageIndex = firstPage + index;
        if (!state.pages[pageIndex].pendingNew) continue;
        const std::uintptr_t address = state.base + pageIndex * kPageSize;
        (void)kernel::memory::address_space::unmapPage(state.owner, address, nullptr);
        const std::uint64_t physical = state.pages[pageIndex].physicalAddress;
        if (physical != 0) {
            (void)kernel::memory::address_space::zeroFrame(physical);
            (void)kernel::memory::address_space::releaseFrame(
                physical, FrameOwner::VmRegion, FrameReleaseReason::Other);
        }
        state.pages[pageIndex] = PageRecord{};
    }
    clearPendingMarks(state, firstPage, pageCount);
}

bool releaseState(BareRegionState& state, FrameReleaseReason reason) {
    // Remove all virtual mappings first. A committed NoAccess page still has
    // a non-present physical PTE and is cleared by unmapPage as well.
    for (std::size_t index = 0; index < state.pageCount; ++index) {
        if (!state.pages[index].committed) continue;
        MappingInfo removed{};
        if (!kernel::memory::address_space::unmapPage(
                state.owner, state.base + index * kPageSize, &removed)) {
            diagnostic("page-table unmap failed during region release");
            return false;
        }
        if (removed.hasEntry && removed.physicalAddress !=
                state.pages[index].physicalAddress) {
            diagnostic("page-table frame disagrees with region metadata");
            return false;
        }
    }
    for (std::size_t index = 0; index < state.pageCount; ++index) {
        if (!state.pages[index].committed) continue;
        const std::uint64_t physical = state.pages[index].physicalAddress;
        (void)kernel::memory::address_space::zeroFrame(physical);
        if (!kernel::memory::address_space::releaseFrame(
                physical, FrameOwner::VmRegion, reason)) {
            diagnostic("physical frame release failed during region release");
            return false;
        }
        state.pages[index] = PageRecord{};
    }
    state.committedPages = 0;
    state.active = false;
    state.owner = nullptr;
    state.generation = 0;
    return true;
}

} // namespace

VirtualMemoryRegion::VirtualMemoryRegion()
    : base(nullptr), reservedSize(0), committedSize(0),
      opaqueState(nullptr), generation(0) {}

VirtualMemoryRegion::~VirtualMemoryRegion() {
    if (detail::RegionAccess::state(*this) != nullptr) (void)release(*this);
}

VmResult reserve(std::size_t size, std::size_t alignment, void* preferredBase,
                 VirtualMemoryRegion* region) {
    if (region == nullptr) {
#if defined(GXOS_NATIVEAOT_C188R12R4R5R4R5R2R2_NATIVE_ALLOC)
        nativeAllocBackendFailure(GX_NATIVE_ALLOC_OP_VM_RESERVE,
            GX_NATIVE_ALLOC_BRANCH_VM_RESERVE_INVALID_ARGUMENT, VmResult::InvalidArgument);
#endif
        return VmResult::InvalidArgument;
    }
    if (detail::RegionAccess::state(*region) != nullptr) {
#if defined(GXOS_NATIVEAOT_C188R12R4R5R4R5R2R2_NATIVE_ALLOC)
        nativeAllocBackendFailure(GX_NATIVE_ALLOC_OP_VM_RESERVE,
            GX_NATIVE_ALLOC_BRANCH_VM_RESERVE_ALREADY_RESERVED, VmResult::AlreadyReserved);
#endif
        return VmResult::AlreadyReserved;
    }
    AddressSpace* owner = kernel::memory::address_space::current();
    if (owner == nullptr) {
        diagnostic("true reservation backend has no initialized address space");
#if defined(GXOS_NATIVEAOT_C188R12R4R5R4R5R2R2_NATIVE_ALLOC)
        nativeAllocBackendFailure(GX_NATIVE_ALLOC_OP_VM_RESERVE,
            GX_NATIVE_ALLOC_BRANCH_VM_RESERVE_NO_ADDRESS_SPACE, VmResult::Unsupported);
#endif
        return VmResult::Unsupported;
    }
    if (size == 0) {
#if defined(GXOS_NATIVEAOT_C188R12R4R5R4R5R2R2_NATIVE_ALLOC)
        nativeAllocBackendFailure(GX_NATIVE_ALLOC_OP_VM_RESERVE,
            GX_NATIVE_ALLOC_BRANCH_VM_RESERVE_INVALID_ARGUMENT, VmResult::InvalidArgument);
#endif
        return VmResult::InvalidArgument;
    }
    if (alignment == 0) alignment = kPageSize;
    if (!isPowerOfTwo(alignment) || alignment < kPageSize) {
#if defined(GXOS_NATIVEAOT_C188R12R4R5R4R5R2R2_NATIVE_ALLOC)
        nativeAllocBackendFailure(GX_NATIVE_ALLOC_OP_VM_RESERVE,
            GX_NATIVE_ALLOC_BRANCH_VM_RESERVE_ALIGNMENT, VmResult::AlignmentError);
#endif
        return VmResult::AlignmentError;
    }
    std::size_t roundedSize = 0;
    if (!roundUp(size, kPageSize, &roundedSize) || roundedSize == 0 ||
        roundedSize > kMaxRegionSize) {
#if defined(GXOS_NATIVEAOT_C188R12R4R5R4R5R2R2_NATIVE_ALLOC)
        nativeAllocBackendFailure(GX_NATIVE_ALLOC_OP_VM_RESERVE,
            GX_NATIVE_ALLOC_BRANCH_VM_RESERVE_RANGE, VmResult::RangeOverflow);
#endif
        return VmResult::RangeOverflow;
    }

    std::uintptr_t requested = 0;
    if (preferredBase != nullptr) {
        requested = reinterpret_cast<std::uintptr_t>(preferredBase);
        if ((requested % kPageSize) != 0 || (requested % alignment) != 0) {
            diagnostic("preferred base alignment rejected");
#if defined(GXOS_NATIVEAOT_C188R12R4R5R4R5R2R2_NATIVE_ALLOC)
            nativeAllocBackendFailure(GX_NATIVE_ALLOC_OP_VM_RESERVE,
                GX_NATIVE_ALLOC_BRANCH_VM_RESERVE_PREFERRED_ALIGNMENT, VmResult::AlignmentError);
#endif
            return VmResult::AlignmentError;
        }
        if (requested < kRuntimeRangeBase ||
            requested > kRuntimeRangeBase + kRuntimeRangeSize - roundedSize) {
            diagnostic("preferred base is outside the runtime reservation range");
#if defined(GXOS_NATIVEAOT_C188R12R4R5R4R5R2R2_NATIVE_ALLOC)
            nativeAllocBackendFailure(GX_NATIVE_ALLOC_OP_VM_RESERVE,
                GX_NATIVE_ALLOC_BRANCH_VM_RESERVE_PREFERRED_RANGE, VmResult::AddressUnavailable);
#endif
            return VmResult::AddressUnavailable;
        }
    }

    std::uintptr_t selected = 0;
    const std::uintptr_t end = kRuntimeRangeBase + kRuntimeRangeSize - roundedSize;
    const std::uintptr_t first = preferredBase == nullptr ? kRuntimeRangeBase : requested;
    for (std::uintptr_t candidate = first; candidate <= end; candidate += kPageSize) {
        if ((candidate % alignment) != 0) {
            if (preferredBase != nullptr) break;
            continue;
        }
        bool free = true;
        for (std::size_t index = 0; index < kMaxRegions; ++index) {
            if (overlaps(g_regions[index], candidate, roundedSize)) {
                free = false;
                break;
            }
        }
        if (free && !kernel::memory::address_space::rangeHasPresentMapping(
                owner, candidate, roundedSize / kPageSize)) {
            selected = candidate;
            break;
        }
        if (preferredBase != nullptr) break;
    }
    if (selected == 0) {
        diagnostic("requested virtual interval is unavailable");
#if defined(GXOS_NATIVEAOT_C188R12R4R5R4R5R2R2_NATIVE_ALLOC)
        nativeAllocBackendFailure(GX_NATIVE_ALLOC_OP_VM_RESERVE,
            GX_NATIVE_ALLOC_BRANCH_VM_RESERVE_ADDRESS_UNAVAILABLE, VmResult::AddressUnavailable);
#endif
        return VmResult::AddressUnavailable;
    }

    BareRegionState* state = nullptr;
    for (std::size_t index = 0; index < kMaxRegions; ++index) {
        if (!g_regions[index].active) {
            state = &g_regions[index];
            break;
        }
    }
    if (state == nullptr) {
        diagnostic("reservation metadata pool exhausted");
#if defined(GXOS_NATIVEAOT_C188R12R4R5R4R5R2R2_NATIVE_ALLOC)
        nativeAllocBackendFailure(GX_NATIVE_ALLOC_OP_VM_RESERVE,
            GX_NATIVE_ALLOC_BRANCH_VM_RESERVE_METADATA_EXHAUSTED, VmResult::OutOfMemory);
#endif
        return VmResult::OutOfMemory;
    }

    *state = BareRegionState{};
    state->active = true;
    state->owner = owner;
    state->base = selected;
    state->size = roundedSize;
    state->pageCount = roundedSize / kPageSize;
    state->generation = g_nextGeneration++;
    if (state->generation == 0) state->generation = g_nextGeneration++;

    region->base = reinterpret_cast<void*>(selected);
    region->reservedSize = roundedSize;
    region->committedSize = 0;
    detail::RegionAccess::state(*region) = state;
    detail::RegionAccess::generation(*region) = state->generation;
    diagnostic("true unbacked reservation created");
    return VmResult::Ok;
}

VmResult commit(VirtualMemoryRegion& region, std::size_t offset,
                std::size_t size, MemoryProtection protection) {
    BareRegionState* state = stateFor(region);
    if (state == nullptr) {
#if defined(GXOS_NATIVEAOT_C188R12R4R5R4R5R2R2_NATIVE_ALLOC)
        nativeAllocBackendFailure(GX_NATIVE_ALLOC_OP_VM_COMMIT,
            GX_NATIVE_ALLOC_BRANCH_VM_COMMIT_NO_STATE, VmResult::AlreadyReleased);
#endif
        return VmResult::AlreadyReleased;
    }
    if (!supportedProtection(protection)) {
#if defined(GXOS_NATIVEAOT_C188R12R4R5R4R5R2R2_NATIVE_ALLOC)
        nativeAllocBackendFailure(GX_NATIVE_ALLOC_OP_VM_COMMIT,
            GX_NATIVE_ALLOC_BRANCH_VM_COMMIT_UNSUPPORTED_PROTECTION, VmResult::ProtectionUnsupported);
#endif
        return VmResult::ProtectionUnsupported;
    }
    std::size_t firstPage = 0;
    std::size_t pageCount = 0;
    if (!validPageRange(*state, offset, size, &firstPage, &pageCount)) {
        const VmResult result = (size == 0 || (offset % kPageSize) != 0 ||
                (size % kPageSize) != 0) ? VmResult::AlignmentError
                                          : VmResult::OutOfRange;
#if defined(GXOS_NATIVEAOT_C188R12R4R5R4R5R2R2_NATIVE_ALLOC)
        nativeAllocBackendFailure(GX_NATIVE_ALLOC_OP_VM_COMMIT,
            GX_NATIVE_ALLOC_BRANCH_VM_COMMIT_ALIGNMENT_OR_RANGE, result);
#endif
        return result;
    }

    clearPendingMarks(*state, firstPage, pageCount);
    std::size_t newCount = 0;
    for (std::size_t index = 0; index < pageCount; ++index) {
        const std::size_t pageIndex = firstPage + index;
        if (state->pages[pageIndex].committed) continue;
        const std::uint64_t physical = kernel::memory::address_space::allocateFrame(
            FrameOwner::VmRegion);
        if (physical == 0) {
#if defined(GXOS_NATIVEAOT_C188R12R4R5R4R5R2R2_NATIVE_ALLOC)
            nativeAllocBackendFailure(GX_NATIVE_ALLOC_OP_VM_COMMIT,
                GX_NATIVE_ALLOC_BRANCH_VM_COMMIT_FRAME_UNAVAILABLE, VmResult::OutOfMemory);
#endif
#if defined(GUIDEXOS_NATIVEAOT_C011EC96_PHYSICAL_FRAME_PROVENANCE)
            // The failed allocation is observed before rollback.  In the
            // C95 16-page exhaustion case, newCount is the exact number of
            // tentative pages that consumed the pool first.
            guideXosNativeAotC011EC96RollbackObserved(
                1u, static_cast<uint64_t>(firstPage),
                static_cast<uint64_t>(pageCount),
                static_cast<uint64_t>(newCount));
#endif
            rollbackNewPages(*state, firstPage, pageCount);
#if defined(GUIDEXOS_NATIVEAOT_C011EC96_PHYSICAL_FRAME_PROVENANCE)
            guideXosNativeAotC011EC96RollbackObserved(
                2u, static_cast<uint64_t>(firstPage),
                static_cast<uint64_t>(pageCount),
                static_cast<uint64_t>(newCount));
#endif
            diagnostic("physical frame allocation exhausted during commit");
            return VmResult::OutOfMemory;
        }
        if (!kernel::memory::address_space::zeroFrame(physical)) {
#if defined(GXOS_NATIVEAOT_C188R12R4R5R4R5R2R2_NATIVE_ALLOC)
            nativeAllocBackendBooleanFailure(GX_NATIVE_ALLOC_OP_VM_COMMIT,
                GX_NATIVE_ALLOC_BRANCH_VM_COMMIT_ZERO_FRAME_FAILED);
#endif
            (void)kernel::memory::address_space::releaseFrame(
                physical, FrameOwner::VmRegion, FrameReleaseReason::Other);
            rollbackNewPages(*state, firstPage, pageCount);
            diagnostic("physical frame zeroing failed during commit");
            return VmResult::HostFailure;
        }
        state->pages[pageIndex].physicalAddress = physical;
        if (!mapCommittedPage(*state, pageIndex, physical, protection)) {
#if defined(GXOS_NATIVEAOT_C188R12R4R5R4R5R2R2_NATIVE_ALLOC)
            nativeAllocBackendBooleanFailure(GX_NATIVE_ALLOC_OP_VM_COMMIT,
                GX_NATIVE_ALLOC_BRANCH_VM_COMMIT_PAGE_MAP_FAILED);
#endif
            (void)kernel::memory::address_space::releaseFrame(
                physical, FrameOwner::VmRegion, FrameReleaseReason::Other);
            state->pages[pageIndex] = PageRecord{};
            rollbackNewPages(*state, firstPage, pageCount);
            diagnostic("page-table mapping failed during commit");
            return VmResult::HostFailure;
        }
        state->pages[pageIndex].pendingNew = true;
        ++newCount;
    }

    std::size_t changedCount = 0;
    for (std::size_t index = 0; index < pageCount; ++index) {
        const std::size_t pageIndex = firstPage + index;
        if (!state->pages[pageIndex].committed ||
            state->pages[pageIndex].protection == protection) continue;
        if (!kernel::memory::address_space::updatePageFlags(
                state->owner, state->base + pageIndex * kPageSize,
                pageFlags(protection))) {
            for (std::size_t rollback = 0; rollback < pageCount; ++rollback) {
                const std::size_t rollbackPage = firstPage + rollback;
                if (state->pages[rollbackPage].pendingProtection) {
                    (void)kernel::memory::address_space::updatePageFlags(
                        state->owner, state->base + rollbackPage * kPageSize,
                        pageFlags(state->pages[rollbackPage].protection));
                }
            }
#if defined(GXOS_NATIVEAOT_C188R12R4R5R4R5R2R2_NATIVE_ALLOC)
            nativeAllocBackendBooleanFailure(GX_NATIVE_ALLOC_OP_VM_COMMIT,
                GX_NATIVE_ALLOC_BRANCH_VM_COMMIT_PROTECTION_UPDATE_FAILED);
#endif
            rollbackNewPages(*state, firstPage, pageCount);
            diagnostic("protection transition failed during commit");
            return VmResult::HostFailure;
        }
        state->pages[pageIndex].pendingProtection = true;
        ++changedCount;
    }

    (void)newCount;
    (void)changedCount;
    for (std::size_t index = 0; index < pageCount; ++index) {
        const std::size_t pageIndex = firstPage + index;
        if (state->pages[pageIndex].pendingNew) {
            state->pages[pageIndex].committed = true;
            state->pages[pageIndex].protection = protection;
            ++state->committedPages;
        } else if (state->pages[pageIndex].pendingProtection) {
            state->pages[pageIndex].protection = protection;
        }
    }
    clearPendingMarks(*state, firstPage, pageCount);
    region.committedSize = state->committedPages * kPageSize;
    diagnostic("commit mapped owned zeroed frames");
    return VmResult::Ok;
}

VmResult decommit(VirtualMemoryRegion& region, std::size_t offset,
                  std::size_t size) {
    BareRegionState* state = stateFor(region);
    if (state == nullptr) return VmResult::AlreadyReleased;
    std::size_t firstPage = 0;
    std::size_t pageCount = 0;
    if (!validPageRange(*state, offset, size, &firstPage, &pageCount)) {
        return (size == 0 || (offset % kPageSize) != 0 ||
                (size % kPageSize) != 0) ? VmResult::AlignmentError
                                          : VmResult::OutOfRange;
    }
    for (std::size_t index = 0; index < pageCount; ++index) {
        const std::size_t pageIndex = firstPage + index;
        PageRecord& page = state->pages[pageIndex];
        if (!page.committed) continue;
        MappingInfo removed{};
        if (!kernel::memory::address_space::unmapPage(
                state->owner, state->base + pageIndex * kPageSize, &removed) ||
            !removed.hasEntry || removed.physicalAddress != page.physicalAddress) {
            diagnostic("page-table unmap disagrees during decommit");
            return VmResult::HostFailure;
        }
        const std::uint64_t physical = page.physicalAddress;
        (void)kernel::memory::address_space::zeroFrame(physical);
        if (!kernel::memory::address_space::releaseFrame(
                physical, FrameOwner::VmRegion, FrameReleaseReason::Decommit)) {
            diagnostic("physical frame release failed during decommit");
            return VmResult::HostFailure;
        }
        page = PageRecord{};
        --state->committedPages;
    }
    region.committedSize = state->committedPages * kPageSize;
    diagnostic("decommit removed mappings and released frames");
    return VmResult::Ok;
}

VmResult protect(VirtualMemoryRegion& region, std::size_t offset,
                 std::size_t size, MemoryProtection protection) {
    BareRegionState* state = stateFor(region);
    if (state == nullptr) return VmResult::AlreadyReleased;
    if (!supportedProtection(protection)) return VmResult::ProtectionUnsupported;
    std::size_t firstPage = 0;
    std::size_t pageCount = 0;
    if (!validPageRange(*state, offset, size, &firstPage, &pageCount)) {
        return (size == 0 || (offset % kPageSize) != 0 ||
                (size % kPageSize) != 0) ? VmResult::AlignmentError
                                          : VmResult::OutOfRange;
    }
    for (std::size_t index = 0; index < pageCount; ++index) {
        if (!state->pages[firstPage + index].committed) return VmResult::NotCommitted;
    }
    clearPendingMarks(*state, firstPage, pageCount);
    for (std::size_t index = 0; index < pageCount; ++index) {
        const std::size_t pageIndex = firstPage + index;
        if (state->pages[pageIndex].protection == protection) continue;
        if (!kernel::memory::address_space::updatePageFlags(
                state->owner, state->base + pageIndex * kPageSize,
                pageFlags(protection))) {
            for (std::size_t rollback = 0; rollback < pageCount; ++rollback) {
                const std::size_t rollbackPage = firstPage + rollback;
                if (state->pages[rollbackPage].pendingProtection) {
                    (void)kernel::memory::address_space::updatePageFlags(
                        state->owner, state->base + rollbackPage * kPageSize,
                        pageFlags(state->pages[rollbackPage].protection));
                }
            }
            clearPendingMarks(*state, firstPage, pageCount);
            diagnostic("page-table protection transition failed");
            return VmResult::HostFailure;
        }
        state->pages[pageIndex].pendingProtection = true;
    }
    for (std::size_t index = 0; index < pageCount; ++index) {
        if (state->pages[firstPage + index].pendingProtection) {
            state->pages[firstPage + index].protection = protection;
        }
    }
    clearPendingMarks(*state, firstPage, pageCount);
    diagnostic("page-table protection updated");
    return VmResult::Ok;
}

VmResult release(VirtualMemoryRegion& region) {
    BareRegionState* state = stateFor(region);
    if (state == nullptr) {
        clearRegion(region);
        return VmResult::AlreadyReleased;
    }
    const bool released = releaseState(*state, FrameReleaseReason::Release);
    if (!released) return VmResult::HostFailure;
    clearRegion(region);
    diagnostic("region released; virtual range and frames returned");
    return VmResult::Ok;
}

VmResult query(const void* address, VirtualMemoryInfo* information) {
    if (address == nullptr || information == nullptr) return VmResult::InvalidArgument;
    *information = VirtualMemoryInfo{};
    std::size_t pageIndex = 0;
    BareRegionState* state = stateForAddress(address, &pageIndex);
    if (state == nullptr) return VmResult::NotFound;

    MappingInfo mapping{};
    if (!mappingMatches(*state, pageIndex, &mapping)) {
        diagnostic("query detected metadata/page-table disagreement");
        return VmResult::HostFailure;
    }
    const std::uintptr_t pageBase = state->base + pageIndex * kPageSize;
    information->regionBase = reinterpret_cast<void*>(state->base);
    information->pageBase = reinterpret_cast<void*>(pageBase);
    information->pageSize = kPageSize;
    information->regionSize = kPageSize;
    information->reservedSize = state->size;
    information->committedSize = state->committedPages * kPageSize;
    information->generation = state->generation;
    information->reserved = true;
    information->committed = state->pages[pageIndex].committed;
    information->mappingPresent = mapping.present;
    information->physicalFrame = state->pages[pageIndex].committed
        ? state->pages[pageIndex].physicalAddress : 0;
    information->protection = information->committed
        ? state->pages[pageIndex].protection : MemoryProtection::NoAccess;
    return VmResult::Ok;
}

VmResult teardownAddressSpace() {
    AddressSpace* owner = kernel::memory::address_space::current();
    if (owner == nullptr) return VmResult::AlreadyReleased;
    for (std::size_t index = 0; index < kMaxRegions; ++index) {
        BareRegionState& state = g_regions[index];
        if (!state.active || state.owner != owner) continue;
        if (!releaseState(state, FrameReleaseReason::Release)) {
            return VmResult::HostFailure;
        }
    }
    kernel::memory::address_space::destroyCurrent();
    diagnostic("address-space teardown released all reservations and frames");
    return VmResult::Ok;
}

std::size_t pageSize() { return kPageSize; }
std::size_t allocationGranularity() { return kPageSize; }
std::size_t maximumRegionSize() { return kMaxRegionSize; }

VirtualMemoryStats stats() {
    VirtualMemoryStats result{};
    for (std::size_t index = 0; index < kMaxRegions; ++index) {
        if (!g_regions[index].active) continue;
        ++result.activeRegions;
        result.committedPages += g_regions[index].committedPages;
        for (std::size_t page = 0; page < g_regions[index].pageCount; ++page) {
            if (g_regions[index].pages[page].committed) ++result.mappingCount;
        }
    }
    const FrameAccounting frames = kernel::memory::address_space::accounting();
    result.totalKnownFrames = frames.totalKnownFrames;
    result.freeFrames = frames.freeFrames;
    result.allocatedFrames = frames.allocatedFrames;
    result.regionOwnedFrames = frames.regionOwnedFrames;
    result.pageTableFrames = frames.pageTableFrames;
    if (frames.mappingCount != result.mappingCount) {
        diagnostic("mapping accounting disagrees with region metadata");
    }
    result.mappingCount = frames.mappingCount;
    result.framesReleasedByDecommit = frames.framesReleasedByDecommit;
    result.framesReleasedByRelease = frames.framesReleasedByRelease;
    result.tlbInvalidations = frames.tlbInvalidations;
    result.activeMetadataEntries = result.activeRegions;
    result.metadataCapacity = kMaxRegions;
    result.trueReservation = true;
    result.physicalBackingAccounting = true;
    result.protectionEnforced = true;
    return result;
}

bool protectionIsEnforced() { return true; }

const char* lastDiagnostic() { return g_diagnostic; }

} // namespace virtual_memory
} // namespace runtime
} // namespace gxos

#undef std

#endif // GXOS_BARE_METAL && GXOS_TRUE_VIRTUAL_MEMORY
