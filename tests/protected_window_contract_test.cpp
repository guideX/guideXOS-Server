#include "../kernel/core/include/kernel/protected_window_contract.h"
#include <cassert>
#include <cstdint>
#include <cstdio>

using namespace kernel::protected_window_contract;

int main() {
    const Owner a{1, 1}, b{2, 1}, recycled{1, 2}, invalid{0, 1};
    assert(valid_owner(a) && !valid_owner(invalid));
    assert(same_owner(a, a) && !same_owner(a, b) && !same_owner(a, recycled));
    assert(valid_handle(42, 42, a, a, true));
    assert(!valid_handle(42, 42, a, b, true));
    assert(!valid_handle(42, 42, a, recycled, true));
    assert(!valid_handle(41, 42, a, a, true));
    assert(!valid_handle(42, 42, a, a, false));
    assert(!valid_handle(0, 0, a, a, true));
    assert(capacity_available(0, 0) && capacity_available(0, 1));
    assert(!capacity_available(1, 1) && !capacity_available(0, 2));
    assert(!capacity_available(UINT32_MAX, UINT32_MAX));
    assert(valid_surface(512, 256) && valid_surface(1, 1));
    assert(!valid_surface(0, 1) && !valid_surface(1, 0));
    assert(!valid_surface(513, 1) && !valid_surface(1, 257));
    assert(!valid_surface(UINT32_MAX, UINT32_MAX));
    assert(valid_rect(512, 256, Rect{511, 255, 1, 1}));
    assert(valid_rect(512, 256, Rect{0, 0, 512, 256}));
    assert(!valid_rect(512, 256, Rect{511, 255, 2, 1}));
    assert(!valid_rect(512, 256, Rect{0, 0, UINT32_MAX, 1}));
    assert(!valid_rect(512, 256, Rect{UINT32_MAX, 0, 2, 1}));
    assert(!valid_rect(512, 256, Rect{0, 0, 0, 1}));
    const uint64_t limit = kernel::amd64_protected_task::kUserCanonicalLimit;
    assert(valid_transfer(0x1000, 512));
    assert(!valid_transfer(0, 1) && !valid_transfer(0x1000, 0));
    assert(!valid_transfer(0x1000, 513));
    assert(!valid_transfer(limit - 1, 2));
    assert(!valid_transfer(UINT64_MAX, 2));
    std::puts("protected window design predicates: PASS");
}
