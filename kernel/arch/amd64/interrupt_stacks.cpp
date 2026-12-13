//
// AMD64 interrupt and exception stack ownership (CPU7C2).
//
// Boot-time publication and validation of the linked stacks, the PIC nesting
// guard, and the fatal reports for rejected nested exceptions and for the
// NMI, #DF and #MC emergency entries. The reports use only polled COM1
// output and reads of the saved frames: no allocation, no locks, no
// interrupts, no recovery.
//

#include "include/arch/interrupt_stacks.h"
#include "kernel/native_elf_fault.h"
#include "kernel/serial_debug.h"
#include "kernel/amd64_guard_pages.h"

using kernel::native_elf::NativeExceptionFrame;

extern "C" uint8_t gxos_amd64_user_entry_stack_bottom[];
extern "C" uint8_t gxos_amd64_user_entry_stack_top[];

#if defined(GXOS_ENABLE_STACK_ISOLATION_DIAGNOSTIC)
// CPU7C2 diagnostic (interrupts.cpp): the copy of the active frame taken
// before the deliberate nested #BP, and a sentinel on the dispatcher stack.
extern "C" NativeExceptionFrame gxos_cpu7c2_expected_active_frame;
extern "C" volatile uint64_t gxos_cpu7c2_dispatcher_sentinel_address;
extern "C" volatile uint64_t gxos_cpu7c2_nested_armed;
constexpr uint64_t kCpu7c2DispatcherSentinel = 0xC7C2D15FA7C4E2A1ull;
#endif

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

void put_frame(const char* label, const NativeExceptionFrame* f)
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
    const StackRange rsp0 = { reinterpret_cast<uint64_t>(gxos_amd64_user_entry_stack_bottom),
                              reinterpret_cast<uint64_t>(gxos_amd64_user_entry_stack_top) };
    if (rsp_on_stack(rsp0, rsp)) return "tss-rsp0";
    if (kernel::memory::guard_pages::runtime_stack_owns(rsp)) return "native-elf-runtime";  // CPU7D3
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
        { reinterpret_cast<uint64_t>(gxos_amd64_user_entry_stack_bottom),
          reinterpret_cast<uint64_t>(gxos_amd64_user_entry_stack_top) },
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
    serial::puts(" separators=16KiB guard-pages=pending-cpu7d2-install\n");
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
extern "C" void gxos_amd64_nested_exception_fatal(const NativeExceptionFrame* nested,
                                                  const NativeExceptionFrame* active)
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
    serial::puts(active && nestedAddress + sizeof(NativeExceptionFrame) <= activeAddress ? "below-nested"
                 : active ? "nested-not-below" : "no-active-frame");
    serial::putc('\n');
#if defined(GXOS_ENABLE_STACK_ISOLATION_DIAGNOSTIC)
    if (gxos_cpu7c2_nested_armed && active) {
        const uint64_t* expected = reinterpret_cast<const uint64_t*>(&gxos_cpu7c2_expected_active_frame);
        const uint64_t* seen = reinterpret_cast<const uint64_t*>(active);
        bool same = true;
        for (uint32_t i = 0; i < sizeof(NativeExceptionFrame) / 8u; ++i) same = same && expected[i] == seen[i];
        const uint64_t sentinelAddress = gxos_cpu7c2_dispatcher_sentinel_address;
        const bool sentinel = sentinelAddress != 0 &&
            *reinterpret_cast<const volatile uint64_t*>(sentinelAddress) == kCpu7c2DispatcherSentinel;
        serial::puts("[CPU7C2] nested-exception=fail-stopped active-frame=");
        serial::puts(same ? "intact" : "CORRUPT");
        serial::puts(" dispatcher-sentinel=");
        serial::puts(sentinel ? "intact" : "CORRUPT");
        serial::puts(" sentinel-stack=");
        serial::puts(is::stack_of(sentinelAddress));
        serial::puts(" nested-vector=0x"); serial::put_hex64(nested ? nested->vector : ~0ull);
        serial::puts(" resumed=0\n");
    }
#endif
    is::put_state();
    serial::puts("[CPU-FATAL] halted=1\n");
}

// NMI, #DF and #MC (exception_entry.asm), on their own IST stack.
extern "C" void gxos_amd64_emergency_fatal(const NativeExceptionFrame* frame)
{
    uint64_t rsp = 0;
    asm volatile("mov %%rsp, %0" : "=r"(rsp));
    serial::puts("[CPU-FATAL] vector=0x"); serial::put_hex64(frame->vector);
    serial::puts(" name="); serial::puts(is::vector_name(frame->vector));
    serial::puts(" policy=halt-no-iret frame-stack="); serial::puts(is::stack_of(reinterpret_cast<uint64_t>(frame)));
    serial::puts(" report-stack="); serial::puts(is::stack_of(rsp));
    serial::puts(" interrupted-stack="); serial::puts(is::stack_of(frame->rsp));
    serial::putc('\n');
    if (frame->vector == is::kDoubleFaultVector) {
        // CPU7D2: a #PF that could not be delivered because its frame push hit
        // a guard leaves the guard address in CR2. Classification only reads
        // static data; this report runs on the IST3 stack.
        uint64_t cr2 = 0;
        asm volatile("mov %%cr2, %0" : "=r"(cr2));
        if (!kernel::memory::guard_pages::report_if_guard_hit("double-fault", cr2, frame->rip, frame->rsp,
                                                              frame->errorCode)) {
            serial::puts("[CPU7D2] double-fault cr2=0x"); serial::put_hex64(cr2);
            serial::puts(" guard=none\n");
        }
    }
    is::put_frame("[CPU-FATAL] emergency", frame);
    is::put_state();
    serial::puts("[CPU-FATAL] halted=1\n");
}
