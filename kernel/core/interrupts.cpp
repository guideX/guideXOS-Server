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
#include "include/kernel/serial_debug.h"
#if defined(__x86_64__)
#include "include/kernel/amd64_protected_task_contract.h"
#include "include/kernel/amd64_privilege_foundation.h"
#include "include/kernel/protected_task_foundation.h"
#endif
#if defined(GXOS_ENABLE_EXCEPTION_ENTRY_PORT)
// DOTNET_RECOVERY3-R2: opt-in CPU7C2 exception-entry port (kernel/Makefile
// EXCEPTION_ENTRY_PORT=1). The production profile compiles none of it.
#if !defined(__x86_64__)
#error "GXOS_ENABLE_EXCEPTION_ENTRY_PORT is AMD64 only"
#endif
#if defined(GXOS_ENABLE_CPL3_DIAGNOSTIC)
#error "EXCEPTION_ENTRY_PORT=1 cannot be combined with CPL3_DIAGNOSTIC=1 in RECOVERY3-R2"
#endif
#include "../arch/amd64/include/arch/interrupt_stacks.h"
#include "include/kernel/amd64_exception_frame.h"
#include "include/kernel/amd64_exception_port_foundation.h"
#endif

namespace kernel {
namespace interrupts {

namespace {
expected_page_fault_handler_t s_expected_page_fault_handler = nullptr;
}

void set_expected_page_fault_handler(expected_page_fault_handler_t handler) {
    s_expected_page_fault_handler = handler;
}

void clear_expected_page_fault_handler() {
    s_expected_page_fault_handler = nullptr;
}

bool dispatch_expected_page_fault(uint64_t fault_address,
                                  uint64_t error_code,
                                  uint64_t fault_rip,
                                  uint64_t* resume_rip) {
    return s_expected_page_fault_handler != nullptr &&
        s_expected_page_fault_handler(fault_address, error_code, fault_rip, resume_rip);
}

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

#if defined(__x86_64__)
// DOTNET_RECOVERY3-R1: shared S22R28 / CPU Improvements layout.
// null, kernel code 0x08, kernel data 0x10, user data 0x1B, user code 0x23,
// 64-bit TSS 0x28 (two slots). The TSS and its stacks are kernel-image BSS;
// nothing here is mapped user-accessible. BSP only (see
// amd64_privilege_foundation.h for the per-CPU extension point).
namespace privilege = ::kernel::amd64_privilege;
alignas(16) static uint64_t s_gdt[privilege::kGdtEntryCount];
alignas(16) static amd64_protected_task::Tss64Layout s_tss;
static privilege::FoundationFault s_privilege_fault =
    privilege::FoundationFault::NullState;
static bool s_privilege_foundation_valid = false;
#else
// GDT: 3 entries - null, code, data
static GDTEntry s_gdt[3];
#endif
static GDTPtr   s_gdtPtr;

#if defined(__x86_64__)
#if !defined(GXOS_ENABLE_EXCEPTION_ENTRY_PORT)
// Kernel-owned 16 KiB exception stack published as TSS.IST1, matching the
// shared Main/CPU Improvements symbol. R1 routes no IDT gate through IST1;
// adopting the CPU7C1 exception entry (and its IST policy) is RECOVERY3-R2.
extern "C" {
alignas(16) uint8_t gxos_exception_stack[16u * 1024u] = {};
}
static_assert(sizeof(gxos_exception_stack) == privilege::kExceptionStackBytes,
              "exception stack size diverges from the shared IST contract");
#else
// R2 port profile: exception_entry.asm owns gxos_exception_stack and the
// other CPU7C2 stacks (arch/interrupt_stacks.h). IST1 is the IRQ stack.
namespace istack = ::kernel::arch::amd64::interrupt_stacks;
namespace port = ::kernel::amd64_exception_port;
static uint64_t s_published_ist[7] = {};
static_assert(istack::kStackBytes[istack::kExceptionStack] == privilege::kExceptionStackBytes,
              "exception stack size diverges from the shared IST contract");
#endif

#if defined(GXOS_ENABLE_CPL3_DIAGNOSTIC)
// Defined by protected_task.asm, which is assembled only in the diagnostic
// profile (kernel/Makefile CPL3_DIAGNOSTIC=1).
extern "C" uint8_t gxos_amd64_user_entry_stack_bottom[];
extern "C" uint8_t gxos_amd64_user_entry_stack_top[];
#endif
#endif

static IDTEntry s_idt[kIDTSize];
static IDTPtr   s_idtPtr;
static irq_handler_t s_handlers[16] = { 0 };

// ----------------------------------------------------------------
// GDT helpers
// ----------------------------------------------------------------

#if defined(__x86_64__)
[[noreturn]] static void privilege_foundation_fail_stop(privilege::FoundationFault fault)
{
    s_privilege_fault = fault;
    s_privilege_foundation_valid = false;
    serial::puts("[PRIV] foundation=FAILED reason=");
    serial::puts(privilege::fault_name(fault));
    serial::puts(" action=halt\n");
    arch::disable_interrupts();
    for (;;) {
        arch::halt();
    }
}

#if defined(GXOS_ENABLE_EXCEPTION_ENTRY_PORT)
[[noreturn]] static void exception_port_fail_stop(const char* stage, const char* reason)
{
    s_privilege_foundation_valid = false;
    serial::puts("[EXC] exception-entry-port=FAILED stage=");
    serial::puts(stage);
    serial::puts(" reason=");
    serial::puts(reason);
    serial::puts(" action=halt\n");
    arch::disable_interrupts();
    for (;;) {
        arch::halt();
    }
}

static void exception_port_check_tss(const char* stage)
{
    const port::PortFault fault = port::validate_tss(&s_tss, s_published_ist);
    if (fault != port::PortFault::None) {
        exception_port_fail_stop(stage, port::port_fault_name(fault));
    }
}
#endif

#if defined(GXOS_ENABLE_CPL3_DIAGNOSTIC)
static uint64_t transition_stack_top()
{
    return reinterpret_cast<uintptr_t>(gxos_amd64_user_entry_stack_top);
}
#endif

static void gdt_init()
{
    s_privilege_foundation_valid = false;
    s_privilege_fault = privilege::FoundationFault::NullState;

    const uint64_t tssBase = reinterpret_cast<uintptr_t>(&s_tss);
#if !defined(GXOS_ENABLE_EXCEPTION_ENTRY_PORT)
    const uint64_t exceptionStackBase = reinterpret_cast<uintptr_t>(gxos_exception_stack);
    privilege::build_tss(&s_tss, exceptionStackBase, sizeof(gxos_exception_stack));
#else
    // CPU7C2 publication order: validate the linked stacks, write their
    // canaries and compute IST1-IST7 before the TSS is built and loaded.
    // No IDT gate exists yet and interrupts are still disabled.
    if (!istack::prepare_and_publish(s_published_ist)) {
        exception_port_fail_stop("publish", port::port_fault_name(
            port::PortFault::InterruptStacksInvalid));
    }
    port::build_tss(&s_tss, s_published_ist);
#endif
    // Writing the descriptor as "available" also makes a repeated init()
    // safe: LTR of a busy descriptor would #GP.
    privilege::build_gdt(s_gdt, tssBase);

    privilege::FoundationFault fault = privilege::validate_gdt(
        s_gdt, privilege::kGdtEntryCount, tssBase, false);
#if !defined(GXOS_ENABLE_EXCEPTION_ENTRY_PORT)
    if (fault == privilege::FoundationFault::None) {
        fault = privilege::validate_tss(&s_tss, exceptionStackBase,
                                        sizeof(gxos_exception_stack), false, 0u);
    }
#endif
    if (fault != privilege::FoundationFault::None) {
        // Nothing has been loaded yet; the firmware/boot GDT is still live.
        privilege_foundation_fail_stop(fault);
    }
#if defined(GXOS_ENABLE_EXCEPTION_ENTRY_PORT)
    exception_port_check_tss("pre-load");
#endif

    s_gdtPtr.limit = privilege::kGdtLimit;
    s_gdtPtr.base = reinterpret_cast<uint64_t>(&s_gdt[0]);

#if defined(__GNUC__) || defined(__clang__)
    // Selector values below are the shared contract's kKernelCodeSelector
    // (0x08) and kKernelDataSelector (0x10); static_asserts in
    // amd64_privilege_foundation.h pin them.
    asm volatile (
        "lgdt %0\n"
        "pushq $0x08\n"
        "leaq 1f(%%rip), %%rax\n"
        "pushq %%rax\n"
        "lretq\n"
        "1:\n"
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

    const uint16_t tssSelector = amd64_protected_task::kTssSelector;
    asm volatile ("ltr %0" : : "r"(tssSelector) : "memory");

    uint16_t taskRegister = 0u;
    asm volatile ("str %0" : "=rm"(taskRegister));
    GDTPtr loaded = {};
    asm volatile ("sgdt %0" : "=m"(loaded));
#else
    uint16_t taskRegister = 0u;
    GDTPtr loaded = {};
#endif

    fault = privilege::validate_loaded_state(taskRegister, loaded.limit, loaded.base,
                                             reinterpret_cast<uint64_t>(&s_gdt[0]),
                                             privilege::kBootstrapCpuIndex);
    if (fault == privilege::FoundationFault::None) {
        // LTR marks the in-memory descriptor busy.
        fault = privilege::validate_gdt(s_gdt, privilege::kGdtEntryCount, tssBase, true);
    }
#if !defined(GXOS_ENABLE_EXCEPTION_ENTRY_PORT)
    if (fault == privilege::FoundationFault::None) {
        fault = privilege::validate_tss(&s_tss, exceptionStackBase,
                                        sizeof(gxos_exception_stack), false, 0u);
    }
#endif
    if (fault != privilege::FoundationFault::None) {
        privilege_foundation_fail_stop(fault);
    }
#if defined(GXOS_ENABLE_EXCEPTION_ENTRY_PORT)
    exception_port_check_tss("post-load");
#endif

    s_privilege_fault = privilege::FoundationFault::None;
    s_privilege_foundation_valid = true;
    serial::puts("[GDT] GDT loaded with code/data/TSS entries, segments reloaded\n");
    serial::puts("[PRIV] foundation=valid cpu=0 gdt=7 tr=0x");
    serial::put_hex16(taskRegister);
#if !defined(GXOS_ENABLE_EXCEPTION_ENTRY_PORT)
    serial::puts(" iopb=closed rsp0=disarmed ist1=exception-stack ist2=reserved ist3=reserved\n");
#else
    serial::puts(" iopb=closed rsp0=disarmed ist1=irq ist2=nmi ist3=double-fault"
                 " ist4=machine-check ist5-7=unused\n");
#endif
}
#else
static void set_gdt_entry(int index, uint32_t base, uint32_t limit, uint8_t access, uint8_t flags)
{
    s_gdt[index].limit_low       = (uint16_t)(limit & 0xFFFF);
    s_gdt[index].base_low        = (uint16_t)(base & 0xFFFF);
    s_gdt[index].base_mid        = (uint8_t)((base >> 16) & 0xFF);
    s_gdt[index].access          = access;
    s_gdt[index].flags_limit_high = (uint8_t)(((limit >> 16) & 0x0F) | (flags & 0xF0));
    s_gdt[index].base_high       = (uint8_t)((base >> 24) & 0xFF);
}

static void gdt_init()
{
    // Entry 0: Null descriptor (required by x86)
    set_gdt_entry(0, 0, 0, 0, 0);

    // Entry 1: 32-bit code segment (selector 0x08)
    // Access: Present (0x80) | DPL=0 (0x00) | Type=code,exec,read (0x1A) = 0x9A
    // Flags: 32-bit (0x40) | 4K granularity (0x80) = 0xC0
    set_gdt_entry(1, 0, 0xFFFFF, 0x9A, 0xC0);

    // Entry 2: 32-bit data segment (selector 0x10)
    // Access: Present (0x80) | DPL=0 (0x00) | Type=data,read,write (0x12) = 0x92
    // Flags: 32-bit (0x40) | 4K granularity (0x80) = 0xC0
    set_gdt_entry(2, 0, 0xFFFFF, 0x92, 0xC0);

    // Load the GDT
    s_gdtPtr.limit = sizeof(s_gdt) - 1;
    s_gdtPtr.base = reinterpret_cast<uint32_t>(&s_gdt[0]);

#if defined(__GNUC__) || defined(__clang__)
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

    serial::puts("[GDT] GDT loaded with 3 entries, segments reloaded\n");
}
#endif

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

// ----------------------------------------------------------------
// IDT helpers
// ----------------------------------------------------------------

#if defined(__x86_64__) || defined(_M_X64)
static void set_idt_entry(int index, uint64_t addr, uint8_t type_attr)
{
    s_idt[index].offset_low  = (uint16_t)(addr & 0xFFFF);
    s_idt[index].selector    = 0x08;
    s_idt[index].ist         = 0;
    s_idt[index].type_attr   = type_attr;
    s_idt[index].offset_mid  = (uint16_t)((addr >> 16) & 0xFFFF);
    s_idt[index].offset_high = (uint32_t)((addr >> 32) & 0xFFFFFFFF);
    s_idt[index].reserved    = 0;
}
#if defined(GXOS_ENABLE_EXCEPTION_ENTRY_PORT)
static void set_idt_entry_ist(int index, uint64_t addr, uint8_t type_attr, uint8_t ist)
{
    set_idt_entry(index, addr, type_attr);
    s_idt[index].ist = static_cast<uint8_t>(ist & 0x07u);
}
#endif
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

extern "C" void irq_dispatch(uint32_t irq_number)
{
#if defined(GXOS_ENABLE_EXCEPTION_ENTRY_PORT)
    // CPU7C2: PIC stubs run on IST1 (the IRQ stack), which the CPU reloads
    // on every entry. Interrupt gates keep IF clear for the whole dispatch,
    // so a second IRQ cannot arrive; if one ever did, its frame has already
    // overwritten this one and the only safe outcome is a fail-stop.
    if (gxos_amd64_irq_depth != 0) gxos_amd64_irq_nesting_fatal(irq_number, 0);
    gxos_amd64_irq_depth = 1;
#endif
    static uint32_t irq_total = 0;
    irq_total++;
    if (irq_total <= 10) {
        serial::puts("[IRQ] dispatch irq=");
        serial::put_hex8(static_cast<uint8_t>(irq_number));
        serial::putc('\n');
    }
    if (irq_number < 16 && s_handlers[irq_number]) {
        s_handlers[irq_number]();
    }
    eoi(static_cast<uint8_t>(irq_number));
#if defined(GXOS_ENABLE_EXCEPTION_ENTRY_PORT)
    if (!istack::canary_intact(istack::kIrqStack, istack::range(istack::kIrqStack))) {
        gxos_amd64_irq_nesting_fatal(irq_number, 1);
    }
    gxos_amd64_irq_depth = 0;
#endif
}

// ----------------------------------------------------------------
// ISR stubs
// ----------------------------------------------------------------

#if defined(__GNUC__) || defined(__clang__)

#if defined(__x86_64__)

// 64-bit ISR stubs
// Stack must be 16-byte aligned before 'call'. After interrupt pushes
// SS/RSP/RFLAGS/CS/RIP (40 bytes) and we push 9 regs (72 bytes), total
// is 112 bytes. We need to sub 8 to make it 120 (divisible by 16) before call.
//
// MinGW uses Microsoft x64 ABI (first arg in RCX)
// Linux/ELF uses System V ABI (first arg in RDI)
#if defined(GXOS_ENABLE_EXCEPTION_ENTRY_PORT)
// DOTNET_RECOVERY3-R2 port profile: the CPU7C2 / Main S22R28 Microsoft x64
// stub, verbatim. The PIC gates select IST1 (the IRQ stack, 16-byte aligned
// top). The CPU pushes 40 bytes (8 mod 16) and the stub 72, so RSP is 0 mod
// 16 after the pushes and stays 16-aligned with the 32-byte home area at the
// CALL. CLD (CPU7C1) runs after the saves; IRETQ restores the interrupted DF.
// The production stub below reserves 40 bytes and therefore calls
// irq_dispatch with RSP 8 mod 16; it is left unchanged until the port is
// guest-qualified (DOTNET_RECOVERY3_R2 report, residual risks).
#if !(defined(__MINGW32__) || defined(__MINGW64__) || defined(_WIN64))
#error "the EXCEPTION_ENTRY_PORT profile supports only the Microsoft x64 (MinGW) kernel ABI"
#endif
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
        "    sub $40, %rsp\n"                              \
        "    mov $" #n ", %ecx\n"                          \
        "    call irq_dispatch\n"                          \
        "    add $40, %rsp\n"                              \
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
        "    sub $8, %rsp\n"                               \
        "    mov $" #n ", %edi\n"                          \
        "    call irq_dispatch\n"                          \
        "    add $8, %rsp\n"                               \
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

#if defined(GXOS_ENABLE_EXCEPTION_ENTRY_PORT)
// DOTNET_RECOVERY3-R2 port profile: the 32 CPU7C2 exception stubs
// (arch/amd64/exception_entry.asm) replace page_fault_stub. Vector 14 reaches
// gxos_amd64_exception_dispatch, which consults the same expected-PF hook.
#define DECLARE_EXCEPTION_STUB(n) extern "C" void exception_stub_##n();
DECLARE_EXCEPTION_STUB(0)  DECLARE_EXCEPTION_STUB(1)  DECLARE_EXCEPTION_STUB(2)
DECLARE_EXCEPTION_STUB(3)  DECLARE_EXCEPTION_STUB(4)  DECLARE_EXCEPTION_STUB(5)
DECLARE_EXCEPTION_STUB(6)  DECLARE_EXCEPTION_STUB(7)  DECLARE_EXCEPTION_STUB(8)
DECLARE_EXCEPTION_STUB(9)  DECLARE_EXCEPTION_STUB(10) DECLARE_EXCEPTION_STUB(11)
DECLARE_EXCEPTION_STUB(12) DECLARE_EXCEPTION_STUB(13) DECLARE_EXCEPTION_STUB(14)
DECLARE_EXCEPTION_STUB(15) DECLARE_EXCEPTION_STUB(16) DECLARE_EXCEPTION_STUB(17)
DECLARE_EXCEPTION_STUB(18) DECLARE_EXCEPTION_STUB(19) DECLARE_EXCEPTION_STUB(20)
DECLARE_EXCEPTION_STUB(21) DECLARE_EXCEPTION_STUB(22) DECLARE_EXCEPTION_STUB(23)
DECLARE_EXCEPTION_STUB(24) DECLARE_EXCEPTION_STUB(25) DECLARE_EXCEPTION_STUB(26)
DECLARE_EXCEPTION_STUB(27) DECLARE_EXCEPTION_STUB(28) DECLARE_EXCEPTION_STUB(29)
DECLARE_EXCEPTION_STUB(30) DECLARE_EXCEPTION_STUB(31)
#undef DECLARE_EXCEPTION_STUB
extern "C" uint8_t gxos_amd64_exception_entry_begin[];
extern "C" uint8_t gxos_amd64_exception_entry_end[];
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
#else
// Page faults push an error code before entering this stub. The expected-fault
// hook may return a replacement RIP; all other page faults remain fatal in
// the architecture dispatcher. This is deliberately separate from IRQ stubs.
extern "C" void page_fault_stub();
extern "C" uint64_t exception_dispatch(uint64_t vector, uint64_t error_code,
                                        uint64_t rip, uint64_t rflags);

#if defined(__MINGW32__) || defined(__MINGW64__) || defined(_WIN64)
asm(
    ".global page_fault_stub\n"
    "page_fault_stub:\n"
    "    push %rax\n"
    "    push %rcx\n"
    "    push %rdx\n"
    "    push %rsi\n"
    "    push %rdi\n"
    "    push %r8\n"
    "    push %r9\n"
    "    push %r10\n"
    "    push %r11\n"
    // MinGW uses the Windows x64 calling convention: reserve the 32-byte
    // home area in addition to the alignment slot before calling C++.
    "    sub $40, %rsp\n"
    "    mov 112(%rsp), %rdx\n"
    "    mov 120(%rsp), %r8\n"
    "    mov 136(%rsp), %r9\n"
    "    mov $14, %ecx\n"
    "    call exception_dispatch\n"
    "    add $40, %rsp\n"
    "    test %rax, %rax\n"
    "    jz 1f\n"
    "    mov %rax, 80(%rsp)\n"
    "    pop %r11\n"
    "    pop %r10\n"
    "    pop %r9\n"
    "    pop %r8\n"
    "    pop %rdi\n"
    "    pop %rsi\n"
    "    pop %rdx\n"
    "    pop %rcx\n"
    "    pop %rax\n"
    "    add $8, %rsp\n"
    "    iretq\n"
    "1:\n"
    "    cli\n"
    "2:\n"
    "    hlt\n"
    "    jmp 2b\n"
);
#else
asm(
    ".global page_fault_stub\n"
    "page_fault_stub:\n"
    "    push %rax\n"
    "    push %rcx\n"
    "    push %rdx\n"
    "    push %rsi\n"
    "    push %rdi\n"
    "    push %r8\n"
    "    push %r9\n"
    "    push %r10\n"
    "    push %r11\n"
    "    sub $8, %rsp\n"
    "    mov 80(%rsp), %rsi\n"
    "    mov 88(%rsp), %rdx\n"
    "    mov 104(%rsp), %rcx\n"
    "    mov $14, %edi\n"
    "    call exception_dispatch\n"
    "    add $8, %rsp\n"
    "    test %rax, %rax\n"
    "    jz 1f\n"
    "    mov %rax, 80(%rsp)\n"
    "    pop %r11\n"
    "    pop %r10\n"
    "    pop %r9\n"
    "    pop %r8\n"
    "    pop %rdi\n"
    "    pop %rsi\n"
    "    pop %rdx\n"
    "    pop %rcx\n"
    "    pop %rax\n"
    "    add $8, %rsp\n"
    "    iretq\n"
    "1:\n"
    "    cli\n"
    "2:\n"
    "    hlt\n"
    "    jmp 2b\n"
);
#endif
#endif // GXOS_ENABLE_EXCEPTION_ENTRY_PORT

typedef void (*stub_fn)();
static stub_fn s_stubs[16] = {
    irq_stub_0,  irq_stub_1,  irq_stub_2,  irq_stub_3,
    irq_stub_4,  irq_stub_5,  irq_stub_6,  irq_stub_7,
    irq_stub_8,  irq_stub_9,  irq_stub_10, irq_stub_11,
    irq_stub_12, irq_stub_13, irq_stub_14, irq_stub_15
};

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

#if defined(GXOS_ENABLE_EXCEPTION_ENTRY_PORT)
static uint64_t idt_gate_offset(int v)
{
    return static_cast<uint64_t>(s_idt[v].offset_low) |
           (static_cast<uint64_t>(s_idt[v].offset_mid) << 16) |
           (static_cast<uint64_t>(s_idt[v].offset_high) << 32);
}

static bool idt_gate_is(int v, uint64_t target, uint8_t ist)
{
    return idt_gate_offset(v) == target && target != 0u &&
           s_idt[v].selector == amd64_protected_task::kKernelCodeSelector &&
           s_idt[v].type_attr == 0x8Eu && s_idt[v].ist == ist && s_idt[v].reserved == 0u;
}

// CPU7C2 post-LIDT verification, plus the R2 rule that no gate other than
// the 32 exception and 16 PIC gates is present (in particular no vector 0x80
// user-exit gate). Runs with interrupts disabled; any mismatch halts.
static void exception_port_verify_idt()
{
    const uint64_t entryBegin = reinterpret_cast<uint64_t>(gxos_amd64_exception_entry_begin);
    const uint64_t entryEnd = reinterpret_cast<uint64_t>(gxos_amd64_exception_entry_end);
    bool exceptionGates = entryEnd > entryBegin;
    for (int v = 0; v < 32; ++v) {
        const uint64_t stub = reinterpret_cast<uint64_t>(s_exception_stubs[v]);
        exceptionGates = exceptionGates && stub >= entryBegin && stub < entryEnd &&
            idt_gate_is(v, stub, istack::vector_ist(static_cast<uint32_t>(v)));
    }
    bool irqGates = true;
    for (int i = 0; i < 16; ++i) {
        irqGates = irqGates && idt_gate_is(kIRQBase + i, reinterpret_cast<uint64_t>(s_stubs[i]),
                                           istack::kStackIst[istack::kIrqStack]);
    }
    bool otherGatesAbsent = true;
    for (int v = kIRQBase + 16; v < kIDTSize; ++v) {
        otherGatesAbsent = otherGatesAbsent && s_idt[v].type_attr == 0u &&
                           idt_gate_offset(v) == 0u && s_idt[v].ist == 0u;
    }
    IDTPtr loaded = {};
    asm volatile ("sidt %0" : "=m"(loaded));
    const bool idtrOk = loaded.base == reinterpret_cast<uint64_t>(&s_idt[0]) &&
                        loaded.limit == sizeof(s_idt) - 1u;
    const bool idtOk = exceptionGates && irqGates && otherGatesAbsent && idtrOk;

    const uint64_t tssIst[7] = { s_tss.ist1, s_tss.ist2, s_tss.ist3, s_tss.ist4,
                                 s_tss.ist5, s_tss.ist6, s_tss.ist7 };
    istack::report_layout(tssIst, idtOk);
    istack::StackRange layout[istack::kStackCount];
    istack::linked_layout(layout);
    if (!exceptionGates) exception_port_fail_stop("idt", "exception-gates");
    if (!irqGates) exception_port_fail_stop("idt", "irq-gates");
    if (!otherGatesAbsent) exception_port_fail_stop("idt", "unexpected-gate");
    if (!idtrOk) exception_port_fail_stop("idt", "idtr");
    if (!istack::ist_table_matches(tssIst, layout)) exception_port_fail_stop("tss", "ist-table");
    exception_port_check_tss("post-lidt");
    serial::puts("[EXC] exception-entry-port=installed vectors=32 irq-ist=1 nmi-ist=2"
                 " df-ist=3 mc-ist=4 vector14=exception_stub_14 gate0x80=absent"
                 " cpl3-entry=disabled recovery=none\n");
}
#endif

// ----------------------------------------------------------------
// Public API  (x86 / amd64)
// ----------------------------------------------------------------

void init()
{
    // CRITICAL: Set up our own GDT first, before any interrupt handling.
    // The UEFI-provided GDT may not be accessible after ExitBootServices
    // or may not be mapped in the kernel's page tables.
    gdt_init();
#if defined(__x86_64__) && defined(GXOS_ENABLE_CPL3_DIAGNOSTIC)
    protected_task::report_foundation_readiness();
#endif

    for (int i = 0; i < kIDTSize; ++i) {
        set_idt_entry(i, 0, 0);
    }

#if defined(GXOS_ENABLE_EXCEPTION_ENTRY_PORT)
    // CPU7C2: NMI IST2, #DF IST3, #MC IST4; every other exception IST0.
    for (int i = 0; i < 32; ++i) {
        set_idt_entry_ist(i, reinterpret_cast<uint64_t>(s_exception_stubs[i]), 0x8E,
                          istack::vector_ist(static_cast<uint32_t>(i)));
    }
#endif

    pic_remap();

    for (int i = 0; i < 16; ++i) {
#if defined(GXOS_ENABLE_EXCEPTION_ENTRY_PORT)
        // CPU7C2: PIC gates select IST1, the dedicated IRQ stack.
        set_idt_entry_ist(kIRQBase + i, reinterpret_cast<uint64_t>(s_stubs[i]), 0x8E,
                          istack::vector_ist(static_cast<uint32_t>(kIRQBase + i)));
#elif defined(__x86_64__) || defined(_M_X64)
        set_idt_entry(kIRQBase + i,
                      reinterpret_cast<uint64_t>(s_stubs[i]),
                      0x8E);
#else
        set_idt_entry(kIRQBase + i,
                      reinterpret_cast<uint32_t>(s_stubs[i]),
                      0x8E);
#endif
    }
#if defined(GXOS_ENABLE_EXCEPTION_ENTRY_PORT)
    // Vector 14 is exception_stub_14 (installed above); page_fault_stub is
    // not linked in this profile.
#elif defined(__x86_64__) || defined(_M_X64)
    set_idt_entry(14, reinterpret_cast<uint64_t>(page_fault_stub), 0x8E);
#endif

    load_idt();
#if defined(GXOS_ENABLE_EXCEPTION_ENTRY_PORT)
    exception_port_verify_idt();
#endif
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

// ----------------------------------------------------------------
// AMD64 privilege foundation queries (DOTNET_RECOVERY3-R1)
// Names and contracts follow Main S22R28 / CPU Improvements so the
// protected-task port can consume them unchanged.
// ----------------------------------------------------------------

bool privilege_foundation_valid()
{
#if defined(__x86_64__)
    return s_privilege_foundation_valid &&
           s_privilege_fault == privilege::FoundationFault::None;
#else
    return false;
#endif
}

uint32_t privilege_foundation_fault()
{
#if defined(__x86_64__)
    return static_cast<uint32_t>(s_privilege_fault);
#else
    return 0xFFFFFFFFu;
#endif
}

bool user_selectors_valid()
{
#if defined(__x86_64__)
    return privilege_foundation_valid();
#else
    return false;
#endif
}

bool set_user_entry_stack(uint64_t stackBase, uint64_t stackBytes)
{
#if defined(__x86_64__) && defined(GXOS_ENABLE_CPL3_DIAGNOSTIC)
    const uint64_t ownedBase =
        reinterpret_cast<uintptr_t>(gxos_amd64_user_entry_stack_bottom);
    const uint64_t ownedTop = transition_stack_top();
    if (!privilege::rsp0_request_valid(privilege_foundation_valid(),
                                       privilege::kBootstrapCpuIndex,
                                       stackBase, stackBytes,
                                       ownedBase, ownedTop)) {
        return false;
    }
    s_tss.rsp0 = ownedTop;
    return privilege::validate_tss(&s_tss,
               reinterpret_cast<uintptr_t>(gxos_exception_stack),
               sizeof(gxos_exception_stack), true, ownedTop) ==
           privilege::FoundationFault::None;
#else
    // The default profile owns no transition stack and can never arm RSP0.
    (void)stackBase;
    (void)stackBytes;
    return false;
#endif
}

void clear_user_entry_stack()
{
#if defined(__x86_64__)
    s_tss.rsp0 = 0u;
#endif
}

bool user_exit_gate_valid()
{
    // RECOVERY3-R1 installs no DPL3 vector 0x80 gate. The exit dispatcher,
    // task address space and recovery continuation are not ported yet, so the
    // gate is reported invalid in every profile and no CPL3 entry can pass
    // the protected-task readiness checks.
    return false;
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

bool privilege_foundation_valid() { return false; }
uint32_t privilege_foundation_fault() { return 0xFFFFFFFFu; }
bool user_selectors_valid() { return false; }
bool set_user_entry_stack(uint64_t stackBase, uint64_t stackBytes)
{
    (void)stackBase;
    (void)stackBytes;
    return false;
}
void clear_user_entry_stack() {}
bool user_exit_gate_valid() { return false; }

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

