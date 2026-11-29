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

// Send End-of-Interrupt to PIC for a given IRQ
void eoi(uint8_t irq);

// Opt-in expected-fault hook used only by bounded VM tests. Returning true
// supplies a resume RIP; returning false preserves the normal fatal fault
// path. Normal boots never install this hook.
using expected_page_fault_handler_t = bool (*)(uint64_t fault_address,
                                                uint64_t error_code,
                                                uint64_t fault_rip,
                                                uint64_t* resume_rip);
void set_expected_page_fault_handler(expected_page_fault_handler_t handler);
void clear_expected_page_fault_handler();
bool dispatch_expected_page_fault(uint64_t fault_address,
                                  uint64_t error_code,
                                  uint64_t fault_rip,
                                  uint64_t* resume_rip);

// AMD64 privilege foundation (DOTNET_RECOVERY3-R1). init() installs the
// shared S22R28 GDT/TSS layout on the bootstrap CPU and halts if it cannot
// validate it. These queries never enter CPL3.
bool privilege_foundation_valid();
// FoundationFault value from amd64_privilege_foundation.h; 0 means none.
uint32_t privilege_foundation_fault();
// Main/CPU Improvements protected-task interface names.
bool user_selectors_valid();
// Arms TSS.RSP0 with the kernel-owned transition stack. Always false outside
// the CPL3 diagnostic profile.
bool set_user_entry_stack(uint64_t stackBase, uint64_t stackBytes);
void clear_user_entry_stack();
// False in every R1 profile: no vector 0x80 exit gate is installed yet.
bool user_exit_gate_valid();

} // namespace interrupts
} // namespace kernel

#endif // KERNEL_INTERRUPTS_H
