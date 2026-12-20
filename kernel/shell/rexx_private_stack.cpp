// Invocation-owned synchronous REXX stack. This is deliberately separate from
// the shared task, IRQ, exception, and lifecycle stack machinery.

#include "rexx_private_stack.h"

#include "rexx_alloc.h"
#include "rexx_invocation_gate.h"
#if defined(GXOS_REXX_COMPILE_STACK_AUDIT) && \
    (!defined(GXOS_BARE_METAL) || !defined(GXOS_REXX_INTEGRATION) || \
     !defined(GXOS_REXX_RECOVERY7_GUARDED_STACK) || !defined(__x86_64__) || \
     defined(GXOS_REXX_OWNERSHIP_TEST) || defined(GXOS_REXX_ALLOCATOR_TEST))
#error "The REXX compile-stack audit requires the uninstrumented AMD64 guarded profile"
#endif
#if defined(GXOS_REXX_COMPILE_STACK_AUDIT) || defined(GXOS_REXX_OWNERSHIP_TEST)
#define REXX_COMPILE_QUALIFICATION 1
#endif

#if defined(GXOS_BARE_METAL) && defined(GXOS_REXX_INTEGRATION) && \
    defined(GXOS_REXX_RECOVERY7_GUARDED_STACK)
#include "rexx_compile_owner.h"

namespace {
static uint64_t s_compile_permit;
static uintptr_t s_compile_stack_low;
static uintptr_t s_compile_stack_top;
static_assert(__atomic_always_lock_free(sizeof(uint64_t), 0),
              "REXX compile permits require lock-free 64-bit atomics");
}

extern "C" int rexx_compile_consume_permit(uint64_t permit,
                                           RexxCompileOperation operation)
{
    if (permit == 0u || (permit & 3u) != static_cast<uint64_t>(operation) ||
        __atomic_load_n(&s_compile_permit, __ATOMIC_ACQUIRE) != permit)
        return 0;

    uintptr_t rsp;
    asm volatile ("mov %%rsp, %0" : "=r"(rsp));
    if (rsp < __atomic_load_n(&s_compile_stack_low, __ATOMIC_RELAXED) ||
        rsp >= __atomic_load_n(&s_compile_stack_top, __ATOMIC_RELAXED))
        return 0;

    // Only one call can consume this permit. It is gone before the parser or
    // compiler follows any input or invokes the allocator.
    return __atomic_compare_exchange_n(&s_compile_permit, &permit, 0u, false,
                                        __ATOMIC_ACQ_REL, __ATOMIC_RELAXED);
}
#endif
#if defined(GXOS_REXX_OWNERSHIP_TEST)
#include "../../tests/rexx_recovery8r2_ownership_test_support.h"
#endif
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

#if !(defined(GXOS_BARE_METAL) && defined(GXOS_REXX_INTEGRATION)) || \
    defined(REXX_COMPILE_QUALIFICATION)
#define REXX_PRIVATE_STACK_RUNNER 1
#endif

typedef int32_t (*RexxPrivateStackRawEntry)(void* context);
extern "C" int32_t gxos_amd64_rexx_call_on_private_stack(
    uintptr_t stack_top, RexxPrivateStackRawEntry entry, void* context);

namespace kernel {
namespace shell {
namespace {

static const size_t kRexxPrivateStackBytes = 1024u * 1024u;
#if defined(GXOS_REXX_RECOVERY7_GUARDED_STACK)
static volatile uint64_t s_rexxGuardPageBase = 0u;
static volatile uint32_t s_rexxGuardActive = 0u;
#if defined(REXX_PRIVATE_STACK_RUNNER) || defined(GXOS_REXX_RECOVERY8_PF_DIAGNOSTIC)
static const uint32_t kRexxStackOwnerId = 0x52580001u;
static memory::GuardedSupervisorStack s_rexxGuardedStack{};
#endif
static_assert(memory::kRexxGuardedStackUsableBytes == kRexxPrivateStackBytes,
              "REXX guarded-stack capacity must match the private-stack ABI");
#endif

class InvocationAdmission {
public:
    InvocationAdmission()
        : owner_(0), acquired_(guidexos_rexx_invocation_try_acquire(&owner_) != 0)
    {
    }

    ~InvocationAdmission()
    {
        if (acquired_) (void)guidexos_rexx_invocation_release(&owner_);
    }

    bool acquired() const { return acquired_; }

private:
    InvocationAdmission(const InvocationAdmission&);
    InvocationAdmission& operator=(const InvocationAdmission&);
    char owner_;
    bool acquired_;
};

#if defined(REXX_PRIVATE_STACK_RUNNER)
static const uint8_t kUnusedStackPattern = 0xA5u;
#if !defined(GXOS_REXX_RECOVERY7_GUARDED_STACK)
static const size_t kCanaryBytes = 64u;
static const size_t kAlignmentBytes = 16u;
static const uint8_t kCanaryPattern = 0xD7u;
#endif

struct PrivateStackInvocation {
    RexxPrivateStackEntry hosted_entry;
    void* context;
    uintptr_t stack_low;
    uintptr_t stack_top;
};

#if !defined(REXX_COMPILE_QUALIFICATION)
static int32_t invoke_entry(void* opaque)
{
    PrivateStackInvocation* invocation =
        static_cast<PrivateStackInvocation*>(opaque);
    return invocation->hosted_entry(invocation->context, invocation->stack_low,
                                    invocation->stack_top);
}
#endif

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
#endif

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
#if defined(GXOS_REXX_RECOVERY9_NATIVE_DIAGNOSTIC)
volatile uint64_t gxos_recovery9_expected_guard = 0u;
#endif
}

#if defined(GXOS_REXX_RECOVERY9_NATIVE_DIAGNOSTIC)
extern "C" void gxos_recovery9_break_pf_gate();
extern "C" volatile uint16_t gxos_recovery9_expected_ss;
#endif
bool rexx_recovery8_trigger_guard_page_fault(bool double_fault)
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
#if defined(GXOS_REXX_RECOVERY9_NATIVE_DIAGNOSTIC)
    gxos_recovery9_expected_guard = guard;
    if (double_fault) gxos_recovery9_break_pf_gate();
    asm volatile (
        "movw %%ss, %1\n\t"
        "movq %%rsp, %0\n\t"
        ".global gxos_recovery9_guard_site\n"
        "gxos_recovery9_guard_site: movb (%2), %%al\n\t"
#else
    (void)double_fault;
    asm volatile (
        "movq %%rsp, %0\n\t"
        "movb (%1), %%al\n\t"
#endif
#if defined(GXOS_REXX_RECOVERY9_NATIVE_DIAGNOSTIC)
        : "=m"(gxos_recovery8_expected_interrupted_rsp), "=m"(gxos_recovery9_expected_ss)
        : "r"(guard)
#else
        : "=m"(gxos_recovery8_expected_interrupted_rsp)
        : "r"(guard)
#endif
        : "rax", "memory");

    serial::puts("[RECOVERY8-PF-ERROR] guarded read unexpectedly returned; kernel halted\n");
    for (;;) asm volatile ("cli; hlt" ::: "memory");
}
#endif

#if defined(REXX_PRIVATE_STACK_RUNNER)
static RexxPrivateStackStatus run_on_private_stack(
    RexxPrivateStackRawEntry entry, PrivateStackInvocation& invocation,
    int32_t* return_code,
    size_t* high_water_bytes)
{
    if (return_code != NULL) *return_code = 0;
    if (high_water_bytes != NULL) *high_water_bytes = 0u;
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
    invocation.stack_low = static_cast<uintptr_t>(s_rexxGuardedStack.usableBase);
    invocation.stack_top = stack_top;
    for (size_t index = 0u; index < kRexxPrivateStackBytes; ++index)
        stack_base[index] = kUnusedStackPattern;

    *return_code = gxos_amd64_rexx_call_on_private_stack(
        stack_top, entry, &invocation);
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
    invocation.stack_low = reinterpret_cast<uintptr_t>(stack_base);
    invocation.stack_top = stack_top;

    for (size_t index = 0u; index < kCanaryBytes; ++index)
        canary[index] = kCanaryPattern;
    for (size_t index = 0u; index < kRexxPrivateStackBytes; ++index)
        stack_base[index] = kUnusedStackPattern;

    *return_code = gxos_amd64_rexx_call_on_private_stack(
        stack_top, entry, &invocation);
    *high_water_bytes = measure_high_water(stack_base);
    const bool intact = canary_intact(canary);

    // The owner remains live until execution and measurement both finish.
    guidexos_rexx_free(allocation);
    return intact ? RexxPrivateStackStatus::Success
                  : RexxPrivateStackStatus::CanaryDamaged;
#endif
}
#endif

RexxPrivateStackStatus rexx_run_on_private_stack(
    RexxPrivateStackEntry entry, void* context, int32_t* return_code,
    size_t* high_water_bytes)
{
#if defined(GXOS_BARE_METAL) && defined(GXOS_REXX_INTEGRATION)
    (void)entry;
    (void)context;
    if (return_code != NULL) *return_code = 0;
    if (high_water_bytes != NULL) *high_water_bytes = 0u;
    return RexxPrivateStackStatus::ExecutionDisabled;
#else
    PrivateStackInvocation invocation{entry, context, 0u, 0u};
    return run_on_private_stack(entry != nullptr ? invoke_entry : nullptr,
                                invocation, return_code, high_water_bytes);
#endif
}

#if defined(REXX_COMPILE_QUALIFICATION)
namespace {
struct CompileRequest {
    const char* source;
    size_t length;
    RexxQualificationResult result;
};

// Written only while holding InvocationAdmission. A generation is never
// reused, including when the mapping reuses the same virtual addresses.
static uint64_t s_compile_generation;

class CompileStackScope {
public:
    CompileStackScope(uintptr_t low, uintptr_t top)
    {
        __atomic_store_n(&s_compile_stack_low, low, __ATOMIC_RELAXED);
        __atomic_store_n(&s_compile_stack_top, top, __ATOMIC_RELAXED);
    }

    ~CompileStackScope()
    {
        __atomic_store_n(&s_compile_permit, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&s_compile_stack_low, 0u, __ATOMIC_RELAXED);
        __atomic_store_n(&s_compile_stack_top, 0u, __ATOMIC_RELAXED);
    }

    CompileStackScope(const CompileStackScope&) = delete;
    CompileStackScope& operator=(const CompileStackScope&) = delete;
};

static uint64_t arm_compile_permit(uint64_t generation,
                                   RexxCompileOperation operation)
{
    const uint64_t permit = (generation << 2) | static_cast<uint64_t>(operation);
    __atomic_store_n(&s_compile_permit, permit, __ATOMIC_RELEASE);
#if defined(GXOS_REXX_OWNERSHIP_TEST)
    rexx_qualification_observe_permit(permit, operation);
#endif
    return permit;
}

static int32_t invoke_compile(void* opaque)
{
    const auto& invocation = *static_cast<const PrivateStackInvocation*>(opaque);
    auto& request = *static_cast<CompileRequest*>(invocation.context);
    uintptr_t rsp;
    asm volatile ("mov %%rsp, %0" : "=r"(rsp));
    if (rsp < invocation.stack_low || rsp >= invocation.stack_top ||
        s_compile_generation == (UINT64_MAX >> 2))
        return -1;

    const uint64_t generation = ++s_compile_generation;
    const CompileStackScope stack_scope(invocation.stack_low, invocation.stack_top);

    RexxLexer lexer;
    RexxParser parser;
    RexxAstProgram* program = nullptr;
    if (rexx_lexer_init(&lexer, request.source, request.length) != REXX_LEXER_STATUS_OK)
        return -1;

    request.result.parser_status = rexx_parser_parse_owned(
        arm_compile_permit(generation, REXX_COMPILE_PARSE), &parser, &lexer, &program);
    if (request.result.parser_status == REXX_PARSER_STATUS_OK) {
        request.result.compiler_status = rexx_compiler_compile_owned(
            arm_compile_permit(generation, REXX_COMPILE_BYTECODE),
            program, &request.result.instruction_count);
        if (!rexx_parser_dispose_owned(
                arm_compile_permit(generation, REXX_COMPILE_DISPOSE_AST), &parser))
            return -1;
    }
    return 0;
}
} // namespace

#if defined(GXOS_REXX_COMPILE_STACK_AUDIT)
// Retain this local root for the object audit. The production link omits it.
[[gnu::used]] static
#endif
RexxPrivateStackStatus rexx_qualification_compile(
    const char* source, size_t length, RexxQualificationResult* result)
{
    if (result == nullptr) return RexxPrivateStackStatus::InvalidArgument;
    CompileRequest request{source, length, {REXX_PARSER_STATUS_INVALID_ARGUMENT,
        REXX_COMPILER_STATUS_INVALID_ARGUMENT, 0u}};
    PrivateStackInvocation invocation{nullptr, &request, 0u, 0u};
    int32_t rc;
    size_t high_water;
    const RexxPrivateStackStatus status = run_on_private_stack(
        invoke_compile, invocation, &rc, &high_water);
    if (status == RexxPrivateStackStatus::Success && rc == 0)
        *result = request.result;
    return (status == RexxPrivateStackStatus::Success && rc != 0)
        ? RexxPrivateStackStatus::InvalidArgument : status;
}
#endif

} // namespace shell
} // namespace kernel
