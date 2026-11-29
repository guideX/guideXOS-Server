//
// Legacy 8259A PIC programming, IRQ classification and acknowledgment (CPU7C3).
//
// This header is the single owner of every write to the PIC command ports
// (0x20, 0xA0). irq_dispatch in kernel/core/interrupts.cpp calls dispatch()
// with the real port I/O; the hosted test (tests/pic8259_ack_test.cpp)
// calls the same templates against an 8259A model. Device IRQ handlers clear
// their own device's interrupt condition and never acknowledge the PIC.
//
// Acknowledgment contract (one PIC EOI owner: dispatch()):
//
//   IRQ                 handler   PIC acknowledgment (OCW2 specific EOI)
//   real 0-6            runs      master 0x60|irq
//   real 7              runs      master 0x67                 (ISR bit 7 set)
//   spurious 7          skipped   none                        (master ISR bit 7 clear)
//   real 8-14           runs      slave 0x60|(irq-8), then master 0x62
//   real 15             runs      slave 0x67, then master 0x62 (slave ISR bit 7 set)
//   spurious 15         skipped   master 0x62 only            (slave ISR bit 7 clear;
//                                                              the master accepted IRQ2)
//   number >= 16        skipped   none
//
// A specific EOI clears exactly the in-service bit of the IRQ being
// dispatched (8259A datasheet, OCW2 R=0 SL=1 EOI=1), so acknowledgment can
// never retire a different in-service IRQ. Spurious detection reads the In-
// Service Register through OCW3 (RR=1 RIS=1, 0x0B), then restores the IRR read
// selection (0x0A) that ICW1 established, so the post-init read state of both
// PICs is unchanged for any later reader.
//
// Execution model: single BSP, PIC gates are interrupt gates (IF=0), handlers
// never set IF, so dispatch() never nests. The counters are plain words
// written only from dispatch().
//
// Freestanding: no kernel dependencies, so the hosted test includes it as is.
//

#ifndef KERNEL_PIC8259_H
#define KERNEL_PIC8259_H

#include <stdint.h>

namespace kernel {
namespace pic8259 {

// Ports.
constexpr uint16_t kMasterCommand = 0x20;
constexpr uint16_t kMasterData    = 0x21;
constexpr uint16_t kSlaveCommand  = 0xA0;
constexpr uint16_t kSlaveData     = 0xA1;
constexpr uint16_t kIoWaitPort    = 0x80;

// Topology.
constexpr uint32_t kIrqCount      = 16;
constexpr uint8_t  kVectorBase    = 32;       // IRQ n -> vector 32 + n
constexpr uint8_t  kCascadeLine   = 2;        // slave INT on master IR2
constexpr uint8_t  kSpuriousLine  = 7;        // the line an 8259A reports when the request vanished

// Initialization words (unchanged from the pre-CPU7C3 remap sequence).
constexpr uint8_t kIcw1           = 0x11;     // ICW1, ICW4 needed, cascade, edge triggered
constexpr uint8_t kIcw2Master     = kVectorBase;
constexpr uint8_t kIcw2Slave      = kVectorBase + 8;
constexpr uint8_t kIcw3Master     = 1u << kCascadeLine;
constexpr uint8_t kIcw3Slave      = kCascadeLine;
constexpr uint8_t kIcw4           = 0x01;     // 8086 mode, normal EOI, non-buffered, fully nested
constexpr uint8_t kMaskAll        = 0xFF;

static_assert((kIcw1 & 0x02u) == 0u, "the slave contract needs cascade mode (SNGL=0)");
static_assert((kIcw4 & 0x02u) == 0u, "AEOI would make every dispatcher EOI wrong");
static_assert((kIcw4 & 0x10u) == 0u, "special fully nested mode changes the slave EOI rule");
static_assert(kIcw3Master == 0x04u && kIcw3Slave == 0x02u, "the slave must cascade on master IR2");

// Operation command words.
constexpr uint8_t kOcw2SpecificEoi = 0x60;    // R=0 SL=1 EOI=1, level in bits 0-2
constexpr uint8_t kOcw3ReadIrr     = 0x0A;    // OCW3, RR=1 RIS=0
constexpr uint8_t kOcw3ReadIsr     = 0x0B;    // OCW3, RR=1 RIS=1

constexpr uint8_t specific_eoi(uint8_t line) { return static_cast<uint8_t>(kOcw2SpecificEoi | (line & 0x07u)); }

enum class IrqClass : uint8_t {
    Genuine = 0,
    SpuriousMaster,   // IRQ7 with master ISR bit 7 clear
    SpuriousSlave,    // IRQ15 with slave ISR bit 7 clear
    Invalid           // not a PIC IRQ number
};

struct AckCounters {
    uint32_t genuine[kIrqCount];
    uint32_t unhandled;          // genuine IRQs with no registered handler
    uint32_t spurious_master;    // IRQ7
    uint32_t spurious_slave;     // IRQ15
    uint32_t master_eoi;         // EOI commands written to 0x20
    uint32_t slave_eoi;          // EOI commands written to 0xA0
    uint32_t invalid;            // dispatches with an IRQ number >= 16
    uint32_t isr_reads;
    uint8_t  last_master_isr;    // last ISR value read for an IRQ7 classification
    uint8_t  last_slave_isr;     // last ISR value read for an IRQ15 classification
};

typedef void (*Handler)();

// Io: out8(uint16_t, uint8_t), in8(uint16_t) -> uint8_t.
template <typename Io>
inline void io_wait(Io& io)
{
    io.out8(kIoWaitPort, 0);
}

// ICW1-ICW4 for both PICs, then mask every line. register_irq() unmasks.
template <typename Io>
inline void program(Io& io)
{
    io.out8(kMasterCommand, kIcw1);       io_wait(io);
    io.out8(kSlaveCommand,  kIcw1);       io_wait(io);
    io.out8(kMasterData,    kIcw2Master); io_wait(io);
    io.out8(kSlaveData,     kIcw2Slave);  io_wait(io);
    io.out8(kMasterData,    kIcw3Master); io_wait(io);
    io.out8(kSlaveData,     kIcw3Slave);  io_wait(io);
    io.out8(kMasterData,    kIcw4);       io_wait(io);
    io.out8(kSlaveData,     kIcw4);       io_wait(io);
    io.out8(kMasterData,    kMaskAll);
    io.out8(kSlaveData,     kMaskAll);
}

// OCW3 read of the In-Service Register on one PIC, restoring the IRR selection.
template <typename Io>
inline uint8_t read_isr(Io& io, uint16_t command_port)
{
    io.out8(command_port, kOcw3ReadIsr);
    const uint8_t isr = io.in8(command_port);
    io.out8(command_port, kOcw3ReadIrr);
    return isr;
}

// Classify before any handler runs. Only IRQ7 and IRQ15 touch the PIC here.
template <typename Io>
inline IrqClass classify(Io& io, uint32_t irq, AckCounters& c)
{
    if (irq >= kIrqCount) return IrqClass::Invalid;
    if (irq == kSpuriousLine) {
        const uint8_t isr = read_isr(io, kMasterCommand);
        ++c.isr_reads;
        c.last_master_isr = isr;
        if ((isr & (1u << kSpuriousLine)) == 0u) return IrqClass::SpuriousMaster;
    } else if (irq == 8u + kSpuriousLine) {
        const uint8_t isr = read_isr(io, kSlaveCommand);
        ++c.isr_reads;
        c.last_slave_isr = isr;
        if ((isr & (1u << kSpuriousLine)) == 0u) return IrqClass::SpuriousSlave;
    }
    return IrqClass::Genuine;
}

// The only PIC EOI writes in the kernel.
template <typename Io>
inline void acknowledge(Io& io, uint32_t irq, IrqClass cls, AckCounters& c)
{
    switch (cls) {
    case IrqClass::Genuine:
        if (irq >= 8u) {
            io.out8(kSlaveCommand, specific_eoi(static_cast<uint8_t>(irq - 8u)));
            ++c.slave_eoi;
            io.out8(kMasterCommand, specific_eoi(kCascadeLine));
        } else {
            io.out8(kMasterCommand, specific_eoi(static_cast<uint8_t>(irq)));
        }
        ++c.master_eoi;
        break;
    case IrqClass::SpuriousSlave:
        io.out8(kMasterCommand, specific_eoi(kCascadeLine));
        ++c.master_eoi;
        break;
    case IrqClass::SpuriousMaster:
    case IrqClass::Invalid:
        break;
    }
}

// Platform: the Io operations plus
//   enter(irq)        claims dispatch ownership (CPU7C2 IRQ depth); first call
//   leave(irq, cls)   releases it (canary check, depth release); last call
template <typename Platform>
inline IrqClass dispatch(Platform& p, uint32_t irq, const Handler* handlers, AckCounters& c)
{
    p.enter(irq);
    const IrqClass cls = classify(p, irq, c);
    switch (cls) {
    case IrqClass::Genuine: {
        ++c.genuine[irq];
        const Handler handler = handlers[irq];
        if (handler) handler();
        else ++c.unhandled;
        break;
    }
    case IrqClass::SpuriousMaster: ++c.spurious_master; break;
    case IrqClass::SpuriousSlave:  ++c.spurious_slave;  break;
    case IrqClass::Invalid:        ++c.invalid;         break;
    }
    acknowledge(p, irq, cls, c);
    p.leave(irq, cls);
    return cls;
}

inline uint32_t genuine_total(const AckCounters& c, uint32_t first, uint32_t last)
{
    uint32_t total = 0;
    for (uint32_t i = first; i <= last && i < kIrqCount; ++i) total += c.genuine[i];
    return total;
}

// Every genuine IRQ and every spurious IRQ15 retires one master EOI; every
// genuine slave IRQ retires one slave EOI; nothing else writes an EOI.
inline bool counters_consistent(const AckCounters& c)
{
    return c.master_eoi == genuine_total(c, 0, kIrqCount - 1) + c.spurious_slave &&
           c.slave_eoi == genuine_total(c, 8, kIrqCount - 1);
}

} // namespace pic8259
} // namespace kernel

#endif // KERNEL_PIC8259_H
