#pragma once

//
// AMD64 normalized exception frame and classification (DOTNET_RECOVERY3-R2).
//
// Provenance:
//   CPU Improvements CPU7C2 95065ba2397d6725a6eeba8c13a65aadf22fc8d2,
//   kernel/core/include/kernel/native_elf_fault.h (NativeExceptionFrame,
//   kExceptionHardwareErrorCodeMask, classify_exception_frame and the
//   dispositions). Only the generic AMD64 part is reproduced here; the
//   Native ELF recovery policy is not.
//
//   Main Integration S22R29 (ce4d4a98, current main 1135bbb7) publishes a
//   neutral header of its own, kernel/core/include/kernel/amd64_exception_contract.h
//   (kernel::amd64_exception::NormalizedFrame). Its layout is the same 176
//   bytes and its error-code table is the CPU7C1-corrected one, but it has
//   no CPU7C2 classifier, and it names the last two words userRsp/userSs.
//   In 64-bit mode the CPU always pushes SS:RSP, so CPU7C2's rsp/ss names
//   are used here. The two headers use different namespaces on purpose, so
//   they cannot collide. The hosted test checks layout and table equivalence
//   against both upstream headers when they are available.
//
// Upstream proposal: CPU Improvements publishes this contract (frame,
// error-code table, classifier, dispositions) as one shared neutral header,
// for example kernel/arch/amd64/include/arch/exception_frame.h. Then
// native_elf_fault.h, Main's amd64_exception_contract.h and this file all
// become thin includes of it. .NET must not grow a different layout.
//
// Freestanding: the kernel and the hosted tests include it unchanged.
//

#include <stddef.h>
#include <stdint.h>

#include "amd64_protected_task_contract.h"

namespace kernel {
namespace amd64_exception_entry {

// Layout produced by kernel/arch/amd64/exception_entry.asm:
//   [  0] rax rcx rdx rbx rbp rsi rdi r8 r9 r10 r11 r12 r13 r14 r15
//   [120] vector
//   [128] error code (hardware, or a synthetic zero)
//   [136] rip cs rflags rsp ss   (pushed by the CPU, always including SS:RSP)
struct ExceptionFrame {
    uint64_t rax;
    uint64_t rcx;
    uint64_t rdx;
    uint64_t rbx;
    uint64_t rbp;
    uint64_t rsi;
    uint64_t rdi;
    uint64_t r8;
    uint64_t r9;
    uint64_t r10;
    uint64_t r11;
    uint64_t r12;
    uint64_t r13;
    uint64_t r14;
    uint64_t r15;
    uint64_t vector;
    uint64_t errorCode;
    uint64_t rip;
    uint64_t cs;
    uint64_t rflags;
    uint64_t rsp;
    uint64_t ss;
};

static_assert(offsetof(ExceptionFrame, rax) == 0u, "first saved GPR");
static_assert(offsetof(ExceptionFrame, r15) == 112u, "fifteen saved GPRs");
static_assert(offsetof(ExceptionFrame, vector) == 120u, "exception_entry.asm vector slot");
static_assert(offsetof(ExceptionFrame, errorCode) == 128u, "exception_entry.asm error slot");
static_assert(offsetof(ExceptionFrame, rip) == 136u, "CPU frame starts after the error slot");
static_assert(offsetof(ExceptionFrame, cs) == 144u, "CPU frame CS");
static_assert(offsetof(ExceptionFrame, rflags) == 152u, "CPU frame RFLAGS");
static_assert(offsetof(ExceptionFrame, rsp) == 160u, "CPU frame RSP");
static_assert(offsetof(ExceptionFrame, ss) == 168u, "CPU frame is RIP CS RFLAGS RSP SS");
static_assert(sizeof(ExceptionFrame) == 176u, "normalized exception frame size");

// Dispatcher return values consumed by exception_entry.asm. Any value other
// than Resume or Recover fail-stops; FailStop is the explicit spelling.
constexpr uint64_t kExceptionDispositionResume = 0;   // IRETQ to the (possibly edited) frame
constexpr uint64_t kExceptionDispositionRecover = 1;  // jump to a recorded kernel continuation
constexpr uint64_t kExceptionDispositionFailStop = 2; // cli; hlt forever

constexpr uint64_t kExceptionVectorCount = 32;

// Vectors for which the CPU pushes an error code in IA-32e mode (Intel SDM
// Vol. 3A Table 6-1, AMD APM Vol. 2 Table 8-1): #DF, #TS, #NP, #SS, #GP, #PF,
// #AC, #CP, and AMD #VC and #SX. #MF (16), #MC (18), #XM (19), #VE (20),
// #HV (28) and the reserved vectors push none.
constexpr uint32_t kExceptionHardwareErrorCodeMask =
    (1u << 8) | (1u << 10) | (1u << 11) | (1u << 12) | (1u << 13) |
    (1u << 14) | (1u << 17) | (1u << 21) | (1u << 29) | (1u << 30);

constexpr bool exception_vector_has_hardware_error_code(uint64_t vector) {
    return vector < kExceptionVectorCount &&
           ((kExceptionHardwareErrorCodeMask >> vector) & 1u) != 0;
}

// Selectors the shared GDT can place in an exception frame. A CPL0
// interrupted context may run with a null SS (architecturally valid in
// 64-bit mode, and observed under QEMU TCG with IST1 active).
constexpr uint64_t kExceptionKernelCs = amd64_protected_task::kKernelCodeSelector;
constexpr uint64_t kExceptionKernelSs = amd64_protected_task::kKernelDataSelector;
constexpr uint64_t kExceptionUserCs = amd64_protected_task::kUserCodeSelector;
constexpr uint64_t kExceptionUserSs = amd64_protected_task::kUserDataSelector;
static_assert(kExceptionKernelCs == 0x08 && kExceptionKernelSs == 0x10 &&
                  kExceptionUserCs == 0x23 && kExceptionUserSs == 0x1B,
              "exception selectors must equal CPU7C2's literal values");

enum class ExceptionFrameStatus : uint32_t {
    Valid = 0,
    VectorOutOfRange,
    SyntheticErrorCodeNonzero,
    ErrorCodeHighBits,
    ErrorCodeMustBeZero,
    UnknownCodeSelector,
    StackSelectorMismatch,
    RflagsReservedBits,
    NonCanonicalRip,
    NonCanonicalRsp,
};

constexpr bool exception_address_canonical(uint64_t value) {
    return (value >> 47) == 0 || (value >> 47) == 0x1FFFFull;
}

// Checks only what the CPU and the entry stubs guarantee for a genuine
// delivery through this IDT. A failure means the frame was not produced by
// that contract (for example a vector/stub mismatch that shifted the frame),
// and the dispatcher must fail-stop instead of resuming.
constexpr ExceptionFrameStatus classify_exception_frame(const ExceptionFrame& frame) {
    if (frame.vector >= kExceptionVectorCount) return ExceptionFrameStatus::VectorOutOfRange;
    if (exception_vector_has_hardware_error_code(frame.vector)) {
        if ((frame.errorCode >> 32) != 0) return ExceptionFrameStatus::ErrorCodeHighBits;
        if ((frame.vector == 8 || frame.vector == 17) && frame.errorCode != 0) {
            return ExceptionFrameStatus::ErrorCodeMustBeZero;
        }
    } else if (frame.errorCode != 0) {
        return ExceptionFrameStatus::SyntheticErrorCodeNonzero;
    }
    if (frame.cs == kExceptionKernelCs) {
        if (frame.ss != kExceptionKernelSs && frame.ss != 0) {
            return ExceptionFrameStatus::StackSelectorMismatch;
        }
    } else if (frame.cs == kExceptionUserCs) {
        if (frame.ss != kExceptionUserSs) return ExceptionFrameStatus::StackSelectorMismatch;
    } else {
        return ExceptionFrameStatus::UnknownCodeSelector;
    }
    // Bit 1 is always one; VM (17) is impossible in 64-bit mode; bits 22-63
    // are reserved zero.
    if ((frame.rflags & 0x2u) == 0 || (frame.rflags & (1ull << 17)) != 0 ||
        (frame.rflags >> 22) != 0) {
        return ExceptionFrameStatus::RflagsReservedBits;
    }
    if (!exception_address_canonical(frame.rip)) return ExceptionFrameStatus::NonCanonicalRip;
    if (!exception_address_canonical(frame.rsp)) return ExceptionFrameStatus::NonCanonicalRsp;
    return ExceptionFrameStatus::Valid;
}

constexpr const char* exception_frame_status_name(ExceptionFrameStatus status) {
    return status == ExceptionFrameStatus::Valid ? "valid"
        : status == ExceptionFrameStatus::VectorOutOfRange ? "vector-out-of-range"
        : status == ExceptionFrameStatus::SyntheticErrorCodeNonzero ? "synthetic-error-nonzero"
        : status == ExceptionFrameStatus::ErrorCodeHighBits ? "error-high-bits"
        : status == ExceptionFrameStatus::ErrorCodeMustBeZero ? "error-must-be-zero"
        : status == ExceptionFrameStatus::UnknownCodeSelector ? "unknown-cs"
        : status == ExceptionFrameStatus::StackSelectorMismatch ? "ss-mismatch"
        : status == ExceptionFrameStatus::RflagsReservedBits ? "rflags-reserved"
        : status == ExceptionFrameStatus::NonCanonicalRip ? "rip-noncanonical"
        : status == ExceptionFrameStatus::NonCanonicalRsp ? "rsp-noncanonical"
        : "unknown";
}

} // namespace amd64_exception_entry
} // namespace kernel

// The C++ dispatcher reached from exception_entry.asm (Microsoft x64 ABI,
// frame in RCX). It may edit frame->rip only on an authorized resume.
extern "C" uint64_t gxos_amd64_exception_dispatch(
    kernel::amd64_exception_entry::ExceptionFrame* frame);
