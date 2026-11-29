//
// AMD64 interrupt and exception stack ownership (CPU7C2), .NET Support port.
//
// DOTNET_RECOVERY3-R2 adaptation of CPU Improvements CPU7C2
// 95065ba2397d6725a6eeba8c13a65aadf22fc8d2 kernel/arch/amd64/interrupt_stacks.cpp.
// Differences, all because of what .NET links in this profile:
//   * The frame type is kernel::amd64_exception_entry::ExceptionFrame
//     (same layout as kernel::native_elf::NativeExceptionFrame).
//   * The foreign range checked against the interrupt stacks is the boot
//     stack (boot.asm), not TSS RSP0: the EXCEPTION_ENTRY_PORT profile cannot
//     be combined with CPL3_DIAGNOSTIC, so no RSP0 stack is linked. The
//     fatal reports name the boot stack instead of "tss-rsp0".
//   * The CPU7C2 STACK_ISOLATION_DIAGNOSTIC probe hooks are not ported.
// The contract header arch/interrupt_stacks.h is byte-identical to CPU7C2.
//
// Compiled only in the EXCEPTION_ENTRY_PORT=1 profile (kernel/Makefile).
//

#if defined(__x86_64__) && defined(GXOS_ENABLE_EXCEPTION_ENTRY_PORT)

#include "include/arch/interrupt_stacks.h"
#include "kernel/amd64_exception_frame.h"
#include "kernel/serial_debug.h"

using kernel::amd64_exception_entry::ExceptionFrame;

extern "C" uint8_t boot_stack_bottom[];
extern "C" uint8_t boot_stack_top[];

extern "C" {
volatile uint32_t gxos_amd64_irq_depth = 0;
}

namespace kernel {
namespace arch {
namespace amd64 {
namespace interrupt_stacks {

namespace {
StackRange s_layout[kStackCount] = {};
bool s_published = false;

void put_frame(const char* label, const ExceptionFrame* f)
{
    serial::puts(label);
    serial::puts(" frame=0x"); serial::put_hex64(reinterpret_cast<uint64_t>(f));
    if (!f) { serial::putc('\n'); return; }
    serial::puts(" vector=0x"); serial::put_hex64(f->vector);
    serial::puts(" error=0x"); serial::put_hex64(f->errorCode);
    serial::puts(" rip=0x"); serial::put_hex64(f->rip);
    serial::puts(" cs=0x"); serial::put_hex64(f->cs);
    serial::puts(" rflags=0x"); serial::put_hex64(f->rflags);
    serial::puts(" rsp=0x"); serial::put_hex64(f->rsp);
    serial::puts(" ss=0x"); serial::put_hex64(f->ss);
    serial::putc('\n');
}

const char* stack_of(uint64_t rsp)
{
    if (!s_published) return "unpublished";
    const uint32_t id = owning_stack(s_layout, rsp);
    if (id != kStackCount) return stack_name(id);
    const StackRange boot = { reinterpret_cast<uint64_t>(boot_stack_bottom),
                              reinterpret_cast<uint64_t>(boot_stack_top) };
    if (rsp_on_stack(boot, rsp)) return "boot";
    return "other";
}

void put_state()
{
    serial::puts("[CPU-FATAL] exception-depth=0x"); serial::put_hex64(gxos_amd64_exception_depth);
    serial::puts(" irq-depth=0x"); serial::put_hex32(gxos_amd64_irq_depth);
    serial::puts(" active-frame=0x"); serial::put_hex64(gxos_amd64_exception_active_frame);
    serial::puts(" latch=0x"); serial::put_hex64(gxos_amd64_fatal_latch);
    serial::puts(" canaries=");
    for (uint32_t i = 0; i < kStackCount; ++i) {
        if (i) serial::putc(',');
        serial::puts(stack_name(i));
        serial::putc(':');
        serial::puts(!s_published ? "?" : canary_intact(i, s_layout[i]) ? "ok" : "CORRUPT");
    }
    serial::putc('\n');
}

const char* vector_name(uint64_t v)
{
    return v == kNmiVector ? "NMI" : v == kDoubleFaultVector ? "#DF"
        : v == kMachineCheckVector ? "#MC" : "exception";
}
} // namespace

bool prepare_and_publish(uint64_t (&istOut)[7])
{
    linked_layout(s_layout);
    const StackRange foreign[] = {
        { reinterpret_cast<uint64_t>(boot_stack_bottom),
          reinterpret_cast<uint64_t>(boot_stack_top) },
    };
    const LayoutStatus status = validate_layout(s_layout, foreign, 1);
    if (status != LayoutStatus::Valid) {
        serial::puts("[CPU7C2] interrupt-stacks=INVALID reason=");
        serial::puts(layout_status_name(status));
        serial::puts(" fail-stop=1\n");
        return false;
    }
    for (uint32_t i = 0; i < kStackCount; ++i) write_canary(i, s_layout[i]);
    for (uint32_t i = 0; i < 7; ++i) istOut[i] = 0;
    for (uint32_t i = 0; i < kStackCount; ++i) {
        if (kStackIst[i] != 0) istOut[kStackIst[i] - 1u] = s_layout[i].top & ~0xFull;
    }
    s_published = true;
    return ist_table_matches(istOut, s_layout);
}

void report_layout(const uint64_t (&ist)[7], bool idtMatches)
{
    serial::puts("[CPU7C2] interrupt-stacks=");
    serial::puts(idtMatches && ist_table_matches(ist, s_layout) ? "verified" : "MISMATCH");
    for (uint32_t i = 0; i < kStackCount; ++i) {
        serial::putc(' ');
        serial::puts(stack_name(i));
        serial::puts("=0x"); serial::put_hex64(s_layout[i].base);
        serial::puts("..0x"); serial::put_hex64(s_layout[i].top);
        if (kStackIst[i]) { serial::puts("/ist"); serial::putc(static_cast<char>('0' + kStackIst[i])); }
    }
    serial::puts(" separators=4KiB-mapped guard-pages=none\n");
}

const StackRange& range(uint32_t id) { return s_layout[id]; }
bool published() { return s_published; }

} // namespace interrupt_stacks
} // namespace amd64
} // namespace arch
} // namespace kernel

namespace is = kernel::arch::amd64::interrupt_stacks;
namespace serial = kernel::serial;

extern "C" bool gxos_amd64_exception_stack_intact()
{
    return is::published() && is::canary_intact(is::kExceptionStack, is::range(is::kExceptionStack));
}

static bool claim_fatal(uint64_t vector)
{
    uint64_t expected = 0;
    return __atomic_compare_exchange_n(&gxos_amd64_fatal_latch, &expected, vector + 1u, false,
                                       __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

// Called from irq_dispatch (IRQ stack, IF=0). The PIC stubs use IST1, which
// the CPU reloads on every entry; a second IRQ while one is dispatched has
// already overwritten the first frame, so this can only fail-stop.
extern "C" void gxos_amd64_irq_nesting_fatal(uint32_t irq, uint32_t reason)
{
    if (!claim_fatal(0x20u + irq)) {
        __atomic_add_fetch(&gxos_amd64_secondary_fatal_count, 1u, __ATOMIC_SEQ_CST);
        for (;;) asm volatile("cli; hlt");
    }
    uint64_t rsp = 0;
    asm volatile("mov %%rsp, %0" : "=r"(rsp));
    serial::puts("[CPU-FATAL] irq=0x"); serial::put_hex8(static_cast<uint8_t>(irq));
    serial::puts(reason == 0 ? " reason=irq-nested" : " reason=irq-stack-canary");
    serial::puts(" rsp=0x"); serial::put_hex64(rsp);
    serial::puts(" stack="); serial::puts(is::published() ? "irq" : "unpublished");
    serial::puts(" policy=halt\n");
    for (;;) asm volatile("cli; hlt");
}

// Rejected nested exception (exception_entry.asm). Runs on the nested-fatal
// stack. Never resumes either frame.
extern "C" void gxos_amd64_nested_exception_fatal(const ExceptionFrame* nested,
                                                  const ExceptionFrame* active)
{
    const uint64_t nestedAddress = reinterpret_cast<uint64_t>(nested);
    const uint64_t activeAddress = reinterpret_cast<uint64_t>(active);
    uint64_t rsp = 0;
    asm volatile("mov %%rsp, %0" : "=r"(rsp));
    serial::puts("[CPU-FATAL] nested-exception policy=halt nested-frame-stack=");
    serial::puts(is::stack_of(nestedAddress));
    serial::puts(" active-frame-stack=");
    serial::puts(active ? is::stack_of(activeAddress) : "none");
    serial::puts(" report-stack=");
    serial::puts(is::stack_of(rsp));
    serial::putc('\n');
    is::put_frame("[CPU-FATAL] nested", nested);
    is::put_frame("[CPU-FATAL] active", active);
    serial::puts("[CPU-FATAL] active-preserved=");
    serial::puts(active && nestedAddress + sizeof(ExceptionFrame) <= activeAddress ? "below-nested"
                 : active ? "nested-not-below" : "no-active-frame");
    serial::putc('\n');
    is::put_state();
    serial::puts("[CPU-FATAL] halted=1\n");
}

// NMI, #DF and #MC (exception_entry.asm), on their own IST stack.
extern "C" void gxos_amd64_emergency_fatal(const ExceptionFrame* frame)
{
    uint64_t rsp = 0;
    asm volatile("mov %%rsp, %0" : "=r"(rsp));
    serial::puts("[CPU-FATAL] vector=0x"); serial::put_hex64(frame->vector);
    serial::puts(" name="); serial::puts(is::vector_name(frame->vector));
    serial::puts(" policy=halt-no-iret frame-stack="); serial::puts(is::stack_of(reinterpret_cast<uint64_t>(frame)));
    serial::puts(" report-stack="); serial::puts(is::stack_of(rsp));
    serial::puts(" interrupted-stack="); serial::puts(is::stack_of(frame->rsp));
    serial::putc('\n');
    is::put_frame("[CPU-FATAL] emergency", frame);
    is::put_state();
    serial::puts("[CPU-FATAL] halted=1\n");
}

#endif // __x86_64__ && GXOS_ENABLE_EXCEPTION_ENTRY_PORT
