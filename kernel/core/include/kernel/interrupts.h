//
// Kernel Interrupt Infrastructure
//
// Provides IDT setup, PIC (8259) remapping, and IRQ dispatch
// for the x86-64 kernel.
//
// Copyright (c) 2026 guideXOS Server
//

#ifndef KERNEL_INTERRUPTS_H
#define KERNEL_INTERRUPTS_H

#include "kernel/types.h"
#include "kernel/pic8259.h"

#if defined(GXOS_ENABLE_BSP_APIC_BASE_PROBE_DIAGNOSTIC)
namespace guideXOS { struct BootInfo; }
#endif

namespace kernel {
namespace interrupts {

// Initialize IDT, remap PIC, and enable interrupts
void init();

#if defined(GXOS_ENABLE_BSP_APIC_BASE_PROBE_DIAGNOSTIC)
// Cold BSP boot only, before IRQ registration or protected-task entry.
void init_with_bsp_apic_base_probe(const guideXOS::BootInfo* boot);
#endif

// Register handler callback for a given IRQ number (0–15)
typedef void (*irq_handler_t)();
void register_irq(uint8_t irq, irq_handler_t handler);

// CPU7C3: PIC acknowledgment has a single owner, the common IRQ dispatcher
// (kernel/core/include/kernel/pic8259.h). Handlers registered here clear
// their device's interrupt condition and must not acknowledge the PIC, so
// there is deliberately no public EOI function.

// Read-only PIC acknowledgment accounting (x86/amd64 8259 builds only):
// genuine IRQs, spurious IRQ7/IRQ15, master/slave EOIs, invalid IRQ numbers.
const pic8259::AckCounters& pic_ack_counters();

} // namespace interrupts
} // namespace kernel

#endif // KERNEL_INTERRUPTS_H
