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
#include "include/kernel/pic8259.h"
#include "include/kernel/arch.h"
#include "include/kernel/native_elf_fault.h"
#include "include/kernel/serial_debug.h"
#include "include/kernel/amd64_protected_task_contract.h"

#if defined(__x86_64__) || defined(_M_X64)
#include "../arch/amd64/include/arch/interrupt_stacks.h"
#include "include/kernel/amd64_guard_pages.h"
#endif

#if defined(GXOS_ENABLE_STACK_ISOLATION_DIAGNOSTIC) && !defined(GXOS_ENABLE_EXCEPTION_ENTRY_DIAGNOSTIC)
#error "STACK_ISOLATION_DIAGNOSTIC requires EXCEPTION_ENTRY_DIAGNOSTIC=1"
#endif

#if defined(GXOS_ENABLE_BSP_APIC_BASE_PROBE_DIAGNOSTIC)
#include "arch/bsp_apic_base_probe.h"
#include "arch/bsp_xapic_admission.h"
#include "../../guideXOSBootLoader/bootinfo_acpi.h"
#endif

namespace kernel {
namespace interrupts {

#if defined(__x86_64__)
extern "C" void gxos_amd64_user_exit_stub();
extern "C" uint8_t gxos_amd64_user_entry_stack_bottom[];
extern "C" uint8_t gxos_amd64_user_entry_stack_top[];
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
static bool s_user_exit_gate_valid = false;
#else
// GDT: 3 entries - null, code, data
static GDTEntry s_gdt[3];
#endif
static GDTPtr   s_gdtPtr;

static IDTEntry s_idt[kIDTSize];
static IDTPtr   s_idtPtr;
static irq_handler_t s_handlers[16] = { 0 };

#if defined(GXOS_ENABLE_BSP_APIC_BASE_PROBE_DIAGNOSTIC)
using arch::amd64::ApicBaseProbeStatus;
static_assert(sizeof(IDTEntry) == 16 && sizeof(IDTPtr) == 10, "AMD64 probe IDT layout");
static_assert(__builtin_offsetof(TSS64, ist2) == 44 && __builtin_offsetof(TSS64, ist3) == 52,
              "AMD64 probe emergency IST layout");
static_assert(amd64_protected_task::kKernelCodeSelector == 0x08 &&
              amd64_protected_task::kKernelDataSelector == 0x10, "AMD64 probe fixup selectors");
extern "C" ApicBaseProbeStatus gxos_amd64_read_boot_apic_base(
    uint64_t* value, const IDTPtr* probe_idt, const IDTPtr* kernel_idt, uint32_t msr_index);
extern "C" void gxos_amd64_apic_base_gp();
extern "C" void gxos_amd64_apic_base_emergency_stop();
#if defined(GXOS_ENABLE_BSP_APIC_BASE_GP_QUALIFICATION_DIAGNOSTIC)
struct ApicBaseGpEvidence {
    uint64_t vector;
    uint64_t error_code;
    uint64_t instruction_rip;
    uint64_t cs;
    uint64_t rflags;
    uint64_t rsp;
    uint64_t ss;
    uint64_t continuation_rip;
    uint64_t continuation_reached;
    // Bit 0: RSP at the continuation equals the armed RSP. Bit 1: R11D still
    // holds the armed index. Bit 2: ECX still holds the armed index.
    uint64_t continuation_integrity;
};
static_assert(sizeof(ApicBaseGpEvidence) == 80, "AMD64 GP evidence layout");
constexpr uint64_t kApicBaseContinuationIntegrityAll = 0x7;
extern "C" volatile ApicBaseGpEvidence gxos_amd64_apic_base_gp_evidence;
extern "C" volatile uint64_t apic_base_probe_rsp;
extern "C" volatile uint32_t apic_base_probe_msr;
extern "C" void gxos_amd64_apic_base_rdmsr();
extern "C" void gxos_amd64_apic_base_fault();
#endif
// CPU7C2: the temporary IDT's NMI and #DF gates select IST2 and IST3, which
// are now the live NMI and #DF stacks (arch/interrupt_stacks.h). The live
// gates for those vectors are not reachable while this IDT is loaded, and the
// emergency stop uses no stack, so the stacks are never shared in time.
static IDTEntry s_apic_probe_idt[kIDTSize];
#endif

#if defined(__x86_64__) || defined(_M_X64)
namespace istack = kernel::arch::amd64::interrupt_stacks;
static uint64_t s_published_ist[7] = {};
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
    // CPU7C2: validate the linked interrupt stacks, write their canaries and
    // publish IST1 (PIC), IST2 (NMI), IST3 (#DF) and IST4 (#MC) before LTR.
    // No IDT gate exists yet. An invalid layout fail-stops here, with
    // interrupts still disabled, rather than running on overlapping stacks.
#if defined(__x86_64__)
    if (!istack::prepare_and_publish(s_published_ist)) {
        asm volatile("cli");
        for (;;) arch::halt();
    }
    s_tss.ist1 = s_published_ist[0];
    s_tss.ist2 = s_published_ist[1];
    s_tss.ist3 = s_published_ist[2];
    s_tss.ist4 = s_published_ist[3];
    s_tss.ist5 = s_published_ist[4];
    s_tss.ist6 = s_published_ist[5];
    s_tss.ist7 = s_published_ist[6];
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

// CPU7C3: kernel/core/include/kernel/pic8259.h owns the ICW sequence and
// every PIC command-port write (EOI, OCW3). This is its real port I/O.
namespace {
struct PicPortIo {
    void out8(uint16_t port, uint8_t value) { arch::outb(port, value); }
    uint8_t in8(uint16_t port) { return arch::inb(port); }
};
} // namespace

static_assert(kPICMaster == pic8259::kMasterCommand && kPICSlave == pic8259::kSlaveCommand &&
              kPICMasterData == pic8259::kMasterData && kPICSlaveData == pic8259::kSlaveData &&
              kIRQBase == pic8259::kVectorBase, "interrupts.cpp and pic8259.h disagree on the PIC layout");

static void pic_remap()
{
    // ICW1-ICW4 as before CPU7C3, then mask all IRQs; register_irq() unmasks.
    PicPortIo io;
    pic8259::program(io);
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

// CPU7C3: there is no public PIC EOI. irq_dispatch (through
// pic8259::dispatch) acknowledges every PIC IRQ exactly once; device
// handlers only clear their own device's interrupt condition.

// ----------------------------------------------------------------
// IDT helpers
// ----------------------------------------------------------------

#if defined(__x86_64__) || defined(_M_X64)
#if defined(GXOS_ENABLE_BSP_APIC_BASE_PROBE_DIAGNOSTIC)
static void set_idt_entry(int index, uint64_t addr, uint8_t type_attr, uint8_t ist = 0,
                          IDTEntry* idt = s_idt)
#else
static void set_idt_entry(int index, uint64_t addr, uint8_t type_attr, uint8_t ist = 0)
#endif
{
#if !defined(GXOS_ENABLE_BSP_APIC_BASE_PROBE_DIAGNOSTIC)
    auto* idt = s_idt;
#endif
    idt[index].offset_low  = (uint16_t)(addr & 0xFFFF);
    idt[index].selector    = 0x08;
    idt[index].ist         = ist & 0x07u;
    idt[index].type_attr   = type_attr;
    idt[index].offset_mid  = (uint16_t)((addr >> 16) & 0xFFFF);
    idt[index].offset_high = (uint32_t)((addr >> 32) & 0xFFFFFFFF);
    idt[index].reserved    = 0;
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

#if defined(GXOS_ENABLE_STACK_ISOLATION_DIAGNOSTIC)
static void cpu7c2_irq_probe(uint32_t irq_number);
static volatile bool s_cpu7c2_irq_probe_pending = false;
#endif

// CPU7C3 acknowledgment accounting. Written only by irq_dispatch (IF=0,
// single BSP, never nested); read through pic_ack_counters().
static pic8259::AckCounters s_pic_ack = {};

#if defined(GXOS_ENABLE_PIC_ACK_DIAGNOSTIC)
static void cpu7c3_report_counters(const char* when);
#endif

namespace {
// The kernel side of pic8259::dispatch: real port I/O plus the CPU7C2
// dispatch-ownership guard around it.
struct PicDispatchPlatform : PicPortIo {
    void enter(uint32_t irq_number)
    {
#if defined(__x86_64__)
        // CPU7C2: PIC stubs run on IST1 (the IRQ stack), which the CPU reloads
        // on every entry. Interrupt gates keep IF clear for the whole dispatch,
        // so a second IRQ cannot arrive; if one ever did, its frame has already
        // overwritten this one and the only safe outcome is a fail-stop.
        if (gxos_amd64_irq_depth != 0) gxos_amd64_irq_nesting_fatal(irq_number, 0);
        gxos_amd64_irq_depth = 1;
#endif
#if defined(GXOS_ENABLE_STACK_ISOLATION_DIAGNOSTIC)
        if (irq_number == 0 && s_cpu7c2_irq_probe_pending) {
            s_cpu7c2_irq_probe_pending = false;
            cpu7c2_irq_probe(irq_number);
        }
#endif
        static uint32_t irq_total = 0;
        irq_total++;
        if (irq_total <= 10) {
            serial::puts("[IRQ] dispatch irq=");
            serial::put_hex8(static_cast<uint8_t>(irq_number));
            serial::putc('\n');
        }
    }

    void leave(uint32_t irq_number, pic8259::IrqClass cls)
    {
        // Bounded log: the first four spurious or invalid dispatches of each kind.
        if (cls != pic8259::IrqClass::Genuine) {
            const uint32_t seen = cls == pic8259::IrqClass::SpuriousMaster ? s_pic_ack.spurious_master
                                : cls == pic8259::IrqClass::SpuriousSlave  ? s_pic_ack.spurious_slave
                                                                           : s_pic_ack.invalid;
            if (seen <= 4u) {
                serial::puts(cls == pic8259::IrqClass::Invalid ? "[IRQ] invalid irq=0x"
                                                               : "[IRQ] spurious irq=0x");
                serial::put_hex32(irq_number);
                if (cls != pic8259::IrqClass::Invalid) {
                    serial::puts(" isr=0x");
                    serial::put_hex8(cls == pic8259::IrqClass::SpuriousSlave ? s_pic_ack.last_slave_isr
                                                                             : s_pic_ack.last_master_isr);
                }
                serial::puts(" handler=skipped eoi=");
                serial::puts(cls == pic8259::IrqClass::SpuriousSlave ? "master-cascade" : "none");
                serial::puts(" count=0x");
                serial::put_hex32(seen);
                serial::putc('\n');
            }
        }
#if defined(GXOS_ENABLE_PIC_ACK_DIAGNOSTIC)
        if (irq_number == 0 && cls == pic8259::IrqClass::Genuine && (s_pic_ack.genuine[0] % 500u) == 0u) {
            cpu7c3_report_counters("periodic");
        }
#endif
#if defined(__x86_64__)
        // Ownership is released only after the PIC acknowledgment.
        if (!istack::canary_intact(istack::kIrqStack, istack::range(istack::kIrqStack))) {
            gxos_amd64_irq_nesting_fatal(irq_number, 1);
        }
        gxos_amd64_irq_depth = 0;
#else
        (void)irq_number;
#endif
    }
};
} // namespace

extern "C" void irq_dispatch(uint32_t irq_number)
{
    PicDispatchPlatform platform;
    (void)pic8259::dispatch(platform, irq_number, s_handlers, s_pic_ack);
}

const pic8259::AckCounters& pic_ack_counters()
{
    return s_pic_ack;
}

#if defined(GXOS_ENABLE_PIC_ACK_DIAGNOSTIC)
// ----------------------------------------------------------------
// CPU7C3 opt-in PIC acknowledgment diagnostic (PIC_ACK_DIAGNOSTIC=1).
//
// Runs once at the end of init(), before any device IRQ is registered:
//   A. synthetic delivery: INT 0x27 / INT 0x2F with IF=0 and both ISRs
//      empty. Delivery is software; the ISR values that drive the
//      classification come from the real (emulated) controller.
//   B. genuine IRQ7 from the ISA parallel port (QEMU -parallel null), first
//      with a handler that clears the device condition, then with none.
//   C. genuine IRQ15 from the secondary IDE channel (QEMU ide-cd on ide.1):
//      ATAPI IDENTIFY PACKET DEVICE with nIEN=0.
// Each phase reports counter deltas; masks and handlers are restored after.
// ----------------------------------------------------------------
namespace {
constexpr uint16_t kLptStatus   = 0x379;
constexpr uint16_t kLptControl  = 0x37A;
constexpr uint8_t  kLptIdle     = 0x0C;   // INIT (not reset) | SELECT IN
constexpr uint8_t  kLptIrqArm   = 0x1C;   // ... | IRQ enable
constexpr uint8_t  kLptStrobe   = 0x0D;   // ... | STROBE (no IRQ request)
constexpr uint16_t kAta2Data    = 0x170;
constexpr uint16_t kAta2Drive   = 0x176;
constexpr uint16_t kAta2Status  = 0x177;
constexpr uint16_t kAta2Command = 0x177;
constexpr uint16_t kAta2Control = 0x376;  // write: device control, read: alt status
constexpr uint32_t kSpinLimit   = 50000000u;

volatile uint32_t s_cpu7c3_irq7_calls = 0;
volatile uint32_t s_cpu7c3_irq15_calls = 0;
volatile uint8_t  s_cpu7c3_irq7_status = 0;
volatile uint8_t  s_cpu7c3_irq15_status = 0;

// Device-level acknowledgment only. The PIC EOI belongs to the dispatcher.
void cpu7c3_irq7_handler()
{
    s_cpu7c3_irq7_status = arch::inb(kLptStatus);   // clears the port's IRQ request
    s_cpu7c3_irq7_calls = s_cpu7c3_irq7_calls + 1u;
}

void cpu7c3_irq15_handler()
{
    s_cpu7c3_irq15_status = arch::inb(kAta2Status); // clears the drive's INTRQ
    s_cpu7c3_irq15_calls = s_cpu7c3_irq15_calls + 1u;
}

bool cpu7c3_wait(const volatile uint32_t& value, uint32_t target)
{
    for (uint32_t i = 0; i < kSpinLimit; ++i) {
        if (value >= target) return true;
        asm volatile("pause" ::: "memory");
    }
    return value >= target;
}

uint8_t cpu7c3_isr(uint16_t command_port)
{
    PicPortIo io;
    return pic8259::read_isr(io, command_port);
}

struct Cpu7c3Delta {
    uint32_t genuine7, genuine15, unhandled, spurious7, spurious15, master_eoi, slave_eoi, invalid;
};

Cpu7c3Delta cpu7c3_delta(const pic8259::AckCounters& before)
{
    const volatile pic8259::AckCounters& now = s_pic_ack;
    Cpu7c3Delta d;
    d.genuine7   = now.genuine[7] - before.genuine[7];
    d.genuine15  = now.genuine[15] - before.genuine[15];
    d.unhandled  = now.unhandled - before.unhandled;
    d.spurious7  = now.spurious_master - before.spurious_master;
    d.spurious15 = now.spurious_slave - before.spurious_slave;
    d.master_eoi = now.master_eoi - before.master_eoi;
    d.slave_eoi  = now.slave_eoi - before.slave_eoi;
    d.invalid    = now.invalid - before.invalid;
    return d;
}

pic8259::AckCounters cpu7c3_snapshot()
{
    arch::disable_interrupts();
    const pic8259::AckCounters copy = s_pic_ack;
    return copy;
}

void cpu7c3_print_delta(const Cpu7c3Delta& d)
{
    serial::puts(" d-genuine7=0x");   serial::put_hex32(d.genuine7);
    serial::puts(" d-genuine15=0x");  serial::put_hex32(d.genuine15);
    serial::puts(" d-unhandled=0x");  serial::put_hex32(d.unhandled);
    serial::puts(" d-spurious7=0x");  serial::put_hex32(d.spurious7);
    serial::puts(" d-spurious15=0x"); serial::put_hex32(d.spurious15);
    serial::puts(" d-master-eoi=0x"); serial::put_hex32(d.master_eoi);
    serial::puts(" d-slave-eoi=0x");  serial::put_hex32(d.slave_eoi);
    serial::puts(" d-invalid=0x");    serial::put_hex32(d.invalid);
}
} // namespace

static void cpu7c3_report_counters(const char* when)
{
    const pic8259::AckCounters& c = s_pic_ack;
    serial::puts("[CPU7C3] pic-ack when=");
    serial::puts(when);
    serial::puts(" irq0=0x");  serial::put_hex32(c.genuine[0]);
    serial::puts(" irq1=0x");  serial::put_hex32(c.genuine[1]);
    serial::puts(" irq3=0x");  serial::put_hex32(c.genuine[3]);
    serial::puts(" irq7=0x");  serial::put_hex32(c.genuine[7]);
    serial::puts(" irq12=0x"); serial::put_hex32(c.genuine[12]);
    serial::puts(" irq15=0x"); serial::put_hex32(c.genuine[15]);
    serial::puts(" genuine=0x"); serial::put_hex32(pic8259::genuine_total(c, 0, 15));
    serial::puts(" unhandled=0x"); serial::put_hex32(c.unhandled);
    serial::puts(" spurious7=0x"); serial::put_hex32(c.spurious_master);
    serial::puts(" spurious15=0x"); serial::put_hex32(c.spurious_slave);
    serial::puts(" master-eoi=0x"); serial::put_hex32(c.master_eoi);
    serial::puts(" slave-eoi=0x"); serial::put_hex32(c.slave_eoi);
    serial::puts(" invalid=0x"); serial::put_hex32(c.invalid);
    serial::puts(" isr-reads=0x"); serial::put_hex32(c.isr_reads);
    serial::puts(" consistent=");
    serial::puts(pic8259::counters_consistent(c) ? "1" : "0");
    serial::putc('\n');
}

static void run_pic_ack_diagnostic()
{
    bool ok = true;
    const uint8_t saved_master_mask = arch::inb(kPICMasterData);
    const uint8_t saved_slave_mask  = arch::inb(kPICSlaveData);

    // A. Synthetic delivery against the real ISRs (IF=0, nothing in service).
    pic8259::AckCounters before = cpu7c3_snapshot();
    const uint8_t isr_m0 = cpu7c3_isr(kPICMaster);
    const uint8_t isr_s0 = cpu7c3_isr(kPICSlave);
    s_handlers[7] = cpu7c3_irq7_handler;    // installed but the lines stay masked
    s_handlers[15] = cpu7c3_irq15_handler;
    asm volatile("int $0x27" ::: "memory");
    asm volatile("int $0x2F" ::: "memory");
    Cpu7c3Delta d = cpu7c3_delta(before);
    const bool synthetic_ok = isr_m0 == 0u && isr_s0 == 0u &&
        d.spurious7 == 1u && d.spurious15 == 1u && d.genuine7 == 0u && d.genuine15 == 0u &&
        s_cpu7c3_irq7_calls == 0u && s_cpu7c3_irq15_calls == 0u &&
        d.master_eoi == 1u && d.slave_eoi == 0u &&
        s_pic_ack.last_master_isr == 0u && s_pic_ack.last_slave_isr == 0u &&
        cpu7c3_isr(kPICMaster) == 0u && cpu7c3_isr(kPICSlave) == 0u;
    ok = ok && synthetic_ok;
    serial::puts("[CPU7C3] synthetic-spurious delivery=software-int vectors=0x27,0x2F isr-before=0x");
    serial::put_hex8(isr_m0); serial::putc('/'); serial::put_hex8(isr_s0);
    serial::puts(" handler-calls=0x"); serial::put_hex32(s_cpu7c3_irq7_calls + s_cpu7c3_irq15_calls);
    cpu7c3_print_delta(d);
    serial::puts(synthetic_ok ? " result=classified-spurious\n" : " result=FAILED\n");

    // B. Genuine IRQ7 from the parallel port.
    before = cpu7c3_snapshot();
    arch::outb(kLptControl, kLptIdle);
    pic_unmask_irq(7);
    arch::enable_interrupts();
    arch::outb(kLptControl, kLptIrqArm);    // enable the port IRQ (no request yet)
    arch::outb(kLptControl, kLptIrqArm);    // ACK cycle: request IRQ7
    const bool irq7_handled = cpu7c3_wait(s_cpu7c3_irq7_calls, 1u);
    arch::disable_interrupts();
    s_handlers[7] = nullptr;                // genuine IRQ with no registered handler
    const uint32_t unhandled_target = s_pic_ack.unhandled + 1u;
    arch::enable_interrupts();
    if (irq7_handled) arch::outb(kLptControl, kLptIrqArm);
    const bool irq7_unhandled = irq7_handled && cpu7c3_wait(*reinterpret_cast<volatile uint32_t*>(&s_pic_ack.unhandled), unhandled_target);
    arch::disable_interrupts();
    (void)arch::inb(kLptStatus);            // device acknowledgment for the unhandled request
    arch::outb(kLptControl, kLptStrobe);    // IRQ enable off without a new request
    arch::outb(kLptControl, kLptIdle);
    arch::outb(kPICMasterData, saved_master_mask);
    d = cpu7c3_delta(before);
    const uint8_t isr_m7 = cpu7c3_isr(kPICMaster);
    const bool irq7_ok = irq7_handled && irq7_unhandled && s_cpu7c3_irq7_calls == 1u &&
        d.genuine7 == 2u && d.unhandled == 1u && d.spurious7 == 0u && d.master_eoi == 2u &&
        d.slave_eoi == 0u && (isr_m7 & 0x80u) == 0u;
    ok = ok && irq7_ok;
    serial::puts("[CPU7C3] genuine-irq7 source=lpt1 handled=");
    serial::puts(irq7_handled ? "1" : "0");
    serial::puts(" unhandled=");
    serial::puts(irq7_unhandled ? "1" : "0");
    serial::puts(" classify-isr=0x"); serial::put_hex8(s_pic_ack.last_master_isr);
    serial::puts(" device-status=0x"); serial::put_hex8(s_cpu7c3_irq7_status);
    serial::puts(" isr-after=0x"); serial::put_hex8(isr_m7);
    cpu7c3_print_delta(d);
    serial::puts(irq7_ok ? " result=acknowledged\n" : " result=FAILED\n");

    // C. Genuine IRQ15 from the secondary IDE channel.
    before = cpu7c3_snapshot();
    arch::outb(kAta2Drive, 0xA0);
    for (int i = 0; i < 4; ++i) (void)arch::inb(kAta2Control);
    const uint8_t ata_status = arch::inb(kAta2Status);
    bool irq15_handled = false;
    if (ata_status != 0xFFu && ata_status != 0x00u) {
        pic_unmask_irq(15);
        arch::outb(kAta2Control, 0x00);    // nIEN=0: drive may assert INTRQ
        for (uint32_t i = 0; i < kSpinLimit && (arch::inb(kAta2Control) & 0x80u); ++i) { }
        arch::enable_interrupts();
        arch::outb(kAta2Command, 0xA1);    // IDENTIFY PACKET DEVICE
        irq15_handled = cpu7c3_wait(s_cpu7c3_irq15_calls, 1u);
        for (int w = 0; w < 256 && (arch::inb(kAta2Control) & 0x08u); ++w) (void)arch::inw(kAta2Data);
        for (uint32_t i = 0; i < 2000000u; ++i) asm volatile("pause" ::: "memory");
        arch::disable_interrupts();
        arch::outb(kAta2Control, 0x02);    // nIEN=1 again
    }
    arch::outb(kPICMasterData, saved_master_mask);
    arch::outb(kPICSlaveData, saved_slave_mask);
    s_handlers[15] = nullptr;
    d = cpu7c3_delta(before);
    const uint8_t isr_m15 = cpu7c3_isr(kPICMaster);
    const uint8_t isr_s15 = cpu7c3_isr(kPICSlave);
    const bool irq15_ok = irq15_handled && d.genuine15 >= 1u && d.genuine15 == s_cpu7c3_irq15_calls &&
        d.unhandled == 0u && d.spurious15 == 0u && d.slave_eoi == d.genuine15 &&
        d.master_eoi == d.genuine15 && isr_m15 == 0u && isr_s15 == 0u;
    ok = ok && irq15_ok;
    serial::puts("[CPU7C3] genuine-irq15 source=ide-secondary drive-status=0x");
    serial::put_hex8(ata_status);
    serial::puts(" handled=");
    serial::puts(irq15_handled ? "1" : "0");
    serial::puts(" classify-isr=0x"); serial::put_hex8(s_pic_ack.last_slave_isr);
    serial::puts(" device-status=0x"); serial::put_hex8(s_cpu7c3_irq15_status);
    serial::puts(" isr-after=0x"); serial::put_hex8(isr_m15); serial::putc('/'); serial::put_hex8(isr_s15);
    cpu7c3_print_delta(d);
    serial::puts(irq15_ok ? " result=acknowledged\n" : " result=FAILED\n");

    cpu7c3_report_counters("diagnostic");
    serial::puts("[CPU7C3] pic-ack-diagnostic=");
    serial::puts(ok ? "passed" : "FAILED");
    serial::puts(" masks-restored=0x");
    serial::put_hex8(arch::inb(kPICMasterData)); serial::putc('/'); serial::put_hex8(arch::inb(kPICSlaveData));
    serial::putc('\n');
    arch::enable_interrupts();
}
#endif // GXOS_ENABLE_PIC_ACK_DIAGNOSTIC

// ----------------------------------------------------------------
// ISR stubs
// ----------------------------------------------------------------

#if defined(__GNUC__) || defined(__clang__)

#if defined(__x86_64__)

// 64-bit ISR stubs
// The PIC gates select IST1, the dedicated IRQ stack (CPU7C2), whose top is
// 16-byte aligned and never shared with exception dispatch. A 64-bit stack switch
// pushes SS/RSP/RFLAGS/CS/RIP, then this stub saves volatile GPRs. Align each
// ABI call explicitly and restore the exact interrupted frame pointer.
// CPU7C1: both ABIs require DF=0 at a call, and an interrupted context may
// have DF set. CLD runs after the GPR saves; the interrupted DF stays in the
// CPU-pushed RFLAGS and IRETQ restores it.
//
// MinGW uses Microsoft x64 ABI (first arg in RCX)
// Linux/ELF uses System V ABI (first arg in RDI)
#if defined(__MINGW32__) || defined(__MINGW64__) || defined(_WIN64)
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
        "    cld\n"                                        \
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
        "    cld\n"                                        \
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

// Every amd64 CPU exception gets a real IDT target. The entry stubs live in
// kernel/arch/amd64/exception_entry.asm (CPU7C1). They keep a hardware error
// code only for the vectors that architecturally push one, supply a synthetic
// zero otherwise, save all 15 GPRs, clear DF, and switch to the kernel-owned
// exception stack before entering gxos_native_exception_dispatch.
#define DECLARE_EXCEPTION_STUB(n) extern "C" void exception_stub_##n();
DECLARE_EXCEPTION_STUB(0)  DECLARE_EXCEPTION_STUB(1)  DECLARE_EXCEPTION_STUB(2)  DECLARE_EXCEPTION_STUB(3)
DECLARE_EXCEPTION_STUB(4)  DECLARE_EXCEPTION_STUB(5)  DECLARE_EXCEPTION_STUB(6)  DECLARE_EXCEPTION_STUB(7)
DECLARE_EXCEPTION_STUB(8)  DECLARE_EXCEPTION_STUB(9)  DECLARE_EXCEPTION_STUB(10) DECLARE_EXCEPTION_STUB(11)
DECLARE_EXCEPTION_STUB(12) DECLARE_EXCEPTION_STUB(13) DECLARE_EXCEPTION_STUB(14) DECLARE_EXCEPTION_STUB(15)
DECLARE_EXCEPTION_STUB(16) DECLARE_EXCEPTION_STUB(17) DECLARE_EXCEPTION_STUB(18) DECLARE_EXCEPTION_STUB(19)
DECLARE_EXCEPTION_STUB(20) DECLARE_EXCEPTION_STUB(21) DECLARE_EXCEPTION_STUB(22) DECLARE_EXCEPTION_STUB(23)
DECLARE_EXCEPTION_STUB(24) DECLARE_EXCEPTION_STUB(25) DECLARE_EXCEPTION_STUB(26) DECLARE_EXCEPTION_STUB(27)
DECLARE_EXCEPTION_STUB(28) DECLARE_EXCEPTION_STUB(29) DECLARE_EXCEPTION_STUB(30) DECLARE_EXCEPTION_STUB(31)
#undef DECLARE_EXCEPTION_STUB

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

#if defined(GXOS_ENABLE_EXCEPTION_ENTRY_DIAGNOSTIC)
// CPU7C1 opt-in guest self-test of the production exception entry. See
// kernel/arch/amd64/exception_entry_selftest.asm. Disabled in the stock build.
struct ExceptionEntrySelftestRecord {
    uint64_t gprs[15];
    uint64_t rflags;
    uint64_t rsp;
    uint64_t armed_rsp;
    uint64_t reached;
};
static_assert(sizeof(ExceptionEntrySelftestRecord) == 152, "selftest record layout");
extern "C" void gxos_amd64_selftest_bp(ExceptionEntrySelftestRecord* record);
extern "C" void gxos_amd64_selftest_gp(ExceptionEntrySelftestRecord* record);
extern "C" void gxos_amd64_selftest_bp_resume();
extern "C" void gxos_amd64_selftest_gp_rdmsr();
extern "C" void gxos_amd64_selftest_gp_continuation();
extern "C" volatile uint64_t gxos_amd64_selftest_armed_rsp;

namespace {
enum class SelftestArm : uint32_t { None = 0, Breakpoint = 3, GeneralProtection = 13 };
volatile SelftestArm s_selftest_arm = SelftestArm::None;
kernel::native_elf::NativeExceptionFrame s_selftest_frame{};
uint64_t s_selftest_dispatcher_rflags = 0;
uint32_t s_selftest_intercepts = 0;
}

#if defined(GXOS_ENABLE_STACK_ISOLATION_DIAGNOSTIC)
// CPU7C2 opt-in guest diagnostic (STACK_ISOLATION_DIAGNOSTIC=1|2). From the
// first PIT IRQ0 dispatch, on the IRQ stack, one INT3 is raised at a fixed
// site. The armed intercept below records where the CPU frame and the C++
// dispatcher ran and resumes it. Mode 2 then raises a second INT3 from the
// same site whose intercept raises a third INT3 while the dispatcher is
// active; the production common entry must reject that nested entry, report
// it on the nested-fatal stack and fail-stop. Mode 2 never reaches the
// desktop by design.
extern "C" {
volatile uint64_t gxos_cpu7c2_armed_rsp = 0;
kernel::native_elf::NativeExceptionFrame gxos_cpu7c2_expected_active_frame = {};
volatile uint64_t gxos_cpu7c2_dispatcher_sentinel_address = 0;
volatile uint64_t gxos_cpu7c2_nested_armed = 0;
}
extern "C" void gxos_cpu7c2_bp_resume();
extern "C" void gxos_cpu7c2_nested_bp_resume();

namespace {
enum class Cpu7c2Arm : uint32_t { None = 0, IrqBreakpoint = 1, NestedOuter = 2 };
volatile Cpu7c2Arm s_cpu7c2_arm = Cpu7c2Arm::None;
struct Cpu7c2Observation {
    uint64_t frameAddress;
    uint64_t frameRsp;
    uint64_t dispatcherRsp;
    uint64_t exceptionDepth;
    uint64_t activeFrame;
    uint32_t irqDepth;
    uint32_t intercepts;
};
Cpu7c2Observation s_cpu7c2{};
constexpr uint64_t kCpu7c2IrqSentinel = 0xC7C2150A7E5E47A1ull;
constexpr uint64_t kCpu7c2DispatcherSentinel = 0xC7C2D15FA7C4E2A1ull;
}

[[noreturn]] static void cpu7c2_fail(const char* what)
{
    serial::puts("[CPU7C2] stack-isolation-diagnostic=FAILED check=");
    serial::puts(what);
    serial::puts(" fail-stop=1\n");
    asm volatile("cli");
    for (;;) arch::halt();
}

// The only INT3 sites of this diagnostic. #BP is a trap: the saved RIP is
// the label after each INT3.
__attribute__((noinline, noclone)) static void cpu7c2_raise_bp()
{
    asm volatile(
        "movq %%rsp, gxos_cpu7c2_armed_rsp(%%rip)\n\t"
        "int3\n\t"
        ".global gxos_cpu7c2_bp_resume\n"
        "gxos_cpu7c2_bp_resume:\n\t"
        "movq $0, gxos_cpu7c2_armed_rsp(%%rip)\n\t"
        ::: "memory");
}

__attribute__((noinline, noclone)) static void cpu7c2_raise_nested_bp()
{
    asm volatile(
        "int3\n\t"
        ".global gxos_cpu7c2_nested_bp_resume\n"
        "gxos_cpu7c2_nested_bp_resume:\n\t"
        ::: "memory");
}

static uint64_t cpu7c2_current_rsp()
{
    uint64_t rsp = 0;
    asm volatile("mov %%rsp, %0" : "=r"(rsp));
    return rsp;
}

static bool cpu7c2_intercept(kernel::native_elf::NativeExceptionFrame* frame)
{
    const Cpu7c2Arm arm = s_cpu7c2_arm;
    if (arm == Cpu7c2Arm::None || frame->vector != 3 || frame->errorCode != 0 ||
        frame->cs != amd64_protected_task::kKernelCodeSelector ||
        gxos_cpu7c2_armed_rsp == 0 || frame->rsp != gxos_cpu7c2_armed_rsp ||
        frame->rip != reinterpret_cast<uint64_t>(gxos_cpu7c2_bp_resume)) {
        return false;
    }
    s_cpu7c2_arm = Cpu7c2Arm::None;
    s_cpu7c2.frameAddress = reinterpret_cast<uint64_t>(frame);
    s_cpu7c2.frameRsp = frame->rsp;
    s_cpu7c2.dispatcherRsp = cpu7c2_current_rsp();
    s_cpu7c2.exceptionDepth = gxos_amd64_exception_depth;
    s_cpu7c2.activeFrame = gxos_amd64_exception_active_frame;
    s_cpu7c2.irqDepth = gxos_amd64_irq_depth;
    ++s_cpu7c2.intercepts;
    if (arm == Cpu7c2Arm::IrqBreakpoint) return true;

    // NestedOuter: keep this dispatch active and raise a nested #BP on the
    // exception stack. The production entry must not return here.
    volatile uint64_t sentinel = kCpu7c2DispatcherSentinel;
    gxos_cpu7c2_expected_active_frame = *frame;
    gxos_cpu7c2_dispatcher_sentinel_address = reinterpret_cast<uint64_t>(&sentinel);
    gxos_cpu7c2_nested_armed = 1;
    serial::puts("[CPU7C2] nested-exception=armed active-frame=0x");
    serial::put_hex64(s_cpu7c2.frameAddress);
    serial::puts(" active-rip=0x"); serial::put_hex64(frame->rip);
    serial::puts(" active-rsp=0x"); serial::put_hex64(frame->rsp);
    serial::puts(" dispatcher-rsp=0x"); serial::put_hex64(s_cpu7c2.dispatcherRsp);
    serial::puts(" sentinel=0x"); serial::put_hex64(gxos_cpu7c2_dispatcher_sentinel_address);
    serial::puts(" expected=fail-stop\n");
    cpu7c2_raise_nested_bp();
    (void)sentinel;
    cpu7c2_fail("nested-exception-resumed");
}

static const char* cpu7c2_stack(uint64_t address)
{
    istack::StackRange layout[istack::kStackCount];
    istack::linked_layout(layout);
    const uint32_t id = istack::owning_stack(layout, address);
    return id == istack::kStackCount ? "other" : istack::stack_name(id);
}

static void cpu7c2_irq_probe(uint32_t irq_number)
{
    volatile uint64_t irqSentinel[4] = { kCpu7c2IrqSentinel, kCpu7c2IrqSentinel + 1,
                                         kCpu7c2IrqSentinel + 2, kCpu7c2IrqSentinel + 3 };
    const uint64_t probeRsp = cpu7c2_current_rsp();
    s_cpu7c2 = {};
    s_cpu7c2_arm = Cpu7c2Arm::IrqBreakpoint;
    cpu7c2_raise_bp();
    bool sentinelOk = true;
    for (uint32_t i = 0; i < 4; ++i) sentinelOk = sentinelOk && irqSentinel[i] == kCpu7c2IrqSentinel + i;
    const auto& irq = istack::range(istack::kIrqStack);
    const auto& exc = istack::range(istack::kExceptionStack);
    const bool frameOnIrq = istack::rsp_on_stack(irq, s_cpu7c2.frameAddress) &&
                            istack::rsp_on_stack(irq, s_cpu7c2.frameRsp);
    const bool dispatcherOnException = istack::rsp_on_stack(exc, s_cpu7c2.dispatcherRsp);
    serial::puts("[CPU7C2] irq-exception-nesting=");
    serial::puts(s_cpu7c2.intercepts == 1 ? "resumed" : "NOT-RESUMED");
    serial::puts(" irq=0x"); serial::put_hex8(static_cast<uint8_t>(irq_number));
    serial::puts(" probe-rsp=0x"); serial::put_hex64(probeRsp);
    serial::puts(" probe-stack="); serial::puts(cpu7c2_stack(probeRsp));
    serial::puts(" frame=0x"); serial::put_hex64(s_cpu7c2.frameAddress);
    serial::puts(" frame-stack="); serial::puts(cpu7c2_stack(s_cpu7c2.frameAddress));
    serial::puts(" dispatcher-rsp=0x"); serial::put_hex64(s_cpu7c2.dispatcherRsp);
    serial::puts(" dispatcher-stack="); serial::puts(cpu7c2_stack(s_cpu7c2.dispatcherRsp));
    serial::puts(" exception-depth=0x"); serial::put_hex64(s_cpu7c2.exceptionDepth);
    serial::puts(" irq-depth=0x"); serial::put_hex32(s_cpu7c2.irqDepth);
    serial::puts(" irq-sentinel="); serial::puts(sentinelOk ? "intact" : "CORRUPT");
    serial::puts(" depth-after=0x"); serial::put_hex64(gxos_amd64_exception_depth);
    serial::puts(" canaries=");
    serial::puts(istack::canary_intact(istack::kIrqStack, irq) &&
                 istack::canary_intact(istack::kExceptionStack, exc) ? "intact" : "CORRUPT");
    serial::putc('\n');
    if (s_cpu7c2.intercepts != 1 || !sentinelOk || !frameOnIrq || !dispatcherOnException ||
        s_cpu7c2.exceptionDepth != 1 || s_cpu7c2.activeFrame != s_cpu7c2.frameAddress ||
        s_cpu7c2.irqDepth != 1 || gxos_amd64_exception_depth != 0 ||
        gxos_amd64_exception_active_frame != 0 || gxos_amd64_fatal_latch != 0 ||
        !istack::canary_intact(istack::kIrqStack, irq) ||
        !istack::canary_intact(istack::kExceptionStack, exc)) {
        cpu7c2_fail("irq-exception-nesting");
    }
    serial::puts("[CPU7C2] irq-exception-nesting=passed\n");
#if GXOS_ENABLE_STACK_ISOLATION_DIAGNOSTIC == 2
    serial::puts("[CPU7C2] nested-exception probe begins; expected result is a fail-stop\n");
    s_cpu7c2_arm = Cpu7c2Arm::NestedOuter;
    cpu7c2_raise_bp();
    cpu7c2_fail("nested-outer-returned");
#endif
}
#endif // GXOS_ENABLE_STACK_ISOLATION_DIAGNOSTIC

// Called by gxos_native_exception_dispatch for a classified-valid frame. It
// accepts exactly one armed exception at the probe's own RIP and RSP and
// nothing else; every other exception keeps its normal fail-stop path.
extern "C" bool gxos_exception_entry_selftest_intercept(
    kernel::native_elf::NativeExceptionFrame* frame)
{
#if defined(GXOS_ENABLE_STACK_ISOLATION_DIAGNOSTIC)
    if (cpu7c2_intercept(frame)) return true;
#endif
    const SelftestArm arm = s_selftest_arm;
    if (arm == SelftestArm::None || frame->vector != static_cast<uint64_t>(arm) ||
        frame->errorCode != 0 || frame->cs != amd64_protected_task::kKernelCodeSelector ||
        gxos_amd64_selftest_armed_rsp == 0 || frame->rsp != gxos_amd64_selftest_armed_rsp) {
        return false;
    }
    const uint64_t expected_rip = arm == SelftestArm::Breakpoint
        ? reinterpret_cast<uint64_t>(gxos_amd64_selftest_bp_resume)
        : reinterpret_cast<uint64_t>(gxos_amd64_selftest_gp_rdmsr);
    if (frame->rip != expected_rip) return false;
    uint64_t flags = 0;
    asm volatile("pushfq\n\tpop %0" : "=r"(flags));
    s_selftest_dispatcher_rflags = flags;
    s_selftest_frame = *frame;
    ++s_selftest_intercepts;
    s_selftest_arm = SelftestArm::None;
    if (arm == SelftestArm::GeneralProtection) {
        frame->rip = reinterpret_cast<uint64_t>(gxos_amd64_selftest_gp_continuation);
    }
    return true;
}

[[noreturn]] static void exception_entry_selftest_fail(const char* what)
{
    serial::puts("[CPU7C1] exception-entry-selftest=FAILED check=");
    serial::puts(what);
    serial::puts(" fail-stop=1\n");
    asm volatile("cli");
    for (;;) arch::halt();
}

static void exception_entry_selftest_print(const char* label, const ExceptionEntrySelftestRecord& r,
                                           uint32_t gprs_ok)
{
    const auto& f = s_selftest_frame;
    serial::puts(label);
    serial::puts(" vector="); serial::put_hex64(f.vector);
    serial::puts(" error=0x"); serial::put_hex64(f.errorCode);
    serial::puts(" rip=0x"); serial::put_hex64(f.rip);
    serial::puts(" cs=0x"); serial::put_hex64(f.cs);
    serial::puts(" rflags=0x"); serial::put_hex64(f.rflags);
    serial::puts(" rsp=0x"); serial::put_hex64(f.rsp);
    serial::puts(" ss=0x"); serial::put_hex64(f.ss);
    serial::puts(" frame-df="); serial::puts((f.rflags & (1ull << 10)) ? "1" : "0");
    serial::puts(" dispatcher-df="); serial::puts((s_selftest_dispatcher_rflags & (1ull << 10)) ? "1" : "0");
    serial::puts(" resumed-df="); serial::puts((r.rflags & (1ull << 10)) ? "1" : "0");
    serial::puts(" rsp-restored="); serial::puts(r.rsp == r.armed_rsp ? "1" : "0");
    serial::puts(" gprs=0x"); serial::put_hex32(gprs_ok);
    serial::putc('\n');
}

static uint32_t exception_entry_selftest_gprs(const ExceptionEntrySelftestRecord& r, uint64_t rcx)
{
    uint32_t ok = 0;
    for (uint32_t i = 0; i < 15; ++i) {
        uint64_t expected = 0x7C1A000000000000ull + i;
        if (i == 1) expected = rcx;
        if (i == 14) expected = reinterpret_cast<uint64_t>(&r);
        if (r.gprs[i] == expected) ok |= 1u << i;
    }
    return ok;
}

static void run_exception_entry_selftest()
{
    constexpr uint64_t kDF = 1ull << 10;
    constexpr uint32_t kAllGprs = 0x7FFFu;
    ExceptionEntrySelftestRecord bp{};
    s_selftest_arm = SelftestArm::Breakpoint;
    gxos_amd64_selftest_bp(&bp);
    const uint32_t bp_gprs = exception_entry_selftest_gprs(bp, 0x7C1A000000000001ull);
    if (s_selftest_intercepts != 1 || bp.reached != 1) exception_entry_selftest_fail("bp-not-resumed");
    exception_entry_selftest_print("[CPU7C1] bp-entry=resumed", bp, bp_gprs);
    if (s_selftest_frame.vector != 3 || s_selftest_frame.errorCode != 0 ||
        s_selftest_frame.ss != amd64_protected_task::kKernelDataSelector ||
        (s_selftest_frame.rflags & kDF) == 0 || (s_selftest_dispatcher_rflags & kDF) != 0 ||
        (bp.rflags & kDF) == 0 || bp.rsp != bp.armed_rsp || bp_gprs != kAllGprs) {
        exception_entry_selftest_fail("bp-frame");
    }

    ExceptionEntrySelftestRecord gp{};
    s_selftest_arm = SelftestArm::GeneralProtection;
    gxos_amd64_selftest_gp(&gp);
    s_selftest_arm = SelftestArm::None;
    if (gp.reached == 2) {
        // The accelerator returned from RDMSR (QEMU 11.0.0 WHPX). Nothing was
        // delivered; only RAX/RDX may differ from the pattern.
        if (s_selftest_intercepts != 1 || (gp.rflags & kDF) == 0) exception_entry_selftest_fail("gp-returned");
        serial::puts("[CPU7C1] gp-entry=not-delivered rdmsr-returned=1 cleanup=clean\n");
    } else {
        const uint32_t gp_gprs = exception_entry_selftest_gprs(gp, 0x800u);
        if (s_selftest_intercepts != 2 || gp.reached != 1) exception_entry_selftest_fail("gp-not-resumed");
        exception_entry_selftest_print("[CPU7C1] gp-entry=delivered", gp, gp_gprs);
        if (s_selftest_frame.vector != 13 || s_selftest_frame.errorCode != 0 ||
            s_selftest_frame.ss != amd64_protected_task::kKernelDataSelector ||
            (s_selftest_frame.rflags & kDF) == 0 || (s_selftest_dispatcher_rflags & kDF) != 0 ||
            (gp.rflags & kDF) == 0 || gp.rsp != gp.armed_rsp || gp_gprs != kAllGprs) {
            exception_entry_selftest_fail("gp-frame");
        }
    }
    serial::puts("[CPU7C1] exception-entry-selftest=passed\n");
}
#endif // GXOS_ENABLE_EXCEPTION_ENTRY_DIAGNOSTIC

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

#if defined(GXOS_ENABLE_BSP_APIC_BASE_PROBE_DIAGNOSTIC)
#if defined(GXOS_ENABLE_BSP_APIC_BASE_GP_QUALIFICATION_DIAGNOSTIC)
static bool apic_base_probe_cleanup_verified()
{
    IDTPtr current{};
    asm volatile("sidt %0" : "=m"(current));
    return current.limit == s_idtPtr.limit && current.base == s_idtPtr.base &&
           apic_base_probe_rsp == 0 && apic_base_probe_msr == 0;
}

[[noreturn]] static void apic_base_probe_fail_closed()
{
    serial::puts("[CPU7B2R1] probe-cleanup=FAILED fail-stop=1\n");
    gxos_amd64_apic_base_emergency_stop();
    for (;;) arch::halt();
}

// One opt-in exact-site #GP(0) qualification read. The destination is a
// sentinel and the assembly publishes only an index 0x1B result, even if a
// hypervisor or emulator returns from RDMSR instead of delivering #GP(0).
static void qualify_exact_site_gp(const IDTPtr& probe_idtr, uint32_t msr_index, const char* label)
{
    constexpr uint64_t kSuppressedResult = 0xD15EA5EDBAD0C0DEull;
    uint64_t suppressed_result = kSuppressedResult;
    const auto fault_status = gxos_amd64_read_boot_apic_base(
        &suppressed_result, &probe_idtr, &s_idtPtr, msr_index);
    if (!apic_base_probe_cleanup_verified() || suppressed_result != kSuppressedResult) {
        apic_base_probe_fail_closed();
    }

    ApicBaseGpEvidence evidence{};
    evidence.vector = gxos_amd64_apic_base_gp_evidence.vector;
    evidence.error_code = gxos_amd64_apic_base_gp_evidence.error_code;
    evidence.instruction_rip = gxos_amd64_apic_base_gp_evidence.instruction_rip;
    evidence.cs = gxos_amd64_apic_base_gp_evidence.cs;
    evidence.rflags = gxos_amd64_apic_base_gp_evidence.rflags;
    evidence.rsp = gxos_amd64_apic_base_gp_evidence.rsp;
    evidence.ss = gxos_amd64_apic_base_gp_evidence.ss;
    evidence.continuation_rip = gxos_amd64_apic_base_gp_evidence.continuation_rip;
    evidence.continuation_reached = gxos_amd64_apic_base_gp_evidence.continuation_reached;
    evidence.continuation_integrity = gxos_amd64_apic_base_gp_evidence.continuation_integrity;
    const uint64_t rejected_flags = (1ull << 8) | (1ull << 9) | (1ull << 10) |
                                    (1ull << 14) | (1ull << 17);
    const bool delivered = fault_status == ApicBaseProbeStatus::GeneralProtection &&
        evidence.vector == 13 && evidence.error_code == 0 &&
        evidence.instruction_rip == reinterpret_cast<uint64_t>(gxos_amd64_apic_base_rdmsr) &&
        evidence.cs == amd64_protected_task::kKernelCodeSelector &&
        evidence.ss == amd64_protected_task::kKernelDataSelector && evidence.rsp != 0 &&
        (evidence.rflags & rejected_flags) == 0 &&
        evidence.continuation_rip == reinterpret_cast<uint64_t>(gxos_amd64_apic_base_fault) &&
        evidence.continuation_reached == 1 &&
        evidence.continuation_integrity == kApicBaseContinuationIntegrityAll;

    serial::puts(label);
    if (delivered) {
        serial::puts("delivered vector=13 error=0 rip=0x");
        serial::put_hex64(evidence.instruction_rip);
        serial::puts(" cs=0x");
        serial::put_hex64(evidence.cs);
        serial::puts(" rsp=0x");
        serial::put_hex64(evidence.rsp);
        serial::puts(" rflags=0x");
        serial::put_hex64(evidence.rflags);
        serial::puts(" ss=0x");
        serial::put_hex64(evidence.ss);
        serial::puts(" continuation=0x");
        serial::put_hex64(evidence.continuation_rip);
        serial::puts(" reached=1 integrity=0x");
        serial::put_hex64(evidence.continuation_integrity);
        serial::puts(" result=suppressed cleanup=clean\n");
    } else if (fault_status == ApicBaseProbeStatus::Observed) {
        serial::puts("not-delivered returned-value=suppressed cleanup=clean\n");
    } else {
        serial::puts("rejected status=");
        serial::put_hex64(static_cast<uint64_t>(fault_status));
        serial::puts(" vector=0x");
        serial::put_hex64(evidence.vector);
        serial::puts(" error=0x");
        serial::put_hex64(evidence.error_code);
        serial::puts(" rip=0x");
        serial::put_hex64(evidence.instruction_rip);
        serial::puts(" reached=0x");
        serial::put_hex64(evidence.continuation_reached);
        serial::puts(" integrity=0x");
        serial::put_hex64(evidence.continuation_integrity);
        serial::puts(" result=suppressed cleanup=clean\n");
    }
}
#endif

static ApicBaseProbeStatus read_boot_apic_base(uint64_t& value)
{
    // Only the cold BSP interrupt initialization can call this reader. Once
    // consumed, even a later reinitialization cannot arm it again.
    static bool attempted = false;
    uint16_t task_register = 0;
    asm volatile ("str %0" : "=rm"(task_register));
    if (attempted || !s_user_selectors_valid || !s_tss_loaded || s_tss.rsp0 != 0 ||
        task_register != amd64_protected_task::kTssSelector) {
        return ApicBaseProbeStatus::InvalidContext;
    }
    attempted = true;

    // Build a detached IDT. The live IDT is never edited and the assembly
    // restores the original IDTR before exposing a result.
    for (int i = 0; i < kIDTSize; ++i) s_apic_probe_idt[i] = s_idt[i];
    const auto emergency = reinterpret_cast<uint64_t>(gxos_amd64_apic_base_emergency_stop);
    set_idt_entry(2, emergency, 0x8E, istack::vector_ist(2), s_apic_probe_idt);
    set_idt_entry(8, emergency, 0x8E, istack::vector_ist(8), s_apic_probe_idt);
    set_idt_entry(13, reinterpret_cast<uint64_t>(gxos_amd64_apic_base_gp),
                  0x8E, 0, s_apic_probe_idt);
    const IDTPtr probe_idtr{sizeof(s_apic_probe_idt) - 1u,
                            reinterpret_cast<uint64_t>(s_apic_probe_idt)};
#if defined(GXOS_ENABLE_BSP_APIC_BASE_GP_QUALIFICATION_DIAGNOSTIC)
    // CPU7B2R1 historical index. QEMU 11.0.0 returns zero without #GP for an
    // unknown index under both WHPX (MSR exit: "return 0 on read") and TCG
    // (helper_rdmsr default case), so this read is retained only as evidence.
    constexpr uint32_t kQualificationInvalidMsr = 0xFFFFFFFFu;
    // CPU7B3 index. 0x800 is reserved in the architectural x2APIC MSR range.
    // RDMSR raises #GP(0) there in xAPIC mode for every index, and in x2APIC
    // mode for a reserved index. It reads no APIC register in either mode and
    // needs no LAPIC MMIO mapping.
    constexpr uint32_t kQualificationX2ApicReservedMsr = 0x800u;
    qualify_exact_site_gp(probe_idtr, kQualificationInvalidMsr, "[CPU7B2R1] invalid-msr-gp=");
    qualify_exact_site_gp(probe_idtr, kQualificationX2ApicReservedMsr,
                          "[CPU7B3] x2apic-reserved-msr-gp=");

    const auto followup = gxos_amd64_read_boot_apic_base(
        &value, &probe_idtr, &s_idtPtr, 0x1Bu);
    if (!apic_base_probe_cleanup_verified()) apic_base_probe_fail_closed();
    serial::puts("[CPU7B2R1] followup-apic-base=");
    serial::puts(followup == ApicBaseProbeStatus::Observed ? "observed" : "failed");
    serial::puts(" cleanup=clean\n");
    return followup;
#else
    return gxos_amd64_read_boot_apic_base(&value, &probe_idtr, &s_idtPtr, 0x1Bu);
#endif
}

static void init_pic(const guideXOS::BootInfo* probe_boot)
#else
void init()
#endif
{
    // CRITICAL: Set up our own GDT first, before any interrupt handling.
    // The UEFI-provided GDT may not be accessible after ExitBootServices
    // or may not be mapped in the kernel's page tables.
    gdt_init();

    for (int i = 0; i < kIDTSize; ++i) {
        set_idt_entry(i, 0, 0);
    }

#if defined(__x86_64__)
    // CPU7C2: NMI IST2, #DF IST3, #MC IST4; every other exception IST0.
    for (int i = 0; i < 32; ++i) {
        set_idt_entry(i, reinterpret_cast<uint64_t>(s_exception_stubs[i]), 0x8E,
                      istack::vector_ist(static_cast<uint32_t>(i)));
    }
#endif

    pic_remap();

    for (int i = 0; i < 16; ++i) {
#if defined(__x86_64__) || defined(_M_X64)
        set_idt_entry(kIRQBase + i,
                      reinterpret_cast<uint64_t>(s_stubs[i]),
                      0x8E, istack::vector_ist(static_cast<uint32_t>(kIRQBase + i)));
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
        s_idt[0x80].type_attr == 0xEEu && s_idt[0x80].reserved == 0u &&
        s_idt[0x80].offset_low ==
            static_cast<uint16_t>(reinterpret_cast<uintptr_t>(gxos_amd64_user_exit_stub)) &&
        s_idt[0x80].offset_mid == static_cast<uint16_t>(
            reinterpret_cast<uintptr_t>(gxos_amd64_user_exit_stub) >> 16) &&
        s_idt[0x80].offset_high == static_cast<uint32_t>(
            reinterpret_cast<uintptr_t>(gxos_amd64_user_exit_stub) >> 32);
#endif

    load_idt();
#if defined(__x86_64__)
    // CPU7C2: verify the loaded TSS and every installed gate against the
    // stack contract before anything can be delivered on an IST stack.
    {
        bool idt_ok = true;
        for (int v = 0; v < 32; ++v) {
            idt_ok = idt_ok && s_idt[v].ist == istack::vector_ist(static_cast<uint32_t>(v));
        }
        for (int i = 0; i < 16; ++i) {
            idt_ok = idt_ok && s_idt[kIRQBase + i].ist == istack::kStackIst[istack::kIrqStack];
        }
        idt_ok = idt_ok && s_idt[0x80].ist == 0;
        const uint64_t tss_ist[7] = { s_tss.ist1, s_tss.ist2, s_tss.ist3, s_tss.ist4,
                                      s_tss.ist5, s_tss.ist6, s_tss.ist7 };
        istack::report_layout(tss_ist, idt_ok);
        istack::StackRange layout[istack::kStackCount];
        istack::linked_layout(layout);
        if (!idt_ok || !istack::ist_table_matches(tss_ist, layout)) {
            asm volatile("cli");
            for (;;) arch::halt();
        }
    }
#endif
#if defined(__x86_64__) && defined(GXOS_ENABLE_EXCEPTION_ENTRY_DIAGNOSTIC)
    // Cold BSP, live IDT loaded, interrupts still disabled.
    run_exception_entry_selftest();
#endif
#if defined(GXOS_ENABLE_BSP_APIC_BASE_PROBE_DIAGNOSTIC)
    if (probe_boot) {
        const auto& roster = arch::amd64::boot_per_cpu_state();
        const auto sample = arch::amd64::sample_bootstrap_apic_base(roster, read_boot_apic_base);
        serial::puts("[CPU7B2] apic-base-msr=");
        serial::puts(arch::amd64::apic_base_probe_status_name(sample.status));
        if (sample.observation()) {
            serial::puts(" raw=0x");
            serial::put_hex64(sample.value);
        }
        serial::putc('\n');
        arch::amd64::report_bsp_xapic_admission(roster,
            guideXOS::bootinfo_acpi_interrupt_topology(probe_boot), sample.observation());
    }
#endif
#if defined(__x86_64__)
    // CPU7D2: GDT, TSS and IDT are live and verified, interrupts are still
    // disabled. Make every stack guard non-present before the first STI.
    memory::guard_pages::install_at_boot();
#endif
#if defined(GXOS_ENABLE_STACK_ISOLATION_DIAGNOSTIC)
    // Runs from the first IRQ0 dispatch once the PIT handler is registered.
    s_cpu7c2_irq_probe_pending = true;
#endif
    arch::enable_interrupts();

    serial::puts("[IRQ] IDT loaded, PIC remapped, interrupts enabled\n");
    serial::puts("[IRQ] Master PIC mask: 0x");
    serial::put_hex8(arch::inb(kPICMasterData));
    serial::puts(" Slave PIC mask: 0x");
    serial::put_hex8(arch::inb(kPICSlaveData));
    serial::putc('\n');
#if defined(GXOS_ENABLE_PIC_ACK_DIAGNOSTIC)
    run_pic_ack_diagnostic();
#endif
}

#if defined(GXOS_ENABLE_BSP_APIC_BASE_PROBE_DIAGNOSTIC)
void init()
{
    init_pic(nullptr);
}

void init_with_bsp_apic_base_probe(const guideXOS::BootInfo* boot)
{
    init_pic(boot);
}
#endif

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
    s_tss.rsp0 = expectedTop;
    return s_tss.rsp0 == expectedTop;
#else
    (void)stackBase;
    (void)stackBytes;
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

#else // !ARCH_HAS_PIC_8259

// ================================================================
// Non-x86 implementation  —  SPARC / SPARC64 / generic stub
// ================================================================

static irq_handler_t s_handlers[16] = { 0 };

static void eoi(uint8_t irq)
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
