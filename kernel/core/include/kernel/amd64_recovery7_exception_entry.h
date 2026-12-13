#pragma once

#include <stdint.h>

namespace kernel {
namespace amd64_exception_entry {

static const uint8_t kExceptionDispatchIst = 1u;
static const uint8_t kTimerInterruptIst = 2u;
static const uint8_t kGeneralExceptionEntryIst = 3u;
static const uint8_t kPageFaultEmergencyIst = 4u;
static const uint8_t kDoubleFaultEmergencyIst = 5u;
static const uint8_t kNmiEmergencyIst = 6u;
static const uint8_t kMachineCheckEmergencyIst = 7u;

inline uint8_t ist_for_exception_vector(uint32_t vector)
{
    if (vector == 14u) return kPageFaultEmergencyIst;
    if (vector == 8u) return kDoubleFaultEmergencyIst;
    if (vector == 2u) return kNmiEmergencyIst;
    if (vector == 18u) return kMachineCheckEmergencyIst;
    return kGeneralExceptionEntryIst;
}

template <typename Tss>
inline void configure_rexx_exception_ists(Tss& tss,
                                           uint64_t generalTop,
                                           uint64_t pageFaultTop,
                                           uint64_t doubleFaultTop,
                                           uint64_t nmiTop,
                                           uint64_t machineCheckTop)
{
    tss.ist3 = generalTop & ~0xFull;
    tss.ist4 = pageFaultTop & ~0xFull;
    tss.ist5 = doubleFaultTop & ~0xFull;
    tss.ist6 = nmiTop & ~0xFull;
    tss.ist7 = machineCheckTop & ~0xFull;
}

inline bool rexx_guard_fault_matches(uint64_t faultAddress,
                                     uint64_t guardBase,
                                     bool reservationActive)
{
    return reservationActive && faultAddress >= guardBase &&
           faultAddress - guardBase < 4096u;
}

} // namespace amd64_exception_entry
} // namespace kernel
