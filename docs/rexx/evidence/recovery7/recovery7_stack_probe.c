#include <stddef.h>
#include <stdint.h>

__attribute__((noinline)) uint64_t recovery7_large_fixed(size_t seed) {
    volatile uint8_t frame[12288];
    for (size_t i = 0; i < sizeof(frame); i += 257) frame[i] = (uint8_t)(seed + i);
    return frame[0] + frame[4096] + frame[8192] + frame[12287];
}

__attribute__((noinline)) uint64_t recovery7_dynamic(size_t n, size_t seed) {
    volatile uint8_t *frame = (volatile uint8_t *)__builtin_alloca(n);
    for (size_t i = 0; i < n; i += 4096) frame[i] = (uint8_t)(seed + i);
    if (n != 0) frame[n - 1] = 7;
    return n == 0 ? 0 : frame[n - 1];
}

__attribute__((noinline)) uint64_t recovery7_callee(uint64_t a, uint64_t b, uint64_t c,
                                                    uint64_t d, uint64_t e) {
    return a + b + c + d + e;
}

__attribute__((noinline)) uint64_t recovery7_abi_call(size_t seed) {
    volatile uint8_t frame[8192];
    frame[0] = (uint8_t)seed;
    frame[4096] = (uint8_t)(seed + 1);
    return recovery7_callee(seed, seed + 1, seed + 2, seed + 3, seed + 4) + frame[0] + frame[4096];
}
