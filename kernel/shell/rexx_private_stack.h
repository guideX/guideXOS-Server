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
    StackReleaseFailure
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

} // namespace shell
} // namespace kernel

#endif // KERNEL_SHELL_REXX_PRIVATE_STACK_H
