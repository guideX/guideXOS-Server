// Invocation-owned synchronous REXX stack. This is deliberately separate from
// the shared task, IRQ, exception, and lifecycle stack machinery.

#include "rexx_private_stack.h"

#include "rexx_alloc.h"
#include "rexx_invocation_gate.h"

#include <stdint.h>

typedef int32_t (*RexxPrivateStackRawEntry)(void* context);
extern "C" int32_t gxos_amd64_rexx_call_on_private_stack(
    uintptr_t stack_top, RexxPrivateStackRawEntry entry, void* context);

namespace kernel {
namespace shell {
namespace {

static const size_t kRexxPrivateStackBytes = 1024u * 1024u;
static const size_t kCanaryBytes = 64u;
static const size_t kAlignmentBytes = 16u;
static const uint8_t kCanaryPattern = 0xD7u;
static const uint8_t kUnusedStackPattern = 0xA5u;

struct PrivateStackInvocation {
    RexxPrivateStackEntry entry;
    void* context;
    uintptr_t stack_low;
    uintptr_t stack_top;
};

class InvocationAdmission {
public:
    InvocationAdmission()
        : acquired_(guidexos_rexx_invocation_try_acquire() != 0)
    {
    }

    ~InvocationAdmission()
    {
        if (acquired_) guidexos_rexx_invocation_release();
    }

    bool acquired() const { return acquired_; }

private:
    InvocationAdmission(const InvocationAdmission&);
    InvocationAdmission& operator=(const InvocationAdmission&);
    bool acquired_;
};

static int32_t invoke_entry(void* opaque)
{
    PrivateStackInvocation* invocation =
        static_cast<PrivateStackInvocation*>(opaque);
    return invocation->entry(invocation->context, invocation->stack_low,
                             invocation->stack_top);
}

static bool canary_intact(const uint8_t* canary)
{
    for (size_t index = 0u; index < kCanaryBytes; ++index) {
        if (canary[index] != kCanaryPattern) return false;
    }
    return true;
}

static size_t measure_high_water(const uint8_t* stack_base)
{
    for (size_t index = 0u; index < kRexxPrivateStackBytes; ++index) {
        if (stack_base[index] != kUnusedStackPattern)
            return kRexxPrivateStackBytes - index;
    }
    return 0u;
}

} // namespace

size_t rexx_private_stack_capacity_bytes()
{
    return kRexxPrivateStackBytes;
}

RexxPrivateStackStatus rexx_run_on_private_stack(
    RexxPrivateStackEntry entry, void* context, int32_t* return_code,
    size_t* high_water_bytes)
{
    if (return_code != NULL) *return_code = 0;
    if (high_water_bytes != NULL) *high_water_bytes = 0u;
    if (entry == NULL || return_code == NULL || high_water_bytes == NULL ||
        kRexxPrivateStackBytes > static_cast<size_t>(-1) -
            kCanaryBytes - (kAlignmentBytes - 1u)) {
        return RexxPrivateStackStatus::InvalidArgument;
    }

    // This try gate is shared with mutable process-global callback
    // registration. No allocator or interpreter state is touched on denial.
    InvocationAdmission admission;
    if (!admission.acquired()) return RexxPrivateStackStatus::InvocationBusy;

    const size_t allocation_bytes = kRexxPrivateStackBytes + kCanaryBytes +
                                    (kAlignmentBytes - 1u);
    uint8_t* allocation = static_cast<uint8_t*>(
        guidexos_rexx_malloc(allocation_bytes));
    if (allocation == NULL) return RexxPrivateStackStatus::OutOfMemory;

    const uintptr_t raw_address = reinterpret_cast<uintptr_t>(allocation);
    if (raw_address > static_cast<uintptr_t>(-1) - (kAlignmentBytes - 1u)) {
        guidexos_rexx_free(allocation);
        return RexxPrivateStackStatus::InvalidArgument;
    }
    const uintptr_t aligned_address =
        (raw_address + (kAlignmentBytes - 1u)) &
        ~static_cast<uintptr_t>(kAlignmentBytes - 1u);
    uint8_t* canary = reinterpret_cast<uint8_t*>(aligned_address);
    uint8_t* stack_base = canary + kCanaryBytes;
    const uintptr_t stack_top = reinterpret_cast<uintptr_t>(stack_base) +
                                kRexxPrivateStackBytes;
    PrivateStackInvocation invocation = {
        entry, context, reinterpret_cast<uintptr_t>(stack_base), stack_top
    };

    for (size_t index = 0u; index < kCanaryBytes; ++index)
        canary[index] = kCanaryPattern;
    for (size_t index = 0u; index < kRexxPrivateStackBytes; ++index)
        stack_base[index] = kUnusedStackPattern;

    *return_code = gxos_amd64_rexx_call_on_private_stack(
        stack_top, invoke_entry, &invocation);
    *high_water_bytes = measure_high_water(stack_base);
    const bool intact = canary_intact(canary);

    // The owner remains live until execution and measurement both finish.
    guidexos_rexx_free(allocation);
    return intact ? RexxPrivateStackStatus::Success
                  : RexxPrivateStackStatus::CanaryDamaged;
}

} // namespace shell
} // namespace kernel
