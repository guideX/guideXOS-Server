// Invocation-owned AMD64 stack for the opt-in REXX integration.
//
// The helper does not make an incomplete stack bound safe. Its canary and
// high-water scan are diagnostics; the compiler stack budget remains the
// execution gate.

#ifndef KERNEL_SHELL_REXX_PRIVATE_STACK_H
#define KERNEL_SHELL_REXX_PRIVATE_STACK_H

#include <stddef.h>
#include <stdint.h>

namespace kernel {
namespace shell {

typedef int32_t (*RexxPrivateStackEntry)(void* context,
                                         uintptr_t stack_low,
                                         uintptr_t stack_top);

enum class RexxPrivateStackStatus : uint32_t {
    Success = 0,
    InvalidArgument,
    OutOfMemory,
    CanaryDamaged,
    InvocationBusy,
    StackReservationFailure,
    StackReleaseFailure,
    ExecutionDisabled
};

// Admit at most one invocation system-wide. Admission is acquired before any
// private-stack allocation or callback entry; nested/concurrent calls return
// InvocationBusy immediately. The return code and measurement are initialized
// on every path.
RexxPrivateStackStatus rexx_run_on_private_stack(
    RexxPrivateStackEntry entry, void* context, int32_t* return_code,
    size_t* high_water_bytes);

size_t rexx_private_stack_capacity_bytes();

#if defined(GXOS_REXX_RECOVERY7_GUARDED_STACK)
// Called only from the emergency exception path on a non-REXX stack.
bool rexx_guard_page_address_active(uint64_t faultAddress);
#endif

#if defined(GXOS_BARE_METAL) && defined(GXOS_REXX_INTEGRATION) && \
    defined(GXOS_REXX_RECOVERY8_PF_DIAGNOSTIC) && defined(__x86_64__)
// Diagnostic-image-only, one-shot CPL0 read of the active guarded-stack page.
// The expected exception is terminal; the function must not return on success.
bool rexx_recovery8_trigger_guard_page_fault(bool double_fault = false);
#endif

} // namespace shell
} // namespace kernel

#endif // KERNEL_SHELL_REXX_PRIVATE_STACK_H
