#pragma once
#include "task_address_space.h"
#include "protected_elf_contract.h"

namespace kernel { namespace protected_elf {
// Kernel-only diagnostic image ownership. The caller must authenticate the
// immutable snapshot with read_s22r37_image before calling map_image.
struct Image {
    memory::TaskAddressSpace space;
};
bool map_image(Image* image, const uint8_t* bytes, size_t length,
               uint32_t taskId, uint64_t kernelCr3,
               const memory::AddressSpacePlatform& platform);
// The address space must be inactive. Retains ownership on failure.
bool release_image(Image* image, const memory::AddressSpacePlatform& platform);
#if defined(GXOS_ENABLE_S22R37_PROTECTED_ELF_DIAGNOSTIC)
bool read_s22r37_image(uint8_t* destination, size_t capacity);
#endif
} }
