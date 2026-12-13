// Invocation-owned synchronous REXX stack. This is deliberately separate from
// the shared task, IRQ, exception, and lifecycle stack machinery.

#include "rexx_private_stack.h"

#include "rexx_alloc.h"
#include "rexx_invocation_gate.h"
#if defined(GXOS_REXX_RECOVERY7_GUARDED_STACK)
#include "../core/include/kernel/amd64_memory_foundation.h"
#include "../core/include/kernel/amd64_recovery7_exception_entry.h"
#include "../core/include/kernel/guarded_supervisor_stack.h"
#endif
#if defined(GXOS_BARE_METAL) && defined(GXOS_REXX_INTEGRATION) && \
    defined(GXOS_REXX_RECOVERY8_PF_DIAGNOSTIC) && defined(__x86_64__)
#include "../core/include/kernel/serial_debug.h"
#endif

#include <stdint.h>

typedef int32_t (*RexxPrivateStackRawEntry)(void* context);
extern "C" int32_t gxos_amd64_rexx_call_on_private_stack(
    uintptr_t stack_top, RexxPrivateStackRawEntry entry, void* context);

namespace kernel {
namespace shell {
namespace {

static const size_t kRexxPrivateStackBytes = 1024u * 1024u;
#if !defined(GXOS_REXX_RECOVERY7_GUARDED_STACK)
static const size_t kCanaryBytes = 64u;
static const size_t kAlignmentBytes = 16u;
static const uint8_t kCanaryPattern = 0xD7u;
#else
static const uint32_t kRexxStackOwnerId = 0x52580001u;
static volatile uint64_t s_rexxGuardPageBase = 0u;
static volatile uint32_t s_rexxGuardActive = 0u;
static memory::GuardedSupervisorStack s_rexxGuardedStack{};
static_assert(memory::kRexxGuardedStackUsableBytes == kRexxPrivateStackBytes,
              "REXX guarded-stack capacity must match the private-stack ABI");
#endif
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

#if !defined(GXOS_REXX_RECOVERY7_GUARDED_STACK)
static bool canary_intact(const uint8_t* canary)
{
    for (size_t index = 0u; index < kCanaryBytes; ++index) {
        if (canary[index] != kCanaryPattern) return false;
    }
    return true;
}
#endif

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

#if defined(GXOS_REXX_RECOVERY7_GUARDED_STACK)
bool rexx_guard_page_address_active(uint64_t faultAddress)
{
    const uint64_t base = s_rexxGuardPageBase;
    return amd64_exception_entry::rexx_guard_fault_matches(
        faultAddress, base, s_rexxGuardActive != 0u);
}
#endif

#if defined(GXOS_BARE_METAL) && defined(GXOS_REXX_INTEGRATION) && \
    defined(GXOS_REXX_RECOVERY8_PF_DIAGNOSTIC) && defined(__x86_64__)
extern "C" {
volatile uint64_t gxos_recovery8_expected_interrupted_rsp = 0u;
}

bool rexx_recovery8_trigger_guard_page_fault()
{
    static bool started = false;
    if (started || s_rexxGuardedStack.active || s_rexxGuardActive != 0u)
        return false;

    InvocationAdmission admission;
    if (!admission.acquired()) return false;

    const memory::AddressSpacePlatform platform = memory::amd64_address_space_platform();
    const memory::GuardedStackStatus reserveStatus =
        memory::reserve_rexx_supervisor_stack(kRexxStackOwnerId, platform,
                                              &s_rexxGuardedStack);
    if (reserveStatus != memory::GuardedStackStatus::Ok) {
        if (s_rexxGuardedStack.active)
            (void)memory::release_rexx_supervisor_stack(&s_rexxGuardedStack, platform);
        return false;
    }

    started = true;
    s_rexxGuardPageBase = s_rexxGuardedStack.guardBase;
    s_rexxGuardActive = 1u;
    gxos_recovery8_expected_interrupted_rsp = 0u;

    serial::puts("[RECOVERY8-PF-ARMED] guard=0x");
    serial::put_hex64(s_rexxGuardedStack.guardBase);
    serial::puts(" usable=0x");
    serial::put_hex64(s_rexxGuardedStack.usableBase);
    serial::puts("..0x");
    serial::put_hex64(s_rexxGuardedStack.usableTop);
    serial::puts(" trigger=supervisor-read policy=terminal-only rexx=disabled\n");

    const uintptr_t guard = static_cast<uintptr_t>(s_rexxGuardedStack.guardBase);
    asm volatile (
        "movq %%rsp, %0\n\t"
        "movb (%1), %%al\n\t"
        : "=m"(gxos_recovery8_expected_interrupted_rsp)
        : "r"(guard)
        : "rax", "memory");

    serial::puts("[RECOVERY8-PF-ERROR] guarded read unexpectedly returned; kernel halted\n");
    for (;;) asm volatile ("cli; hlt" ::: "memory");
}
#endif

RexxPrivateStackStatus rexx_run_on_private_stack(
    RexxPrivateStackEntry entry, void* context, int32_t* return_code,
    size_t* high_water_bytes)
{
    if (return_code != NULL) *return_code = 0;
    if (high_water_bytes != NULL) *high_water_bytes = 0u;
#if defined(GXOS_BARE_METAL) && defined(GXOS_REXX_INTEGRATION)
    /*
     * The RECOVERY7 stack is implemented, but its cumulative execution budget
     * is not yet certified. Keep the kernel entry closed so no caller can use
     * the generic callback parameter to bypass the shell/CLI rejection gate.
     * Hosted ABI tests continue to exercise the stack-switch implementation.
     */
    (void)entry;
    (void)context;
    return RexxPrivateStackStatus::ExecutionDisabled;
#endif
    if (entry == NULL || return_code == NULL || high_water_bytes == NULL ||
#if !defined(GXOS_REXX_RECOVERY7_GUARDED_STACK)
        kRexxPrivateStackBytes > static_cast<size_t>(-1) -
            kCanaryBytes - (kAlignmentBytes - 1u)) {
#else
        kRexxPrivateStackBytes > static_cast<size_t>(-1) - 1u) {
#endif
        return RexxPrivateStackStatus::InvalidArgument;
    }

    // This try gate is shared with mutable process-global callback
    // registration. No allocator or interpreter state is touched on denial.
    InvocationAdmission admission;
    if (!admission.acquired()) return RexxPrivateStackStatus::InvocationBusy;

#if defined(GXOS_REXX_RECOVERY7_GUARDED_STACK)
    const memory::AddressSpacePlatform platform = memory::amd64_address_space_platform();
    if (s_rexxGuardedStack.active) {
        const memory::GuardedStackStatus priorRelease =
            memory::release_rexx_supervisor_stack(&s_rexxGuardedStack, platform);
        if (priorRelease != memory::GuardedStackStatus::Ok)
            return RexxPrivateStackStatus::StackReleaseFailure;
        s_rexxGuardActive = 0u;
        s_rexxGuardPageBase = 0u;
    }
    const memory::GuardedStackStatus reserveStatus =
        memory::reserve_rexx_supervisor_stack(kRexxStackOwnerId, platform,
                                              &s_rexxGuardedStack);
    if (reserveStatus != memory::GuardedStackStatus::Ok) {
        // A TLB failure can leave a quarantined reservation whose translations
        // are not yet proven absent. Retry teardown while still on the caller's
        // original stack; never enter the interpreter on a partial reservation.
        if (s_rexxGuardedStack.active &&
            memory::release_rexx_supervisor_stack(&s_rexxGuardedStack, platform) !=
                memory::GuardedStackStatus::Ok) {
            return RexxPrivateStackStatus::StackReleaseFailure;
        }
        return RexxPrivateStackStatus::StackReservationFailure;
    }

    s_rexxGuardPageBase = s_rexxGuardedStack.guardBase;
    s_rexxGuardActive = 1u;
    uint8_t* stack_base = reinterpret_cast<uint8_t*>(
        static_cast<uintptr_t>(s_rexxGuardedStack.usableBase));
    const uintptr_t stack_top = static_cast<uintptr_t>(s_rexxGuardedStack.usableTop);
    PrivateStackInvocation invocation = {
        entry, context, static_cast<uintptr_t>(s_rexxGuardedStack.usableBase), stack_top
    };
    for (size_t index = 0u; index < kRexxPrivateStackBytes; ++index)
        stack_base[index] = kUnusedStackPattern;

    *return_code = gxos_amd64_rexx_call_on_private_stack(
        stack_top, invoke_entry, &invocation);
    *high_water_bytes = measure_high_water(stack_base);

    // The assembly call has restored the caller's RSP before this teardown.
    const memory::GuardedStackStatus releaseStatus =
        memory::release_rexx_supervisor_stack(&s_rexxGuardedStack, platform);
    if (releaseStatus != memory::GuardedStackStatus::Ok)
        return RexxPrivateStackStatus::StackReleaseFailure;
    s_rexxGuardActive = 0u;
    s_rexxGuardPageBase = 0u;
    return RexxPrivateStackStatus::Success;
#else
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
#endif
}

} // namespace shell
} // namespace kernel
