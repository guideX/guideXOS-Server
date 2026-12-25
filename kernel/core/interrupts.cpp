//
// Kernel Interrupt Infrastructure - Implementation
//
// Sets up IDT (256 entries), remaps the 8259 PIC so IRQs 0-15 map to
// vectors 32-47, and provides IRQ dispatch with handler registration.
//
// Supports both 32-bit (x86) and 64-bit (amd64) targets.
// Non-x86 architectures compile a stub implementation (interrupt
// controllers differ per platform and will be filled in per-arch).
//
// Copyright (c) 2026 guideXOS Server
//

#include "include/kernel/interrupts.h"
#include "include/kernel/arch.h"
#include "include/kernel/native_elf_fault.h"
#include "include/kernel/serial_debug.h"
#include "include/kernel/amd64_protected_task_contract.h"
#if defined(GXOS_REXX_RECOVERY9_NATIVE_DIAGNOSTIC)
#include "include/kernel/rexx_recovery9_diagnostic.h"
#include "include/kernel/pit.h"
#include "../shell/rexx_private_stack.h"
#endif
#if defined(GXOS_REXX_RECOVERY7_GUARDED_STACK)
#include "include/kernel/amd64_recovery7_exception_entry.h"
#endif
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
#include "include/kernel/amd64_extended_state_contract.h"
#endif
#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
#include "include/kernel/amd64_timer_preemption_contract.h"
#include "include/kernel/protected_task.h"
#endif

namespace kernel {
namespace interrupts {

#if defined(__x86_64__)
extern "C" void gxos_amd64_user_exit_stub();
extern "C" uint8_t gxos_amd64_user_entry_stack_bottom[];
extern "C" uint8_t gxos_amd64_user_entry_stack_top[];
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
extern "C" void gxos_amd64_entry_probe_stub();
extern "C" void gxos_amd64_entry_probe_dispatch(const void* frame);
#endif
#endif

// ================================================================
// x86 / amd64  —  IDT + 8259 PIC implementation
// ================================================================

#if ARCH_HAS_PIC_8259

// ----------------------------------------------------------------
// IDT structures — architecture-dependent
// ----------------------------------------------------------------

#if defined(__GNUC__) || defined(__clang__)
#define PACKED __attribute__((packed))
#else
#pragma pack(push, 1)
#define PACKED
#endif

#if defined(__x86_64__) || defined(_M_X64)
// 64-bit IDT entry (16 bytes)
struct IDTEntry {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t  ist;
    uint8_t  type_attr;
    uint16_t offset_mid;
    uint32_t offset_high;
    uint32_t reserved;
} PACKED;

struct IDTPtr {
    uint16_t limit;
    uint64_t base;
} PACKED;
#else
// 32-bit IDT entry (8 bytes)
struct IDTEntry {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t  zero;
    uint8_t  type_attr;
    uint16_t offset_high;
} PACKED;

struct IDTPtr {
    uint16_t limit;
    uint32_t base;
} PACKED;
#endif

#if !defined(__GNUC__) && !defined(__clang__)
#pragma pack(pop)
#endif

// ----------------------------------------------------------------
// GDT structures (required for interrupt handling)
// ----------------------------------------------------------------

#if defined(__x86_64__) || defined(_M_X64)
// 64-bit GDT entry (8 bytes)
struct GDTEntry {
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t  base_mid;
    uint8_t  access;
    uint8_t  flags_limit_high;
    uint8_t  base_high;
} PACKED;

struct TSS64 {
    uint32_t reserved0;
    uint64_t rsp0;
    uint64_t rsp1;
    uint64_t rsp2;
    uint64_t reserved1;
    uint64_t ist1;
    uint64_t ist2;
    uint64_t ist3;
    uint64_t ist4;
    uint64_t ist5;
    uint64_t ist6;
    uint64_t ist7;
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t iomapBase;
} PACKED;
static_assert(sizeof(TSS64) == sizeof(amd64_protected_task::Tss64Layout),
              "TSS64 hardware layout must match the privilege contract");

struct GDTPtr {
    uint16_t limit;
    uint64_t base;
} PACKED;
#else
// 32-bit GDT entry (8 bytes)
struct GDTEntry {
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t  base_mid;
    uint8_t  access;
    uint8_t  flags_limit_high;
    uint8_t  base_high;
} PACKED;

struct GDTPtr {
    uint16_t limit;
    uint32_t base;
} PACKED;
#endif

// ----------------------------------------------------------------
// Constants
// ----------------------------------------------------------------

static const int kIDTSize           = 256;
static const uint8_t kPICMaster     = 0x20;
static const uint8_t kPICSlave      = 0xA0;
static const uint8_t kPICMasterData = 0x21;
static const uint8_t kPICSlaveData  = 0xA1;
static const uint8_t kIRQBase       = 32;

// ----------------------------------------------------------------
// Static data
// ----------------------------------------------------------------

#if defined(__x86_64__) || defined(_M_X64)
// GDT: null, kernel code/data, user data/code, and a 64-bit TSS (two slots).
static GDTEntry s_gdt[7];
static TSS64 s_tss;
static bool s_user_selectors_valid = false;
static bool s_tss_loaded = false;
static uint64_t s_user_entry_stack_base = 0u;
static uint64_t s_user_entry_stack_bytes = 0u;
static uint32_t s_user_entry_stack_identity = 0u;
static uint32_t s_user_entry_stack_generation = 0u;
static bool s_user_exit_gate_valid = false;
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
static bool s_entry_probe_gate_valid = false;
#endif
#else
// GDT: 3 entries - null, code, data
static GDTEntry s_gdt[3];
#endif
static GDTPtr   s_gdtPtr;

static IDTEntry s_idt[kIDTSize];
static IDTPtr   s_idtPtr;
static irq_handler_t s_handlers[16] = { 0 };
#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
static volatile uint64_t s_irq0DispatchCount = 0u;
#endif

#if defined(__x86_64__) || defined(_M_X64)
// Exception diagnostics must not use the interrupted Native ELF stack.  The
// app stack is intentionally isolated from this bounded kernel-owned stack.
extern "C" alignas(16) uint8_t gxos_exception_stack[16u * 1024u] = {};
#if defined(GXOS_REXX_RECOVERY7_GUARDED_STACK)
extern "C" {
alignas(16) uint8_t gxos_rexx_general_exception_entry_stack[16u * 1024u] = {};
alignas(16) uint8_t gxos_rexx_page_fault_emergency_stack[16u * 1024u] = {};
alignas(16) uint8_t gxos_rexx_double_fault_emergency_stack[16u * 1024u] = {};
alignas(16) uint8_t gxos_rexx_nmi_emergency_stack[16u * 1024u] = {};
alignas(16) uint8_t gxos_rexx_machine_check_emergency_stack[16u * 1024u] = {};
}
#endif
#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
extern "C" alignas(16) uint8_t gxos_s22r30_irq_stack[16u * 1024u] = {};
static const uint64_t kIrqStackCanary = 0x5332325233304951ull;

static void initialize_s22r30_irq_stack()
{
    uint64_t* words = reinterpret_cast<uint64_t*>(gxos_s22r30_irq_stack);
    for (uint32_t i = 0u; i < 8u; ++i) words[i] = kIrqStackCanary ^ i;
}

static bool s22r30_irq_stack_intact()
{
    const uint64_t* words = reinterpret_cast<const uint64_t*>(gxos_s22r30_irq_stack);
    for (uint32_t i = 0u; i < 8u; ++i) {
        if (words[i] != (kIrqStackCanary ^ i)) return false;
    }
    return true;
}
#endif
// A nested exception cannot reuse the single bounded dispatch stack. The
// entry stub detects it before switching stacks, preserves its raw frame here,
// and halts without attempting recovery.
extern "C" alignas(4) volatile uint32_t gxos_exception_dispatch_active = 0u;
#if defined(GXOS_REXX_RECOVERY7_GUARDED_STACK)
extern "C" alignas(4) volatile uint32_t gxos_ist_terminal_capture = 0u;
#endif
extern "C" volatile uint64_t gxos_exception_nested_vector = 0u;
extern "C" volatile uint64_t gxos_exception_nested_error = 0u;
extern "C" volatile uint64_t gxos_exception_nested_rip = 0u;
extern "C" volatile uint64_t gxos_exception_nested_cs = 0u;
#endif

// ----------------------------------------------------------------
// GDT helpers
// ----------------------------------------------------------------

static void set_gdt_entry(int index, uint32_t base, uint32_t limit, uint8_t access, uint8_t flags)
{
    s_gdt[index].limit_low       = (uint16_t)(limit & 0xFFFF);
    s_gdt[index].base_low        = (uint16_t)(base & 0xFFFF);
    s_gdt[index].base_mid        = (uint8_t)((base >> 16) & 0xFF);
    s_gdt[index].access          = access;
    s_gdt[index].flags_limit_high = (uint8_t)(((limit >> 16) & 0x0F) | (flags & 0xF0));
    s_gdt[index].base_high       = (uint8_t)((base >> 24) & 0xFF);
}

#if defined(__x86_64__) || defined(_M_X64)
static bool segment_descriptor_matches(int index, uint8_t access, uint8_t flags)
{
    return index >= 0 && index < 5 && s_gdt[index].base_low == 0u &&
           s_gdt[index].base_mid == 0u && s_gdt[index].base_high == 0u &&
           s_gdt[index].limit_low == 0xFFFFu &&
           s_gdt[index].access == access &&
           s_gdt[index].flags_limit_high ==
               static_cast<uint8_t>(0x0Fu | (flags & 0xF0u));
}

static bool tss_descriptor_matches()
{
    const uint64_t base = static_cast<uint64_t>(s_gdt[5].base_low) |
        (static_cast<uint64_t>(s_gdt[5].base_mid) << 16) |
        (static_cast<uint64_t>(s_gdt[5].base_high) << 24) |
        (static_cast<uint64_t>(s_gdt[6].limit_low) << 32) |
        (static_cast<uint64_t>(s_gdt[6].base_low) << 48);
    return base == reinterpret_cast<uintptr_t>(&s_tss) &&
           s_gdt[5].limit_low == sizeof(TSS64) - 1u &&
           s_gdt[5].flags_limit_high == 0u &&
           s_gdt[5].access == 0x89u &&
           s_gdt[6].base_mid == 0u && s_gdt[6].access == 0u &&
           s_gdt[6].flags_limit_high == 0u && s_gdt[6].base_high == 0u;
}

static void set_tss_descriptor(int index, uint64_t base, uint32_t limit)
{
    set_gdt_entry(index, static_cast<uint32_t>(base), limit, 0x89, 0x00);
    s_gdt[index + 1].limit_low = static_cast<uint16_t>((base >> 32) & 0xFFFFu);
    s_gdt[index + 1].base_low = static_cast<uint16_t>((base >> 48) & 0xFFFFu);
    s_gdt[index + 1].base_mid = 0;
    s_gdt[index + 1].access = 0;
    s_gdt[index + 1].flags_limit_high = 0;
    s_gdt[index + 1].base_high = 0;
}
#endif

static void gdt_init()
{
    // Entry 0: Null descriptor (required by x86)
    set_gdt_entry(0, 0, 0, 0, 0);
    
#if defined(__x86_64__) || defined(_M_X64)
    // Entry 1: 64-bit code segment (selector 0x08)
    // Access: Present (0x80) | DPL=0 (0x00) | Type=code,exec,read (0x1A) = 0x9A
    // Flags: Long mode (0x20) = 0x20 (no 4K granularity needed in 64-bit)
    set_gdt_entry(1, 0, 0xFFFFF,
                  amd64_protected_task::kKernelCodeAccess,
                  amd64_protected_task::kLongCodeFlags);
    
    // Entry 2: 64-bit data segment (selector 0x10)
    // Access: Present (0x80) | DPL=0 (0x00) | Type=data,read,write (0x12) = 0x92
    // Flags: 0x00 (no long mode bit for data segments)
    set_gdt_entry(2, 0, 0xFFFFF,
                  amd64_protected_task::kKernelDataAccess,
                  amd64_protected_task::kLongDataFlags);

    // Entry 3: user data segment (selector 0x18, RPL3 selector 0x1B).
    set_gdt_entry(3, 0, 0xFFFFF,
                  amd64_protected_task::kUserDataAccess, 0xC0);

    // Entry 4: 64-bit user code segment (selector 0x20, RPL3 selector 0x23).
    set_gdt_entry(4, 0, 0xFFFFF,
                  amd64_protected_task::kUserCodeAccess,
                  amd64_protected_task::kLongCodeFlags);

    s_tss = {};
    s_tss.iomapBase = sizeof(TSS64);
    s_tss.ist1 = (reinterpret_cast<uint64_t>(gxos_exception_stack) + sizeof(gxos_exception_stack)) & ~0x0Full;
#if defined(GXOS_REXX_RECOVERY7_GUARDED_STACK)
    amd64_exception_entry::configure_rexx_exception_ists(
        s_tss,
        reinterpret_cast<uint64_t>(gxos_rexx_general_exception_entry_stack) +
            sizeof(gxos_rexx_general_exception_entry_stack),
        reinterpret_cast<uint64_t>(gxos_rexx_page_fault_emergency_stack) +
            sizeof(gxos_rexx_page_fault_emergency_stack),
        reinterpret_cast<uint64_t>(gxos_rexx_double_fault_emergency_stack) +
            sizeof(gxos_rexx_double_fault_emergency_stack),
        reinterpret_cast<uint64_t>(gxos_rexx_nmi_emergency_stack) +
            sizeof(gxos_rexx_nmi_emergency_stack),
        reinterpret_cast<uint64_t>(gxos_rexx_machine_check_emergency_stack) +
            sizeof(gxos_rexx_machine_check_emergency_stack));
#endif
#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
    initialize_s22r30_irq_stack();
    s_tss.ist2 = (reinterpret_cast<uint64_t>(gxos_s22r30_irq_stack) + sizeof(gxos_s22r30_irq_stack)) & ~0x0Full;
#endif
    set_tss_descriptor(5, reinterpret_cast<uint64_t>(&s_tss), sizeof(TSS64) - 1u);
    s_user_selectors_valid =
        amd64_protected_task::valid_selector_layout() &&
        segment_descriptor_matches(1,
            amd64_protected_task::kKernelCodeAccess,
            amd64_protected_task::kLongCodeFlags) &&
        segment_descriptor_matches(2,
            amd64_protected_task::kKernelDataAccess,
            amd64_protected_task::kLongDataFlags) &&
        segment_descriptor_matches(3,
            amd64_protected_task::kUserDataAccess, 0xC0u) &&
        segment_descriptor_matches(4,
            amd64_protected_task::kUserCodeAccess,
            amd64_protected_task::kLongCodeFlags) &&
        tss_descriptor_matches() &&
        s_tss.iomapBase == sizeof(TSS64);
#else
    // Entry 1: 32-bit code segment (selector 0x08)
    // Access: Present (0x80) | DPL=0 (0x00) | Type=code,exec,read (0x1A) = 0x9A
    // Flags: 32-bit (0x40) | 4K granularity (0x80) = 0xC0
    set_gdt_entry(1, 0, 0xFFFFF, 0x9A, 0xC0);
    
    // Entry 2: 32-bit data segment (selector 0x10)
    // Access: Present (0x80) | DPL=0 (0x00) | Type=data,read,write (0x12) = 0x92
    // Flags: 32-bit (0x40) | 4K granularity (0x80) = 0xC0
    set_gdt_entry(2, 0, 0xFFFFF, 0x92, 0xC0);
#endif
    
    // Load the GDT
    s_gdtPtr.limit = sizeof(s_gdt) - 1;
#if defined(__x86_64__) || defined(_M_X64)
    s_gdtPtr.base = reinterpret_cast<uint64_t>(&s_gdt[0]);
#else
    s_gdtPtr.base = reinterpret_cast<uint32_t>(&s_gdt[0]);
#endif

#if defined(__GNUC__) || defined(__clang__)
#if defined(__x86_64__)
    // 64-bit: Load GDT and reload segment registers
    asm volatile (
        "lgdt %0\n"
        // Reload CS by far jumping to the next instruction
        "pushq $0x08\n"           // Push code segment selector
        "leaq 1f(%%rip), %%rax\n" // Get address of label 1
        "pushq %%rax\n"           // Push target address
        "lretq\n"                 // Far return to reload CS
        "1:\n"
        // Reload data segment registers
        "movw $0x10, %%ax\n"
        "movw %%ax, %%ds\n"
        "movw %%ax, %%es\n"
        "movw %%ax, %%fs\n"
        "movw %%ax, %%gs\n"
        "movw %%ax, %%ss\n"
        : 
        : "m"(s_gdtPtr)
        : "rax", "memory"
    );
#else
    // 32-bit: Load GDT and reload segment registers
    asm volatile (
        "lgdt %0\n"
        // Reload CS via far jump
        "ljmp $0x08, $1f\n"
        "1:\n"
        // Reload data segment registers
        "movw $0x10, %%ax\n"
        "movw %%ax, %%ds\n"
        "movw %%ax, %%es\n"
        "movw %%ax, %%fs\n"
        "movw %%ax, %%gs\n"
        "movw %%ax, %%ss\n"
        : 
        : "m"(s_gdtPtr)
        : "eax", "memory"
    );
#endif
#endif

#if defined(__x86_64__)
    const uint16_t tssSelector = amd64_protected_task::kTssSelector;
    asm volatile ("ltr %0" : : "r"(tssSelector) : "memory");
    uint16_t loadedTaskRegister = 0u;
    asm volatile ("str %0" : "=rm"(loadedTaskRegister));
    s_tss_loaded = loadedTaskRegister == amd64_protected_task::kTssSelector &&
                   s_gdt[5].access == 0x8Bu &&
                   (s_gdtPtr.limit == sizeof(s_gdt) - 1u);
    serial::puts("[GDT] GDT loaded with code/data/TSS entries, segments reloaded\n");
#else
    serial::puts("[GDT] GDT loaded with 3 entries, segments reloaded\n");
#endif
}

// ----------------------------------------------------------------
// PIC helpers
// ----------------------------------------------------------------

static void io_wait()
{
    arch::outb(0x80, 0);
}

static void pic_remap()
{
    arch::outb(kPICMaster,     0x11); io_wait();
    arch::outb(kPICSlave,      0x11); io_wait();
    arch::outb(kPICMasterData, kIRQBase); io_wait();
    arch::outb(kPICSlaveData,  kIRQBase + 8); io_wait();
    arch::outb(kPICMasterData, 0x04); io_wait();
    arch::outb(kPICSlaveData,  0x02); io_wait();
    arch::outb(kPICMasterData, 0x01); io_wait();
    arch::outb(kPICSlaveData,  0x01); io_wait();

    // Mask all IRQs after remap; register_irq() will unmask as needed
    arch::outb(kPICMasterData, 0xFF);
    arch::outb(kPICSlaveData,  0xFF);
}

static void pic_unmask_irq(uint8_t irq)
{
    if (irq < 8) {
        uint8_t mask = arch::inb(kPICMasterData);
        mask &= ~(1 << irq);
        arch::outb(kPICMasterData, mask);
    } else {
        uint8_t mmask = arch::inb(kPICMasterData);
        mmask &= ~(1 << 2);
        arch::outb(kPICMasterData, mmask);

        uint8_t smask = arch::inb(kPICSlaveData);
        smask &= ~(1 << (irq - 8));
        arch::outb(kPICSlaveData, smask);
    }
}

void eoi(uint8_t irq)
{
    if (irq >= 8) {
        arch::outb(kPICSlave, 0x20);
    }
    arch::outb(kPICMaster, 0x20);
}

#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
void get_pic_masks(uint8_t* masterMask, uint8_t* slaveMask)
{
    if (masterMask) *masterMask = arch::inb(kPICMasterData);
    if (slaveMask) *slaveMask = arch::inb(kPICSlaveData);
}

void set_pic_masks(uint8_t masterMask, uint8_t slaveMask)
{
    arch::outb(kPICMasterData, masterMask);
    arch::outb(kPICSlaveData, slaveMask);
}

uint64_t irq0_dispatch_count()
{
    return s_irq0DispatchCount;
}

#endif

// ----------------------------------------------------------------
// IDT helpers
// ----------------------------------------------------------------

#if defined(__x86_64__) || defined(_M_X64)
static void set_idt_entry(int index, uint64_t addr, uint8_t type_attr, uint8_t ist = 0)
{
    s_idt[index].offset_low  = (uint16_t)(addr & 0xFFFF);
    s_idt[index].selector    = 0x08;
    s_idt[index].ist         = ist & 0x07u;
    s_idt[index].type_attr   = type_attr;
    s_idt[index].offset_mid  = (uint16_t)((addr >> 16) & 0xFFFF);
    s_idt[index].offset_high = (uint32_t)((addr >> 32) & 0xFFFFFFFF);
    s_idt[index].reserved    = 0;
}
#else
static void set_idt_entry(int index, uint32_t addr, uint8_t type_attr)
{
    s_idt[index].offset_low  = (uint16_t)(addr & 0xFFFF);
    s_idt[index].selector    = 0x08;
    s_idt[index].zero        = 0;
    s_idt[index].type_attr   = type_attr;
    s_idt[index].offset_high = (uint16_t)((addr >> 16) & 0xFFFF);
}
#endif

// ----------------------------------------------------------------
// Common IRQ dispatch (called from assembly stubs)
// ----------------------------------------------------------------

#if defined(__x86_64__) && defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
extern "C" void irq_dispatch(uint32_t irq_number,
                              const amd64_timer_preemption::InterruptContext* context)
#else
extern "C" void irq_dispatch(uint32_t irq_number)
#endif
{
#if defined(__x86_64__) && defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    // This is the first C-level work on a CPL3 IRQ path. The hook records the
    // outgoing task bases and installs kernel FS/GS requirements before the
    // timer/PIC handlers run.
    if (irq_number == 0u && context &&
        amd64_protected_task::is_user_origin(context->cs)) {
        protected_task::handle_s22r34_irq0_entry(context);
    }
#endif
    static uint32_t irq_total = 0;
    irq_total++;
#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
    if (irq_number == 0u && s_irq0DispatchCount != ~static_cast<uint64_t>(0u)) {
        ++s_irq0DispatchCount;
    }
#endif
    bool logDispatch = irq_total <= 10u;
#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
    if (protected_task::s22r30_preemption_active()) logDispatch = false;
#endif
    if (logDispatch) {
        serial::puts("[IRQ] dispatch irq=");
        serial::put_hex8(static_cast<uint8_t>(irq_number));
        serial::putc('\n');
    }
    if (irq_number < 16 && s_handlers[irq_number]) {
        s_handlers[irq_number]();
    }
    eoi(static_cast<uint8_t>(irq_number));
#if defined(__x86_64__) && defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
    if (irq_number == 0u && context &&
        amd64_protected_task::is_user_origin(context->cs)) {
        protected_task::handle_s22r30_irq0(context);
    }
    if (irq_number == 0u && !s22r30_irq_stack_intact()) {
        serial::puts("[S22R30-SCHED] failure=irq-stack-canary\n");
        arch::disable_interrupts();
        for (;;) arch::halt();
    }
#endif
#if defined(__x86_64__) && defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    if (irq_number == 0u && context &&
        amd64_protected_task::is_user_origin(context->cs)) {
        protected_task::prepare_s22r34_user_return(context);
    }
#endif
}

// ----------------------------------------------------------------
// ISR stubs
// ----------------------------------------------------------------

#if defined(__GNUC__) || defined(__clang__)

#if defined(__x86_64__)

#if defined(GXOS_REXX_RECOVERY7_GUARDED_STACK) && (defined(__MINGW32__) || defined(__MINGW64__) || defined(_WIN64))
#define MAKE_IRQ_STUB(n) extern "C" void irq_stub_##n();
#else
// 64-bit ISR stubs
// The configured IST stack top is 16-byte aligned. A 64-bit stack switch
// pushes SS/RSP/RFLAGS/CS/RIP, then this stub saves volatile GPRs. Align each
// ABI call explicitly and restore the exact interrupted frame pointer.
//
// MinGW uses Microsoft x64 ABI (first arg in RCX)
// Linux/ELF uses System V ABI (first arg in RDI)
#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
#if defined(__MINGW32__) || defined(__MINGW64__) || defined(_WIN64)
// S22R30 diagnostic entry: normalize the no-error IRQ frame, save every GPR,
// and pass the stable frame to C++ using the Microsoft x64 ABI.
#define MAKE_IRQ_STUB(n)                                   \
    extern "C" void irq_stub_##n();                        \
    asm(                                                   \
        ".global irq_stub_" #n "\n"                        \
        "irq_stub_" #n ":\n"                               \
        "    push $0\n"                                    \
        "    push $" #n "+32\n"                            \
        "    push %rax\n"                                  \
        "    push %rcx\n"                                  \
        "    push %rdx\n"                                  \
        "    push %rbx\n"                                  \
        "    push %rbp\n"                                  \
        "    push %rsi\n"                                  \
        "    push %rdi\n"                                  \
        "    push %r8\n"                                   \
        "    push %r9\n"                                   \
        "    push %r10\n"                                  \
        "    push %r11\n"                                  \
        "    push %r12\n"                                  \
        "    push %r13\n"                                  \
        "    push %r14\n"                                  \
        "    push %r15\n"                                  \
        "    mov %rsp, %r12\n"                             \
        "    and $-16, %rsp\n"                             \
        "    sub $32, %rsp\n"                              \
        "    mov $" #n ", %ecx\n"                          \
        "    mov %r12, %rdx\n"                             \
        "    cld\n"                                        \
        "    call irq_dispatch\n"                          \
        "    mov %r12, %rsp\n"                             \
        "    pop %r15\n"                                   \
        "    pop %r14\n"                                   \
        "    pop %r13\n"                                   \
        "    pop %r12\n"                                   \
        "    pop %r11\n"                                   \
        "    pop %r10\n"                                   \
        "    pop %r9\n"                                    \
        "    pop %r8\n"                                    \
        "    pop %rdi\n"                                   \
        "    pop %rsi\n"                                   \
        "    pop %rbp\n"                                   \
        "    pop %rbx\n"                                   \
        "    pop %rdx\n"                                   \
        "    pop %rcx\n"                                   \
        "    pop %rax\n"                                   \
        "    add $16, %rsp\n"                              \
        "    iretq\n"                                      \
    );
#else
// SysV counterpart for hosted AMD64 inspection builds.
#define MAKE_IRQ_STUB(n)                                   \
    extern "C" void irq_stub_##n();                        \
    asm(                                                   \
        ".global irq_stub_" #n "\n"                        \
        "irq_stub_" #n ":\n"                               \
        "    push $0\n"                                    \
        "    push $" #n "+32\n"                            \
        "    push %rax\n"                                  \
        "    push %rcx\n"                                  \
        "    push %rdx\n"                                  \
        "    push %rbx\n"                                  \
        "    push %rbp\n"                                  \
        "    push %rsi\n"                                  \
        "    push %rdi\n"                                  \
        "    push %r8\n"                                   \
        "    push %r9\n"                                   \
        "    push %r10\n"                                  \
        "    push %r11\n"                                  \
        "    push %r12\n"                                  \
        "    push %r13\n"                                  \
        "    push %r14\n"                                  \
        "    push %r15\n"                                  \
        "    mov %rsp, %r12\n"                             \
        "    and $-16, %rsp\n"                             \
        "    mov $" #n ", %edi\n"                          \
        "    mov %r12, %rsi\n"                             \
        "    cld\n"                                        \
        "    call irq_dispatch\n"                          \
        "    mov %r12, %rsp\n"                             \
        "    pop %r15\n"                                   \
        "    pop %r14\n"                                   \
        "    pop %r13\n"                                   \
        "    pop %r12\n"                                   \
        "    pop %r11\n"                                   \
        "    pop %r10\n"                                   \
        "    pop %r9\n"                                    \
        "    pop %r8\n"                                    \
        "    pop %rdi\n"                                   \
        "    pop %rsi\n"                                   \
        "    pop %rbp\n"                                   \
        "    pop %rbx\n"                                   \
        "    pop %rdx\n"                                   \
        "    pop %rcx\n"                                   \
        "    pop %rax\n"                                   \
        "    add $16, %rsp\n"                              \
        "    iretq\n"                                      \
    );
#endif
#elif defined(__MINGW32__) || defined(__MINGW64__) || defined(_WIN64)
// Microsoft x64 ABI: first argument in RCX
#define MAKE_IRQ_STUB(n)                                   \
    extern "C" void irq_stub_##n();                        \
    asm(                                                   \
        ".global irq_stub_" #n "\n"                        \
        "irq_stub_" #n ":\n"                               \
        "    push %rax\n"                                  \
        "    push %rcx\n"                                  \
        "    push %rdx\n"                                  \
        "    push %rsi\n"                                  \
        "    push %rdi\n"                                  \
        "    push %r8\n"                                   \
        "    push %r9\n"                                   \
        "    push %r10\n"                                  \
        "    push %r11\n"                                  \
        "    sub $32, %rsp\n"                              \
        "    mov $" #n ", %ecx\n"                          \
        "    call irq_dispatch\n"                          \
        "    add $32, %rsp\n"                              \
        "    pop %r11\n"                                   \
        "    pop %r10\n"                                   \
        "    pop %r9\n"                                    \
        "    pop %r8\n"                                    \
        "    pop %rdi\n"                                   \
        "    pop %rsi\n"                                   \
        "    pop %rdx\n"                                   \
        "    pop %rcx\n"                                   \
        "    pop %rax\n"                                   \
        "    iretq\n"                                      \
    );
#else
// System V ABI: first argument in RDI
#define MAKE_IRQ_STUB(n)                                   \
    extern "C" void irq_stub_##n();                        \
    asm(                                                   \
        ".global irq_stub_" #n "\n"                        \
        "irq_stub_" #n ":\n"                               \
        "    push %rax\n"                                  \
        "    push %rcx\n"                                  \
        "    push %rdx\n"                                  \
        "    push %rsi\n"                                  \
        "    push %rdi\n"                                  \
        "    push %r8\n"                                   \
        "    push %r9\n"                                   \
        "    push %r10\n"                                  \
        "    push %r11\n"                                  \
        "    push %r12\n"                                  \
        "    mov %rsp, %r12\n"                             \
        "    and $-16, %rsp\n"                             \
        "    mov $" #n ", %edi\n"                          \
        "    call irq_dispatch\n"                          \
        "    mov %r12, %rsp\n"                             \
        "    pop %r12\n"                                   \
        "    pop %r11\n"                                   \
        "    pop %r10\n"                                   \
        "    pop %r9\n"                                    \
        "    pop %r8\n"                                    \
        "    pop %rdi\n"                                   \
        "    pop %rsi\n"                                   \
        "    pop %rdx\n"                                   \
        "    pop %rcx\n"                                   \
        "    pop %rax\n"                                   \
        "    iretq\n"                                      \
    );
#endif

#endif // guarded AMD64 assembly entry

#else // 32-bit

// 32-bit ISR stubs (cdecl: arg on stack)
#define MAKE_IRQ_STUB(n)                                   \
    extern "C" void irq_stub_##n();                        \
    asm(                                                   \
        ".global irq_stub_" #n "\n"                        \
        "irq_stub_" #n ":\n"                               \
        "    pusha\n"                                      \
        "    push $" #n "\n"                                \
        "    call irq_dispatch\n"                           \
        "    add $4, %esp\n"                                \
        "    popa\n"                                       \
        "    iret\n"                                       \
    );

#endif // arch select

MAKE_IRQ_STUB(0)
MAKE_IRQ_STUB(1)
MAKE_IRQ_STUB(2)
MAKE_IRQ_STUB(3)
MAKE_IRQ_STUB(4)
MAKE_IRQ_STUB(5)
MAKE_IRQ_STUB(6)
MAKE_IRQ_STUB(7)
MAKE_IRQ_STUB(8)
MAKE_IRQ_STUB(9)
MAKE_IRQ_STUB(10)
MAKE_IRQ_STUB(11)
MAKE_IRQ_STUB(12)
MAKE_IRQ_STUB(13)
MAKE_IRQ_STUB(14)
MAKE_IRQ_STUB(15)

typedef void (*stub_fn)();
static stub_fn s_stubs[16] = {
    irq_stub_0,  irq_stub_1,  irq_stub_2,  irq_stub_3,
    irq_stub_4,  irq_stub_5,  irq_stub_6,  irq_stub_7,
    irq_stub_8,  irq_stub_9,  irq_stub_10, irq_stub_11,
    irq_stub_12, irq_stub_13, irq_stub_14, irq_stub_15
};

#if defined(__x86_64__)

// Every amd64 CPU exception gets a real IDT target.  The stubs normalize the
// error-code and no-error forms, save all general-purpose registers, and
// switch to the kernel-owned exception stack before entering C++.
#if defined(GXOS_REXX_RECOVERY7_GUARDED_STACK) && (defined(__MINGW32__) || defined(__MINGW64__) || defined(_WIN64))
#define MAKE_EXCEPTION_STUB_NO_ERROR(n) extern "C" void exception_stub_##n();
#define MAKE_EXCEPTION_STUB_WITH_ERROR(n) extern "C" void exception_stub_##n();
#else
#define MAKE_EXCEPTION_STUB_NO_ERROR(n)                    \
    extern "C" void exception_stub_##n();                 \
    asm(                                                    \
        ".intel_syntax noprefix\n"                       \
        ".global exception_stub_" #n "\n"                 \
        "exception_stub_" #n ":\n"                      \
        "    push 0\n"                                    \
        "    push " #n "\n"                                \
        "    push r15\n"                                   \
        "    push r14\n"                                   \
        "    push r13\n"                                   \
        "    push r12\n"                                   \
        "    push r11\n"                                   \
        "    push r10\n"                                   \
        "    push r9\n"                                    \
        "    push r8\n"                                    \
        "    push rdi\n"                                   \
        "    push rsi\n"                                   \
        "    push rbp\n"                                   \
        "    push rbx\n"                                   \
        "    push rdx\n"                                   \
        "    push rcx\n"                                   \
        "    push rax\n"                                   \
        "    mov r12, rsp\n"                               \
        "    xor eax, eax\n"                               \
        "    mov edx, 1\n"                                 \
        "    lock cmpxchg DWORD PTR [rip + gxos_exception_dispatch_active], edx\n" \
        "    jnz .nested_exception_fatal_" #n "\n"        \
        "    lea rsp, [rip + gxos_exception_stack + 16384]\n" \
        "    and rsp, -16\n"                               \
        "    sub rsp, 32\n"                                \
        "    mov rcx, r12\n"                               \
        "    call gxos_native_exception_dispatch\n"         \
        "    add rsp, 32\n"                                \
        "    mov DWORD PTR [rip + gxos_exception_dispatch_active], 0\n" \
        "    test rax, rax\n"                              \
        "    jz .exception_return_" #n "\n"                 \
        "    cmp rax, 2\n"                                \
        "    je .protected_task_recover_" #n "\n"          \
        "    jmp .native_exception_recover_" #n "\n"       \
        ".exception_return_" #n ":\n"                    \
        "    mov rsp, r12\n"                               \
        "    pop rax\n"                                   \
        "    pop rcx\n"                                   \
        "    pop rdx\n"                                   \
        "    pop rbx\n"                                   \
        "    pop rbp\n"                                   \
        "    pop rsi\n"                                   \
        "    pop rdi\n"                                   \
        "    pop r8\n"                                    \
        "    pop r9\n"                                    \
        "    pop r10\n"                                   \
        "    pop r11\n"                                   \
        "    pop r12\n"                                   \
        "    pop r13\n"                                   \
        "    pop r14\n"                                   \
        "    pop r15\n"                                   \
        "    add rsp, 16\n"                                \
        "    iretq\n"                                      \
        ".native_exception_recover_" #n ":\n"             \
        "    mov rsp, [rip + gxos_native_fault_recovery_rsp]\n" \
        "    jmp [rip + gxos_native_fault_recovery_rip]\n"   \
        ".protected_task_recover_" #n ":\n"              \
        "    mov rsp, [rip + gxos_protected_task_kernel_resume_rsp]\n" \
        "    mov ax, 0x10\n"                              \
        "    mov ds, ax\n"                                \
        "    mov es, ax\n"                                \
        "    mov fs, ax\n"                                \
        "    mov gs, ax\n"                                \
        "    mov ecx, 0xC0000100\n"                       \
        "    mov rax, [rip + gxos_protected_task_kernel_fs_base]\n" \
        "    mov rdx, rax\n"                              \
        "    shr rdx, 32\n"                               \
        "    wrmsr\n"                                     \
        "    mov ecx, 0xC0000101\n"                       \
        "    mov rax, [rip + gxos_protected_task_kernel_gs_base]\n" \
        "    mov rdx, rax\n"                              \
        "    shr rdx, 32\n"                               \
        "    wrmsr\n"                                     \
        "    push QWORD PTR [rip + gxos_protected_task_kernel_resume_rflags]\n" \
        "    popfq\n"                                     \
        "    jmp QWORD PTR [rip + gxos_protected_task_kernel_resume_rip]\n" \
        ".nested_exception_fatal_" #n ":\n"              \
        "    mov rax, [r12 + 120]\n"                     \
        "    mov [rip + gxos_exception_nested_vector], rax\n" \
        "    mov rax, [r12 + 128]\n"                     \
        "    mov [rip + gxos_exception_nested_error], rax\n" \
        "    mov rax, [r12 + 136]\n"                     \
        "    mov [rip + gxos_exception_nested_rip], rax\n" \
        "    mov rax, [r12 + 144]\n"                     \
        "    mov [rip + gxos_exception_nested_cs], rax\n" \
        "    cli\n"                                       \
        ".nested_exception_halt_" #n ":\n"               \
        "    hlt\n"                                       \
        "    jmp .nested_exception_halt_" #n "\n"         \
        ".att_syntax prefix\n"                            \
    );

#define MAKE_EXCEPTION_STUB_WITH_ERROR(n)                  \
    extern "C" void exception_stub_##n();                 \
    asm(                                                    \
        ".intel_syntax noprefix\n"                       \
        ".global exception_stub_" #n "\n"                 \
        "exception_stub_" #n ":\n"                      \
        "    push " #n "\n"                                \
        "    push r15\n"                                   \
        "    push r14\n"                                   \
        "    push r13\n"                                   \
        "    push r12\n"                                   \
        "    push r11\n"                                   \
        "    push r10\n"                                   \
        "    push r9\n"                                    \
        "    push r8\n"                                    \
        "    push rdi\n"                                   \
        "    push rsi\n"                                   \
        "    push rbp\n"                                   \
        "    push rbx\n"                                   \
        "    push rdx\n"                                   \
        "    push rcx\n"                                   \
        "    push rax\n"                                   \
        "    mov r12, rsp\n"                               \
        "    xor eax, eax\n"                               \
        "    mov edx, 1\n"                                 \
        "    lock cmpxchg DWORD PTR [rip + gxos_exception_dispatch_active], edx\n" \
        "    jnz .nested_exception_fatal_" #n "\n"        \
        "    lea rsp, [rip + gxos_exception_stack + 16384]\n" \
        "    and rsp, -16\n"                               \
        "    sub rsp, 32\n"                                \
        "    mov rcx, r12\n"                               \
        "    call gxos_native_exception_dispatch\n"         \
        "    add rsp, 32\n"                                \
        "    mov DWORD PTR [rip + gxos_exception_dispatch_active], 0\n" \
        "    test rax, rax\n"                              \
        "    jz .exception_return_" #n "\n"                 \
        "    cmp rax, 2\n"                                \
        "    je .protected_task_recover_" #n "\n"          \
        "    jmp .native_exception_recover_" #n "\n"       \
        ".exception_return_" #n ":\n"                    \
        "    mov rsp, r12\n"                               \
        "    pop rax\n"                                   \
        "    pop rcx\n"                                   \
        "    pop rdx\n"                                   \
        "    pop rbx\n"                                   \
        "    pop rbp\n"                                   \
        "    pop rsi\n"                                   \
        "    pop rdi\n"                                   \
        "    pop r8\n"                                    \
        "    pop r9\n"                                    \
        "    pop r10\n"                                   \
        "    pop r11\n"                                   \
        "    pop r12\n"                                   \
        "    pop r13\n"                                   \
        "    pop r14\n"                                   \
        "    pop r15\n"                                   \
        "    add rsp, 16\n"                                \
        "    iretq\n"                                      \
        ".native_exception_recover_" #n ":\n"             \
        "    mov rsp, [rip + gxos_native_fault_recovery_rsp]\n" \
        "    jmp [rip + gxos_native_fault_recovery_rip]\n"   \
        ".protected_task_recover_" #n ":\n"              \
        "    mov rsp, [rip + gxos_protected_task_kernel_resume_rsp]\n" \
        "    mov ax, 0x10\n"                              \
        "    mov ds, ax\n"                                \
        "    mov es, ax\n"                                \
        "    mov fs, ax\n"                                \
        "    mov gs, ax\n"                                \
        "    mov ecx, 0xC0000100\n"                       \
        "    mov rax, [rip + gxos_protected_task_kernel_fs_base]\n" \
        "    mov rdx, rax\n"                              \
        "    shr rdx, 32\n"                               \
        "    wrmsr\n"                                     \
        "    mov ecx, 0xC0000101\n"                       \
        "    mov rax, [rip + gxos_protected_task_kernel_gs_base]\n" \
        "    mov rdx, rax\n"                              \
        "    shr rdx, 32\n"                               \
        "    wrmsr\n"                                     \
        "    push QWORD PTR [rip + gxos_protected_task_kernel_resume_rflags]\n" \
        "    popfq\n"                                     \
        "    jmp QWORD PTR [rip + gxos_protected_task_kernel_resume_rip]\n" \
        ".nested_exception_fatal_" #n ":\n"              \
        "    mov rax, [r12 + 120]\n"                     \
        "    mov [rip + gxos_exception_nested_vector], rax\n" \
        "    mov rax, [r12 + 128]\n"                     \
        "    mov [rip + gxos_exception_nested_error], rax\n" \
        "    mov rax, [r12 + 136]\n"                     \
        "    mov [rip + gxos_exception_nested_rip], rax\n" \
        "    mov rax, [r12 + 144]\n"                     \
        "    mov [rip + gxos_exception_nested_cs], rax\n" \
        "    cli\n"                                       \
        ".nested_exception_halt_" #n ":\n"               \
        "    hlt\n"                                       \
        "    jmp .nested_exception_halt_" #n "\n"         \
        ".att_syntax prefix\n"                            \
    );

#endif // guarded AMD64 assembly entry

MAKE_EXCEPTION_STUB_NO_ERROR(0)
MAKE_EXCEPTION_STUB_NO_ERROR(1)
MAKE_EXCEPTION_STUB_NO_ERROR(2)
MAKE_EXCEPTION_STUB_NO_ERROR(3)
MAKE_EXCEPTION_STUB_NO_ERROR(4)
MAKE_EXCEPTION_STUB_NO_ERROR(5)
MAKE_EXCEPTION_STUB_NO_ERROR(6)
MAKE_EXCEPTION_STUB_NO_ERROR(7)
MAKE_EXCEPTION_STUB_WITH_ERROR(8)
MAKE_EXCEPTION_STUB_NO_ERROR(9)
MAKE_EXCEPTION_STUB_WITH_ERROR(10)
MAKE_EXCEPTION_STUB_WITH_ERROR(11)
MAKE_EXCEPTION_STUB_WITH_ERROR(12)
MAKE_EXCEPTION_STUB_WITH_ERROR(13)
MAKE_EXCEPTION_STUB_WITH_ERROR(14)
MAKE_EXCEPTION_STUB_NO_ERROR(15)
MAKE_EXCEPTION_STUB_NO_ERROR(16) // #MF has no hardware error code.
MAKE_EXCEPTION_STUB_WITH_ERROR(17)
MAKE_EXCEPTION_STUB_NO_ERROR(18)
MAKE_EXCEPTION_STUB_NO_ERROR(19)
MAKE_EXCEPTION_STUB_NO_ERROR(20)
MAKE_EXCEPTION_STUB_WITH_ERROR(21)
MAKE_EXCEPTION_STUB_NO_ERROR(22)
MAKE_EXCEPTION_STUB_NO_ERROR(23)
MAKE_EXCEPTION_STUB_NO_ERROR(24)
MAKE_EXCEPTION_STUB_NO_ERROR(25)
MAKE_EXCEPTION_STUB_NO_ERROR(26)
MAKE_EXCEPTION_STUB_NO_ERROR(27)
MAKE_EXCEPTION_STUB_NO_ERROR(28)
MAKE_EXCEPTION_STUB_WITH_ERROR(29)
MAKE_EXCEPTION_STUB_WITH_ERROR(30)
MAKE_EXCEPTION_STUB_NO_ERROR(31)

typedef void (*exception_stub_fn)();
static exception_stub_fn s_exception_stubs[32] = {
    exception_stub_0,  exception_stub_1,  exception_stub_2,  exception_stub_3,
    exception_stub_4,  exception_stub_5,  exception_stub_6,  exception_stub_7,
    exception_stub_8,  exception_stub_9,  exception_stub_10, exception_stub_11,
    exception_stub_12, exception_stub_13, exception_stub_14, exception_stub_15,
    exception_stub_16, exception_stub_17, exception_stub_18, exception_stub_19,
    exception_stub_20, exception_stub_21, exception_stub_22, exception_stub_23,
    exception_stub_24, exception_stub_25, exception_stub_26, exception_stub_27,
    exception_stub_28, exception_stub_29, exception_stub_30, exception_stub_31
};

#endif // defined(__x86_64__)

static void load_idt()
{
    s_idtPtr.limit = sizeof(s_idt) - 1;
#if defined(__x86_64__)
    s_idtPtr.base  = reinterpret_cast<uint64_t>(&s_idt[0]);
#else
    s_idtPtr.base  = reinterpret_cast<uint32_t>(&s_idt[0]);
#endif
    asm volatile ("lidt %0" : : "m"(s_idtPtr));
}

#elif defined(_MSC_VER)

// MSVC: Windows-hosted dev builds don't need a real IDT
// (mouse is via Win32 WndProc). For bare-metal MSVC builds,
// link a NASM-assembled ISR trampoline object.

static void irq_stub_placeholder() {}
typedef void (*stub_fn)();
static stub_fn s_stubs[16] = {
    irq_stub_placeholder, irq_stub_placeholder, irq_stub_placeholder, irq_stub_placeholder,
    irq_stub_placeholder, irq_stub_placeholder, irq_stub_placeholder, irq_stub_placeholder,
    irq_stub_placeholder, irq_stub_placeholder, irq_stub_placeholder, irq_stub_placeholder,
    irq_stub_placeholder, irq_stub_placeholder, irq_stub_placeholder, irq_stub_placeholder
};

static void load_idt()
{
    s_idtPtr.limit = sizeof(s_idt) - 1;
#if defined(_M_X64)
    s_idtPtr.base  = reinterpret_cast<uint64_t>(&s_idt[0]);
#else
    s_idtPtr.base  = reinterpret_cast<uint32_t>(&s_idt[0]);
#endif
    (void)s_idtPtr;
}

#endif

// ----------------------------------------------------------------
// Public API  (x86 / amd64)
// ----------------------------------------------------------------

#if defined(GXOS_REXX_RECOVERY9_NATIVE_DIAGNOSTIC)
#include "rexx_recovery9_diagnostic.inc"
#endif

void init()
{
    // CRITICAL: Set up our own GDT first, before any interrupt handling.
    // The UEFI-provided GDT may not be accessible after ExitBootServices
    // or may not be mapped in the kernel's page tables.
    gdt_init();

    for (int i = 0; i < kIDTSize; ++i) {
        set_idt_entry(i, 0, 0);
    }

#if defined(__x86_64__)
    for (int i = 0; i < 32; ++i) {
#if defined(GXOS_REXX_RECOVERY7_GUARDED_STACK)
        const uint8_t exceptionIst =
            amd64_exception_entry::ist_for_exception_vector(static_cast<uint32_t>(i));
        set_idt_entry(i, reinterpret_cast<uint64_t>(s_exception_stubs[i]),
                      0x8E, exceptionIst);
#else
        set_idt_entry(i, reinterpret_cast<uint64_t>(s_exception_stubs[i]), 0x8E);
#endif
    }
#endif

    pic_remap();

    for (int i = 0; i < 16; ++i) {
#if defined(__x86_64__) || defined(_M_X64)
#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
        const uint8_t irqIst = i == 0 ? 2u : 1u;
#else
        const uint8_t irqIst = 1u;
#endif
        set_idt_entry(kIRQBase + i,
                      reinterpret_cast<uint64_t>(s_stubs[i]),
                      0x8E, irqIst);
#else
        set_idt_entry(kIRQBase + i,
                      reinterpret_cast<uint32_t>(s_stubs[i]),
                      0x8E);
#endif
    }

#if defined(__x86_64__) && defined(GXOS_ENABLE_CPL3_DIAGNOSTIC)
    set_idt_entry(0x80, reinterpret_cast<uint64_t>(gxos_amd64_user_exit_stub),
                  0xEE); // Present, DPL3, 64-bit interrupt gate.
    s_user_exit_gate_valid = s_idt[0x80].selector ==
            amd64_protected_task::kKernelCodeSelector &&
        s_idt[0x80].ist == 0u && s_idt[0x80].type_attr == 0xEEu &&
        s_idt[0x80].reserved == 0u &&
        s_idt[0x80].offset_low ==
            static_cast<uint16_t>(reinterpret_cast<uintptr_t>(gxos_amd64_user_exit_stub)) &&
        s_idt[0x80].offset_mid == static_cast<uint16_t>(
            reinterpret_cast<uintptr_t>(gxos_amd64_user_exit_stub) >> 16) &&
        s_idt[0x80].offset_high == static_cast<uint32_t>(
            reinterpret_cast<uintptr_t>(gxos_amd64_user_exit_stub) >> 32);
#endif

#if defined(__x86_64__) && defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    // The diagnostic-only gate deliberately has IST=0. A CPL3 INT therefore
    // consumes the active task's TSS.RSP0 stack and returns to the same task.
    set_idt_entry(0x81, reinterpret_cast<uint64_t>(gxos_amd64_entry_probe_stub),
                  0xEE, 0u);
    s_entry_probe_gate_valid = s_idt[0x81].selector ==
            amd64_protected_task::kKernelCodeSelector &&
        s_idt[0x81].ist == 0u && s_idt[0x81].type_attr == 0xEEu &&
        s_idt[0x81].reserved == 0u &&
        s_idt[0x81].offset_low == static_cast<uint16_t>(
            reinterpret_cast<uintptr_t>(gxos_amd64_entry_probe_stub)) &&
        s_idt[0x81].offset_mid == static_cast<uint16_t>(
            reinterpret_cast<uintptr_t>(gxos_amd64_entry_probe_stub) >> 16) &&
        s_idt[0x81].offset_high == static_cast<uint32_t>(
            reinterpret_cast<uintptr_t>(gxos_amd64_entry_probe_stub) >> 32);
#endif

    load_idt();
    arch::enable_interrupts();

    serial::puts("[IRQ] IDT loaded, PIC remapped, interrupts enabled\n");
    serial::puts("[IRQ] Master PIC mask: 0x");
    serial::put_hex8(arch::inb(kPICMasterData));
    serial::puts(" Slave PIC mask: 0x");
    serial::put_hex8(arch::inb(kPICSlaveData));
    serial::putc('\n');
}

void register_irq(uint8_t irq, irq_handler_t handler)
{
    serial::puts("[IRQ] register_irq called for IRQ ");
    serial::put_hex8(irq);
    serial::putc('\n');
    
    if (irq < 16) {
        s_handlers[irq] = handler;
        serial::puts("[IRQ] Handler stored, unmasking...\n");
        pic_unmask_irq(irq);
        serial::puts("[IRQ] Registered and unmasked IRQ ");
        serial::put_hex8(irq);
        serial::puts(" Master mask: 0x");
        serial::put_hex8(arch::inb(kPICMasterData));
        serial::puts(" Slave mask: 0x");
        serial::put_hex8(arch::inb(kPICSlaveData));
        serial::putc('\n');
    }
}

bool set_user_entry_stack(uint64_t stackBase, uint64_t stackBytes)
{
#if defined(__x86_64__)
    const uint64_t expectedBase =
        reinterpret_cast<uintptr_t>(gxos_amd64_user_entry_stack_bottom);
    const uint64_t expectedTop =
        reinterpret_cast<uintptr_t>(gxos_amd64_user_entry_stack_top);
    if (!s_user_selectors_valid || !s_tss_loaded || expectedTop <= expectedBase ||
        stackBase != expectedBase || stackBytes != expectedTop - expectedBase ||
        (expectedBase & 0xFu) != 0u || (expectedTop & 0xFu) != 0u ||
        stackBytes < 4096u) {
        return false;
    }
    uint64_t flags = 0u;
    asm volatile("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    s_tss.rsp0 = expectedTop;
    s_user_entry_stack_base = expectedBase;
    s_user_entry_stack_bytes = expectedTop - expectedBase;
    s_user_entry_stack_identity = 0u;
    s_user_entry_stack_generation = 0u;
    const bool valid = s_tss.rsp0 == expectedTop;
    if ((flags & (1ull << 9)) != 0u) asm volatile("sti" : : : "memory");
    return valid;
#else
    (void)stackBase;
    (void)stackBytes;
    return false;
#endif
}

bool set_user_entry_stack_for_task(uint64_t stackBase, uint64_t stackBytes,
                                   uint32_t identity, uint32_t generation)
{
#if defined(__x86_64__) && defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    if (!s_user_selectors_valid || !s_tss_loaded || identity == 0u || generation == 0u ||
        stackBase == 0u || stackBytes < 4096u || (stackBase & 0xFu) != 0u ||
        (stackBytes & 0xFu) != 0u ||
        stackBase > ~static_cast<uint64_t>(0u) - stackBytes ||
        !kernel::amd64_extended_state::canonical_address(stackBase) ||
        !kernel::amd64_extended_state::canonical_address(stackBase + stackBytes)) {
        return false;
    }
    uint64_t flags = 0u;
    asm volatile("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    s_tss.rsp0 = stackBase + stackBytes;
    s_user_entry_stack_base = stackBase;
    s_user_entry_stack_bytes = stackBytes;
    s_user_entry_stack_identity = identity;
    s_user_entry_stack_generation = generation;
    const bool valid = s_tss.rsp0 == stackBase + stackBytes &&
        s_user_entry_stack_identity == identity &&
        s_user_entry_stack_generation == generation;
    if ((flags & (1ull << 9)) != 0u) asm volatile("sti" : : : "memory");
    return valid;
#else
    (void)stackBase;
    (void)stackBytes;
    (void)identity;
    (void)generation;
    return false;
#endif
}

bool set_kernel_fallback_entry_stack()
{
#if defined(__x86_64__)
    const uint64_t base = reinterpret_cast<uintptr_t>(gxos_amd64_user_entry_stack_bottom);
    const uint64_t top = reinterpret_cast<uintptr_t>(gxos_amd64_user_entry_stack_top);
    if (!s_user_selectors_valid || !s_tss_loaded || top <= base ||
        (base & 0xFu) != 0u || (top & 0xFu) != 0u) return false;
    uint64_t flags = 0u;
    asm volatile("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    s_tss.rsp0 = top;
    s_user_entry_stack_base = base;
    s_user_entry_stack_bytes = top - base;
    s_user_entry_stack_identity = 0u;
    s_user_entry_stack_generation = 0u;
    const bool valid = s_tss.rsp0 == top;
    if ((flags & (1ull << 9)) != 0u) asm volatile("sti" : : : "memory");
    return valid;
#else
    return false;
#endif
}

bool current_user_entry_stack(uint64_t* stackBase, uint64_t* stackBytes,
                              uint64_t* rsp0, uint32_t* identity,
                              uint32_t* generation)
{
#if defined(__x86_64__)
    if (!s_user_selectors_valid || !s_tss_loaded || !stackBase || !stackBytes ||
        !rsp0 || !identity || !generation || s_user_entry_stack_bytes == 0u) return false;
    *stackBase = s_user_entry_stack_base;
    *stackBytes = s_user_entry_stack_bytes;
    *rsp0 = s_tss.rsp0;
    *identity = s_user_entry_stack_identity;
    *generation = s_user_entry_stack_generation;
    return *rsp0 == *stackBase + *stackBytes;
#else
    (void)stackBase;
    (void)stackBytes;
    (void)rsp0;
    (void)identity;
    (void)generation;
    return false;
#endif
}

bool user_selectors_valid()
{
#if defined(__x86_64__)
    return s_user_selectors_valid && s_tss_loaded;
#else
    return false;
#endif
}

bool user_exit_gate_valid()
{
#if defined(__x86_64__) && defined(GXOS_ENABLE_CPL3_DIAGNOSTIC)
    return s_user_exit_gate_valid && user_selectors_valid();
#else
    return false;
#endif
}

bool user_entry_probe_gate_valid()
{
#if defined(__x86_64__) && defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
    return s_entry_probe_gate_valid && user_selectors_valid();
#else
    return false;
#endif
}

#else // !ARCH_HAS_PIC_8259

// ================================================================
// Non-x86 implementation  —  SPARC / SPARC64 / generic stub
// ================================================================

static irq_handler_t s_handlers[16] = { 0 };

void eoi(uint8_t irq)
{
#if defined(ARCH_SPARC)
    arch::slavio_eoi(static_cast<uint32_t>(irq));
#elif defined(ARCH_SPARC64)
    arch::pci_eoi(static_cast<uint32_t>(irq));
#else
    (void)irq;
#endif
}

void init()
{
    arch::enable_interrupts();
}

void register_irq(uint8_t irq, irq_handler_t handler)
{
    if (irq >= 16) return;
    s_handlers[irq] = handler;
#if defined(ARCH_SPARC)
    arch::slavio_irq_enable(static_cast<uint32_t>(irq));
#elif defined(ARCH_SPARC64)
    arch::pci_irq_enable(static_cast<uint32_t>(irq));
#else
    (void)irq;
    (void)handler;
#endif
}

// C-linkage dispatch called from boot.s (SPARC v8)
extern "C" void sparc_irq_dispatch(uint32_t irq_index)
{
    uint32_t irq = irq_index + 1;
    if (irq < 16 && s_handlers[irq]) {
        s_handlers[irq]();
    }
    eoi(static_cast<uint8_t>(irq));
}

// C-linkage dispatch called from boot.s (SPARC v9)
// tt_value is the raw trap type (0x41..0x4F for IRQ 1..15)
extern "C" void sparc64_irq_dispatch(uint64_t tt_value)
{
    uint32_t irq = static_cast<uint32_t>(tt_value) - 0x40u;
    if (irq >= 1 && irq < 16 && s_handlers[irq]) {
        s_handlers[irq]();
    }
    eoi(static_cast<uint8_t>(irq));
}

#endif // ARCH_HAS_PIC_8259

} // namespace interrupts
} // namespace kernel
