#pragma once

//
// AMD64 privilege foundation: GDT/TSS encoding and fail-closed validation.
//
// Provenance (DOTNET_RECOVERY3-R1):
//   Layout and descriptor values are adapted from Main Integration S22R28
//   (14be308b7282a2131b0f124eeccd662a5378014d, kernel/core/interrupts.cpp
//   gdt_init/set_tss_descriptor/segment_descriptor_matches/
//   tss_descriptor_matches) as carried unchanged by CPU Improvements
//   38693e65b85d97b3cb17d38b86afbc77b86c21d3.
//   The selector, access-byte and TSS layout constants themselves come from
//   the shared amd64_protected_task_contract.h, which is byte-identical to
//   both of those revisions (blob f10ea950).
//
// Ownership:
//   CPU Improvements owns the shared GDT/TSS/IST layout. This header only
//   expresses that layout as pure, host-testable functions so the .NET kernel
//   and its hosted regression check exactly the same rules. It must not grow
//   a second, different layout. When CPU Improvements publishes a shared
//   foundation header, .NET should consume it and delete this file.
//
// Scope:
//   BSP only. One TSS, owned by the kernel image. Per-CPU TSS/RSP0/IST is a
//   future CPU Improvements extension; every entry point here takes the
//   logical CPU index so that extension has a single place to change.
//

#include <stdint.h>

#include "amd64_protected_task_contract.h"

namespace kernel {
namespace amd64_privilege {

namespace contract = ::kernel::amd64_protected_task;

// ---------------------------------------------------------------------------
// GDT layout (shared with Main S22R28 and CPU Improvements)
// ---------------------------------------------------------------------------

static const uint32_t kGdtNullIndex = 0u;
static const uint32_t kGdtKernelCodeIndex = 1u;   // selector 0x08
static const uint32_t kGdtKernelDataIndex = 2u;   // selector 0x10
static const uint32_t kGdtUserDataIndex = 3u;     // selector 0x18 | RPL3 = 0x1B
static const uint32_t kGdtUserCodeIndex = 4u;     // selector 0x20 | RPL3 = 0x23
static const uint32_t kGdtTssLowIndex = 5u;       // selector 0x28
static const uint32_t kGdtTssHighIndex = 6u;
static const uint32_t kGdtEntryCount = 7u;
static const uint16_t kGdtLimit = static_cast<uint16_t>(kGdtEntryCount * 8u - 1u);

// S22R28 encodes the flat user data descriptor with G=1, D/B=1 (0xC0).
static const uint8_t kUserDataFlags = 0xC0u;

static const uint8_t kTssAvailableAccess = 0x89u; // P=1, DPL=0, type 9
static const uint8_t kTssBusyAccess = 0x8Bu;      // P=1, DPL=0, type 11

static const uint32_t kTssBytes = 104u;
static const uint32_t kTssLimit = kTssBytes - 1u;
// An I/O map base at or beyond the TSS limit means "no bitmap": every IN/OUT
// at CPL > IOPL faults. IOPL is 0 for user frames (contract kUserRflags).
static const uint16_t kIomapBaseClosed = static_cast<uint16_t>(kTssBytes);

// ---------------------------------------------------------------------------
// IST numbering (shared ABI)
// ---------------------------------------------------------------------------
//   IST1: the kernel-owned 16 KiB exception stack (gxos_exception_stack).
//   IST2: reserved for NMI emergency entry (CPU7B2 probe IDT).
//   IST3: reserved for #DF emergency entry (CPU7B2 probe IDT).
//   IST4-7: unassigned.
// .NET R1 configures IST1 in the TSS exactly as Main/CPU Improvements do but
// routes no gate through it yet (all gates stay IST0). IST2/IST3 stay zero
// until CPU7C2 publishes dedicated NMI/#DF stacks.
static const uint8_t kIstNone = 0u;
static const uint8_t kIstExceptionStack = 1u;
static const uint8_t kIstReservedNmi = 2u;
static const uint8_t kIstReservedDoubleFault = 3u;
static const uint64_t kExceptionStackBytes = 16u * 1024u;

// Kernel-owned privilege transition stack (TSS.RSP0 target). Defined in
// protected_task.asm as gxos_amd64_user_entry_stack_{bottom,top}.
static const uint64_t kTransitionStackBytes = 16u * 1024u;

static const uint32_t kBootstrapCpuIndex = 0u;

// ---------------------------------------------------------------------------
// Descriptor encoding
// ---------------------------------------------------------------------------

constexpr uint64_t encode_segment(uint32_t base, uint32_t limit,
                                  uint8_t access, uint8_t flags)
{
    return (static_cast<uint64_t>(limit & 0xFFFFu)) |
           (static_cast<uint64_t>(base & 0xFFFFu) << 16) |
           (static_cast<uint64_t>((base >> 16) & 0xFFu) << 32) |
           (static_cast<uint64_t>(access) << 40) |
           (static_cast<uint64_t>((limit >> 16) & 0x0Fu) << 48) |
           (static_cast<uint64_t>(flags & 0xF0u) << 48) |
           (static_cast<uint64_t>((base >> 24) & 0xFFu) << 56);
}

constexpr uint64_t kernel_code_descriptor()
{
    return encode_segment(0u, 0xFFFFFu, contract::kKernelCodeAccess,
                          contract::kLongCodeFlags);
}

constexpr uint64_t kernel_data_descriptor()
{
    return encode_segment(0u, 0xFFFFFu, contract::kKernelDataAccess,
                          contract::kLongDataFlags);
}

constexpr uint64_t user_data_descriptor()
{
    return encode_segment(0u, 0xFFFFFu, contract::kUserDataAccess,
                          kUserDataFlags);
}

constexpr uint64_t user_code_descriptor()
{
    return encode_segment(0u, 0xFFFFFu, contract::kUserCodeAccess,
                          contract::kLongCodeFlags);
}

// The flat segment encoder must agree with the shared contract's own
// flat_segment_descriptor() for every flat entry.
static_assert(kernel_code_descriptor() ==
                  contract::flat_segment_descriptor(contract::kKernelCodeAccess,
                                                    contract::kLongCodeFlags),
              "kernel code descriptor diverges from the shared contract");
static_assert(kernel_data_descriptor() ==
                  contract::flat_segment_descriptor(contract::kKernelDataAccess,
                                                    contract::kLongDataFlags),
              "kernel data descriptor diverges from the shared contract");
static_assert(user_data_descriptor() ==
                  contract::flat_segment_descriptor(contract::kUserDataAccess,
                                                    kUserDataFlags),
              "user data descriptor diverges from the shared contract");
static_assert(user_code_descriptor() ==
                  contract::flat_segment_descriptor(contract::kUserCodeAccess,
                                                    contract::kLongCodeFlags),
              "user code descriptor diverges from the shared contract");
static_assert(contract::valid_selector_layout(), "shared selector layout changed");
static_assert((kGdtKernelCodeIndex << 3) == contract::kKernelCodeSelector &&
                  (kGdtKernelDataIndex << 3) == contract::kKernelDataSelector &&
                  ((kGdtUserDataIndex << 3) | 3u) == contract::kUserDataSelector &&
                  ((kGdtUserCodeIndex << 3) | 3u) == contract::kUserCodeSelector &&
                  (kGdtTssLowIndex << 3) == contract::kTssSelector,
              "GDT index order diverges from the shared selectors");
// SYSRET in 64-bit mode loads CS = STAR[63:48] + 16 and SS = STAR[63:48] + 8.
// The shared layout requires user data to sit directly below user code.
static_assert(kGdtUserCodeIndex == kGdtUserDataIndex + 1u,
              "SYSRET requires user data immediately below user code");

static_assert(sizeof(contract::Tss64Layout) == kTssBytes, "TSS64 size changed");
static_assert(__builtin_offsetof(contract::Tss64Layout, rsp0) == 4u, "TSS RSP0 offset");
static_assert(__builtin_offsetof(contract::Tss64Layout, ist1) == 36u, "TSS IST1 offset");
static_assert(__builtin_offsetof(contract::Tss64Layout, ist2) == 44u, "TSS IST2 offset");
static_assert(__builtin_offsetof(contract::Tss64Layout, ist3) == 52u, "TSS IST3 offset");
static_assert(__builtin_offsetof(contract::Tss64Layout, iomapBase) == 102u, "TSS IOPB offset");

// STAR[63:48] value that makes SYSRET produce the shared user selectors.
static const uint16_t kSysretSelectorBase =
    static_cast<uint16_t>(contract::kUserDataSelector - 8u - 3u);
static_assert(((kSysretSelectorBase + 16u) | 3u) == contract::kUserCodeSelector &&
                  ((kSysretSelectorBase + 8u) | 3u) == contract::kUserDataSelector,
              "STAR SYSRET base does not produce the shared user selectors");

inline void encode_tss_descriptor(uint64_t base, uint32_t limit,
                                  uint64_t* low, uint64_t* high)
{
    *low = encode_segment(static_cast<uint32_t>(base), limit,
                          kTssAvailableAccess, 0x00u);
    *high = (base >> 32) & 0xFFFFFFFFull;
}

inline uint64_t tss_descriptor_base(uint64_t low, uint64_t high)
{
    return ((low >> 16) & 0xFFFFull) |
           (((low >> 32) & 0xFFull) << 16) |
           (((low >> 56) & 0xFFull) << 24) |
           ((high & 0xFFFFFFFFull) << 32);
}

inline uint32_t descriptor_limit(uint64_t descriptor)
{
    return static_cast<uint32_t>((descriptor & 0xFFFFull) |
                                 (((descriptor >> 48) & 0x0Full) << 16));
}

inline uint8_t descriptor_access(uint64_t descriptor)
{
    return static_cast<uint8_t>((descriptor >> 40) & 0xFFu);
}

inline uint8_t descriptor_flags(uint64_t descriptor)
{
    return static_cast<uint8_t>((descriptor >> 48) & 0xF0u);
}

inline uint8_t descriptor_dpl(uint64_t descriptor)
{
    return static_cast<uint8_t>((descriptor_access(descriptor) >> 5) & 3u);
}

inline void build_gdt(uint64_t* gdt, uint64_t tssBase)
{
    gdt[kGdtNullIndex] = 0u;
    gdt[kGdtKernelCodeIndex] = kernel_code_descriptor();
    gdt[kGdtKernelDataIndex] = kernel_data_descriptor();
    gdt[kGdtUserDataIndex] = user_data_descriptor();
    gdt[kGdtUserCodeIndex] = user_code_descriptor();
    encode_tss_descriptor(tssBase, kTssLimit,
                          &gdt[kGdtTssLowIndex], &gdt[kGdtTssHighIndex]);
}

inline void build_tss(contract::Tss64Layout* tss, uint64_t exceptionStackBase,
                      uint64_t exceptionStackBytes)
{
    *tss = contract::Tss64Layout{};
    // RSP0 starts disarmed. Only set_user_entry_stack() may arm it, and only
    // with the kernel-owned transition stack, immediately before an
    // authorized CPL3 entry.
    tss->rsp0 = 0u;
    tss->ist1 = (exceptionStackBase + exceptionStackBytes) & ~0x0Full;
    tss->iomapBase = kIomapBaseClosed;
}

// ---------------------------------------------------------------------------
// Fail-closed validation
// ---------------------------------------------------------------------------

enum class FoundationFault : uint32_t {
    None = 0,
    SelectorLayout,
    NullDescriptor,
    KernelCode,
    KernelData,
    UserData,
    UserCode,
    TssBase,
    TssLimit,
    TssType,
    TssHigh,
    IomapOpen,
    Rsp0Armed,
    Ist1Missing,
    Ist1Misaligned,
    Ist1OutOfBounds,
    IstReservedInUse,
    TssReservedNonZero,
    TaskRegister,
    GdtrMismatch,
    NotBootstrapCpu,
    NullState
};

inline const char* fault_name(FoundationFault fault)
{
    switch (fault) {
    case FoundationFault::None: return "none";
    case FoundationFault::SelectorLayout: return "selector-layout";
    case FoundationFault::NullDescriptor: return "null-descriptor";
    case FoundationFault::KernelCode: return "kernel-code";
    case FoundationFault::KernelData: return "kernel-data";
    case FoundationFault::UserData: return "user-data";
    case FoundationFault::UserCode: return "user-code";
    case FoundationFault::TssBase: return "tss-base";
    case FoundationFault::TssLimit: return "tss-limit";
    case FoundationFault::TssType: return "tss-type";
    case FoundationFault::TssHigh: return "tss-high";
    case FoundationFault::IomapOpen: return "iomap-open";
    case FoundationFault::Rsp0Armed: return "rsp0-armed";
    case FoundationFault::Ist1Missing: return "ist1-missing";
    case FoundationFault::Ist1Misaligned: return "ist1-misaligned";
    case FoundationFault::Ist1OutOfBounds: return "ist1-out-of-bounds";
    case FoundationFault::IstReservedInUse: return "ist-reserved-in-use";
    case FoundationFault::TssReservedNonZero: return "tss-reserved-nonzero";
    case FoundationFault::TaskRegister: return "task-register";
    case FoundationFault::GdtrMismatch: return "gdtr-mismatch";
    case FoundationFault::NotBootstrapCpu: return "not-bootstrap-cpu";
    case FoundationFault::NullState: return "null-state";
    }
    return "unknown";
}

// Bit 40 is the descriptor's Accessed bit (type bit 0). Loading a segment
// register from a code or data descriptor makes the CPU set it in memory.
static const uint64_t kDescriptorAccessedBit = 1ull << 40;

// Exact before loading. After the segment reloads the CPU may have set the
// Accessed bit (and nothing else) on a code or data descriptor.
constexpr bool segment_descriptor_matches(uint64_t actual, uint64_t expected,
                                          bool afterLoad)
{
    return actual == expected ||
        (afterLoad && actual == (expected | kDescriptorAccessedBit));
}

// tssBusy: false before LTR (descriptor available), true after LTR (the CPU
// sets the busy bit in memory). The same post-load call also accepts the
// Accessed bit the segment reloads set on the code and data descriptors.
inline FoundationFault validate_gdt(const uint64_t* gdt, uint32_t count,
                                    uint64_t expectedTssBase, bool tssBusy)
{
    if (!gdt) return FoundationFault::NullState;
    if (!contract::valid_selector_layout()) return FoundationFault::SelectorLayout;
    if (count != kGdtEntryCount) return FoundationFault::SelectorLayout;
    if (gdt[kGdtNullIndex] != 0u) return FoundationFault::NullDescriptor;
    if (!segment_descriptor_matches(gdt[kGdtKernelCodeIndex], kernel_code_descriptor(), tssBusy)) {
        return FoundationFault::KernelCode;
    }
    if (!segment_descriptor_matches(gdt[kGdtKernelDataIndex], kernel_data_descriptor(), tssBusy)) {
        return FoundationFault::KernelData;
    }
    if (!segment_descriptor_matches(gdt[kGdtUserDataIndex], user_data_descriptor(), tssBusy)) {
        return FoundationFault::UserData;
    }
    if (!segment_descriptor_matches(gdt[kGdtUserCodeIndex], user_code_descriptor(), tssBusy)) {
        return FoundationFault::UserCode;
    }

    const uint64_t low = gdt[kGdtTssLowIndex];
    const uint64_t high = gdt[kGdtTssHighIndex];
    if ((high >> 32) != 0u) return FoundationFault::TssHigh;
    if (tss_descriptor_base(low, high) != expectedTssBase) return FoundationFault::TssBase;
    if (descriptor_limit(low) != kTssLimit) return FoundationFault::TssLimit;
    const uint8_t access = descriptor_access(low);
    if (access != (tssBusy ? kTssBusyAccess : kTssAvailableAccess) ||
        descriptor_flags(low) != 0u) {
        return FoundationFault::TssType;
    }
    return FoundationFault::None;
}

inline FoundationFault validate_tss(const contract::Tss64Layout* tss,
                                    uint64_t exceptionStackBase,
                                    uint64_t exceptionStackBytes,
                                    bool rsp0MayBeArmed,
                                    uint64_t transitionStackTop)
{
    if (!tss) return FoundationFault::NullState;
    if (tss->reserved0 != 0u || tss->reserved1 != 0u || tss->reserved2 != 0u ||
        tss->reserved3 != 0u || tss->rsp1 != 0u || tss->rsp2 != 0u) {
        return FoundationFault::TssReservedNonZero;
    }
    if (tss->iomapBase < kTssBytes) return FoundationFault::IomapOpen;
    if (tss->rsp0 != 0u &&
        (!rsp0MayBeArmed || transitionStackTop == 0u || tss->rsp0 != transitionStackTop)) {
        return FoundationFault::Rsp0Armed;
    }
    if (tss->ist1 == 0u) return FoundationFault::Ist1Missing;
    if ((tss->ist1 & 0x0Fu) != 0u) return FoundationFault::Ist1Misaligned;
    if (exceptionStackBytes < 4096u ||
        tss->ist1 <= exceptionStackBase ||
        tss->ist1 > exceptionStackBase + exceptionStackBytes ||
        tss->ist1 + 16u <= exceptionStackBase + exceptionStackBytes) {
        // IST1 must be the (16-aligned) top of the owned exception stack, not
        // an arbitrary point inside or outside it.
        return FoundationFault::Ist1OutOfBounds;
    }
    if (tss->ist2 != 0u || tss->ist3 != 0u || tss->ist4 != 0u ||
        tss->ist5 != 0u || tss->ist6 != 0u || tss->ist7 != 0u) {
        return FoundationFault::IstReservedInUse;
    }
    return FoundationFault::None;
}

inline FoundationFault validate_loaded_state(uint16_t taskRegister,
                                             uint16_t gdtrLimit,
                                             uint64_t gdtrBase,
                                             uint64_t expectedGdtBase,
                                             uint32_t cpuIndex)
{
    if (cpuIndex != kBootstrapCpuIndex) return FoundationFault::NotBootstrapCpu;
    if (gdtrLimit != kGdtLimit || gdtrBase != expectedGdtBase) {
        return FoundationFault::GdtrMismatch;
    }
    if (taskRegister != contract::kTssSelector) return FoundationFault::TaskRegister;
    return FoundationFault::None;
}

// RSP0 arming policy: only the exact kernel-owned transition stack, only on
// the bootstrap CPU, only after the foundation validated, 16-byte aligned on
// both ends and at least one page.
inline bool rsp0_request_valid(bool foundationValid, uint32_t cpuIndex,
                               uint64_t requestedBase, uint64_t requestedBytes,
                               uint64_t ownedBase, uint64_t ownedTop)
{
    return foundationValid && cpuIndex == kBootstrapCpuIndex &&
           ownedBase != 0u && ownedTop > ownedBase &&
           requestedBase == ownedBase &&
           requestedBytes == ownedTop - ownedBase &&
           requestedBytes >= 4096u &&
           (ownedBase & 0x0Fu) == 0u && (ownedTop & 0x0Fu) == 0u;
}

} // namespace amd64_privilege
} // namespace kernel
