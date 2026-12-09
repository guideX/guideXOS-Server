// DOTNET_RECOVERY3-R3A2 hosted test for kernel/arch/amd64/include/arch/
// boot_stack.h: the painted boot-stack peak-depth reading.
// Hosted only: nothing here is hardware-enforced protection.

#include <cstdio>
#include <cstdint>
#include <vector>

#include "arch/boot_stack.h"

namespace bs = kernel::arch::amd64::boot_stack;

namespace {
int g_checks = 0;
int g_failures = 0;
void check(bool condition, const char* label) {
    ++g_checks;
    if (!condition) { ++g_failures; std::printf("FAIL: %s\n", label); }
}

std::vector<uint64_t> painted() {
    return std::vector<uint64_t>(bs::kBootStackBytes / 8u, bs::kBootStackPaint);
}

// Simulates a stack that grew down to `depth` bytes below the top.
void use(std::vector<uint64_t>& stack, uint64_t depth, uint64_t value) {
    const uint64_t qwords = stack.size();
    for (uint64_t i = 0; i < (depth + 7u) / 8u && i < qwords; ++i) stack[qwords - 1u - i] = value;
}
} // namespace

int main() {
    check(bs::kBootStackBytes == 1048576u, "boot stack is 1 MiB");
    check(bs::kBootStackBytes % 4096u == 0, "boot stack is a whole number of pages");
    check(bs::kMinimumHeadroomBytes < bs::kBootStackBytes, "headroom threshold below the size");

    auto stack = painted();
    bs::Usage u = bs::measure(stack.data(), bs::kBootStackBytes);
    check(u.peakUsedBytes == 0 && u.headroomBytes == bs::kBootStackBytes && !u.exhausted,
          "untouched stack: nothing used");
    check(bs::headroomSufficient(u), "untouched stack: headroom sufficient");

    use(stack, 0x12345, 0);
    u = bs::measure(stack.data(), bs::kBootStackBytes);
    check(u.peakUsedBytes == ((0x12345u + 7u) & ~7ull), "peak-used is rounded up to the qword");
    check(u.peakUsedBytes + u.headroomBytes == bs::kBootStackBytes, "used plus headroom is the size");
    check(bs::headroomSufficient(u), "74 KiB peak leaves sufficient headroom");

    // A frame that skips most of its area (sparse writes) is still bounded by
    // the lowest qword it touched.
    stack = painted();
    stack[stack.size() - 1u] = 1;
    stack[(bs::kBootStackBytes - 300000u) / 8u] = 2;
    u = bs::measure(stack.data(), bs::kBootStackBytes);
    check(u.headroomBytes == ((bs::kBootStackBytes - 300000u) / 8u) * 8u, "sparse frame: lowest write bounds the peak");

    stack = painted();
    use(stack, bs::kBootStackBytes - bs::kMinimumHeadroomBytes + 8u, 0);
    u = bs::measure(stack.data(), bs::kBootStackBytes);
    check(!bs::headroomSufficient(u) && !u.exhausted, "below the headroom threshold: insufficient, not exhausted");

    stack = painted();
    use(stack, bs::kBootStackBytes - bs::kMinimumHeadroomBytes, 0);
    u = bs::measure(stack.data(), bs::kBootStackBytes);
    check(bs::headroomSufficient(u), "exactly the threshold: sufficient");

    stack = painted();
    stack[0] = 0;
    u = bs::measure(stack.data(), bs::kBootStackBytes);
    check(u.exhausted && !bs::headroomSufficient(u) && u.peakUsedBytes == bs::kBootStackBytes,
          "bottom qword overwritten: exhausted");

    // A value that happens to equal the paint is indistinguishable; the
    // reading can only under-report by such qwords, never over-report.
    stack = painted();
    use(stack, 4096u, bs::kBootStackPaint);
    u = bs::measure(stack.data(), bs::kBootStackBytes);
    check(u.peakUsedBytes == 0, "paint-valued writes are not counted (documented limit)");

    std::printf("AMD64_BOOT_STACK checks=%d failures=%d\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
