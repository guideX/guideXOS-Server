#pragma once

#include "../../../../guideXOSBootLoader/amd64_boot_paging.h"

namespace kernel {
namespace memory {

enum class BootPageTableStatus { Ok, Invalid, ArenaOverlap, CapacityExceeded };

// Called on the active boot tree. The loader guarantees an identity mapping
// for each table page. The mapper also lets hosted tests walk the same tree.
inline BootPageTableStatus check_boot_page_tables(
    uint64_t tablePhysical, uint64_t arenaBase, uint64_t arenaEnd,
    void* (*mapPhysical)(void*, uint64_t), void* context,
    uint32_t& count, uint32_t level = 0)
{
    using namespace guideXOS::amd64_boot_paging;
    constexpr uint64_t kPresent = 1u << 0;
    constexpr uint64_t kLarge = 1u << 7;
    if (level > 3 || tablePhysical == 0 || (tablePhysical & kPageMask) != 0 ||
        tablePhysical >= kIdentityLimit) return BootPageTableStatus::Invalid;
    if (tablePhysical >= arenaBase && tablePhysical < arenaEnd) {
        return BootPageTableStatus::ArenaOverlap;
    }
    if (count >= kMaxTablePages) return BootPageTableStatus::CapacityExceeded;
    ++count;

    const auto* table = static_cast<const uint64_t*>(mapPhysical(context, tablePhysical));
    if (!table) return BootPageTableStatus::Invalid;
    if (level == 3) return BootPageTableStatus::Ok;

    for (uint32_t i = 0; i < 512; ++i) {
        const uint64_t entry = table[i];
        if ((entry & kPresent) == 0) continue;
        if ((entry & kLarge) != 0) {
            if (level == 0) return BootPageTableStatus::Invalid;
            continue;
        }
        const auto status = check_boot_page_tables(entry & kAddressMask,
            arenaBase, arenaEnd, mapPhysical, context, count, level + 1);
        if (status != BootPageTableStatus::Ok) return status;
    }
    return BootPageTableStatus::Ok;
}

// CPU7D1: software-available PTE bit 9 marks a leaf the kernel page editor
// made non-present on purpose. The frame field of such a leaf still names
// the frame it mapped, so an authorized hole stays attributable.
constexpr uint64_t kAuthorizedHoleMarker = 1ull << 9;

enum class LeafRangeStatus {
    Ok,
    Invalid,
    MissingAncestor,
    LargePage,
    UnexpectedHole,
    MalformedHole,
    PermissionMismatch,
    FrameMismatch
};

struct LeafRangeResult {
    LeafRangeStatus status;
    uint64_t pagesChecked;
    uint64_t authorizedHoles;
    uint64_t firstBadVirtual;
};

// Checks that each 4 KiB page of [virtualBase, virtualBase + pages * 4 KiB)
// is mapped by a present, supervisor, writable 4 KiB leaf whose frame is
// physicalBase plus the page offset, below present, supervisor, writable,
// non-large ancestors. This is the boot loader's leaf contract for the
// kernel virtual alias and its physical identity alias. A non-present leaf is
// accepted only for a page listed in permittedHoles that carries
// kAuthorizedHoleMarker and still names the expected frame. Any other hole
// is rejected, so unintended missing mappings stay errors.
inline LeafRangeResult check_kernel_leaf_range(
    uint64_t rootPhysical, uint64_t virtualBase, uint64_t pages,
    uint64_t physicalBase, const uint64_t* permittedHoles, uint32_t holeCount,
    void* (*mapPhysical)(void*, uint64_t), void* context)
{
    using namespace guideXOS::amd64_boot_paging;
    constexpr uint64_t kPresent = 1u << 0;
    constexpr uint64_t kWritable = 1u << 1;
    constexpr uint64_t kUser = 1u << 2;
    constexpr uint64_t kLarge = 1u << 7;
    LeafRangeResult result{LeafRangeStatus::Invalid, 0u, 0u, virtualBase};
    if (!mapPhysical || rootPhysical == 0 || (rootPhysical & kPageMask) != 0 ||
        (virtualBase & kPageMask) != 0 || (physicalBase & kPageMask) != 0 ||
        pages == 0 || pages > (kIdentityLimit >> 12) ||
        virtualBase >= kIdentityLimit || physicalBase >= kIdentityLimit ||
        pages > ((kIdentityLimit - virtualBase) >> 12) ||
        pages > ((kIdentityLimit - physicalBase) >> 12) ||
        (holeCount != 0 && !permittedHoles)) return result;

    for (uint64_t page = 0; page < pages; ++page) {
        const uint64_t va = virtualBase + (page << 12);
        const uint64_t expected = physicalBase + (page << 12);
        result.firstBadVirtual = va;
        const uint64_t* table = static_cast<const uint64_t*>(mapPhysical(context, rootPhysical));
        if (!table) { result.status = LeafRangeStatus::Invalid; return result; }
        for (uint32_t level = 0; level < 3; ++level) {
            const uint64_t entry = table[(va >> (39 - 9 * level)) & 0x1FFu];
            if ((entry & kPresent) == 0) { result.status = LeafRangeStatus::MissingAncestor; return result; }
            if ((entry & kLarge) != 0) { result.status = LeafRangeStatus::LargePage; return result; }
            if ((entry & kUser) != 0 || (entry & kWritable) == 0) {
                result.status = LeafRangeStatus::PermissionMismatch;
                return result;
            }
            table = static_cast<const uint64_t*>(mapPhysical(context, entry & kAddressMask));
            if (!table) { result.status = LeafRangeStatus::Invalid; return result; }
        }
        const uint64_t leaf = table[(va >> 12) & 0x1FFu];
        if ((leaf & kPresent) == 0) {
            bool permitted = false;
            for (uint32_t h = 0; h < holeCount; ++h) {
                if (permittedHoles[h] == va) { permitted = true; break; }
            }
            if (!permitted) { result.status = LeafRangeStatus::UnexpectedHole; return result; }
            if ((leaf & kAuthorizedHoleMarker) == 0 || (leaf & kAddressMask) != expected) {
                result.status = LeafRangeStatus::MalformedHole;
                return result;
            }
            ++result.authorizedHoles;
        } else {
            if ((leaf & kUser) != 0 || (leaf & kWritable) == 0 ||
                (leaf & kLarge) != 0 || (leaf & kAuthorizedHoleMarker) != 0) {
                result.status = LeafRangeStatus::PermissionMismatch;
                return result;
            }
            if ((leaf & kAddressMask) != expected) {
                result.status = LeafRangeStatus::FrameMismatch;
                return result;
            }
        }
        ++result.pagesChecked;
    }
    result.status = LeafRangeStatus::Ok;
    result.firstBadVirtual = 0;
    return result;
}

inline const char* leaf_range_status_name(LeafRangeStatus status)
{
    switch (status) {
    case LeafRangeStatus::Ok: return "ok";
    case LeafRangeStatus::Invalid: return "invalid";
    case LeafRangeStatus::MissingAncestor: return "missing-ancestor";
    case LeafRangeStatus::LargePage: return "large-page";
    case LeafRangeStatus::UnexpectedHole: return "unexpected-hole";
    case LeafRangeStatus::MalformedHole: return "malformed-hole";
    case LeafRangeStatus::PermissionMismatch: return "permission-mismatch";
    case LeafRangeStatus::FrameMismatch: return "frame-mismatch";
    }
    return "unknown";
}

}
}
