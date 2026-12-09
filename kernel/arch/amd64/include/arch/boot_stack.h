//
// AMD64 boot stack size and peak-depth measurement (DOTNET_RECOVERY3-R3A2).
//
// The storage is boot_stack_bottom..boot_stack_top in kernel/arch/amd64/
// boot.asm, which paints every byte with kBootStackPaint before calling
// kernel_main. Everything kernel_main runs, including the NativeAOT launch and
// the Navigator smoke paths, uses this stack. It was 16 KiB until R3A2, and
// the NativeAOT VM commit path alone needed 64 KiB, so it overflowed into the
// BSS linked below it without any fault (the boot loader maps the whole image
// present and writable; there is no guard page).
//
// The paint gives a peak-depth reading: the lowest qword that no longer holds
// the paint bounds the deepest point the stack reached. A reading with the
// bottom qword already overwritten means the stack was exhausted.
// It is freestanding and has no kernel dependencies so hosted tests can
// include it unchanged.
//

#ifndef ARCH_AMD64_BOOT_STACK_H
#define ARCH_AMD64_BOOT_STACK_H

#include <stdint.h>

namespace kernel {
namespace arch {
namespace amd64 {
namespace boot_stack {

// Keep in step with BOOT_STACK_BYTES / BOOT_STACK_PAINT in boot.asm.
static const uint64_t kBootStackBytes = 1048576u;
static const uint64_t kBootStackPaint = 0x4B5354534B535453ull;
// A boot that leaves less than this unused is reported as low headroom.
static const uint64_t kMinimumHeadroomBytes = 262144u;

struct Usage {
    uint64_t sizeBytes;
    uint64_t peakUsedBytes;   // top minus the lowest overwritten qword
    uint64_t headroomBytes;   // painted bytes still intact below that point
    bool exhausted;           // the bottom qword was overwritten
};

// Scans upward from the bottom for the first qword that is not the paint.
// `bottom` must be 8-byte aligned and `bytes` a multiple of 8.
inline Usage measure(const volatile uint64_t* bottom, uint64_t bytes)
{
    Usage usage = { bytes, 0, 0, false };
    const uint64_t qwords = bytes / 8u;
    uint64_t intact = 0;
    while (intact < qwords && bottom[intact] == kBootStackPaint) ++intact;
    usage.headroomBytes = intact * 8u;
    usage.peakUsedBytes = bytes - usage.headroomBytes;
    usage.exhausted = intact == 0;
    return usage;
}

inline bool headroomSufficient(const Usage& usage)
{
    return !usage.exhausted && usage.headroomBytes >= kMinimumHeadroomBytes;
}

} // namespace boot_stack
} // namespace amd64
} // namespace arch
} // namespace kernel

#endif
