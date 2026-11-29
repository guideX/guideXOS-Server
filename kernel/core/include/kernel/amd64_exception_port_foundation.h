#pragma once

//
// TSS IST policy for the opt-in CPU7C2 exception-entry port
// (DOTNET_RECOVERY3-R2, kernel/Makefile EXCEPTION_ENTRY_PORT=1).
//
// RECOVERY3-R1 (amd64_privilege_foundation.h, unchanged) requires IST1 to be
// the top of the 16 KiB exception stack and IST2-IST7 to be zero. CPU7C2
// moved IST1 to the IRQ stack and gave NMI, #DF and #MC IST2-IST4. This
// header is the port profile's replacement for build_tss()/validate_tss():
// the same R1 rules for every non-IST field, plus the CPU7C2 IST table.
// It is a separate header so the production profile's objects stay
// byte-identical to RECOVERY3-R1.
//
// The expected IST values come from
// arch/interrupt_stacks.h prepare_and_publish(), which validated the linked
// stack layout first; IST5-IST7 must be zero, and no IST may be populated
// unless the whole CPU7C2 table is.
//

#include <stdint.h>

#include "amd64_privilege_foundation.h"

namespace kernel {
namespace amd64_exception_port {

namespace contract = ::kernel::amd64_protected_task;
namespace privilege = ::kernel::amd64_privilege;

enum class PortFault : uint32_t {
    None = 0,
    NullState,
    TssReservedNonZero,
    IomapOpen,
    Rsp0Armed,
    IstTableIncomplete,    // a CPU7C2 slot (IST1-4) is zero
    IstMisaligned,
    IstTableMismatch,      // a populated slot differs from the published table
    IstUnusedSlotInUse,    // IST5-7 non-zero
    InterruptStacksInvalid // prepare_and_publish() rejected the linked layout
};

inline const char* port_fault_name(PortFault f)
{
    switch (f) {
    case PortFault::None: return "none";
    case PortFault::NullState: return "null-state";
    case PortFault::TssReservedNonZero: return "tss-reserved-nonzero";
    case PortFault::IomapOpen: return "iomap-open";
    case PortFault::Rsp0Armed: return "rsp0-armed";
    case PortFault::IstTableIncomplete: return "ist-table-incomplete";
    case PortFault::IstMisaligned: return "ist-misaligned";
    case PortFault::IstTableMismatch: return "ist-table-mismatch";
    case PortFault::IstUnusedSlotInUse: return "ist-unused-slot-in-use";
    case PortFault::InterruptStacksInvalid: return "interrupt-stacks-invalid";
    }
    return "unknown";
}

// IST slots CPU7C2 assigns (1-based): IRQ, NMI, #DF, #MC.
constexpr uint32_t kCpu7c2IstSlots = 4u;

inline void build_tss(contract::Tss64Layout* tss, const uint64_t (&ist)[7])
{
    *tss = contract::Tss64Layout{};
    tss->rsp0 = 0u;  // disarmed; this profile has no CPL3 transition stack
    tss->ist1 = ist[0];
    tss->ist2 = ist[1];
    tss->ist3 = ist[2];
    tss->ist4 = ist[3];
    tss->ist5 = ist[4];
    tss->ist6 = ist[5];
    tss->ist7 = ist[6];
    tss->iomapBase = privilege::kIomapBaseClosed;
}

// expected: the table prepare_and_publish() produced. RSP0 must be zero in
// this profile (it cannot be combined with CPL3_DIAGNOSTIC).
inline PortFault validate_tss(const contract::Tss64Layout* tss, const uint64_t (&expected)[7])
{
    if (!tss) return PortFault::NullState;
    if (tss->reserved0 != 0u || tss->reserved1 != 0u || tss->reserved2 != 0u ||
        tss->reserved3 != 0u || tss->rsp1 != 0u || tss->rsp2 != 0u) {
        return PortFault::TssReservedNonZero;
    }
    if (tss->iomapBase < privilege::kTssBytes) return PortFault::IomapOpen;
    if (tss->rsp0 != 0u) return PortFault::Rsp0Armed;
    const uint64_t live[7] = { tss->ist1, tss->ist2, tss->ist3, tss->ist4,
                               tss->ist5, tss->ist6, tss->ist7 };
    for (uint32_t i = 0; i < kCpu7c2IstSlots; ++i) {
        if (expected[i] == 0u || live[i] == 0u) return PortFault::IstTableIncomplete;
        if ((expected[i] & 0x0Fu) != 0u || (live[i] & 0x0Fu) != 0u) return PortFault::IstMisaligned;
        if (live[i] != expected[i]) return PortFault::IstTableMismatch;
    }
    for (uint32_t i = kCpu7c2IstSlots; i < 7u; ++i) {
        if (expected[i] != 0u || live[i] != 0u) return PortFault::IstUnusedSlotInUse;
    }
    for (uint32_t i = 0; i < kCpu7c2IstSlots; ++i) {
        for (uint32_t j = i + 1u; j < kCpu7c2IstSlots; ++j) {
            if (live[i] == live[j]) return PortFault::IstTableMismatch;
        }
    }
    return PortFault::None;
}

} // namespace amd64_exception_port
} // namespace kernel
