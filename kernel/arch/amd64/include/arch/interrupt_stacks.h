//
// AMD64 interrupt and exception stack ownership contract (CPU7C2).
//
// The storage lives in kernel/arch/amd64/exception_entry.asm. This header is
// the single description of what each stack is for, which IST slot selects
// it, and the checks the kernel (and the hosted tests) apply to the linked
// layout. It is freestanding and has no kernel dependencies so the hosted
// tests can include it unchanged.
//
//   Stack            Bytes   Selected by                  Runs
//   exception        16384   software, common entry       C++ dispatch of vectors 0-31 except 2/8/18
//   nested-fatal      8192   software, common entry       report of a rejected nested exception
//   irq              16384   IST1 (PIC vectors 32-47)     PIC stubs and irq_dispatch
//   nmi               8192   IST2 (vector 2)              NMI fatal report
//   double-fault      8192   IST3 (vector 8)              #DF fatal report
//   machine-check     8192   IST4 (vector 18)             #MC fatal report
//
// Every stack is page aligned and separated from its neighbours by one
// 16 KiB separator, with one more above the last stack. CPU7D2 makes every
// separator a non-present guard in the kernel virtual alias before the first
// STI (kernel/core/include/kernel/amd64_kernel_guard_pages.h), so an overflow
// faults into the guard. The physical identity alias of the same frames stays
// mapped; the canary at the bottom of each stack remains the second check.
//

#ifndef ARCH_AMD64_INTERRUPT_STACKS_H
#define ARCH_AMD64_INTERRUPT_STACKS_H

#include <stdint.h>

namespace kernel {
namespace arch {
namespace amd64 {
namespace interrupt_stacks {

enum StackId : uint32_t {
    kExceptionStack = 0,
    kNestedFatalStack,
    kIrqStack,
    kNmiStack,
    kDoubleFaultStack,
    kMachineCheckStack,
    kStackCount
};

constexpr uint64_t kPageBytes = 4096;
constexpr uint64_t kSeparatorBytes = 4u * kPageBytes;  // == guard_pages::kGuardBytes
constexpr uint64_t kCanaryWords = 8;
constexpr uint64_t kCanaryBytes = kCanaryWords * 8u;
constexpr uint64_t kCanaryBase = 0x7C2C57AC4CA9A400ull;

constexpr uint64_t kStackBytes[kStackCount] = {
    16384u,  // exception
    8192u,   // nested-fatal
    16384u,  // irq
    8192u,   // nmi
    8192u,   // double-fault
    8192u,   // machine-check
};

// TSS IST slot (1-7) that selects each stack, or 0 when the stack is entered
// by software from the exception common entry.
constexpr uint8_t kStackIst[kStackCount] = { 0, 0, 1, 2, 3, 4 };

constexpr const char* stack_name(uint32_t id) {
    return id == kExceptionStack ? "exception"
        : id == kNestedFatalStack ? "nested-fatal"
        : id == kIrqStack ? "irq"
        : id == kNmiStack ? "nmi"
        : id == kDoubleFaultStack ? "double-fault"
        : id == kMachineCheckStack ? "machine-check"
        : "other";
}

// IDT IST field for each gate the kernel installs. Exceptions other than the
// three emergency vectors stay on IST0: at CPL0 the CPU pushes the hardware
// frame on the interrupted stack, and the common entry moves C++ dispatch to
// the exception stack. From CPL3 the CPU uses TSS RSP0 (unchanged by CPU7C2).
constexpr uint8_t kNmiVector = 2;
constexpr uint8_t kDoubleFaultVector = 8;
constexpr uint8_t kMachineCheckVector = 18;
constexpr uint8_t kIrqVectorBase = 32;
constexpr uint8_t kIrqVectorCount = 16;
constexpr uint8_t kUserExitVector = 0x80;

constexpr uint8_t vector_ist(uint32_t vector) {
    return vector == kNmiVector ? kStackIst[kNmiStack]
        : vector == kDoubleFaultVector ? kStackIst[kDoubleFaultStack]
        : vector == kMachineCheckVector ? kStackIst[kMachineCheckStack]
        : (vector >= kIrqVectorBase && vector < kIrqVectorBase + kIrqVectorCount)
            ? kStackIst[kIrqStack]
        : 0u;
}

constexpr bool vector_is_emergency(uint32_t vector) {
    return vector == kNmiVector || vector == kDoubleFaultVector || vector == kMachineCheckVector;
}

struct StackRange {
    uint64_t base;  // lowest byte
    uint64_t top;   // one past the highest byte; the initial RSP
};

constexpr bool range_contains(const StackRange& r, uint64_t address) {
    return address >= r.base && address < r.top;
}

// The frame pointer an entry stub hands over (RSP after its pushes) may equal
// the top only if nothing was pushed, so "on this stack" means base < rsp <= top.
constexpr bool rsp_on_stack(const StackRange& r, uint64_t rsp) {
    return rsp > r.base && rsp <= r.top;
}

constexpr bool ranges_overlap(const StackRange& a, const StackRange& b) {
    return a.base < b.top && b.base < a.top;
}

enum class LayoutStatus : uint32_t {
    Valid = 0,
    Misaligned,
    WrongSize,
    Overlap,
    NoSeparator,
    OverlapsForeign,
};

constexpr const char* layout_status_name(LayoutStatus s) {
    return s == LayoutStatus::Valid ? "valid"
        : s == LayoutStatus::Misaligned ? "misaligned"
        : s == LayoutStatus::WrongSize ? "wrong-size"
        : s == LayoutStatus::Overlap ? "overlap"
        : s == LayoutStatus::NoSeparator ? "no-separator"
        : s == LayoutStatus::OverlapsForeign ? "overlaps-foreign"
        : "unknown";
}

// Checks the linked layout: page-aligned bases and tops, the contract sizes,
// no overlap, at least one separator page between any two stacks, and no
// overlap with any foreign range (another stack the kernel owns, for example
// TSS RSP0 or the boot stack).
inline LayoutStatus validate_layout(const StackRange (&stacks)[kStackCount],
                                    const StackRange* foreign, uint32_t foreignCount) {
    for (uint32_t i = 0; i < kStackCount; ++i) {
        const StackRange& r = stacks[i];
        if ((r.base & (kPageBytes - 1u)) != 0 || (r.top & (kPageBytes - 1u)) != 0) {
            return LayoutStatus::Misaligned;
        }
        if (r.top <= r.base || r.top - r.base != kStackBytes[i]) return LayoutStatus::WrongSize;
    }
    for (uint32_t i = 0; i < kStackCount; ++i) {
        for (uint32_t j = i + 1; j < kStackCount; ++j) {
            const StackRange& a = stacks[i];
            const StackRange& b = stacks[j];
            if (ranges_overlap(a, b)) return LayoutStatus::Overlap;
            const uint64_t gap = a.top <= b.base ? b.base - a.top : a.base - b.top;
            if (gap < kSeparatorBytes) return LayoutStatus::NoSeparator;
        }
        for (uint32_t f = 0; foreign && f < foreignCount; ++f) {
            if (ranges_overlap(stacks[i], foreign[f])) return LayoutStatus::OverlapsForeign;
        }
    }
    return LayoutStatus::Valid;
}

// TSS IST pointers must select exactly the contract stacks: IST1-IST4 are the
// 16-byte-aligned tops of irq, nmi, double-fault and machine-check, IST5-IST7
// are unused (zero).
inline bool ist_table_matches(const uint64_t (&ist)[7], const StackRange (&stacks)[kStackCount]) {
    uint64_t expected[7] = {0, 0, 0, 0, 0, 0, 0};
    for (uint32_t i = 0; i < kStackCount; ++i) {
        if (kStackIst[i] != 0) expected[kStackIst[i] - 1u] = stacks[i].top & ~0xFull;
    }
    for (uint32_t i = 0; i < 7; ++i) {
        if (ist[i] != expected[i]) return false;
        if (ist[i] != 0 && (ist[i] & 0xFu) != 0) return false;
    }
    return true;
}

constexpr uint64_t canary_word(uint32_t id, uint32_t word) {
    return kCanaryBase ^ (static_cast<uint64_t>(id) << 8) ^ word;
}

inline void write_canary(uint32_t id, const StackRange& r) {
    volatile uint64_t* words = reinterpret_cast<volatile uint64_t*>(r.base);
    for (uint32_t w = 0; w < kCanaryWords; ++w) words[w] = canary_word(id, w);
}

inline bool canary_intact(uint32_t id, const StackRange& r) {
    const volatile uint64_t* words = reinterpret_cast<const volatile uint64_t*>(r.base);
    for (uint32_t w = 0; w < kCanaryWords; ++w) {
        if (words[w] != canary_word(id, w)) return false;
    }
    return true;
}

// Index of the contract stack an address belongs to, or kStackCount.
inline uint32_t owning_stack(const StackRange (&stacks)[kStackCount], uint64_t rsp) {
    for (uint32_t i = 0; i < kStackCount; ++i) {
        if (rsp_on_stack(stacks[i], rsp)) return i;
    }
    return kStackCount;
}

} // namespace interrupt_stacks
} // namespace amd64
} // namespace arch
} // namespace kernel

// Linked storage and nesting state (exception_entry.asm).
extern "C" {
extern uint8_t gxos_exception_stack[];
extern uint8_t gxos_exception_stack_end[];
extern uint8_t gxos_amd64_nested_fatal_stack[];
extern uint8_t gxos_amd64_nested_fatal_stack_end[];
extern uint8_t gxos_amd64_irq_stack[];
extern uint8_t gxos_amd64_irq_stack_end[];
extern uint8_t gxos_amd64_nmi_stack[];
extern uint8_t gxos_amd64_nmi_stack_end[];
extern uint8_t gxos_amd64_double_fault_stack[];
extern uint8_t gxos_amd64_double_fault_stack_end[];
extern uint8_t gxos_amd64_machine_check_stack[];
extern uint8_t gxos_amd64_machine_check_stack_end[];

// 0 when no ordinary exception is being dispatched, 1 while one is.
extern volatile uint64_t gxos_amd64_exception_depth;
// Frame of the exception being dispatched (valid while depth is 1).
extern volatile uint64_t gxos_amd64_exception_active_frame;
// 0, or (vector + 1) of the first fatal entry (emergency vector or rejected
// nesting). Once set no exception is dispatched or resumed again.
extern volatile uint64_t gxos_amd64_fatal_latch;
extern volatile uint64_t gxos_amd64_secondary_fatal_count;
extern volatile uint64_t gxos_amd64_secondary_fatal_vector;
extern volatile uint64_t gxos_amd64_nmi_during_fatal_count;
// PIC dispatch depth (interrupt_stacks.cpp), 0 or 1.
extern volatile uint32_t gxos_amd64_irq_depth;
void gxos_amd64_irq_nesting_fatal(uint32_t irq, uint32_t reason);
}

namespace kernel {
namespace arch {
namespace amd64 {
namespace interrupt_stacks {

inline void linked_layout(StackRange (&out)[kStackCount]) {
    out[kExceptionStack] = { reinterpret_cast<uint64_t>(gxos_exception_stack),
                             reinterpret_cast<uint64_t>(gxos_exception_stack_end) };
    out[kNestedFatalStack] = { reinterpret_cast<uint64_t>(gxos_amd64_nested_fatal_stack),
                               reinterpret_cast<uint64_t>(gxos_amd64_nested_fatal_stack_end) };
    out[kIrqStack] = { reinterpret_cast<uint64_t>(gxos_amd64_irq_stack),
                       reinterpret_cast<uint64_t>(gxos_amd64_irq_stack_end) };
    out[kNmiStack] = { reinterpret_cast<uint64_t>(gxos_amd64_nmi_stack),
                       reinterpret_cast<uint64_t>(gxos_amd64_nmi_stack_end) };
    out[kDoubleFaultStack] = { reinterpret_cast<uint64_t>(gxos_amd64_double_fault_stack),
                               reinterpret_cast<uint64_t>(gxos_amd64_double_fault_stack_end) };
    out[kMachineCheckStack] = { reinterpret_cast<uint64_t>(gxos_amd64_machine_check_stack),
                                reinterpret_cast<uint64_t>(gxos_amd64_machine_check_stack_end) };
}

// Kernel only (interrupt_stacks.cpp). prepare_and_publish validates the
// linked layout, writes the canaries and fills the TSS IST1-IST7 values; it
// must run before the TSS is loaded and before any gate selects an IST.
bool prepare_and_publish(uint64_t (&istOut)[7]);
void report_layout(const uint64_t (&ist)[7], bool idtMatches);
const StackRange& range(uint32_t id);
bool published();

} // namespace interrupt_stacks
} // namespace amd64
} // namespace arch
} // namespace kernel

#endif // ARCH_AMD64_INTERRUPT_STACKS_H
