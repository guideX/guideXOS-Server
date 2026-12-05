#include "kernel/shell/rexx_private_stack.h"
#include "kernel/shell/rexx_alloc.h"
#include "rexx_os_io.h"
#include "rexx_output.h"

#include <wchar.h>
#include <windows.h>

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#if defined(_MSC_VER)
#include <intrin.h>
#define REXX_TEST_NOINLINE __declspec(noinline)
#else
#define REXX_TEST_NOINLINE __attribute__((noinline))
#endif

extern "C" uintptr_t rexx_private_stack_nonvolatile_probe(
    uintptr_t stack_top, int32_t (*entry)(void*), void* context);
extern "C" int32_t rexx_private_stack_shadow_probe(void* context);
extern "C" int32_t gxos_amd64_rexx_call_on_private_stack(
    uintptr_t stack_top, int32_t (*entry)(void*), void* context);
extern "C" void guidexos_rexx_test_fail_on(size_t allocation_attempt);
extern "C" size_t guidexos_rexx_test_allocation_attempts(void);

static int s_failures;
#if !defined(_MSC_VER)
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
#endif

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
#if defined(_MSC_VER)
    return reinterpret_cast<uintptr_t>(_AddressOfReturnAddress());
#else
    uintptr_t value = 0u;
    __asm__ volatile("mov %%rsp, %0" : "=r"(value));
    return value;
#endif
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
    size_t allocations_before_inner;
    size_t allocations_after_inner;
    int inner_callback_called;
};

static int32_t inner_entry(void* opaque, uintptr_t low, uintptr_t top)
{
    NestedContext* context = static_cast<NestedContext*>(opaque);
    context->inner_callback_called = 1;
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
    context->allocations_before_inner =
        guidexos_rexx_test_allocation_attempts();
    context->inner_status = kernel::shell::rexx_run_on_private_stack(
        inner_entry, context, &context->inner_code,
        &context->inner_high_water);
    context->allocations_after_inner =
        guidexos_rexx_test_allocation_attempts();
    context->outer_rsp_after = current_rsp();
    return 17;
}

struct ReentryProbe {
    kernel::shell::RexxPrivateStackStatus status;
    int32_t return_code;
    size_t high_water;
    size_t allocation_attempts_before;
    size_t allocation_attempts_after;
    int callback_called;
};

static int32_t reentry_probe_entry(void* opaque, uintptr_t low, uintptr_t top)
{
    ReentryProbe* probe = static_cast<ReentryProbe*>(opaque);
    (void)low;
    (void)top;
    probe->callback_called = 1;
    return 99;
}

static void attempt_private_stack_reentry(ReentryProbe* probe)
{
    probe->allocation_attempts_before =
        guidexos_rexx_test_allocation_attempts();
    probe->status = kernel::shell::rexx_run_on_private_stack(
        reentry_probe_entry, probe, &probe->return_code, &probe->high_water);
    probe->allocation_attempts_after =
        guidexos_rexx_test_allocation_attempts();
}

struct AddressReentryContext {
    ReentryProbe probe;
    RexxOSIOStatus registration_status;
    size_t callback_calls;
    int while_invocation_active;
};

static int32_t replaced_address_dispatcher(void* opaque,
                                          const char* environment,
                                          size_t environment_length,
                                          const char* command,
                                          size_t command_length)
{
    (void)opaque;
    (void)environment;
    (void)environment_length;
    (void)command;
    (void)command_length;
    return 98;
}

static int32_t address_reentry_dispatcher(void* opaque,
                                         const char* environment,
                                         size_t environment_length,
                                         const char* command,
                                         size_t command_length)
{
    AddressReentryContext* context =
        static_cast<AddressReentryContext*>(opaque);
    ++context->callback_calls;
    if (context->while_invocation_active) {
        attempt_private_stack_reentry(&context->probe);
        context->registration_status = rexx_os_set_address_dispatcher(
            replaced_address_dispatcher, NULL);
    }
    (void)environment;
    (void)environment_length;
    (void)command;
    (void)command_length;
    return 17;
}

static int32_t address_callback_entry(void* opaque,
                                     uintptr_t low,
                                     uintptr_t top)
{
    (void)opaque;
    (void)low;
    (void)top;
    return rexx_os_dispatch_address("KERNEL", 6u, "probe", 5u);
}

struct OutputReentryContext {
    ReentryProbe probe;
    size_t callback_calls;
};

static int output_reentry_writer(void* opaque,
                                 RexxOutputStream stream,
                                 const char* bytes,
                                 size_t length)
{
    OutputReentryContext* context =
        static_cast<OutputReentryContext*>(opaque);
    ++context->callback_calls;
    (void)stream;
    (void)bytes;
    (void)length;
    attempt_private_stack_reentry(&context->probe);
    return 1;
}

static int32_t output_callback_entry(void* opaque,
                                    uintptr_t low,
                                    uintptr_t top)
{
    OutputReentryContext* context =
        static_cast<OutputReentryContext*>(opaque);
    RexxOutputHost host = {};
    RexxOutputContext output = {};
    (void)low;
    (void)top;
    host.write = output_reentry_writer;
    host.context = context;
    rexx_output_init(&output, &host);
    return rexx_output_write(&output, REXX_OUTPUT_STDOUT, "ok", 2u) ? 0 : 1;
}

struct VfsReentryContext {
    ReentryProbe probe;
    RexxOSIOStatus registration_status;
    size_t open_calls;
    size_t size_calls;
    size_t read_calls;
    size_t close_calls;
    int while_invocation_active;
};

static RexxOSIOStatus vfs_reentry_open(void* opaque,
                                       const char* path,
                                       void** out_handle)
{
    VfsReentryContext* context = static_cast<VfsReentryContext*>(opaque);
    ++context->open_calls;
    if (context->while_invocation_active) {
        attempt_private_stack_reentry(&context->probe);
        context->registration_status = rexx_os_set_vfs_operations(NULL, NULL);
    }
    (void)path;
    *out_handle = reinterpret_cast<void*>(static_cast<uintptr_t>(1u));
    return REXX_OS_IO_OK;
}

static RexxOSIOStatus vfs_reentry_size(void* opaque,
                                       void* handle,
                                       uint64_t* out_size)
{
    VfsReentryContext* context = static_cast<VfsReentryContext*>(opaque);
    ++context->size_calls;
    (void)handle;
    *out_size = 0u;
    return REXX_OS_IO_OK;
}

static RexxOSIOStatus vfs_reentry_read(void* opaque,
                                       void* handle,
                                       void* buffer,
                                       uint32_t requested,
                                       uint32_t* out_read)
{
    VfsReentryContext* context = static_cast<VfsReentryContext*>(opaque);
    ++context->read_calls;
    (void)handle;
    (void)buffer;
    (void)requested;
    *out_read = 0u;
    return REXX_OS_IO_READ_FAILED;
}

static RexxOSIOStatus vfs_reentry_close(void* opaque, void* handle)
{
    VfsReentryContext* context = static_cast<VfsReentryContext*>(opaque);
    ++context->close_calls;
    (void)handle;
    return REXX_OS_IO_OK;
}

static int32_t vfs_callback_entry(void* opaque,
                                 uintptr_t low,
                                 uintptr_t top)
{
    char* bytes = NULL;
    size_t length = 0u;
    (void)opaque;
    (void)low;
    (void)top;
    const RexxOSIOStatus status = rexx_os_read_file_ex(
        "reentry.rx", &bytes, &length);
    rexx_os_free_file(bytes);
    return status == REXX_OS_IO_OK && length == 0u ? 0 : 1;
}

struct BlockingInvocationContext {
    HANDLE entered_event;
    HANDLE release_event;
    kernel::shell::RexxPrivateStackStatus status;
    int32_t return_code;
    size_t high_water;
};

static int32_t blocking_private_stack_entry(void* opaque,
                                           uintptr_t low,
                                           uintptr_t top)
{
    BlockingInvocationContext* context =
        static_cast<BlockingInvocationContext*>(opaque);
    (void)low;
    (void)top;
    if (!SetEvent(context->entered_event)) return 101;
    return WaitForSingleObject(context->release_event, 5000u) == WAIT_OBJECT_0
               ? 0 : 102;
}

static DWORD WINAPI blocking_invocation_thread(void* opaque)
{
    BlockingInvocationContext* context =
        static_cast<BlockingInvocationContext*>(opaque);
    context->status = kernel::shell::rexx_run_on_private_stack(
        blocking_private_stack_entry, context, &context->return_code,
        &context->high_water);
    return 0u;
}

struct CompetingInvocationContext {
    kernel::shell::RexxPrivateStackStatus status;
    int32_t return_code;
    size_t high_water;
    int callback_called;
};

static int32_t competing_entry(void* opaque, uintptr_t low, uintptr_t top)
{
    CompetingInvocationContext* context =
        static_cast<CompetingInvocationContext*>(opaque);
    (void)low;
    (void)top;
    context->callback_called = 1;
    return 99;
}

static DWORD WINAPI competing_invocation_thread(void* opaque)
{
    CompetingInvocationContext* context =
        static_cast<CompetingInvocationContext*>(opaque);
    context->status = kernel::shell::rexx_run_on_private_stack(
        competing_entry, context, &context->return_code,
        &context->high_water);
    return 0u;
}

struct RecursionContext {
    uintptr_t stack_low;
    uintptr_t stack_top;
    uint64_t checksum;
};

REXX_TEST_NOINLINE static int32_t recurse_with_error(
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

    // Nested entry fails before allocating another stack and returns to the
    // exact outer C frame.
    NestedContext nested = {};
    status = kernel::shell::rexx_run_on_private_stack(
        outer_entry, &nested, &callback_code, &high_water);
    check(status == kernel::shell::RexxPrivateStackStatus::Success);
    check(callback_code == 17);
    check(nested.inner_status ==
          kernel::shell::RexxPrivateStackStatus::InvocationBusy);
    check(nested.inner_code == 0 && nested.inner_high_water == 0u);
    check(nested.inner_callback_called == 0);
    check(nested.allocations_after_inner == nested.allocations_before_inner);
    check(nested.outer_rsp_before == nested.outer_rsp_after);
    check(nested.outer_rsp_before >= nested.outer_low &&
          nested.outer_rsp_before < nested.outer_top);
    check(guidexos_rexx_live_allocations() == 0u);
    check(guidexos_rexx_live_bytes() == 0u);

    // ADDRESS callback reentry and callback-table mutation are both rejected
    // while the invocation owns the shared gate. The installed callback stays
    // live until the owner returns.
    AddressReentryContext address_context = {};
    address_context.while_invocation_active = 1;
    check(rexx_os_set_address_dispatcher(address_reentry_dispatcher,
                                         &address_context) == REXX_OS_IO_OK);
    status = kernel::shell::rexx_run_on_private_stack(
        address_callback_entry, &address_context, &callback_code, &high_water);
    check(status == kernel::shell::RexxPrivateStackStatus::Success);
    check(callback_code == 17 && address_context.callback_calls == 1u);
    check(address_context.probe.status ==
          kernel::shell::RexxPrivateStackStatus::InvocationBusy);
    check(address_context.probe.return_code == 0 &&
          address_context.probe.high_water == 0u &&
          address_context.probe.callback_called == 0);
    check(address_context.probe.allocation_attempts_after ==
          address_context.probe.allocation_attempts_before);
    check(address_context.registration_status == REXX_OS_IO_BUSY);
    address_context.while_invocation_active = 0;
    check(rexx_os_dispatch_address("KERNEL", 6u, "probe", 5u) == 17);
    check(address_context.callback_calls == 2u);
    check(rexx_os_set_address_dispatcher(NULL, NULL) == REXX_OS_IO_OK);

    // SAY/output callbacks cannot recursively enter the private-stack owner.
    OutputReentryContext output_context = {};
    status = kernel::shell::rexx_run_on_private_stack(
        output_callback_entry, &output_context, &callback_code, &high_water);
    check(status == kernel::shell::RexxPrivateStackStatus::Success);
    check(callback_code == 0 && output_context.callback_calls == 1u);
    check(output_context.probe.status ==
          kernel::shell::RexxPrivateStackStatus::InvocationBusy);
    check(output_context.probe.allocation_attempts_after ==
          output_context.probe.allocation_attempts_before);

    // The VFS callback cannot recurse or replace its process-global table
    // while a read is in progress. It remains registered for the next read.
    VfsReentryContext vfs_reentry = {};
    vfs_reentry.while_invocation_active = 1;
    RexxOSVFSOperations vfs_operations = {
        vfs_reentry_open, vfs_reentry_size, vfs_reentry_read, vfs_reentry_close
    };
    check(rexx_os_set_vfs_operations(&vfs_operations, &vfs_reentry) ==
          REXX_OS_IO_OK);
    status = kernel::shell::rexx_run_on_private_stack(
        vfs_callback_entry, &vfs_reentry, &callback_code, &high_water);
    check(status == kernel::shell::RexxPrivateStackStatus::Success);
    check(callback_code == 0);
    check(vfs_reentry.probe.status ==
          kernel::shell::RexxPrivateStackStatus::InvocationBusy);
    check(vfs_reentry.probe.allocation_attempts_after ==
          vfs_reentry.probe.allocation_attempts_before);
    check(vfs_reentry.registration_status == REXX_OS_IO_BUSY);
    check(vfs_reentry.open_calls == 1u && vfs_reentry.size_calls == 1u &&
          vfs_reentry.read_calls == 0u && vfs_reentry.close_calls == 1u);
    vfs_reentry.while_invocation_active = 0;
    char* vfs_bytes = NULL;
    size_t vfs_length = 0u;
    check(rexx_os_read_file_ex("reentry.rx", &vfs_bytes, &vfs_length) ==
          REXX_OS_IO_OK);
    rexx_os_free_file(vfs_bytes);
    check(vfs_reentry.open_calls == 2u && vfs_reentry.close_calls == 2u);
    check(rexx_os_set_vfs_operations(NULL, NULL) == REXX_OS_IO_OK);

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

#if !defined(_MSC_VER)
    s_fail_next_kernel_allocation = 1;
    status = kernel::shell::rexx_run_on_private_stack(
        return_value_entry, &callback_value, &callback_code, &high_water);
    check(status == kernel::shell::RexxPrivateStackStatus::OutOfMemory);
    check(guidexos_rexx_live_allocations() == 0u);
#endif

    // A failed setup releases admission; a sequential owner can reuse it.
    status = kernel::shell::rexx_run_on_private_stack(
        return_value_entry, &callback_value, &callback_code, &high_water);
    check(status == kernel::shell::RexxPrivateStackStatus::Success);
    check(callback_code == callback_value && high_water > 0u);
    check(guidexos_rexx_live_allocations() == 0u);

    // A competing thread is rejected immediately while the owner is active.
    BlockingInvocationContext blocking = {};
    blocking.entered_event = CreateEventA(NULL, TRUE, FALSE, NULL);
    blocking.release_event = CreateEventA(NULL, TRUE, FALSE, NULL);
    check(blocking.entered_event != NULL && blocking.release_event != NULL);
    if (blocking.entered_event != NULL && blocking.release_event != NULL) {
        HANDLE owner = CreateThread(NULL, 0u, blocking_invocation_thread,
                                    &blocking, 0u, NULL);
        check(owner != NULL);
        if (owner != NULL) {
            const DWORD entered = WaitForSingleObject(
                blocking.entered_event, 5000u);
            check(entered == WAIT_OBJECT_0);
            if (entered == WAIT_OBJECT_0) {
                CompetingInvocationContext competing = {};
                const size_t attempts_before =
                    guidexos_rexx_test_allocation_attempts();
                HANDLE contender = CreateThread(
                    NULL, 0u, competing_invocation_thread,
                    &competing, 0u, NULL);
                check(contender != NULL);
                if (contender != NULL) {
                    check(WaitForSingleObject(contender, 5000u) ==
                          WAIT_OBJECT_0);
                    check(competing.status ==
                          kernel::shell::RexxPrivateStackStatus::InvocationBusy);
                    check(competing.return_code == 0 &&
                          competing.high_water == 0u &&
                          competing.callback_called == 0);
                    check(guidexos_rexx_test_allocation_attempts() ==
                          attempts_before);
                    CloseHandle(contender);
                }
            }
            SetEvent(blocking.release_event);
            check(WaitForSingleObject(owner, 5000u) == WAIT_OBJECT_0);
            check(blocking.status ==
                  kernel::shell::RexxPrivateStackStatus::Success);
            check(blocking.return_code == 0 && blocking.high_water > 0u);
            CloseHandle(owner);
        }
    }
    if (blocking.entered_event != NULL) CloseHandle(blocking.entered_event);
    if (blocking.release_event != NULL) CloseHandle(blocking.release_event);

    // Ownership is reusable after both the competing and owning threads exit.
    status = kernel::shell::rexx_run_on_private_stack(
        return_value_entry, &callback_value, &callback_code, &high_water);
    check(status == kernel::shell::RexxPrivateStackStatus::Success);
    check(callback_code == callback_value && guidexos_rexx_live_allocations() == 0u);

    check(guidexos_rexx_live_allocations() == 0u);
    check(guidexos_rexx_live_bytes() == 0u);
    write_measurement("RECOVERY4_DEEP_ERROR_STACK_HIGH_WATER_BYTES=",
                      recursive_high_water);
    if (s_failures != 0) return 1;
    return 0;
}
