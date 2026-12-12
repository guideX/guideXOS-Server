//
// AMD64 kernel stack guard pages (CPU7D2).
//
// Turns the reserved guard ranges below every fixed kernel stack into
// authorized non-present holes, through the CPU7D1 transactional page editor
// (amd64_kernel_page_editor.h), and classifies faulting addresses against
// them. It is freestanding so tests/amd64_kernel_guard_pages_test.cpp
// compiles it unchanged; the kernel binding is amd64_kernel_guard_pages.cpp.
//
//   guard                         sits directly below          class
//   boot-stack                    boot/desktop stack           KernelStackGuard
//   exception-stack ... machine-check-stack
//                                 the six CPU7C2 stacks        InterruptStackSeparator
//   interrupt-block-trailing      above the machine-check top  InterruptStackSeparator
//   tss-rsp0-stack                TSS.RSP0 user-entry stack    KernelStackGuard
//   task-lifecycle-stack          protected-task lifecycle     KernelStackGuard
//
// Size. The AMD64 kernel is built with -mno-stack-arg-probe, so a function
// moves RSP by its whole frame before touching it. A guard catches an
// overflow only if no single descent can step over it, so every guard is
// kGuardBytes (16 KiB) and the emitted-code gate
// (scripts/check-amd64-stack-frames.ps1) rejects any kernel whose largest
// static frame reaches kMaxStackStepBytes.
//
// Coverage. Only the kernel virtual alias becomes non-present. The physical
// identity alias of the same frames stays present and writable (CPU7D1 §3),
// so a stray write through a physical pointer is not caught. Stack overflow
// runs through the virtual alias and is caught.
//
// Lifetime. Holes are applied once, with interrupts disabled, before the
// first STI, and stay for the life of the kernel. Install is all-or-nothing:
// a rejected page restores every page already applied, and an unverifiable
// restore is reported as Unsafe for the caller to fail-stop on.
//

#ifndef KERNEL_AMD64_KERNEL_GUARD_PAGES_H
#define KERNEL_AMD64_KERNEL_GUARD_PAGES_H

#include <stdint.h>
#include "amd64_kernel_page_editor.h"

namespace kernel {
namespace memory {
namespace guard_pages {

constexpr uint64_t kGuardPages = 4;
constexpr uint64_t kGuardBytes = kGuardPages * page_editor::kPageBytes;
// Largest single stack descent the emitted-code gate allows: one guard,
// less room for the pushes a call and prologue make before the frame.
constexpr uint64_t kMaxStackStepBytes = kGuardBytes - 1024u;

enum GuardId : uint32_t {
    kBootStackGuard = 0,
    kExceptionGuard,
    kNestedFatalGuard,
    kIrqGuard,
    kNmiGuard,
    kDoubleFaultGuard,
    kMachineCheckGuard,
    kInterruptTrailingGuard,
    kUserEntryGuard,
    kLifecycleGuard,
    kGuardCount
};

constexpr uint32_t kHoleCount = kGuardCount * static_cast<uint32_t>(kGuardPages);

constexpr const char* guard_name(uint32_t id)
{
    return id == kBootStackGuard ? "boot-stack"
        : id == kExceptionGuard ? "exception-stack"
        : id == kNestedFatalGuard ? "nested-fatal-stack"
        : id == kIrqGuard ? "irq-stack"
        : id == kNmiGuard ? "nmi-stack"
        : id == kDoubleFaultGuard ? "double-fault-stack"
        : id == kMachineCheckGuard ? "machine-check-stack"
        : id == kInterruptTrailingGuard ? "interrupt-block-trailing"
        : id == kUserEntryGuard ? "tss-rsp0-stack"
        : id == kLifecycleGuard ? "task-lifecycle-stack"
        : "none";
}

constexpr page_editor::MappingClass guard_class(uint32_t id)
{
    return (id >= kExceptionGuard && id <= kInterruptTrailingGuard)
        ? page_editor::MappingClass::InterruptStackSeparator
        : page_editor::MappingClass::KernelStackGuard;
}

struct StackSpan {
    uint64_t base;  // lowest byte
    uint64_t top;   // one past the highest byte
};

// What the kernel links. stacks[i] is the stack guard i protects: the guard
// ends exactly at its base. For the trailing guard it is the machine-check
// stack, and the guard starts exactly at its top.
struct LayoutInput {
    uint64_t imageBase;       // kernel virtual alias, page aligned
    uint64_t imageEnd;
    uint64_t bssStart;        // guards are reserved BSS, never code or data
    uint64_t kernelPhysical;  // frame of imageBase
    uint64_t guardBase[kGuardCount];
    StackSpan stacks[kGuardCount];
};

enum class PlanStatus : uint8_t {
    Ok = 0,
    InvalidImage,
    Misaligned,
    OutsideBss,
    NotAdjacent,
    Overlap,
    OverlapsStack,
};

constexpr const char* plan_status_name(PlanStatus s)
{
    return s == PlanStatus::Ok ? "ok"
        : s == PlanStatus::InvalidImage ? "invalid-image"
        : s == PlanStatus::Misaligned ? "misaligned"
        : s == PlanStatus::OutsideBss ? "outside-bss"
        : s == PlanStatus::NotAdjacent ? "not-adjacent"
        : s == PlanStatus::Overlap ? "overlap"
        : s == PlanStatus::OverlapsStack ? "overlaps-stack"
        : "unknown";
}

struct Plan {
    bool valid;
    uint64_t guardBase[kGuardCount];
    page_editor::AuthorizedRegion regions[kGuardCount];
    uint64_t holes[kHoleCount];  // every guard page, guard-major order
};

namespace detail {
constexpr bool spans_overlap(uint64_t aBase, uint64_t aEnd, uint64_t bBase, uint64_t bEnd)
{
    return aBase < bEnd && bBase < aEnd;
}
} // namespace detail

// Validates the linked layout and derives one authorized region per guard,
// each naming the frames its pages must map. Nothing is authorized unless
// every guard passes.
inline PlanStatus build_plan(const LayoutInput& in, Plan& out)
{
    out = Plan{};
    using page_editor::kPageOffsetMask;
    if (in.imageBase == 0u || (in.imageBase & kPageOffsetMask) != 0u ||
        (in.imageEnd & kPageOffsetMask) != 0u || in.imageEnd <= in.imageBase ||
        in.imageEnd > page_editor::kLowerHalfLimit ||
        in.bssStart <= in.imageBase || in.bssStart >= in.imageEnd ||
        in.kernelPhysical == 0u || (in.kernelPhysical & kPageOffsetMask) != 0u) {
        return PlanStatus::InvalidImage;
    }
    for (uint32_t i = 0; i < kGuardCount; ++i) {
        const uint64_t base = in.guardBase[i];
        const StackSpan& s = in.stacks[i];
        if ((base & kPageOffsetMask) != 0u || (s.base & kPageOffsetMask) != 0u ||
            (s.top & kPageOffsetMask) != 0u || s.top <= s.base) {
            return PlanStatus::Misaligned;
        }
        if (base < in.bssStart || base >= in.imageEnd || kGuardBytes > in.imageEnd - base) {
            return PlanStatus::OutsideBss;
        }
        const bool adjacent = i == kInterruptTrailingGuard ? base == s.top
                                                           : base + kGuardBytes == s.base;
        if (!adjacent) return PlanStatus::NotAdjacent;
    }
    for (uint32_t i = 0; i < kGuardCount; ++i) {
        const uint64_t aBase = in.guardBase[i];
        const uint64_t aEnd = aBase + kGuardBytes;
        for (uint32_t j = 0; j < kGuardCount; ++j) {
            if (j != i && detail::spans_overlap(aBase, aEnd, in.guardBase[j], in.guardBase[j] + kGuardBytes)) {
                return PlanStatus::Overlap;
            }
            if (detail::spans_overlap(aBase, aEnd, in.stacks[j].base, in.stacks[j].top)) {
                return PlanStatus::OverlapsStack;
            }
        }
    }
    for (uint32_t i = 0; i < kGuardCount; ++i) {
        const uint64_t base = in.guardBase[i];
        out.guardBase[i] = base;
        out.regions[i] = page_editor::AuthorizedRegion{
            base, kGuardPages, in.kernelPhysical + (base - in.imageBase), guard_class(i),
            page_editor::kAllowClearPresent};
        for (uint32_t p = 0; p < kGuardPages; ++p) {
            out.holes[i * kGuardPages + p] = base + p * page_editor::kPageBytes;
        }
    }
    out.valid = true;
    return PlanStatus::Ok;
}

// Guard that contains address in the kernel virtual alias, or kGuardCount.
inline uint32_t classify(const Plan& plan, uint64_t address)
{
    if (!plan.valid) return kGuardCount;
    for (uint32_t i = 0; i < kGuardCount; ++i) {
        if (address >= plan.guardBase[i] && address - plan.guardBase[i] < kGuardBytes) return i;
    }
    return kGuardCount;
}

struct InstallResult {
    page_editor::Status status;   // Committed, the first rejection, or Unsafe
    uint32_t applied;             // holes live when install returned
    uint32_t failedHole;          // index of the rejected hole, or kHoleCount
    uint32_t restored;            // holes restored by an all-or-nothing rollback
};

// Applies ClearPresent to every hole of the plan. The policy's regions must
// be plan.regions. All-or-nothing: on the first page that does not commit,
// every page already applied is restored (newest first) and the rejection is
// returned with applied == 0. If any of those restores cannot be verified the
// result is Unsafe and the caller must fail-stop.
inline InstallResult install(page_editor::Transaction (&txs)[kHoleCount], const Plan& plan,
                             const page_editor::Policy& policy, const page_editor::Platform& p)
{
    using page_editor::Status;
    InstallResult r{Status::InvalidArgument, 0u, kHoleCount, 0u};
    if (!plan.valid || policy.regions != plan.regions || policy.regionCount != kGuardCount) return r;
    for (uint32_t h = 0; h < kHoleCount; ++h) {
        if (txs[h].state != page_editor::TxState::Idle) return r;
    }
    for (uint32_t h = 0; h < kHoleCount; ++h) {
        const Status s = page_editor::apply(txs[h], policy, p, plan.holes[h],
                                            page_editor::Operation::ClearPresent, false);
        if (s == Status::Committed) {
            ++r.applied;
            continue;
        }
        r.status = s;
        r.failedHole = h;
        if (s == Status::Unsafe) return r;
        for (uint32_t k = h; k-- > 0;) {
            if (page_editor::restore(txs[k], policy, p) != Status::Restored) {
                r.status = Status::Unsafe;
                return r;
            }
            ++r.restored;
            --r.applied;
        }
        return r;
    }
    r.status = Status::Committed;
    return r;
}

// Re-walks every installed hole: each must still be exactly the leaf the
// editor wrote, through the same tables. Returns the first bad hole index,
// or kHoleCount when all are intact.
inline uint32_t verify_installed(const page_editor::Transaction (&txs)[kHoleCount], const Plan& plan,
                                 const page_editor::Policy& policy, const page_editor::Platform& p)
{
    for (uint32_t h = 0; h < kHoleCount; ++h) {
        const page_editor::Transaction& tx = txs[h];
        if (tx.state != page_editor::TxState::Applied || tx.virtualAddress != plan.holes[h] ||
            tx.operation != page_editor::Operation::ClearPresent) {
            return h;
        }
        page_editor::LeafView view{};
        if (page_editor::query(policy, p, plan.holes[h], view) != page_editor::Status::Committed ||
            view.entry != tx.appliedEntry || view.leafIndex != tx.leafIndex) {
            return h;
        }
        for (uint32_t level = 0; level < 4u; ++level) {
            if (view.tables[level] != tx.tables[level]) return h;
        }
    }
    return kHoleCount;
}

} // namespace guard_pages
} // namespace memory
} // namespace kernel

#endif // KERNEL_AMD64_KERNEL_GUARD_PAGES_H
