#pragma once

//
// AMD64 exception dispatch policy for the opt-in CPU7C2 exception-entry port
// (DOTNET_RECOVERY3-R2, kernel/Makefile EXCEPTION_ENTRY_PORT=1).
//
// This is the whole decision the C++ dispatcher makes for an ordinary
// exception (vectors 0-31 except NMI, #DF and #MC, which never reach it).
// It is a pure function of the frame and an injected environment, so the
// kernel dispatcher (arch/amd64/exception_dispatch.cpp) and the hosted
// harness (tests/amd64_exception_entry_test.cpp) run the same code.
//
// Policy:
//   * A malformed frame (classify_exception_frame != Valid) fail-stops.
//   * Every vector except #PF fail-stops. R2 authorizes no other recovery.
//   * #PF resumes only if every pre-check passes, the existing expected-PF
//     hook (kernel::interrupts::dispatch_expected_page_fault) accepts it,
//     and the RIP the hook proposes passes the post-checks. Only then is
//     frame->rip replaced. Nothing else in the frame is ever written.
//   * Recovery (disposition 1) is never returned: .NET has no recorded
//     kernel continuation in R2.
//
// The historical contract being preserved (page_fault_stub ->
// exception_dispatch(14, ...) -> dispatch_expected_page_fault):
//   hook(CR2, hardware error code, faulting RIP, &resume) is called once per
//   #PF. true + resume != 0 -> IRETQ to resume with every other register and
//   the stack unchanged. false, or resume == 0 -> fatal (cli; hlt). The only
//   installer is the opt-in NativeAOT virtual-memory QEMU probe
//   (GXOS_NATIVE_VIRTUAL_MEMORY_QEMU_TEST); production boots install none.
//
// Tightening relative to that contract (each is fail-closed, and none
// rejects an input the only existing hook can accept):
//   * the frame must classify as valid, come from CPL0 (CS 0x08), and must
//     not have been taken during PIC dispatch;
//   * the error code may contain only P, W and I/D; U, RSVD, PK, SS, SGX and
//     high bits are rejected before the hook runs;
//   * CR2 must be canonical (a #PF never reports a non-canonical address);
//   * the resume RIP must be canonical, inside the kernel executable image,
//     and different from the faulting RIP (which would re-fault forever).
//

#include <stdint.h>

#include "amd64_exception_frame.h"

namespace kernel {
namespace amd64_exception_entry {

constexpr uint64_t kPageFaultVector = 14u;

// #PF error-code bits (Intel SDM Vol. 3A 4.7).
constexpr uint64_t kPfPresent = 1u << 0;
constexpr uint64_t kPfWrite = 1u << 1;
constexpr uint64_t kPfUser = 1u << 2;
constexpr uint64_t kPfReservedBit = 1u << 3;
constexpr uint64_t kPfInstructionFetch = 1u << 4;
// Bits an expected kernel #PF may carry. Everything else is either a CPL3
// access, page-table corruption, or a feature this kernel does not enable.
constexpr uint64_t kPfExpectedErrorMask = kPfPresent | kPfWrite | kPfInstructionFetch;

enum class DispatchOutcome : uint32_t {
    ExpectedPageFaultResumed = 0,
    MalformedFrame,
    UnhandledVector,
    PageFaultUserOrigin,
    PageFaultDuringIrq,
    PageFaultErrorCodeUnsupported,
    PageFaultCr2NonCanonical,
    PageFaultNoHook,
    PageFaultHookDeclined,
    PageFaultResumeMissing,
    PageFaultResumeNonCanonical,
    PageFaultResumeOutsideKernelText,
    PageFaultResumeIsFaultingRip,
};

constexpr const char* dispatch_outcome_name(DispatchOutcome o) {
    return o == DispatchOutcome::ExpectedPageFaultResumed ? "expected-pf-resumed"
        : o == DispatchOutcome::MalformedFrame ? "malformed-frame"
        : o == DispatchOutcome::UnhandledVector ? "unhandled-vector"
        : o == DispatchOutcome::PageFaultUserOrigin ? "pf-user-origin"
        : o == DispatchOutcome::PageFaultDuringIrq ? "pf-during-irq"
        : o == DispatchOutcome::PageFaultErrorCodeUnsupported ? "pf-error-unsupported"
        : o == DispatchOutcome::PageFaultCr2NonCanonical ? "pf-cr2-noncanonical"
        : o == DispatchOutcome::PageFaultNoHook ? "pf-no-hook"
        : o == DispatchOutcome::PageFaultHookDeclined ? "pf-hook-declined"
        : o == DispatchOutcome::PageFaultResumeMissing ? "pf-resume-missing"
        : o == DispatchOutcome::PageFaultResumeNonCanonical ? "pf-resume-noncanonical"
        : o == DispatchOutcome::PageFaultResumeOutsideKernelText ? "pf-resume-outside-text"
        : o == DispatchOutcome::PageFaultResumeIsFaultingRip ? "pf-resume-is-fault-rip"
        : "unknown";
}

// Same signature as kernel::interrupts::expected_page_fault_handler_t and
// kernel::interrupts::dispatch_expected_page_fault.
using ExpectedPageFaultHook = bool (*)(uint64_t faultAddress, uint64_t errorCode,
                                       uint64_t faultRip, uint64_t* resumeRip);

struct DispatchEnvironment {
    uint64_t cr2;                 // read by the caller at dispatcher entry
    uint32_t irqDepth;            // gxos_amd64_irq_depth
    uint64_t kernelTextBase;      // first byte of the kernel executable image
    uint64_t kernelTextEnd;       // one past its last byte
    ExpectedPageFaultHook hook;   // dispatch_expected_page_fault, or nullptr
};

struct DispatchDecision {
    uint64_t disposition;         // kExceptionDisposition*
    DispatchOutcome outcome;
    ExceptionFrameStatus frameStatus;
    uint64_t proposedResume;      // what the hook proposed (0 if not called)
    uint32_t hookCalls;           // 0 or 1
};

inline DispatchDecision fail(DispatchOutcome o, ExceptionFrameStatus s, uint64_t proposed,
                             uint32_t calls) {
    DispatchDecision d = { kExceptionDispositionFailStop, o, s, proposed, calls };
    return d;
}

// Decide, and on an authorized resume edit frame->rip. Never writes any
// other part of the frame and never returns kExceptionDispositionRecover.
inline DispatchDecision decide_exception(ExceptionFrame* frame, const DispatchEnvironment& env) {
    const ExceptionFrameStatus status = classify_exception_frame(*frame);
    if (status != ExceptionFrameStatus::Valid) {
        return fail(DispatchOutcome::MalformedFrame, status, 0, 0);
    }
    if (frame->vector != kPageFaultVector) {
        return fail(DispatchOutcome::UnhandledVector, status, 0, 0);
    }
    if (frame->cs != kExceptionKernelCs) {
        return fail(DispatchOutcome::PageFaultUserOrigin, status, 0, 0);
    }
    if (env.irqDepth != 0) {
        return fail(DispatchOutcome::PageFaultDuringIrq, status, 0, 0);
    }
    if ((frame->errorCode & ~kPfExpectedErrorMask) != 0) {
        return fail(DispatchOutcome::PageFaultErrorCodeUnsupported, status, 0, 0);
    }
    if (!exception_address_canonical(env.cr2)) {
        return fail(DispatchOutcome::PageFaultCr2NonCanonical, status, 0, 0);
    }
    if (env.hook == nullptr) {
        return fail(DispatchOutcome::PageFaultNoHook, status, 0, 0);
    }
    uint64_t resume = 0;
    const bool accepted = env.hook(env.cr2, frame->errorCode, frame->rip, &resume);
    if (!accepted) return fail(DispatchOutcome::PageFaultHookDeclined, status, resume, 1);
    if (resume == 0) return fail(DispatchOutcome::PageFaultResumeMissing, status, resume, 1);
    if (!exception_address_canonical(resume)) {
        return fail(DispatchOutcome::PageFaultResumeNonCanonical, status, resume, 1);
    }
    if (env.kernelTextEnd <= env.kernelTextBase || resume < env.kernelTextBase ||
        resume >= env.kernelTextEnd) {
        return fail(DispatchOutcome::PageFaultResumeOutsideKernelText, status, resume, 1);
    }
    if (resume == frame->rip) {
        return fail(DispatchOutcome::PageFaultResumeIsFaultingRip, status, resume, 1);
    }
    frame->rip = resume;
    DispatchDecision d = { kExceptionDispositionResume, DispatchOutcome::ExpectedPageFaultResumed,
                           status, resume, 1 };
    return d;
}

} // namespace amd64_exception_entry
} // namespace kernel
