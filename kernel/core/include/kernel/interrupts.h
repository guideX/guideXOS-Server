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

namespace kernel {
namespace interrupts {

// Initialize IDT, remap PIC, and enable interrupts
void init();

// Register handler callback for a given IRQ number (0–15)
typedef void (*irq_handler_t)();
void register_irq(uint8_t irq, irq_handler_t handler);

#if defined(GXOS_SECURITY3G_TIMER_PREEMPTION_GUEST_PROOF)
// Read-only observations reserved for the SECURITY3G guest-proof build.
uint64_t irq_dispatch_count(uint8_t irq);
uint8_t pic_master_mask_state();
#endif

// Send End-of-Interrupt to PIC for a given IRQ
void eoi(uint8_t irq);

} // namespace interrupts
} // namespace kernel

#endif // KERNEL_INTERRUPTS_H
