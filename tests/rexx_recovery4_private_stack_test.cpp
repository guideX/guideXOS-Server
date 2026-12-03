#include "kernel/shell/rexx_private_stack.h"
#include "kernel/shell/rexx_alloc.h"

#include <wchar.h>
#include <windows.h>

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

extern "C" uintptr_t rexx_private_stack_nonvolatile_probe(
    uintptr_t stack_top, int32_t (*entry)(void*), void* context);
extern "C" int32_t rexx_private_stack_shadow_probe(void* context);
extern "C" int32_t gxos_amd64_rexx_call_on_private_stack(
    uintptr_t stack_top, int32_t (*entry)(void*), void* context);
extern "C" void guidexos_rexx_test_fail_on(size_t allocation_attempt);
extern "C" size_t guidexos_rexx_test_allocation_attempts(void);

static int s_failures;
static int s_fail_next_kernel_allocation;

void* operator new(size_t size) throw()
{
    if (s_fail_next_kernel_allocation) {
        s_fail_next_kernel_allocation = 0;
        return NULL;
    }
    return malloc(size);
}

void operator delete(void* pointer) noexcept { free(pointer); }
void operator delete(void* pointer, size_t) noexcept { free(pointer); }

static void check(bool condition)
{
    if (!condition) ++s_failures;
}

static void write_measurement(const char* label, size_t value)
{
    char output[128];
    size_t length = 0u;
    while (label[length] != '\0' && length < sizeof(output) - 32u) {
        output[length] = label[length];
        ++length;
    }
    char digits[24];
    size_t digit_count = 0u;
    do {
        digits[digit_count++] = static_cast<char>('0' + value % 10u);
        value /= 10u;
    } while (value != 0u && digit_count < sizeof(digits));
    while (digit_count != 0u) output[length++] = digits[--digit_count];
    output[length++] = '\r';
    output[length++] = '\n';
    DWORD written = 0u;
    (void)WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), output,
                    static_cast<DWORD>(length), &written, NULL);
}

static uintptr_t current_rsp()
{
    uintptr_t value = 0u;
    __asm__ volatile("mov %%rsp, %0" : "=r"(value));
    return value;
}

struct AbiProbeContext {
    uintptr_t stack_low;
    uintptr_t stack_top;
    uintptr_t observed_rsp;
    uintptr_t entry_alignment;
    uint64_t shadow_checksum;
    uint32_t in_range;
};

static int32_t return_value_entry(void* context, uintptr_t low, uintptr_t top)
{
    int32_t* value = static_cast<int32_t*>(context);
    check((low & 15u) == 0u && (top & 15u) == 0u);
    check(top > low && top - low ==
          kernel::shell::rexx_private_stack_capacity_bytes());
    const uintptr_t rsp = current_rsp();
    check(rsp >= low && rsp < top);
    return *value;
}

struct NestedContext {
    uintptr_t outer_low;
    uintptr_t outer_top;
    uintptr_t outer_rsp_before;
    uintptr_t outer_rsp_after;
    uintptr_t inner_low;
    uintptr_t inner_top;
    uintptr_t inner_rsp;
    int32_t inner_code;
    size_t inner_high_water;
    kernel::shell::RexxPrivateStackStatus inner_status;
};

static int32_t inner_entry(void* opaque, uintptr_t low, uintptr_t top)
{
    NestedContext* context = static_cast<NestedContext*>(opaque);
    context->inner_low = low;
    context->inner_top = top;
    context->inner_rsp = current_rsp();
    return 23;
}

static int32_t outer_entry(void* opaque, uintptr_t low, uintptr_t top)
{
    NestedContext* context = static_cast<NestedContext*>(opaque);
    context->outer_low = low;
    context->outer_top = top;
    context->outer_rsp_before = current_rsp();
    context->inner_status = kernel::shell::rexx_run_on_private_stack(
        inner_entry, context, &context->inner_code,
        &context->inner_high_water);
    context->outer_rsp_after = current_rsp();
    return 17;
}

struct RecursionContext {
    uintptr_t stack_low;
    uintptr_t stack_top;
    uint64_t checksum;
};

__attribute__((noinline)) static int32_t recurse_with_error(
    RecursionContext* context, uint32_t depth)
{
    volatile uint8_t frame[768];
    frame[0] = static_cast<uint8_t>(depth);
    frame[sizeof(frame) - 1u] = static_cast<uint8_t>(depth ^ 0xA5u);
    if (depth == 0u) return -73;
    const int32_t child = recurse_with_error(context, depth - 1u);
    context->checksum += frame[depth % sizeof(frame)];
    return child;
}

static int32_t deep_error_entry(void* opaque, uintptr_t low, uintptr_t top)
{
    RecursionContext* context = static_cast<RecursionContext*>(opaque);
    context->stack_low = low;
    context->stack_top = top;
    context->checksum = 0u;
    return recurse_with_error(context, 96u);
}

struct VfsStackContext {
    int32_t result;
};

static int32_t vfs_stack_callback(void* opaque, uintptr_t low, uintptr_t top)
{
    VfsStackContext* context = static_cast<VfsStackContext*>(opaque);
    context->result = (low != 0u && top > low) ? 1 : 0;
    return 0;
}

int main()
{
    check(kernel::shell::rexx_private_stack_capacity_bytes() == 1024u * 1024u);
    check(guidexos_rexx_live_allocations() == 0u);
    check(guidexos_rexx_live_bytes() == 0u);

    SYSTEM_INFO system_info = {};
    GetSystemInfo(&system_info);
    const size_t page_bytes = system_info.dwPageSize;
    const size_t usable_bytes = 64u * 1024u;
    const size_t mapping_bytes = usable_bytes + 2u * page_bytes;
    uint8_t* mapping = static_cast<uint8_t*>(VirtualAlloc(
        NULL, mapping_bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    check(mapping != NULL && page_bytes >= 4096u);
    if (mapping != NULL) {
        DWORD old_protection = 0u;
        const bool low_guard = VirtualProtect(mapping, page_bytes,
                                              PAGE_NOACCESS, &old_protection) != 0;
        const bool high_guard = VirtualProtect(mapping + page_bytes + usable_bytes,
                                               page_bytes, PAGE_NOACCESS,
                                               &old_protection) != 0;
        check(low_guard && high_guard);
        if (low_guard && high_guard) {
            const uintptr_t stack_low = reinterpret_cast<uintptr_t>(mapping + page_bytes);
            const uintptr_t stack_top = stack_low + usable_bytes;
            AbiProbeContext probe = { stack_low, stack_top, 0u, 0u, 0u, 0u };
            const uintptr_t preserved = rexx_private_stack_nonvolatile_probe(
                stack_top, rexx_private_stack_shadow_probe, &probe);
            check(preserved == 0x3FFu);
            check(probe.observed_rsp >= stack_low && probe.observed_rsp < stack_top);
            check(probe.entry_alignment == 8u);
            check(probe.in_range == 1u);
            check(probe.shadow_checksum ==
                  (0x1111111111111111ull ^ 0x2222222222222222ull ^
                   0x3333333333333333ull ^ 0x4444444444444444ull));
            check(gxos_amd64_rexx_call_on_private_stack(
                      stack_top, NULL, NULL) == -1);
        }
        VirtualFree(mapping, 0u, MEM_RELEASE);
    }

    // The production owner allocates and releases a new stack on every call.
    int32_t callback_value = 41;
    int32_t callback_code = -1;
    size_t high_water = 0u;
    kernel::shell::RexxPrivateStackStatus status =
        kernel::shell::rexx_run_on_private_stack(
            return_value_entry, &callback_value, &callback_code, &high_water);
    check(status == kernel::shell::RexxPrivateStackStatus::Success);
    check(callback_code == 41 && high_water > 0u && high_water < 4096u);
    check(guidexos_rexx_live_allocations() == 0u);
    check(guidexos_rexx_live_bytes() == 0u);

    // Error returns still unwind through the saved caller RSP and release the
    // private allocation. The measurement is an observation, not a proof.
    RecursionContext recursion = {};
    status = kernel::shell::rexx_run_on_private_stack(
        deep_error_entry, &recursion, &callback_code, &high_water);
    check(status == kernel::shell::RexxPrivateStackStatus::Success);
    check(callback_code == -73 && high_water > 96u * 512u);
    const size_t recursive_high_water = high_water;
    check(recursion.stack_top - recursion.stack_low ==
          kernel::shell::rexx_private_stack_capacity_bytes());
    check(guidexos_rexx_live_allocations() == 0u);

    // A nested callback allocates a distinct stack while the outer stack stays
    // live, then returns to the exact outer C frame.
    NestedContext nested = {};
    status = kernel::shell::rexx_run_on_private_stack(
        outer_entry, &nested, &callback_code, &high_water);
    check(status == kernel::shell::RexxPrivateStackStatus::Success);
    check(callback_code == 17);
    check(nested.inner_status == kernel::shell::RexxPrivateStackStatus::Success);
    check(nested.inner_code == 23 && nested.inner_high_water > 0u);
    check(nested.outer_rsp_before == nested.outer_rsp_after);
    check(nested.outer_rsp_before >= nested.outer_low &&
          nested.outer_rsp_before < nested.outer_top);
    check(nested.inner_rsp >= nested.inner_low &&
          nested.inner_rsp < nested.inner_top);
    check(nested.outer_top <= nested.inner_low || nested.inner_top <= nested.outer_low);
    check(guidexos_rexx_live_allocations() == 0u);
    check(guidexos_rexx_live_bytes() == 0u);

    // Recurring calls do not reuse an active stack owner or leak allocations.
    for (uint32_t index = 0u; index < 24u; ++index) {
        callback_value = static_cast<int32_t>(index);
        status = kernel::shell::rexx_run_on_private_stack(
            return_value_entry, &callback_value, &callback_code, &high_water);
        check(status == kernel::shell::RexxPrivateStackStatus::Success);
        check(callback_code == static_cast<int32_t>(index));
        check(guidexos_rexx_live_allocations() == 0u);
    }

    VfsStackContext vfs_context = {};
    status = kernel::shell::rexx_run_on_private_stack(
        vfs_stack_callback, &vfs_context, &callback_code, &high_water);
    check(status == kernel::shell::RexxPrivateStackStatus::Success &&
          vfs_context.result == 1);

    // Allocation fails before any callback executes and all output fields are
    // initialized. This uses both shim failure and underlying heap failure.
    guidexos_rexx_test_fail_on(1u);
    callback_code = 99;
    high_water = 99u;
    status = kernel::shell::rexx_run_on_private_stack(
        return_value_entry, &callback_value, &callback_code, &high_water);
    check(status == kernel::shell::RexxPrivateStackStatus::OutOfMemory);
    check(callback_code == 0 && high_water == 0u);
    check(guidexos_rexx_test_allocation_attempts() == 1u);
    guidexos_rexx_test_fail_on(0u);

    s_fail_next_kernel_allocation = 1;
    status = kernel::shell::rexx_run_on_private_stack(
        return_value_entry, &callback_value, &callback_code, &high_water);
    check(status == kernel::shell::RexxPrivateStackStatus::OutOfMemory);
    check(guidexos_rexx_live_allocations() == 0u);

    check(guidexos_rexx_live_allocations() == 0u);
    check(guidexos_rexx_live_bytes() == 0u);
    write_measurement("RECOVERY4_DEEP_ERROR_STACK_HIGH_WATER_BYTES=",
                      recursive_high_water);
    if (s_failures != 0) return 1;
    return 0;
}
