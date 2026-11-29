// CPU7C1/CPU7C2 hosted tests for the AMD64 exception entry contract,
// .NET Support port (DOTNET_RECOVERY3-R2).
//
// Adapted from CPU Improvements CPU7C2 95065ba2 tests/amd64_exception_entry_test.cpp.
// Every CPU7C1/CPU7C2 group is kept with only the symbol renames of the .NET
// exception_entry.asm. Added for .NET:
//   * group_dispatch_policy: the real kernel dispatch policy
//     (amd64_exception_dispatch_policy.h) on every vector and frame class;
//   * group_expected_page_fault: the NativeAOT expected-PF contract through
//     the production stub_14 + policy, against the legacy page_fault_stub
//     (extracted verbatim from kernel/core/interrupts.cpp by the script),
//     with the positive and negative cases from the R2 brief;
//   * group_segment_state: FS/GS selectors and the GS-based TEB pointer are
//     unchanged across the entry and IRETQ.
//
// Links the production kernel/arch/amd64/exception_entry.asm object (stubs,
// common and emergency entries, and the linked interrupt stacks) with
// tests/amd64_exception_entry_probe.asm. Every stub is entered with a
// CPU-shaped frame and leaves through its real IRETQ, recovery or fail-stop
// path. A fail-stop path ends in CLI, which raises a privileged-instruction
// exception at CPL3; a vectored handler recognises only the production
// fail-stop labels and returns to the harness. This is hosted CPL3 execution
// of the production entry code, not real exception delivery, and there is no
// hardware IST switch: the harness moves RSP to the IST stack top itself.

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "kernel/core/include/kernel/amd64_exception_dispatch_policy.h"
#include "kernel/arch/amd64/include/arch/interrupt_stacks.h"

using kernel::amd64_exception_entry::ExceptionFrameStatus;
using kernel::amd64_exception_entry::ExceptionFrame;
using kernel::amd64_exception_entry::classify_exception_frame;
using kernel::amd64_exception_entry::exception_vector_has_hardware_error_code;
namespace is = kernel::arch::amd64::interrupt_stacks;
namespace pol = kernel::amd64_exception_entry;

extern "C" {
uint64_t gxos_amd64_exception_recovery_rsp = 0;
uint64_t gxos_amd64_exception_recovery_rip = 0;
volatile uint32_t gxos_amd64_irq_depth = 0;

#define DECLARE_STUB(n) void exception_stub_##n();
DECLARE_STUB(0) DECLARE_STUB(1) DECLARE_STUB(2) DECLARE_STUB(3) DECLARE_STUB(4)
DECLARE_STUB(5) DECLARE_STUB(6) DECLARE_STUB(7) DECLARE_STUB(8) DECLARE_STUB(9)
DECLARE_STUB(10) DECLARE_STUB(11) DECLARE_STUB(12) DECLARE_STUB(13) DECLARE_STUB(14)
DECLARE_STUB(15) DECLARE_STUB(16) DECLARE_STUB(17) DECLARE_STUB(18) DECLARE_STUB(19)
DECLARE_STUB(20) DECLARE_STUB(21) DECLARE_STUB(22) DECLARE_STUB(23) DECLARE_STUB(24)
DECLARE_STUB(25) DECLARE_STUB(26) DECLARE_STUB(27) DECLARE_STUB(28) DECLARE_STUB(29)
DECLARE_STUB(30) DECLARE_STUB(31)
#undef DECLARE_STUB
void gxos_amd64_exception_fail_stop();
void gxos_amd64_emergency_halt();
extern uint8_t gxos_amd64_interrupt_stacks_begin[];
extern uint8_t gxos_amd64_interrupt_stacks_end[];

struct DeliveryRequest {
    uint64_t stub;
    uint64_t pushError;
    uint64_t errorCode;
    uint64_t rflagsSet;
    uint64_t gprs[15];
    uint64_t interruptedRsp;  // 0: harness stack
    uint64_t istTop;          // 0: no IST switch
    uint64_t ripOverride;     // 0: the CPU-saved RIP is the IRETQ continuation
};

struct DeliveryResult {
    uint64_t gprs[15];
    uint64_t rflags;
    uint64_t interruptedRsp;
    uint64_t rspAfter;
    uint64_t path;     // 1 IRETQ, 2 recovery, 3 exception fail-stop, 4 emergency halt,
                       // 5 legacy page_fault_stub halt
    uint64_t haltRsp;  // RSP at the fail-stop CLI
    uint64_t fsSel;    // at the IRETQ continuation
    uint64_t gsSel;
    uint64_t gsSelf;   // gs:[0x30], the TEB self pointer
};

uint64_t gxos_test_deliver(const DeliveryRequest* request, DeliveryResult* result);
uint64_t gxos_test_deliver_nested(const DeliveryRequest* request);
void gxos_test_recover_label();
void gxos_test_halt_landing();
void gxos_test_fault_site();
void gxos_test_text_begin();
void gxos_test_text_end();
uint64_t gxos_test_dispatch_record(ExceptionFrame* frame, uint64_t entryRsp,
                                   uint64_t entryRflags);
// Legacy production stub, extracted verbatim from kernel/core/interrupts.cpp.
void page_fault_stub();
void gxos_test_legacy_pf_end();
uint64_t exception_dispatch(uint64_t vector, uint64_t error_code, uint64_t rip, uint64_t rflags);
}

static_assert(offsetof(DeliveryRequest, gprs) == 32, "probe REQ_GPRS");
static_assert(offsetof(DeliveryRequest, interruptedRsp) == 152, "probe REQ_INTERRUPTED_RSP");
static_assert(offsetof(DeliveryRequest, istTop) == 160, "probe REQ_IST_TOP");
static_assert(offsetof(DeliveryRequest, ripOverride) == 168, "probe REQ_RIP_OVERRIDE");
static_assert(offsetof(DeliveryResult, path) == 144, "probe RES_PATH");
static_assert(offsetof(DeliveryResult, haltRsp) == 152, "probe RES_HALT_RSP");
static_assert(offsetof(DeliveryResult, fsSel) == 160 && offsetof(DeliveryResult, gsSelf) == 176,
              "probe RES_FS_SEL/RES_GS_SELF");

typedef void (*StubFn)();
static const StubFn kStubs[32] = {
    exception_stub_0,  exception_stub_1,  exception_stub_2,  exception_stub_3,
    exception_stub_4,  exception_stub_5,  exception_stub_6,  exception_stub_7,
    exception_stub_8,  exception_stub_9,  exception_stub_10, exception_stub_11,
    exception_stub_12, exception_stub_13, exception_stub_14, exception_stub_15,
    exception_stub_16, exception_stub_17, exception_stub_18, exception_stub_19,
    exception_stub_20, exception_stub_21, exception_stub_22, exception_stub_23,
    exception_stub_24, exception_stub_25, exception_stub_26, exception_stub_27,
    exception_stub_28, exception_stub_29, exception_stub_30, exception_stub_31,
};

static is::StackRange s_layout[is::kStackCount];

static uint64_t current_rsp() {
    uint64_t rsp;
    asm volatile("mov %%rsp, %0" : "=r"(rsp));
    return rsp;
}

// --------------------------------------------------------------------------
// Fixtures for the production entry's C++ callees.
// --------------------------------------------------------------------------
enum DispatchMode : uint32_t { kModeReturn = 0, kModeNested = 1, kModeCorruptCanary = 2,
                               kModePolicy = 3 };

// --------------------------------------------------------------------------
// .NET: the real dispatch policy behind the production stub (kModePolicy).
// The harness runs at CPL3, so the CPU-saved CS/SS are the host's user
// selectors. The fixture substitutes the selected kernel (or user) selectors
// for the policy decision and puts the real ones back before IRETQ; it
// checks that the policy itself never wrote CS or SS. Everything else the
// policy sees is the frame the production stub built.
// --------------------------------------------------------------------------
static pol::DispatchEnvironment s_env;
static pol::DispatchDecision s_decision;
static uint64_t s_frameCs = pol::kExceptionKernelCs;
static uint64_t s_frameSs = pol::kExceptionKernelSs;
static bool s_policySelectorsUntouched = true;
static uint64_t s_hostCs = 0;
static uint64_t s_hostSs = 0;
static uint64_t s_policyRipBefore = 0;
static uint64_t s_policyRipAfter = 0;
static uint64_t s_policyCalls = 0;

static void run_policy(ExceptionFrame* frame) {
    ++s_policyCalls;
    const bool substitute = frame->cs == s_hostCs && frame->ss == s_hostSs;
    if (substitute) { frame->cs = s_frameCs; frame->ss = s_frameSs; }
    s_policyRipBefore = frame->rip;
    s_decision = pol::decide_exception(frame, s_env);
    s_policyRipAfter = frame->rip;
    if (substitute) {
        s_policySelectorsUntouched = frame->cs == s_frameCs && frame->ss == s_frameSs;
        frame->cs = s_hostCs;
        frame->ss = s_hostSs;
    }
}

static ExceptionFrame s_seen;
static const ExceptionFrame* s_seenAddress = nullptr;
static uint64_t s_seenEntryRsp = 0;
static uint64_t s_seenEntryRflags = 0;
static uint64_t s_seenDepth = 0;
static uint64_t s_seenActiveFrame = 0;
static uint64_t s_disposition = 0;
static uint32_t s_dispatchCount = 0;
static DispatchMode s_mode = kModeReturn;
static DeliveryRequest s_nestedRequest;
static uint64_t s_nestedResumed = 0;
static volatile uint64_t* s_shimMarker = nullptr;
static constexpr uint64_t kShimMarker = 0xC7C2C0DE5A1E7E57ull;

extern "C" uint64_t gxos_test_dispatch_record(ExceptionFrame* frame,
                                              uint64_t entryRsp, uint64_t entryRflags) {
    s_seenAddress = frame;
    memcpy(&s_seen, frame, sizeof(s_seen));
    if (s_mode == kModePolicy) {
        s_seenEntryRsp = entryRsp;
        s_seenEntryRflags = entryRflags;
        s_seenDepth = gxos_amd64_exception_depth;
        s_seenActiveFrame = gxos_amd64_exception_active_frame;
        ++s_dispatchCount;
        run_policy(frame);
        return s_decision.disposition;
    }
    s_seenEntryRsp = entryRsp;
    s_seenEntryRflags = entryRflags;
    s_seenDepth = gxos_amd64_exception_depth;
    s_seenActiveFrame = gxos_amd64_exception_active_frame;
    ++s_dispatchCount;
    if (s_mode == kModeNested) {
        volatile uint64_t marker = kShimMarker;
        s_shimMarker = &marker;
        s_nestedResumed = gxos_test_deliver_nested(&s_nestedRequest);
        // Reached only if the production entry resumed the nested frame.
        (void)marker;
    } else if (s_mode == kModeCorruptCanary) {
        reinterpret_cast<volatile uint64_t*>(s_layout[is::kExceptionStack].base)[3] ^= 1u;
    }
    return s_disposition;
}

extern "C" bool gxos_amd64_exception_stack_intact() {
    return is::canary_intact(is::kExceptionStack, s_layout[is::kExceptionStack]);
}

static uint32_t s_nestedReports = 0;
static const ExceptionFrame* s_nestedFrame = nullptr;
static const ExceptionFrame* s_nestedActive = nullptr;
static ExceptionFrame s_nestedCopy;
static uint64_t s_nestedReportRsp = 0;
extern "C" void gxos_amd64_nested_exception_fatal(const ExceptionFrame* nested,
                                                  const ExceptionFrame* active) {
    ++s_nestedReports;
    s_nestedFrame = nested;
    s_nestedActive = active;
    memcpy(&s_nestedCopy, nested, sizeof(s_nestedCopy));
    s_nestedReportRsp = current_rsp();
}

static uint32_t s_emergencyReports = 0;
static const ExceptionFrame* s_emergencyFrame = nullptr;
static ExceptionFrame s_emergencyCopy;
static uint64_t s_emergencyReportRsp = 0;
static uint64_t s_emergencyReportRflags = 0;
extern "C" void gxos_amd64_emergency_fatal(const ExceptionFrame* frame) {
    ++s_emergencyReports;
    s_emergencyFrame = frame;
    memcpy(&s_emergencyCopy, frame, sizeof(s_emergencyCopy));
    // The caller pushed the return address: RSP + 8 was the CALL-site RSP.
    s_emergencyReportRsp = reinterpret_cast<uint64_t>(__builtin_frame_address(0));
    uint64_t flags;
    asm volatile("pushfq\n\tpop %0" : "=r"(flags));
    s_emergencyReportRflags = flags;
}

// Recognise only the two production fail-stop CLIs.
static LONG CALLBACK fail_stop_handler(EXCEPTION_POINTERS* info) {
    if (info->ExceptionRecord->ExceptionCode != STATUS_PRIVILEGED_INSTRUCTION) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    CONTEXT* c = info->ContextRecord;
    uint64_t path = 0;
    if (c->Rip == reinterpret_cast<uint64_t>(gxos_amd64_exception_fail_stop)) path = 3;
    else if (c->Rip == reinterpret_cast<uint64_t>(gxos_amd64_emergency_halt)) path = 4;
    // .NET: the legacy page_fault_stub's own "1: cli" fatal path.
    else if (c->Rip >= reinterpret_cast<uint64_t>(page_fault_stub) &&
             c->Rip < reinterpret_cast<uint64_t>(gxos_test_legacy_pf_end) &&
             *reinterpret_cast<const uint8_t*>(c->Rip) == 0xFA) path = 5;
    else return EXCEPTION_CONTINUE_SEARCH;
    c->Rdx = c->Rsp;
    c->Rax = path;
    c->Rip = reinterpret_cast<uint64_t>(gxos_test_halt_landing);
    return EXCEPTION_CONTINUE_EXECUTION;
}

static int s_failures = 0;
static int s_checks = 0;
#define CHECK(cond, ...) do { ++s_checks; if (!(cond)) { ++s_failures; \
    printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static constexpr uint64_t kDF = 1ull << 10;

static void reset_entry_state() {
    gxos_amd64_exception_depth = 0;
    gxos_amd64_exception_active_frame = 0;
    gxos_amd64_fatal_latch = 0;
    gxos_amd64_secondary_fatal_count = 0;
    gxos_amd64_secondary_fatal_vector = 0;
    gxos_amd64_nmi_during_fatal_count = 0;
    s_mode = kModeReturn;
    s_disposition = 0;
    for (uint32_t i = 0; i < is::kStackCount; ++i) is::write_canary(i, s_layout[i]);
}

// Architectural table, written independently of the production mask.
static bool architectural_error_code(uint32_t v) {
    switch (v) {
    case 8: case 10: case 11: case 12: case 13: case 14: case 17: case 21: case 29: case 30:
        return true;
    default:
        return false;
    }
}

static bool emergency_vector(uint32_t v) { return v == 2 || v == 8 || v == 18; }

static void make_request(DeliveryRequest& req, uint32_t vector, uint64_t error, uint64_t rflagsSet) {
    memset(&req, 0, sizeof(req));
    req.stub = reinterpret_cast<uint64_t>(kStubs[vector]);
    req.pushError = architectural_error_code(vector) ? 1u : 0u;
    req.errorCode = error;
    req.rflagsSet = rflagsSet;
    for (uint32_t i = 0; i < 15; ++i) {
        req.gprs[i] = 0x1100000000000000ull * (i + 1u) + (static_cast<uint64_t>(vector) << 16) + i;
    }
}

static void check_saved_frame(const ExceptionFrame& f, const DeliveryRequest& req, uint32_t v,
                              uint64_t error, uint64_t interruptedRsp, bool df, const char* what) {
    CHECK(f.vector == v, "%s v%u frame vector %llu", what, v, (unsigned long long)f.vector);
    CHECK(f.errorCode == error, "%s v%u error %llx", what, v, (unsigned long long)f.errorCode);
    const uint64_t* saved = &f.rax;
    for (uint32_t i = 0; i < 15; ++i) CHECK(saved[i] == req.gprs[i], "%s v%u saved gpr %u", what, v, i);
    CHECK(f.rsp == interruptedRsp, "%s v%u saved RSP", what, v);
    CHECK(((f.rflags & kDF) != 0) == df, "%s v%u saved DF", what, v);
}

// --------------------------------------------------------------------------
// CPU7C1 groups (ordinary vectors; the emergency vectors moved to CPU7C2).
// --------------------------------------------------------------------------
static void group_classification() {
    for (uint32_t v = 0; v < 32; ++v) {
        CHECK(exception_vector_has_hardware_error_code(v) == architectural_error_code(v),
              "vector %u classification", v);
    }
    CHECK(!exception_vector_has_hardware_error_code(16), "#MF has no error code");
    CHECK(exception_vector_has_hardware_error_code(17), "#AC has an error code");
    CHECK(exception_vector_has_hardware_error_code(21), "#CP has an error code");
    CHECK(!exception_vector_has_hardware_error_code(32), "vector 32 is not an exception");
    CHECK(!exception_vector_has_hardware_error_code(~0ull), "huge vector");
}

static void group_resume_all_vectors() {
    const uint64_t top = s_layout[is::kExceptionStack].top & ~0xFull;
    for (uint32_t v = 0; v < 32; ++v) {
        if (emergency_vector(v)) continue;
        for (int df = 0; df < 2; ++df) {
            DeliveryRequest req;
            DeliveryResult res;
            const uint64_t hwError = architectural_error_code(v) ? (0x0000BEE0u + v) : 0u;
            make_request(req, v, hwError, df ? kDF : 0u);
            memset(&res, 0, sizeof(res));
            reset_entry_state();
            const uint32_t before = s_dispatchCount;
            gxos_test_deliver(&req, &res);

            CHECK(s_dispatchCount == before + 1u, "v%u dispatched once", v);
            CHECK(res.path == 1u, "v%u resumed via IRETQ (path=%llu)", v, (unsigned long long)res.path);
            check_saved_frame(s_seen, req, v, hwError, res.interruptedRsp, df != 0, "resume");
            const uint64_t alignedTop = res.interruptedRsp & ~0xFull;
            CHECK(reinterpret_cast<uint64_t>(s_seenAddress) == alignedTop - sizeof(ExceptionFrame),
                  "v%u frame address", v);
            CHECK((s_seenEntryRflags & kDF) == 0, "v%u DF clear in dispatcher", v);
            CHECK((s_seenEntryRsp & 0xFu) == 8u, "v%u dispatcher entry alignment", v);
            CHECK(s_seenEntryRsp == top - 32u - 8u, "v%u dispatcher stack/shadow placement", v);
            // CPU7C2 nesting state while dispatching, and after.
            CHECK(s_seenDepth == 1u, "v%u depth 1 while dispatching", v);
            CHECK(s_seenActiveFrame == reinterpret_cast<uint64_t>(s_seenAddress), "v%u active frame", v);
            CHECK(gxos_amd64_exception_depth == 0u && gxos_amd64_exception_active_frame == 0u,
                  "v%u depth and active frame cleared after resume", v);
            CHECK(gxos_amd64_fatal_latch == 0u, "v%u no fatal latch", v);
            CHECK(res.rspAfter == res.interruptedRsp, "v%u stack cleanup (rsp %llx vs %llx)", v,
                  (unsigned long long)res.rspAfter, (unsigned long long)res.interruptedRsp);
            for (uint32_t i = 0; i < 15; ++i) {
                CHECK(res.gprs[i] == req.gprs[i], "v%u restored gpr %u", v, i);
            }
            CHECK(((res.rflags & kDF) != 0) == (df != 0), "v%u DF restored by IRETQ", v);
        }
    }
}

static void group_recovery() {
    alignas(16) static uint8_t recoveryStack[256];
    const uint64_t recoveryRsp = reinterpret_cast<uint64_t>(recoveryStack + sizeof(recoveryStack) - 64);
    const uint32_t vectors[] = {0u, 6u, 13u, 14u, 16u, 17u, 21u};
    for (uint32_t v : vectors) {
        DeliveryRequest req;
        DeliveryResult res;
        make_request(req, v, architectural_error_code(v) ? 0x10u : 0u, kDF);
        memset(&res, 0, sizeof(res));
        reset_entry_state();
        gxos_amd64_exception_recovery_rsp = recoveryRsp;
        gxos_amd64_exception_recovery_rip = reinterpret_cast<uint64_t>(gxos_test_recover_label);
        s_disposition = kernel::amd64_exception_entry::kExceptionDispositionRecover;
        gxos_test_deliver(&req, &res);
        CHECK(res.path == 2u, "v%u recovery path", v);
        CHECK(res.rspAfter == recoveryRsp, "v%u recovery RSP", v);
        CHECK((res.rflags & kDF) == 0, "v%u recovery continues with DF clear", v);
        CHECK(s_seen.vector == v, "v%u recovery frame vector", v);
        CHECK(gxos_amd64_exception_depth == 0u && gxos_amd64_exception_active_frame == 0u,
              "v%u depth cleared before the recovery jump", v);
    }
    // Recovery with no recorded continuation, and an unknown disposition, fail-stop.
    for (int k = 0; k < 2; ++k) {
        DeliveryRequest req;
        DeliveryResult res;
        make_request(req, 13, 0, 0);
        memset(&res, 0, sizeof(res));
        reset_entry_state();
        gxos_amd64_exception_recovery_rsp = 0;
        gxos_amd64_exception_recovery_rip = 0;
        s_disposition = k == 0 ? kernel::amd64_exception_entry::kExceptionDispositionRecover : 7u;
        gxos_test_deliver(&req, &res);
        CHECK(res.path == 3u, "disposition %d fail-stops (path=%llu)", k, (unsigned long long)res.path);
        CHECK(gxos_amd64_exception_depth == 1u, "disposition %d keeps the dispatch claimed", k);
    }
    gxos_amd64_exception_recovery_rsp = 0;
    gxos_amd64_exception_recovery_rip = 0;
    reset_entry_state();
}

static ExceptionFrame valid_kernel_frame(uint64_t vector, uint64_t error) {
    ExceptionFrame f;
    memset(&f, 0, sizeof(f));
    f.vector = vector;
    f.errorCode = error;
    f.rip = 0x0000000000245000ull;
    f.cs = 0x08;
    f.rflags = 0x10046;
    f.rsp = 0x0000000022B88A10ull;
    f.ss = 0x10;
    return f;
}

static void group_frame_validation() {
    for (uint32_t v = 0; v < 32; ++v) {
        const uint64_t e = (architectural_error_code(v) && v != 8 && v != 17) ? 0x18u : 0u;
        CHECK(classify_exception_frame(valid_kernel_frame(v, e)) == ExceptionFrameStatus::Valid,
              "v%u valid kernel frame", v);
    }
    ExceptionFrame f = valid_kernel_frame(13, 0);
    f.ss = 0;
    CHECK(classify_exception_frame(f) == ExceptionFrameStatus::Valid, "CPL0 null SS");
    f = valid_kernel_frame(14, 6);
    f.cs = 0x23; f.ss = 0x1B; f.rsp = 0x00007FFFFFFFE000ull; f.rflags = 0x202;
    CHECK(classify_exception_frame(f) == ExceptionFrameStatus::Valid, "CPL3 frame");
    f.ss = 0x10;
    CHECK(classify_exception_frame(f) == ExceptionFrameStatus::StackSelectorMismatch, "CPL3 kernel SS");

    f = valid_kernel_frame(32, 0);
    CHECK(classify_exception_frame(f) == ExceptionFrameStatus::VectorOutOfRange, "vector 32");
    f = valid_kernel_frame(16, 1);
    CHECK(classify_exception_frame(f) == ExceptionFrameStatus::SyntheticErrorCodeNonzero, "#MF synthetic");
    f = valid_kernel_frame(13, 0x100000000ull);
    CHECK(classify_exception_frame(f) == ExceptionFrameStatus::ErrorCodeHighBits, "error high bits");
    f = valid_kernel_frame(8, 4);
    CHECK(classify_exception_frame(f) == ExceptionFrameStatus::ErrorCodeMustBeZero, "#DF nonzero");
    f = valid_kernel_frame(17, 1);
    CHECK(classify_exception_frame(f) == ExceptionFrameStatus::ErrorCodeMustBeZero, "#AC nonzero");
    f = valid_kernel_frame(13, 0); f.cs = 0x33;
    CHECK(classify_exception_frame(f) == ExceptionFrameStatus::UnknownCodeSelector, "unknown CS");
    f = valid_kernel_frame(13, 0); f.ss = 0x1B;
    CHECK(classify_exception_frame(f) == ExceptionFrameStatus::StackSelectorMismatch, "kernel CS user SS");
    f = valid_kernel_frame(13, 0); f.rflags = 0x46;
    f.rflags &= ~0x2ull;
    CHECK(classify_exception_frame(f) == ExceptionFrameStatus::RflagsReservedBits, "rflags bit1");
    f = valid_kernel_frame(13, 0); f.rflags |= 1ull << 17;
    CHECK(classify_exception_frame(f) == ExceptionFrameStatus::RflagsReservedBits, "rflags VM");
    f = valid_kernel_frame(13, 0); f.rflags |= 1ull << 40;
    CHECK(classify_exception_frame(f) == ExceptionFrameStatus::RflagsReservedBits, "rflags high");
    f = valid_kernel_frame(13, 0); f.rip = 0x0000800000000000ull;
    CHECK(classify_exception_frame(f) == ExceptionFrameStatus::NonCanonicalRip, "rip");
    f = valid_kernel_frame(13, 0); f.rip = 0xFFFF800000000000ull;
    CHECK(classify_exception_frame(f) == ExceptionFrameStatus::Valid, "upper-half rip");
    f = valid_kernel_frame(13, 0); f.rsp = 0x0001000000000000ull;
    CHECK(classify_exception_frame(f) == ExceptionFrameStatus::NonCanonicalRsp, "rsp");

    const ExceptionFrame real = valid_kernel_frame(16, 0);
    ExceptionFrame shiftedUp = real;
    shiftedUp.errorCode = real.rip; shiftedUp.rip = real.cs; shiftedUp.cs = real.rflags;
    shiftedUp.rflags = real.rsp; shiftedUp.rsp = real.ss; shiftedUp.ss = 0;
    CHECK(classify_exception_frame(shiftedUp) != ExceptionFrameStatus::Valid, "#MF shifted frame rejected");
    ExceptionFrame ac = valid_kernel_frame(17, 0);
    ExceptionFrame shiftedDown = ac;
    shiftedDown.errorCode = 0; shiftedDown.rip = 0 /* hardware #AC error */; shiftedDown.cs = ac.rip;
    shiftedDown.rflags = ac.cs; shiftedDown.rsp = ac.rflags; shiftedDown.ss = ac.rsp;
    CHECK(classify_exception_frame(shiftedDown) != ExceptionFrameStatus::Valid, "#AC shifted frame rejected");
    ExceptionFrame cp = valid_kernel_frame(21, 3);
    ExceptionFrame cpShift = cp;
    cpShift.errorCode = 0; cpShift.rip = 3; cpShift.cs = cp.rip; cpShift.rflags = cp.cs;
    cpShift.rsp = cp.rflags; cpShift.ss = cp.rsp;
    CHECK(classify_exception_frame(cpShift) != ExceptionFrameStatus::Valid, "#CP shifted frame rejected");
}

// --------------------------------------------------------------------------
// CPU7C2 groups.
// --------------------------------------------------------------------------
static void group_layout() {
    // The production object's linked stacks.
    CHECK(is::validate_layout(s_layout, nullptr, 0) == is::LayoutStatus::Valid, "linked layout valid");
    for (uint32_t i = 0; i < is::kStackCount; ++i) {
        CHECK((s_layout[i].base & 0xFFFu) == 0 && (s_layout[i].top & 0xFFFu) == 0, "%s page aligned",
              is::stack_name(i));
        CHECK(s_layout[i].top - s_layout[i].base == is::kStackBytes[i], "%s size", is::stack_name(i));
        CHECK(s_layout[i].base >= reinterpret_cast<uint64_t>(gxos_amd64_interrupt_stacks_begin) + 4096u &&
              s_layout[i].top + 4096u <= reinterpret_cast<uint64_t>(gxos_amd64_interrupt_stacks_end),
              "%s inside the separated block", is::stack_name(i));
        for (uint32_t j = 0; j < is::kStackCount; ++j) {
            if (i == j) continue;
            CHECK(!is::ranges_overlap(s_layout[i], s_layout[j]), "%s/%s disjoint", is::stack_name(i),
                  is::stack_name(j));
        }
    }
    CHECK(reinterpret_cast<uint64_t>(gxos_amd64_interrupt_stacks_end) -
          reinterpret_cast<uint64_t>(gxos_amd64_interrupt_stacks_begin) == (64u + 28u) * 1024u,
          "block is 64 KiB of stacks plus seven separator pages");
    // The nesting state words are outside every stack.
    const uint64_t state = reinterpret_cast<uint64_t>(&gxos_amd64_exception_depth);
    CHECK(is::owning_stack(s_layout, state) == is::kStackCount, "state words not on a stack");

    // Rejections on synthetic layouts.
    is::StackRange bad[is::kStackCount];
    memcpy(bad, s_layout, sizeof(bad));
    bad[is::kIrqStack] = bad[is::kExceptionStack];
    CHECK(is::validate_layout(bad, nullptr, 0) == is::LayoutStatus::Overlap, "shared IRQ/exception stack rejected");
    memcpy(bad, s_layout, sizeof(bad));
    bad[is::kNmiStack].base += 16; bad[is::kNmiStack].top += 16;
    CHECK(is::validate_layout(bad, nullptr, 0) == is::LayoutStatus::Misaligned, "misaligned rejected");
    memcpy(bad, s_layout, sizeof(bad));
    bad[is::kDoubleFaultStack].top -= 4096;
    CHECK(is::validate_layout(bad, nullptr, 0) == is::LayoutStatus::WrongSize, "wrong size rejected");
    memcpy(bad, s_layout, sizeof(bad));
    bad[is::kNestedFatalStack].base = s_layout[is::kExceptionStack].top;
    bad[is::kNestedFatalStack].top = bad[is::kNestedFatalStack].base + is::kStackBytes[is::kNestedFatalStack];
    CHECK(is::validate_layout(bad, nullptr, 0) == is::LayoutStatus::NoSeparator, "adjacent stacks rejected");
    const is::StackRange foreign = { s_layout[is::kMachineCheckStack].base + 4096u,
                                     s_layout[is::kMachineCheckStack].top + 4096u };
    CHECK(is::validate_layout(s_layout, &foreign, 1) == is::LayoutStatus::OverlapsForeign, "foreign overlap rejected");

    // IST table.
    uint64_t ist[7] = {0, 0, 0, 0, 0, 0, 0};
    ist[0] = s_layout[is::kIrqStack].top;
    ist[1] = s_layout[is::kNmiStack].top;
    ist[2] = s_layout[is::kDoubleFaultStack].top;
    ist[3] = s_layout[is::kMachineCheckStack].top;
    CHECK(is::ist_table_matches(ist, s_layout), "IST1-4 table matches");
    uint64_t shared[7];
    memcpy(shared, ist, sizeof(ist));
    shared[0] = s_layout[is::kExceptionStack].top;  // the pre-CPU7C2 IST1
    CHECK(!is::ist_table_matches(shared, s_layout), "IST1 on the exception stack rejected");
    memcpy(shared, ist, sizeof(ist));
    shared[1] = 0;  // NMI on IST0
    CHECK(!is::ist_table_matches(shared, s_layout), "missing NMI IST rejected");
    memcpy(shared, ist, sizeof(ist));
    shared[2] = shared[1];  // #DF sharing the NMI stack
    CHECK(!is::ist_table_matches(shared, s_layout), "#DF sharing NMI IST rejected");
    memcpy(shared, ist, sizeof(ist));
    shared[5] = s_layout[is::kNestedFatalStack].top;
    CHECK(!is::ist_table_matches(shared, s_layout), "unexpected IST6 rejected");

    // Gate IST assignment.
    for (uint32_t v = 0; v < 256; ++v) {
        const uint8_t expected = v == 2 ? 2 : v == 8 ? 3 : v == 18 ? 4 : (v >= 32 && v < 48) ? 1 : 0;
        CHECK(is::vector_ist(v) == expected, "vector 0x%x IST %u", v, is::vector_ist(v));
        CHECK(is::vector_is_emergency(v) == emergency_vector(v), "vector 0x%x emergency class", v);
    }
    CHECK(is::vector_ist(0x80) == 0, "CPL3 exit gate keeps IST0 (TSS RSP0)");
    uint32_t used[8] = {0};
    for (uint32_t i = 0; i < is::kStackCount; ++i) ++used[is::kStackIst[i]];
    for (uint32_t k = 1; k < 8; ++k) CHECK(used[k] <= 1u, "IST%u selects at most one stack", k);

    // Canaries.
    reset_entry_state();
    for (uint32_t i = 0; i < is::kStackCount; ++i) {
        CHECK(is::canary_intact(i, s_layout[i]), "%s canary written", is::stack_name(i));
        reinterpret_cast<volatile uint64_t*>(s_layout[i].base)[is::kCanaryWords - 1] = 0;
        CHECK(!is::canary_intact(i, s_layout[i]), "%s canary overwrite detected", is::stack_name(i));
    }
    reset_entry_state();
    CHECK(is::owning_stack(s_layout, s_layout[is::kIrqStack].top) == is::kIrqStack, "top belongs to its stack");
    CHECK(is::owning_stack(s_layout, s_layout[is::kIrqStack].base) == is::kStackCount, "base is below its stack");
}

// An ordinary exception taken while the IRQ stack is active (IST0 at CPL0):
// the CPU frame lands on the IRQ stack below the interrupted RSP, C++ runs
// on the exception stack, and nothing above the interrupted RSP changes.
static void group_exception_during_irq() {
    const is::StackRange irq = s_layout[is::kIrqStack];
    const uint64_t interrupted = irq.top - 0x800u - 8u;  // 8 mod 16, inside the IRQ stack
    const uint32_t vectors[] = {3u, 13u, 14u};
    for (uint32_t v : vectors) {
        reset_entry_state();
        volatile uint64_t* live = reinterpret_cast<volatile uint64_t*>(interrupted);
        const uint64_t liveWords = (irq.top - interrupted) / 8u;
        for (uint64_t i = 0; i < liveWords; ++i) live[i] = 0x1E51A7E000000000ull + i;
        DeliveryRequest req;
        DeliveryResult res;
        make_request(req, v, architectural_error_code(v) ? 0x2Au : 0u, kDF);
        req.interruptedRsp = interrupted;
        memset(&res, 0, sizeof(res));
        gxos_amd64_irq_depth = 1;
        gxos_test_deliver(&req, &res);
        gxos_amd64_irq_depth = 0;
        CHECK(res.path == 1u, "irq v%u resumed", v);
        CHECK(is::rsp_on_stack(irq, reinterpret_cast<uint64_t>(s_seenAddress)), "irq v%u frame on IRQ stack", v);
        CHECK(reinterpret_cast<uint64_t>(s_seenAddress) + sizeof(ExceptionFrame) <= interrupted,
              "irq v%u frame below the interrupted RSP", v);
        CHECK(is::rsp_on_stack(s_layout[is::kExceptionStack], s_seenEntryRsp), "irq v%u dispatcher on exception stack", v);
        CHECK(!is::rsp_on_stack(irq, s_seenEntryRsp), "irq v%u dispatcher not on IRQ stack", v);
        bool intact = true;
        for (uint64_t i = 0; i < liveWords; ++i) intact = intact && live[i] == 0x1E51A7E000000000ull + i;
        CHECK(intact, "irq v%u live IRQ stack words above the frame unchanged", v);
        CHECK(res.rspAfter == interrupted, "irq v%u interrupted RSP restored", v);
        check_saved_frame(s_seen, req, v, architectural_error_code(v) ? 0x2Au : 0u, interrupted, true, "irq");
        CHECK(is::canary_intact(is::kIrqStack, irq), "irq v%u IRQ canary intact", v);
    }
    reset_entry_state();
}

// A second ordinary exception raised from inside the dispatcher (on the
// exception stack) must be rejected: no second dispatch, the active frame
// and the dispatcher frame unchanged, the report on the nested-fatal stack,
// and a fail-stop instead of a resume.
static void group_nested_rejected() {
    const uint32_t outerVectors[] = {3u, 13u, 14u};
    const uint32_t nestedVectors[] = {14u, 3u, 13u};
    for (uint32_t k = 0; k < 3; ++k) {
        const uint32_t outer = outerVectors[k];
        const uint32_t nested = nestedVectors[k];
        reset_entry_state();
        DeliveryRequest req;
        DeliveryResult res;
        make_request(req, outer, architectural_error_code(outer) ? 0x40u : 0u, 0);
        make_request(s_nestedRequest, nested, architectural_error_code(nested) ? 0x13u : 0u, kDF);
        for (uint32_t i = 0; i < 15; ++i) s_nestedRequest.gprs[i] ^= 0x00FF00FF00FF00FFull;
        memset(&res, 0, sizeof(res));
        s_mode = kModeNested;
        s_nestedResumed = 0;
        s_shimMarker = nullptr;
        const uint32_t dispatchBefore = s_dispatchCount;
        const uint32_t reportsBefore = s_nestedReports;
        gxos_test_deliver(&req, &res);
        s_mode = kModeReturn;
        ExceptionFrame outerNow;
        memcpy(&outerNow, s_seenAddress, sizeof(outerNow));

        CHECK(res.path == 3u, "nested %u->%u fail-stopped (path=%llu)", outer, nested, (unsigned long long)res.path);
        CHECK(s_nestedResumed == 0, "nested %u->%u never resumed", outer, nested);
        CHECK(s_dispatchCount == dispatchBefore + 1u, "nested %u->%u not dispatched again", outer, nested);
        CHECK(s_nestedReports == reportsBefore + 1u, "nested %u->%u reported once", outer, nested);
        CHECK(s_nestedActive == s_seenAddress, "nested %u->%u report names the active frame", outer, nested);
        CHECK(memcmp(&outerNow, &s_seen, sizeof(outerNow)) == 0, "nested %u->%u active frame unchanged", outer, nested);
        CHECK(s_shimMarker && *s_shimMarker == kShimMarker, "nested %u->%u dispatcher frame unchanged", outer, nested);
        CHECK(is::rsp_on_stack(s_layout[is::kExceptionStack], reinterpret_cast<uint64_t>(s_nestedFrame)),
              "nested %u->%u nested frame on exception stack", outer, nested);
        CHECK(reinterpret_cast<uint64_t>(s_nestedFrame) < reinterpret_cast<uint64_t>(s_shimMarker),
              "nested %u->%u nested frame below the dispatcher frame", outer, nested);
        CHECK(s_nestedCopy.vector == nested, "nested %u->%u nested vector", outer, nested);
        CHECK(s_nestedCopy.errorCode == (architectural_error_code(nested) ? 0x13u : 0u), "nested error code");
        for (uint32_t i = 0; i < 15; ++i) CHECK((&s_nestedCopy.rax)[i] == s_nestedRequest.gprs[i], "nested gpr %u", i);
        CHECK(is::rsp_on_stack(s_layout[is::kNestedFatalStack], s_nestedReportRsp), "nested report on nested-fatal stack");
        CHECK(is::rsp_on_stack(s_layout[is::kNestedFatalStack], res.haltRsp), "fail-stop on nested-fatal stack");
        CHECK(gxos_amd64_fatal_latch == nested + 1u, "latch names the nested vector");
        CHECK(gxos_amd64_exception_depth == 1u, "depth stays claimed");
        CHECK(is::canary_intact(is::kExceptionStack, s_layout[is::kExceptionStack]), "exception canary intact");
    }

    // Depth 0, but the frame is on the exception stack (state lost or an
    // exception raised before the guard): rejected without a dispatch.
    reset_entry_state();
    {
        DeliveryRequest req;
        DeliveryResult res;
        make_request(req, 13, 0, 0);
        req.interruptedRsp = s_layout[is::kExceptionStack].top - 0x100u - 8u;
        memset(&res, 0, sizeof(res));
        const uint32_t dispatchBefore = s_dispatchCount;
        gxos_test_deliver(&req, &res);
        CHECK(res.path == 3u, "frame on exception stack at depth 0 fail-stops");
        CHECK(s_dispatchCount == dispatchBefore, "frame on exception stack not dispatched");
        CHECK(s_nestedActive == nullptr, "no active frame reported");
        CHECK(gxos_amd64_fatal_latch == 14u, "latch names #GP");
    }
    // Depth already 1 from the outside (an exception before the first one
    // cleared): rejected.
    reset_entry_state();
    {
        DeliveryRequest req;
        DeliveryResult res;
        make_request(req, 6, 0, 0);
        memset(&res, 0, sizeof(res));
        gxos_amd64_exception_depth = 1;
        const uint32_t dispatchBefore = s_dispatchCount;
        gxos_test_deliver(&req, &res);
        CHECK(res.path == 3u && s_dispatchCount == dispatchBefore, "claimed depth rejects a second entry");
    }
    // A corrupted exception-stack canary prevents the resume.
    reset_entry_state();
    {
        DeliveryRequest req;
        DeliveryResult res;
        make_request(req, 3, 0, 0);
        memset(&res, 0, sizeof(res));
        s_mode = kModeCorruptCanary;
        gxos_test_deliver(&req, &res);
        s_mode = kModeReturn;
        CHECK(res.path == 3u, "corrupt exception-stack canary fail-stops instead of resuming");
    }
    reset_entry_state();
}

static uint32_t emergency_stack(uint32_t v) {
    return v == 2 ? is::kNmiStack : v == 8 ? is::kDoubleFaultStack : is::kMachineCheckStack;
}

static void group_emergency() {
    const uint32_t vectors[] = {2u, 8u, 18u};
    for (uint32_t v : vectors) {
        for (int df = 0; df < 2; ++df) {
            reset_entry_state();
            const is::StackRange st = s_layout[emergency_stack(v)];
            DeliveryRequest req;
            DeliveryResult res;
            make_request(req, v, 0, df ? kDF : 0u);
            req.istTop = st.top;
            memset(&res, 0, sizeof(res));
            const uint32_t dispatchBefore = s_dispatchCount;
            const uint32_t reportsBefore = s_emergencyReports;
            gxos_test_deliver(&req, &res);
            CHECK(res.path == 4u, "v%u emergency halt (path=%llu)", v, (unsigned long long)res.path);
            CHECK(s_dispatchCount == dispatchBefore, "v%u never reaches the ordinary dispatcher", v);
            CHECK(s_emergencyReports == reportsBefore + 1u, "v%u reported once", v);
            CHECK(reinterpret_cast<uint64_t>(s_emergencyFrame) == st.top - sizeof(ExceptionFrame),
                  "v%u frame at the IST top", v);
            check_saved_frame(s_emergencyCopy, req, v, 0, res.interruptedRsp, df != 0, "emergency");
            CHECK((s_emergencyReportRflags & kDF) == 0, "v%u DF clear in report", v);
            const uint64_t callRsp = s_emergencyReportRsp + 16u;  // above saved RBP and return address
            CHECK((callRsp & 0xFu) == 0, "v%u report call 16-aligned", v);
            CHECK(callRsp + 32u <= reinterpret_cast<uint64_t>(s_emergencyFrame), "v%u shadow space below the frame", v);
            CHECK(is::rsp_on_stack(st, s_emergencyReportRsp), "v%u report on its own IST stack", v);
            CHECK(is::rsp_on_stack(st, res.haltRsp), "v%u halt on its own IST stack", v);
            CHECK(gxos_amd64_fatal_latch == v + 1u, "v%u latch", v);
            CHECK(gxos_amd64_exception_depth == 0u, "v%u ordinary depth untouched", v);
        }
    }

    // NMI while another fatal report runs: counted and returned through IRETQ.
    reset_entry_state();
    {
        gxos_amd64_fatal_latch = 9;  // #DF report running
        DeliveryRequest req;
        DeliveryResult res;
        make_request(req, 2, 0, kDF);
        req.istTop = s_layout[is::kNmiStack].top;
        memset(&res, 0, sizeof(res));
        const uint32_t reportsBefore = s_emergencyReports;
        gxos_test_deliver(&req, &res);
        CHECK(res.path == 1u, "NMI during fatal returns via IRETQ");
        CHECK(s_emergencyReports == reportsBefore, "NMI during fatal not reported");
        CHECK(gxos_amd64_nmi_during_fatal_count == 1u, "NMI during fatal counted");
        CHECK(gxos_amd64_fatal_latch == 9u, "latch unchanged");
        CHECK(res.rspAfter == res.interruptedRsp, "NMI during fatal restores RSP");
        for (uint32_t i = 0; i < 15; ++i) CHECK(res.gprs[i] == req.gprs[i], "NMI during fatal gpr %u", i);
        CHECK((res.rflags & kDF) != 0, "NMI during fatal restores DF");
    }
    // #DF, #MC and ordinary exceptions after the latch: silent halt, no report.
    const uint32_t secondary[] = {8u, 18u, 13u, 3u};
    for (uint32_t v : secondary) {
        reset_entry_state();
        gxos_amd64_fatal_latch = 3;  // NMI report running
        DeliveryRequest req;
        DeliveryResult res;
        make_request(req, v, 0, 0);
        if (emergency_vector(v)) req.istTop = s_layout[emergency_stack(v)].top;
        memset(&res, 0, sizeof(res));
        const uint32_t e = s_emergencyReports, n = s_nestedReports, d = s_dispatchCount;
        gxos_test_deliver(&req, &res);
        CHECK(res.path == 3u, "secondary v%u halts (path=%llu)", v, (unsigned long long)res.path);
        CHECK(s_emergencyReports == e && s_nestedReports == n && s_dispatchCount == d, "secondary v%u not reported", v);
        CHECK(gxos_amd64_secondary_fatal_vector == v && gxos_amd64_secondary_fatal_count == 1u, "secondary v%u recorded", v);
        CHECK(gxos_amd64_fatal_latch == 3u, "secondary v%u keeps the first latch", v);
    }
    reset_entry_state();
}

// ==========================================================================
// .NET Support groups (DOTNET_RECOVERY3-R2).
// ==========================================================================

// Model of the only existing expected-PF hook installer,
// kernel/core/native_virtual_memory_qemu_test.cpp expectedFaultHandler():
// accept iff armed, CR2 equal, W and P bits equal and resumeRip non-null;
// resume = faultRip + instructionLength. The extra modes model hooks that
// misbehave, so the dispatcher's own checks can be exercised.
enum HookMode : uint32_t {
    kHookQemuModel = 0,   // the QEMU probe's logic, verbatim
    kHookAcceptZero,      // returns true with resume 0
    kHookAcceptFixed,     // returns true with a fixed resume
};
struct HookState {
    HookMode mode;
    bool active;
    bool oneShot;         // disarm after the first acceptance
    uint64_t address;
    bool write;
    bool protection;
    uint64_t instructionLength;
    uint64_t expectedRip; // 0: not checked (as in the QEMU probe)
    uint64_t fixedResume;
    // observations
    uint32_t calls;
    uint64_t seenCr2;
    uint64_t seenError;
    uint64_t seenRip;
    bool passed;
};
static HookState s_hook;

static bool test_expected_pf_hook(uint64_t faultAddress, uint64_t errorCode, uint64_t faultRip,
                                  uint64_t* resumeRip) {
    ++s_hook.calls;
    s_hook.seenCr2 = faultAddress;
    s_hook.seenError = errorCode;
    s_hook.seenRip = faultRip;
    if (s_hook.mode == kHookAcceptZero) { if (resumeRip) *resumeRip = 0; return true; }
    if (s_hook.mode == kHookAcceptFixed) { if (resumeRip) *resumeRip = s_hook.fixedResume; return true; }
    const bool isWrite = (errorCode & 0x2) != 0;
    const bool isProtection = (errorCode & 0x1) != 0;
    if (!s_hook.active || faultAddress != s_hook.address || isWrite != s_hook.write ||
        isProtection != s_hook.protection || resumeRip == nullptr ||
        (s_hook.expectedRip != 0 && faultRip != s_hook.expectedRip)) {
        return false;
    }
    s_hook.passed = true;
    if (s_hook.oneShot) s_hook.active = false;
    *resumeRip = faultRip + s_hook.instructionLength;
    return true;
}

static uint64_t s_cr2 = 0;  // the "hardware" CR2 for the next delivery
static uint32_t s_legacyCalls = 0;
static uint32_t s_legacyFatal = 0;
static uint64_t s_legacySeenRip = 0;
static uint64_t s_legacySeenError = 0;

// Mirror of kernel/arch/amd64/syscall.cpp exception_dispatch() case 14 (the
// script checks that the kernel source still has this shape). The legacy
// handle_page_fault() prints and halts; here the fatal is recorded and 0 is
// returned, which sends the legacy stub to its own cli; hlt.
extern "C" uint64_t exception_dispatch(uint64_t vector, uint64_t error_code, uint64_t rip,
                                       uint64_t rflags) {
    (void)rflags;
    ++s_legacyCalls;
    s_legacySeenRip = rip;
    s_legacySeenError = error_code;
    if (vector == 14) {
        const uint64_t fault_addr = s_cr2;
        uint64_t resume_rip = 0;
        if (s_env.hook && s_env.hook(fault_addr, error_code, rip, &resume_rip)) {
            return resume_rip;
        }
    }
    ++s_legacyFatal;
    return 0;
}

static void arm_hook(uint64_t cr2, bool write, bool protection) {
    memset(&s_hook, 0, sizeof(s_hook));
    s_hook.mode = kHookQemuModel;
    s_hook.active = true;
    s_hook.address = cr2;
    s_hook.write = write;
    s_hook.protection = protection;
    s_hook.instructionLength = 2;  // gxos_test_fault_site is "mov al,[rcx]"
}

static void set_policy_env() {
    s_env.cr2 = s_cr2;
    s_env.irqDepth = 0;
    s_env.kernelTextBase = reinterpret_cast<uint64_t>(gxos_test_text_begin);
    s_env.kernelTextEnd = reinterpret_cast<uint64_t>(gxos_test_text_end);
    s_env.hook = &test_expected_pf_hook;
    s_frameCs = pol::kExceptionKernelCs;
    s_frameSs = pol::kExceptionKernelSs;
    s_policySelectorsUntouched = true;
}

static uint64_t fault_site() { return reinterpret_cast<uint64_t>(gxos_test_fault_site); }
static uint64_t continuation() { return fault_site() + 2u; }

// Deliver vector 14 through the production stub and the real policy.
static void deliver_new_pf(uint64_t error, uint64_t rip, DeliveryRequest& req, DeliveryResult& res) {
    reset_entry_state();
    s_mode = kModePolicy;
    set_policy_env();
    make_request(req, 14, error, 0);
    req.ripOverride = rip;
    memset(&res, 0, sizeof(res));
    gxos_test_deliver(&req, &res);
    s_mode = kModeReturn;
}

// Deliver vector 14 through the legacy production page_fault_stub.
static void deliver_old_pf(uint64_t error, uint64_t rip, DeliveryRequest& req, DeliveryResult& res) {
    reset_entry_state();
    set_policy_env();
    memset(&req, 0, sizeof(req));
    make_request(req, 14, error, 0);
    req.stub = reinterpret_cast<uint64_t>(page_fault_stub);
    req.ripOverride = rip;
    memset(&res, 0, sizeof(res));
    s_legacyCalls = 0;
    s_legacyFatal = 0;
    gxos_test_deliver(&req, &res);
}

static void check_resumed(const DeliveryRequest& req, const DeliveryResult& res, const char* what) {
    CHECK(res.path == 1u, "%s resumed via IRETQ (path=%llu)", what, (unsigned long long)res.path);
    CHECK(res.rspAfter == res.interruptedRsp, "%s interrupted RSP restored", what);
    for (uint32_t i = 0; i < 15; ++i) {
        CHECK(res.gprs[i] == req.gprs[i], "%s gpr %u restored", what, i);
    }
}

static void group_dispatch_policy() {
    // Decision table on synthetic frames, independent of the asm.
    const uint64_t textBase = 0x0000000000200000ull, textEnd = 0x0000000000400000ull;
    for (uint32_t v = 0; v < 32; ++v) {
        ExceptionFrame f = valid_kernel_frame(v, (architectural_error_code(v) && v != 8 && v != 17) ? 2u : 0u);
        f.rip = 0x300000;
        pol::DispatchEnvironment env = { 0x5000, 0, textBase, textEnd, &test_expected_pf_hook };
        arm_hook(0x5000, true, false);
        const uint64_t ripBefore = f.rip;
        const pol::DispatchDecision d = pol::decide_exception(&f, env);
        if (v == 14) {
            CHECK(d.disposition == pol::kExceptionDispositionResume &&
                  d.outcome == pol::DispatchOutcome::ExpectedPageFaultResumed, "policy v14 accepted");
            CHECK(f.rip == ripBefore + 2u, "policy v14 replaces RIP with the hook's resume");
        } else {
            CHECK(d.disposition == pol::kExceptionDispositionFailStop &&
                  d.outcome == pol::DispatchOutcome::UnhandledVector, "policy v%u fail-stops", v);
            CHECK(f.rip == ripBefore && s_hook.calls == 0, "policy v%u leaves RIP and hook alone", v);
        }
        CHECK(d.disposition != pol::kExceptionDispositionRecover, "policy v%u never recovers", v);
    }
    // Malformed frames never reach the hook.
    const struct { uint64_t vector, error, cs, ss, rflags, rip, rsp; ExceptionFrameStatus want; } bad[] = {
        { 32, 0, 0x08, 0x10, 0x46, 0x300000, 0x8000, ExceptionFrameStatus::VectorOutOfRange },
        { 14, 0x100000002ull, 0x08, 0x10, 0x46, 0x300000, 0x8000, ExceptionFrameStatus::ErrorCodeHighBits },
        { 14, 2, 0x33, 0x2B, 0x246, 0x300000, 0x8000, ExceptionFrameStatus::UnknownCodeSelector },
        { 14, 2, 0x08, 0x1B, 0x46, 0x300000, 0x8000, ExceptionFrameStatus::StackSelectorMismatch },
        { 14, 2, 0x08, 0x10, 0x44, 0x300000, 0x8000, ExceptionFrameStatus::RflagsReservedBits },
        { 14, 2, 0x08, 0x10, 0x46, 0x0000800000000000ull, 0x8000, ExceptionFrameStatus::NonCanonicalRip },
        { 14, 2, 0x08, 0x10, 0x46, 0x300000, 0x00F0000000000000ull, ExceptionFrameStatus::NonCanonicalRsp },
    };
    for (const auto& b : bad) {
        ExceptionFrame f = valid_kernel_frame(b.vector, b.error);
        f.cs = b.cs; f.ss = b.ss; f.rflags = b.rflags; f.rip = b.rip; f.rsp = b.rsp;
        const ExceptionFrame before = f;
        arm_hook(0x5000, true, false);
        pol::DispatchEnvironment env = { 0x5000, 0, textBase, textEnd, &test_expected_pf_hook };
        const pol::DispatchDecision d = pol::decide_exception(&f, env);
        CHECK(d.outcome == pol::DispatchOutcome::MalformedFrame && d.frameStatus == b.want,
              "malformed %s rejected", pol::exception_frame_status_name(b.want));
        CHECK(d.disposition == pol::kExceptionDispositionFailStop && s_hook.calls == 0 &&
              memcmp(&f, &before, sizeof(f)) == 0, "malformed %s: no hook, frame untouched",
              pol::exception_frame_status_name(b.want));
    }
    // Every outcome has a name; the dispositions are the asm's values.
    for (uint32_t o = 0; o <= static_cast<uint32_t>(pol::DispatchOutcome::PageFaultResumeIsFaultingRip); ++o) {
        CHECK(strcmp(pol::dispatch_outcome_name(static_cast<pol::DispatchOutcome>(o)), "unknown") != 0,
              "outcome %u named", o);
    }
    CHECK(pol::kExceptionDispositionResume == 0 && pol::kExceptionDispositionRecover == 1 &&
          pol::kExceptionDispositionFailStop == 2, "disposition values");
}

static void group_expected_page_fault() {
    const uint64_t cr2 = 0x0000000012345000ull;
    // ---- Positive: the supported inputs of the QEMU probe hook. Old and new
    // paths must agree on the hook arguments, the resume RIP and the state.
    const struct { uint64_t error; bool write; bool protection; const char* name; } ok[] = {
        { 0x0, false, false, "not-present read" },
        { 0x2, true, false, "not-present write" },
        { 0x3, true, true, "read-only write" },
        { 0x1, false, true, "protection read" },
    };
    for (const auto& c : ok) {
        DeliveryRequest oreq, nreq;
        DeliveryResult ores, nres;
        s_cr2 = cr2;
        arm_hook(cr2, c.write, c.protection);
        deliver_old_pf(c.error, fault_site(), oreq, ores);
        const HookState oldHook = s_hook;
        check_resumed(oreq, ores, "old");
        CHECK(s_legacyCalls == 1 && s_legacyFatal == 0, "old %s: dispatched once, not fatal", c.name);

        arm_hook(cr2, c.write, c.protection);
        const uint32_t dispatchBefore = s_dispatchCount;
        deliver_new_pf(c.error, fault_site(), nreq, nres);
        check_resumed(nreq, nres, "new");
        CHECK(s_dispatchCount == dispatchBefore + 1u, "new %s: dispatched once", c.name);
        CHECK(s_decision.outcome == pol::DispatchOutcome::ExpectedPageFaultResumed, "new %s accepted (%s)",
              c.name, pol::dispatch_outcome_name(s_decision.outcome));
        CHECK(s_hook.calls == 1 && oldHook.calls == 1, "%s: hook called exactly once on each path", c.name);
        CHECK(s_hook.seenCr2 == oldHook.seenCr2 && s_hook.seenCr2 == cr2, "%s: same CR2 on both paths", c.name);
        CHECK(s_hook.seenError == oldHook.seenError && s_hook.seenError == c.error, "%s: same error code", c.name);
        CHECK(s_hook.seenRip == oldHook.seenRip && s_hook.seenRip == fault_site(), "%s: same faulting RIP", c.name);
        CHECK(s_policyRipBefore == fault_site() && s_policyRipAfter == continuation(),
              "%s: frame RIP replaced by the resume RIP", c.name);
        CHECK(s_policySelectorsUntouched, "%s: policy did not write CS/SS", c.name);
        CHECK(memcmp(ores.gprs, nres.gprs, sizeof(ores.gprs)) == 0, "%s: identical GPRs after both paths", c.name);
        CHECK(ores.rflags == nres.rflags, "%s: identical RFLAGS after both paths", c.name);
        CHECK(ores.rspAfter == ores.interruptedRsp && nres.rspAfter == nres.interruptedRsp,
              "%s: both paths restore the interrupted RSP", c.name);
        CHECK(gxos_amd64_exception_depth == 0 && gxos_amd64_fatal_latch == 0, "%s: no claim left", c.name);
        CHECK((s_seenEntryRflags & kDF) == 0 && (s_seenEntryRsp & 0xFu) == 8u, "%s: DF clear, ABI aligned", c.name);
    }

    // ---- Negative cases: both paths must refuse to resume, except where the
    // new path is deliberately stricter (marked "tightened").
    struct Neg {
        const char* name;
        uint64_t error;
        uint64_t rip;
        uint64_t cr2;
        uint32_t hookMode;     // HookMode
        uint64_t fixedResume;
        uint64_t expectedRip;  // strict hook: check the faulting RIP
        bool userOrigin;
        uint32_t irqDepth;
        bool runOld;           // the legacy path is executed too
        pol::DispatchOutcome want;
    };
    const uint64_t dataAddress = reinterpret_cast<uint64_t>(&s_hook);
    const Neg neg[] = {
        { "wrong CR2", 0x2, fault_site(), cr2 + 0x1000, kHookQemuModel, 0, 0, false, 0, true,
          pol::DispatchOutcome::PageFaultHookDeclined },
        { "wrong error (read vs write)", 0x0, fault_site(), cr2, kHookQemuModel, 0, 0, false, 0, true,
          pol::DispatchOutcome::PageFaultHookDeclined },
        { "wrong error (P bit)", 0x3, fault_site(), cr2, kHookQemuModel, 0, 0, false, 0, true,
          pol::DispatchOutcome::PageFaultHookDeclined },
        { "wrong faulting RIP (strict hook)", 0x2, continuation(), cr2, kHookQemuModel, 0, fault_site(), false, 0, true,
          pol::DispatchOutcome::PageFaultHookDeclined },
        { "missing recovery target", 0x2, fault_site(), cr2, kHookAcceptZero, 0, 0, false, 0, true,
          pol::DispatchOutcome::PageFaultResumeMissing },
        // Tightened: the legacy stub IRETQs to any non-zero resume.
        { "noncanonical recovery target (tightened)", 0x2, fault_site(), cr2, kHookAcceptFixed,
          0x0000800000000000ull, 0, false, 0, false, pol::DispatchOutcome::PageFaultResumeNonCanonical },
        { "recovery target outside kernel text (tightened)", 0x2, fault_site(), cr2, kHookAcceptFixed,
          dataAddress, 0, false, 0, false, pol::DispatchOutcome::PageFaultResumeOutsideKernelText },
        { "wrong faulting RIP outside text, QEMU hook (tightened)", 0x2, dataAddress, cr2, kHookQemuModel, 0, 0,
          false, 0, false, pol::DispatchOutcome::PageFaultResumeOutsideKernelText },
        { "recovery target equals faulting RIP (tightened)", 0x2, fault_site(), cr2, kHookAcceptFixed,
          fault_site(), 0, false, 0, false, pol::DispatchOutcome::PageFaultResumeIsFaultingRip },
        { "noncanonical CR2 (tightened)", 0x2, fault_site(), 0x0000800000001000ull, kHookQemuModel, 0, 0, false, 0,
          false, pol::DispatchOutcome::PageFaultCr2NonCanonical },
        { "user-mode error bit (tightened)", 0x6, fault_site(), cr2, kHookQemuModel, 0, 0, false, 0, false,
          pol::DispatchOutcome::PageFaultErrorCodeUnsupported },
        { "reserved-bit error (tightened)", 0xA, fault_site(), cr2, kHookQemuModel, 0, 0, false, 0, false,
          pol::DispatchOutcome::PageFaultErrorCodeUnsupported },
        { "CPL3 origin (tightened)", 0x2, fault_site(), cr2, kHookQemuModel, 0, 0, true, 0, false,
          pol::DispatchOutcome::PageFaultUserOrigin },
        { "fault during PIC dispatch (tightened)", 0x2, fault_site(), cr2, kHookQemuModel, 0, 0, false, 1, false,
          pol::DispatchOutcome::PageFaultDuringIrq },
    };
    for (const Neg& n : neg) {
        const bool hookExpected = n.want == pol::DispatchOutcome::PageFaultHookDeclined ||
                                  n.want == pol::DispatchOutcome::PageFaultResumeMissing ||
                                  n.want == pol::DispatchOutcome::PageFaultResumeNonCanonical ||
                                  n.want == pol::DispatchOutcome::PageFaultResumeOutsideKernelText ||
                                  n.want == pol::DispatchOutcome::PageFaultResumeIsFaultingRip;
        if (n.runOld) {
            DeliveryRequest req;
            DeliveryResult res;
            s_cr2 = n.cr2;
            arm_hook(cr2, true, false);
            s_hook.mode = static_cast<HookMode>(n.hookMode);
            s_hook.fixedResume = n.fixedResume;
            s_hook.expectedRip = n.expectedRip;
            deliver_old_pf(n.error, n.rip, req, res);
            CHECK(res.path == 5u, "old %s: legacy stub halts (path=%llu)", n.name, (unsigned long long)res.path);
            // A declined hook reaches handle_page_fault(); an accepting hook
            // with resume 0 returns 0 and the stub halts on its own.
            const uint32_t wantFatal = n.want == pol::DispatchOutcome::PageFaultResumeMissing ? 0u : 1u;
            CHECK(s_legacyFatal == wantFatal, "old %s: legacy handle_page_fault calls %u", n.name, s_legacyFatal);
        }
        DeliveryRequest req;
        DeliveryResult res;
        s_cr2 = n.cr2;
        reset_entry_state();
        s_mode = kModePolicy;
        set_policy_env();
        arm_hook(cr2, true, false);
        s_hook.mode = static_cast<HookMode>(n.hookMode);
        s_hook.fixedResume = n.fixedResume;
        s_hook.expectedRip = n.expectedRip;
        s_env.irqDepth = n.irqDepth;
        if (n.userOrigin) { s_frameCs = pol::kExceptionUserCs; s_frameSs = pol::kExceptionUserSs; }
        make_request(req, 14, n.error, 0);
        req.ripOverride = n.rip;
        memset(&res, 0, sizeof(res));
        gxos_test_deliver(&req, &res);
        s_mode = kModeReturn;
        CHECK(res.path == 3u, "new %s: fail-stop (path=%llu)", n.name, (unsigned long long)res.path);
        CHECK(s_decision.outcome == n.want, "new %s: outcome %s (want %s)", n.name,
              pol::dispatch_outcome_name(s_decision.outcome), pol::dispatch_outcome_name(n.want));
        CHECK(s_decision.disposition == pol::kExceptionDispositionFailStop, "new %s: fail-stop disposition", n.name);
        CHECK(s_hook.calls == (hookExpected ? 1u : 0u), "new %s: hook calls %u", n.name, s_hook.calls);
        CHECK(s_policyRipAfter == s_policyRipBefore, "new %s: frame RIP not replaced", n.name);
        CHECK(gxos_amd64_exception_depth == 1u, "new %s: dispatch claim kept on fail-stop", n.name);
    }

    // ---- Invalid exception frames through the real stubs: the policy must
    // reject before the hook. (a) the host's real user CS, (b) a #PF stub
    // entered without the hardware error word (frame shifted by one slot).
    {
        DeliveryRequest req;
        DeliveryResult res;
        s_cr2 = cr2;
        reset_entry_state();
        s_mode = kModePolicy;
        set_policy_env();
        arm_hook(cr2, true, false);
        s_frameCs = s_hostCs; s_frameSs = s_hostSs;  // no substitution effect
        make_request(req, 14, 0x2, 0);
        req.ripOverride = fault_site();
        memset(&res, 0, sizeof(res));
        gxos_test_deliver(&req, &res);
        s_mode = kModeReturn;
        CHECK(res.path == 3u && s_decision.outcome == pol::DispatchOutcome::MalformedFrame &&
              s_decision.frameStatus == ExceptionFrameStatus::UnknownCodeSelector && s_hook.calls == 0,
              "invalid frame (unknown CS) rejected before the hook");
    }
    {
        DeliveryRequest req;
        DeliveryResult res;
        s_cr2 = cr2;
        reset_entry_state();
        s_mode = kModePolicy;
        set_policy_env();
        arm_hook(cr2, true, false);
        make_request(req, 14, 0x2, 0);
        req.pushError = 0;  // CPU/stub mismatch: no hardware error word
        req.ripOverride = fault_site();
        memset(&res, 0, sizeof(res));
        gxos_test_deliver(&req, &res);
        s_mode = kModeReturn;
        CHECK(res.path == 3u && s_decision.outcome == pol::DispatchOutcome::MalformedFrame && s_hook.calls == 0,
              "invalid frame (shifted, %s) rejected before the hook",
              pol::exception_frame_status_name(s_decision.frameStatus));
    }

    // ---- Double handling. One delivery consults the hook once and never
    // also takes the fatal path; a second delivery of the same fault is
    // decided afresh (a one-shot hook declines it, so it fail-stops).
    {
        DeliveryRequest req;
        DeliveryResult res;
        s_cr2 = cr2;
        arm_hook(cr2, true, false);
        s_hook.oneShot = true;
        HookState keep = s_hook;
        deliver_new_pf(0x2, fault_site(), req, res);
        keep.calls = s_hook.calls; keep.active = s_hook.active; keep.passed = s_hook.passed;
        CHECK(res.path == 1u && keep.calls == 1u && keep.passed && !keep.active, "first delivery accepted once");
        const uint32_t calls = s_hook.calls;
        s_hook = keep;
        reset_entry_state();
        s_mode = kModePolicy;
        set_policy_env();
        make_request(req, 14, 0x2, 0);
        req.ripOverride = fault_site();
        memset(&res, 0, sizeof(res));
        gxos_test_deliver(&req, &res);
        s_mode = kModeReturn;
        CHECK(res.path == 3u && s_decision.outcome == pol::DispatchOutcome::PageFaultHookDeclined &&
              s_hook.calls == calls + 1u, "second delivery of the same fault is not resumed again");
    }
    {
        // No hook installed at all (production boots).
        DeliveryRequest req;
        DeliveryResult res;
        s_cr2 = cr2;
        reset_entry_state();
        s_mode = kModePolicy;
        set_policy_env();
        s_env.hook = nullptr;
        make_request(req, 14, 0x2, 0);
        req.ripOverride = fault_site();
        memset(&res, 0, sizeof(res));
        gxos_test_deliver(&req, &res);
        s_mode = kModeReturn;
        CHECK(res.path == 3u && s_decision.outcome == pol::DispatchOutcome::PageFaultNoHook,
              "no hook installed: fail-stop");
    }
    s_cr2 = 0;
    reset_entry_state();
}

// FS/GS: NativeAOT keeps its TLS in the kernel GS base. The entry must not
// load FS/GS selectors or touch their bases. At CPL3 the harness cannot
// read the base MSRs, so it checks the selectors and the GS-based TEB self
// pointer before delivery and at the IRETQ continuation.
static void group_segment_state() {
    uint16_t fsBefore = 0, gsBefore = 0;
    asm volatile("mov %%fs, %0" : "=r"(fsBefore));
    asm volatile("mov %%gs, %0" : "=r"(gsBefore));
    uint64_t gsSelfBefore = 0;
    asm volatile("mov %%gs:0x30, %0" : "=r"(gsSelfBefore));
    const uint32_t vectors[] = {3u, 13u, 14u};
    for (uint32_t v : vectors) {
        DeliveryRequest req;
        DeliveryResult res;
        make_request(req, v, architectural_error_code(v) ? 0x2u : 0u, kDF);
        memset(&res, 0, sizeof(res));
        reset_entry_state();
        gxos_test_deliver(&req, &res);
        CHECK(res.path == 1u, "segment v%u resumed", v);
        CHECK(res.fsSel == fsBefore && res.gsSel == gsBefore, "segment v%u FS/GS selectors unchanged", v);
        CHECK(res.gsSelf == gsSelfBefore && gsSelfBefore != 0, "segment v%u GS base (TEB self) unchanged", v);
    }
    // Same through the accepted expected-PF path.
    DeliveryRequest req;
    DeliveryResult res;
    s_cr2 = 0x7000;
    arm_hook(0x7000, false, false);
    deliver_new_pf(0x0, fault_site(), req, res);
    CHECK(res.path == 1u && res.fsSel == fsBefore && res.gsSel == gsBefore && res.gsSelf == gsSelfBefore,
          "expected-PF resume keeps FS/GS");
    s_cr2 = 0;
    reset_entry_state();
}

int main() {
    if (!AddVectoredExceptionHandler(1, fail_stop_handler)) {
        printf("FAIL: cannot install vectored handler\n");
        return 2;
    }
    {
        uint16_t cs = 0, ss = 0;
        asm volatile("mov %%cs, %0" : "=r"(cs));
        asm volatile("mov %%ss, %0" : "=r"(ss));
        s_hostCs = cs;
        s_hostSs = ss;
    }
    is::linked_layout(s_layout);
    reset_entry_state();
    group_classification();
    group_frame_validation();
    group_layout();
    group_resume_all_vectors();
    group_recovery();
    group_exception_during_irq();
    group_nested_rejected();
    group_emergency();
    group_dispatch_policy();
    group_expected_page_fault();
    group_segment_state();
    printf("checks=%d failures=%d\n", s_checks, s_failures);
    return s_failures == 0 ? 0 : 1;
}
