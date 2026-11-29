#pragma once

#include <stdint.h>

namespace kernel {
namespace native_elf {
namespace layout {

inline bool is_power_of_two(uint64_t value)
{
    return value != 0u && (value & (value - 1u)) == 0u;
}

inline bool valid_load_segment_alignment(uint64_t alignment,
                                         uint64_t fileOffset,
                                         uint64_t virtualAddress)
{
    if (alignment <= 1u) return true;
    return is_power_of_two(alignment) &&
        (fileOffset & (alignment - 1u)) ==
            (virtualAddress & (alignment - 1u));
}

inline bool calculate_runtime_image_address(uintptr_t allocationBase,
                                            uint64_t virtualMinimum,
                                            uint64_t imageBytes,
                                            uint64_t allocationBytes,
                                            uint64_t alignment,
                                            uintptr_t* imageAddress)
{
    if (!imageAddress || !is_power_of_two(alignment) ||
        alignment > static_cast<uint64_t>(UINTPTR_MAX) ||
        virtualMinimum > static_cast<uint64_t>(UINTPTR_MAX) ||
        allocationBytes < imageBytes ||
        allocationBytes - imageBytes < alignment - 1u) {
        return false;
    }

    const uintptr_t virtualBase = static_cast<uintptr_t>(virtualMinimum);
    const uintptr_t bias = allocationBase - virtualBase;
    const uintptr_t mask = static_cast<uintptr_t>(alignment - 1u);
    const uintptr_t adjustment = (static_cast<uintptr_t>(0u) - bias) & mask;
    if (adjustment > allocationBytes - imageBytes ||
        adjustment > UINTPTR_MAX - allocationBase) {
        return false;
    }

    const uintptr_t alignedAddress = allocationBase + adjustment;
    const uintptr_t allocationOffset = alignedAddress - allocationBase;
    if (allocationOffset > allocationBytes ||
        imageBytes > allocationBytes - allocationOffset ||
        ((alignedAddress - virtualBase) & mask) != 0u) {
        return false;
    }

    *imageAddress = alignedAddress;
    return true;
}

} // namespace layout
} // namespace native_elf
} // namespace kernel
