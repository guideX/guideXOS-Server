//
// AMD64 Native ELF runtime stack with a hardware guard (CPU7D3).
//
// The Native ELF runtime runs each application on its own 128 KiB stack
// (gxos_native_call_on_stack). Before CPU7D3 that stack came from the kernel
// heap (new uint8_t[]), whose block headers sit inline between payloads, so a
// guard page carved from it could share a frame with heap metadata. Instead
// the runtime now owns one dedicated slot reserved in the kernel image BSS
// (native_elf_call.asm):
//
//   guardBase              stackBase                                 stackTop
//   | 16 KiB guard (4 pages) | 128 KiB usable stack (32 pages)        |
//
// Only one Native ELF runtime can be active (native_elf::launch refuses a
// second launch while s_launchInProgress is set, and run_package is its only
// caller), so a single slot reused in sequence is sufficient. That is the
// whole concurrency contract: this is not a stack allocator.
//
// Lifecycle (per launch):
//
//   Unallocated --plan--> Reserved --acquire--> GuardActive --enter--> InUse
//        ^                    ^                      |                   |
//        |                    +------release---------+-------------------+
//        |                    (holes restored and verified; lease Released)
//   any unverifiable edit or restore -------------------------------> Unsafe
//
// acquire() makes the four guard pages non-present holes through the CPU7D1
// page editor (ClearPresent only, region bound to the guard's own frames),
// all-or-nothing, then verifies the holes, every usable stack page and both
// neighbouring pages. release() runs only off the slot (current RSP and the
// recovery continuation must lie outside it) and restores the holes newest
// first; the editor refuses to overwrite a leaf that was changed since.
//
// A guard hit is classified (classify) and never recovered: the runtime may
// have destroyed its own state before the fault arrives.
//
// It is freestanding so tests/amd64_native_elf_stack_test.cpp compiles it
// unchanged; the kernel binding is amd64_kernel_guard_pages.cpp.
//

#ifndef KERNEL_AMD64_NATIVE_ELF_STACK_H
#define KERNEL_AMD64_NATIVE_ELF_STACK_H

#include <stdint.h>
#include "amd64_kernel_page_editor.h"
#include "amd64_kernel_guard_pages.h"

namespace kernel {
namespace memory {
namespace runtime_stack {

constexpr uint64_t kUsableBytes = 128u * 1024u;  // unchanged Native ELF capacity
constexpr uint64_t kUsablePages = kUsableBytes / page_editor::kPageBytes;
constexpr uint64_t kGuardPages = guard_pages::kGuardPages;  // the CPU7D2 16 KiB policy
constexpr uint64_t kGuardBytes = guard_pages::kGuardBytes;
constexpr uint64_t kSlotBytes = kGuardBytes + kUsableBytes;
// Microsoft x64 ABI: 16-byte aligned RSP before CALL and 32 bytes of home
// space above the return address (gxos_native_call_on_stack).
constexpr uint64_t kStackAlignment = 16u;
constexpr uint64_t kShadowSpaceBytes = 32u;

static_assert(kUsableBytes % page_editor::kPageBytes == 0u, "usable stack is whole pages");
static_assert(kGuardBytes == 16384u, "the qualified CPU7D2 guard width");

// RSP at the application entry CALL, as gxos_native_call_on_stack computes it.
constexpr uint64_t entry_call_rsp(uint64_t stackTop)
{
    return (stackTop & ~(kStackAlignment - 1u)) - kShadowSpaceBytes;
}

struct Layout {
    uint64_t imageBase;       // kernel virtual alias, page aligned
    uint64_t imageEnd;
    uint64_t bssStart;        // the slot is reserved BSS, never code or data
    uint64_t kernelPhysical;  // frame of imageBase
    uint64_t guardBase;
    uint64_t stackBase;
    uint64_t stackTop;
    // Memory owned by someone else (kernel heap, the fixed CPU7D2 guards and
    // stacks, guard state, ...). The slot may not touch any of it.
    const page_editor::ProtectedRange* foreign;
    uint32_t foreignCount;
};

enum class PlanStatus : uint8_t {
    Ok = 0,
    InvalidImage,
    Misaligned,
    OutsideBss,
    NotAdjacent,
    WrongCapacity,
    AddressOverflow,
    SharedAllocation,
};

constexpr const char* plan_status_name(PlanStatus s)
{
    return s == PlanStatus::Ok ? "ok"
        : s == PlanStatus::InvalidImage ? "invalid-image"
        : s == PlanStatus::Misaligned ? "misaligned"
        : s == PlanStatus::OutsideBss ? "outside-bss"
        : s == PlanStatus::NotAdjacent ? "not-adjacent"
        : s == PlanStatus::WrongCapacity ? "wrong-capacity"
        : s == PlanStatus::AddressOverflow ? "address-overflow"
        : s == PlanStatus::SharedAllocation ? "shared-allocation"
        : "unknown";
}

struct Plan {
    bool valid;
    uint64_t guardBase;
    uint64_t stackBase;
    uint64_t stackTop;
    uint64_t guardPhysical;  // frame of guardBase
    uint64_t stackPhysical;  // frame of stackBase
    page_editor::AuthorizedRegion region;  // the guard, ClearPresent only
    uint64_t holes[kGuardPages];
};

inline PlanStatus build_plan(const Layout& in, Plan& out)
{
    out = Plan{};
    using page_editor::kPageOffsetMask;
    if (in.imageBase == 0u || (in.imageBase & kPageOffsetMask) != 0u ||
        (in.imageEnd & kPageOffsetMask) != 0u || in.imageEnd <= in.imageBase ||
        in.imageEnd > page_editor::kLowerHalfLimit ||
        in.bssStart <= in.imageBase || in.bssStart >= in.imageEnd ||
        in.kernelPhysical == 0u || (in.kernelPhysical & kPageOffsetMask) != 0u ||
        (in.foreignCount != 0u && !in.foreign)) {
        return PlanStatus::InvalidImage;
    }
    if ((in.guardBase & kPageOffsetMask) != 0u || (in.stackBase & kPageOffsetMask) != 0u ||
        (in.stackTop & kPageOffsetMask) != 0u) {
        return PlanStatus::Misaligned;
    }
    if (in.guardBase > ~0ull - kSlotBytes || in.stackBase > ~0ull - kUsableBytes ||
        in.stackTop < in.stackBase) {
        return PlanStatus::AddressOverflow;
    }
    if (in.guardBase + kGuardBytes != in.stackBase) return PlanStatus::NotAdjacent;
    if (in.stackTop - in.stackBase != kUsableBytes) return PlanStatus::WrongCapacity;
    if (in.guardBase < in.bssStart || in.stackTop > in.imageEnd) return PlanStatus::OutsideBss;
    for (uint32_t i = 0; i < in.foreignCount; ++i) {
        const page_editor::ProtectedRange& r = in.foreign[i];
        if (r.end < r.base) return PlanStatus::InvalidImage;
        if (guard_pages::detail::spans_overlap(in.guardBase, in.stackTop, r.base, r.end)) {
            return PlanStatus::SharedAllocation;
        }
    }
    out.guardBase = in.guardBase;
    out.stackBase = in.stackBase;
    out.stackTop = in.stackTop;
    out.guardPhysical = in.kernelPhysical + (in.guardBase - in.imageBase);
    out.stackPhysical = in.kernelPhysical + (in.stackBase - in.imageBase);
    out.region = page_editor::AuthorizedRegion{
        in.guardBase, kGuardPages, out.guardPhysical, page_editor::MappingClass::RuntimeStackGuard,
        page_editor::kAllowClearPresent};
    for (uint32_t p = 0; p < kGuardPages; ++p) {
        out.holes[p] = in.guardBase + p * page_editor::kPageBytes;
    }
    out.valid = true;
    return PlanStatus::Ok;
}

enum class SlotState : uint8_t { Unallocated = 0, Reserved, GuardActive, InUse, Unsafe };
enum class LeaseState : uint8_t { None = 0, GuardActive, InUse, Released };

constexpr const char* slot_state_name(SlotState s)
{
    return s == SlotState::Unallocated ? "unallocated"
        : s == SlotState::Reserved ? "reserved"
        : s == SlotState::GuardActive ? "guard-active"
        : s == SlotState::InUse ? "in-use"
        : s == SlotState::Unsafe ? "unsafe"
        : "unknown";
}

enum class Result : uint8_t {
    Ok = 0,
    NotPlanned,
    Busy,
    InvalidArgument,
    InstallRejected,     // an edit was refused; every applied hole is restored
    VerifyFailed,        // post-install verification failed; restored
    NotActive,           // enter() before the guard is active
    StaleLease,          // lease from an earlier generation or another owner
    DoubleRelease,
    StackPointerInSlot,  // release() while running on the slot
    LiveContinuation,    // a saved recovery RSP still points into the slot
    WrongAddressSpace,   // not on the kernel root / unsupported paging mode
    Unsafe,              // the page tables are in an unverified state: fail-stop
};

constexpr const char* result_name(Result r)
{
    return r == Result::Ok ? "ok"
        : r == Result::NotPlanned ? "not-planned"
        : r == Result::Busy ? "busy"
        : r == Result::InvalidArgument ? "invalid-argument"
        : r == Result::InstallRejected ? "install-rejected"
        : r == Result::VerifyFailed ? "verify-failed"
        : r == Result::NotActive ? "not-active"
        : r == Result::StaleLease ? "stale-lease"
        : r == Result::DoubleRelease ? "double-release"
        : r == Result::StackPointerInSlot ? "stack-pointer-in-slot"
        : r == Result::LiveContinuation ? "live-continuation"
        : r == Result::WrongAddressSpace ? "wrong-address-space"
        : r == Result::Unsafe ? "unsafe"
        : "unknown";
}

// Zero-initialize.
struct Slot {
    SlotState state;
    Plan plan;
    uint64_t generation;  // advances on every successful acquire
    uint64_t owner;       // the lease holder's identity (Native ELF runtime sequence)
    page_editor::Transaction txs[kGuardPages];
    uint64_t neighbourBelow;  // leaf below the guard, captured by acquire
    uint64_t neighbourAbove;  // leaf at stackTop, captured by acquire
    page_editor::Status lastEditorStatus;
    uint32_t failedHole;      // hole index of the last rejection, or kGuardPages
    uint32_t acquisitions;
    uint32_t releases;
    uint32_t rejections;
};

struct Lease {
    LeaseState state;
    uint64_t generation;
    uint64_t owner;
    uint64_t guardBase;
    uint64_t stackBase;
    uint64_t stackTop;
};

inline Result plan_slot(Slot& slot, const Layout& in, PlanStatus& status)
{
    if (slot.state != SlotState::Unallocated) {
        status = PlanStatus::Ok;
        return Result::Busy;
    }
    status = build_plan(in, slot.plan);
    if (status != PlanStatus::Ok) return Result::NotPlanned;
    for (uint32_t h = 0; h < kGuardPages; ++h) slot.txs[h] = page_editor::Transaction{};
    slot.failedHole = static_cast<uint32_t>(kGuardPages);
    slot.state = SlotState::Reserved;
    return Result::Ok;
}

// The policy the slot edits through must authorize exactly its guard.
inline bool policy_bound(const Slot& slot, const page_editor::Policy& policy)
{
    return slot.plan.valid && policy.regions == &slot.plan.region && policy.regionCount == 1u;
}

inline bool in_slot(const Plan& plan, uint64_t address)
{
    return plan.valid && address >= plan.guardBase && address < plan.stackTop;
}

// Guard containing address while a lease holds the guard live.
inline bool classify(const Slot& slot, uint64_t address)
{
    return (slot.state == SlotState::GuardActive || slot.state == SlotState::InUse) &&
           slot.plan.valid && address >= slot.plan.guardBase &&
           address - slot.plan.guardBase < kGuardBytes;
}

namespace detail {

constexpr uint64_t kAccessedDirty = page_editor::kAccessed | page_editor::kDirty;

inline bool leaf_entry(const page_editor::Policy& policy, const page_editor::Platform& p, uint64_t va,
                       uint64_t& entry)
{
    page_editor::LeafView view{};
    if (page_editor::query(policy, p, va, view) != page_editor::Status::Committed) return false;
    entry = view.entry;
    return true;
}

// Every hole is exactly the leaf the editor wrote, through the same tables.
inline bool holes_intact(const Slot& slot, const page_editor::Policy& policy, const page_editor::Platform& p)
{
    for (uint32_t h = 0; h < kGuardPages; ++h) {
        const page_editor::Transaction& tx = slot.txs[h];
        if (tx.state != page_editor::TxState::Applied || tx.virtualAddress != slot.plan.holes[h] ||
            tx.operation != page_editor::Operation::ClearPresent) {
            return false;
        }
        page_editor::LeafView view{};
        if (page_editor::query(policy, p, slot.plan.holes[h], view) != page_editor::Status::Committed ||
            view.entry != tx.appliedEntry || view.leafIndex != tx.leafIndex ||
            (view.entry & page_editor::kPresent) != 0u) {
            return false;
        }
        for (uint32_t level = 0; level < 4u; ++level) {
            if (view.tables[level] != tx.tables[level]) return false;
        }
    }
    return true;
}

// Every usable page is a present, writable, supervisor leaf of its own frame.
inline bool usable_intact(const Slot& slot, const page_editor::Policy& policy, const page_editor::Platform& p)
{
    for (uint64_t i = 0; i < kUsablePages; ++i) {
        const uint64_t va = slot.plan.stackBase + i * page_editor::kPageBytes;
        uint64_t e = 0;
        if (!leaf_entry(policy, p, va, e)) return false;
        if ((e & page_editor::kPresent) == 0u || (e & page_editor::kWritable) == 0u ||
            (e & page_editor::kUser) != 0u || (e & page_editor::kHoleMarker) != 0u ||
            (e & page_editor::kFrameMask) != slot.plan.stackPhysical + i * page_editor::kPageBytes) {
            return false;
        }
    }
    return true;
}

inline bool neighbours_unchanged(const Slot& slot, const page_editor::Policy& policy,
                                 const page_editor::Platform& p)
{
    uint64_t below = 0, above = 0;
    if (!leaf_entry(policy, p, slot.plan.guardBase - page_editor::kPageBytes, below) ||
        !leaf_entry(policy, p, slot.plan.stackTop, above)) {
        return false;
    }
    return (below & ~kAccessedDirty) == (slot.neighbourBelow & ~kAccessedDirty) &&
           (above & ~kAccessedDirty) == (slot.neighbourAbove & ~kAccessedDirty);
}

// Restores holes [0, count) newest first. Ok, or Unsafe at the first restore
// that is not Restored (nothing further is written).
inline Result restore_holes(Slot& slot, uint32_t count, const page_editor::Policy& policy,
                            const page_editor::Platform& p)
{
    for (uint32_t k = count; k-- > 0;) {
        const page_editor::Status s = page_editor::restore(slot.txs[k], policy, p);
        if (s != page_editor::Status::Restored) {
            slot.lastEditorStatus = s;
            slot.state = SlotState::Unsafe;
            return Result::Unsafe;
        }
    }
    return Result::Ok;
}

} // namespace detail

// Reserved -> GuardActive. On success out is the new lease; on any rejection
// the slot is back in Reserved with no hole applied, or Unsafe.
inline Result acquire(Slot& slot, const page_editor::Policy& policy, const page_editor::Platform& p,
                      uint64_t owner, Lease& out)
{
    out = Lease{};
    if (slot.state == SlotState::Unsafe) return Result::Unsafe;
    if (slot.state == SlotState::Unallocated || !slot.plan.valid) return Result::NotPlanned;
    if (slot.state != SlotState::Reserved) return Result::Busy;
    if (owner == 0u || !policy_bound(slot, policy)) return Result::InvalidArgument;
    for (uint32_t h = 0; h < kGuardPages; ++h) {
        if (slot.txs[h].state == page_editor::TxState::Applied ||
            slot.txs[h].state == page_editor::TxState::Unsafe) {
            return Result::InvalidArgument;
        }
    }
    {
        page_editor::LeafView view{};
        if (page_editor::query(policy, p, slot.plan.stackBase, view) != page_editor::Status::Committed) {
            ++slot.rejections;
            return Result::WrongAddressSpace;
        }
    }
    if (!detail::leaf_entry(policy, p, slot.plan.guardBase - page_editor::kPageBytes, slot.neighbourBelow) ||
        !detail::leaf_entry(policy, p, slot.plan.stackTop, slot.neighbourAbove) ||
        !detail::usable_intact(slot, policy, p)) {
        ++slot.rejections;
        return Result::VerifyFailed;
    }
    for (uint32_t h = 0; h < kGuardPages; ++h) slot.txs[h] = page_editor::Transaction{};
    slot.failedHole = static_cast<uint32_t>(kGuardPages);

    for (uint32_t h = 0; h < kGuardPages; ++h) {
        const page_editor::Status s = page_editor::apply(slot.txs[h], policy, p, slot.plan.holes[h],
                                                         page_editor::Operation::ClearPresent, false);
        if (s == page_editor::Status::Committed) continue;
        slot.lastEditorStatus = s;
        slot.failedHole = h;
        ++slot.rejections;
        if (s == page_editor::Status::Unsafe) {
            slot.state = SlotState::Unsafe;
            return Result::Unsafe;
        }
        if (detail::restore_holes(slot, h, policy, p) != Result::Ok) return Result::Unsafe;
        return Result::InstallRejected;
    }
    if (!detail::holes_intact(slot, policy, p) || !detail::usable_intact(slot, policy, p) ||
        !detail::neighbours_unchanged(slot, policy, p)) {
        ++slot.rejections;
        if (detail::restore_holes(slot, static_cast<uint32_t>(kGuardPages), policy, p) != Result::Ok) {
            return Result::Unsafe;
        }
        return Result::VerifyFailed;
    }
    slot.lastEditorStatus = page_editor::Status::Committed;
    ++slot.generation;
    ++slot.acquisitions;
    slot.owner = owner;
    slot.state = SlotState::GuardActive;
    out = Lease{LeaseState::GuardActive, slot.generation, owner,
                slot.plan.guardBase, slot.plan.stackBase, slot.plan.stackTop};
    return Result::Ok;
}

inline bool lease_current(const Slot& slot, const Lease& lease)
{
    return lease.generation != 0u && lease.generation == slot.generation && lease.owner == slot.owner &&
           lease.guardBase == slot.plan.guardBase && lease.stackTop == slot.plan.stackTop;
}

// GuardActive -> InUse: the only way to obtain the stack top to run on.
inline Result enter(Slot& slot, Lease& lease, uint64_t& stackTop)
{
    stackTop = 0u;
    if (lease.state == LeaseState::Released) return Result::StaleLease;
    if (!lease_current(slot, lease)) return Result::StaleLease;
    if (slot.state != SlotState::GuardActive || lease.state != LeaseState::GuardActive) {
        return Result::NotActive;
    }
    slot.state = SlotState::InUse;
    lease.state = LeaseState::InUse;
    stackTop = slot.plan.stackTop;
    return Result::Ok;
}

// GuardActive|InUse -> Reserved. Runs off the slot: the caller's RSP and any
// saved recovery continuation must lie outside [guardBase, stackTop).
inline Result release(Slot& slot, Lease& lease, const page_editor::Policy& policy,
                      const page_editor::Platform& p, uint64_t recoveryRsp)
{
    if (lease.state == LeaseState::Released) return Result::DoubleRelease;
    if (lease.state == LeaseState::None || !lease_current(slot, lease)) return Result::StaleLease;
    if (slot.state != SlotState::GuardActive && slot.state != SlotState::InUse) {
        return slot.state == SlotState::Unsafe ? Result::Unsafe : Result::DoubleRelease;
    }
    if (!policy_bound(slot, policy)) return Result::InvalidArgument;
    if (in_slot(slot.plan, p.readStackPointer(p.context))) return Result::StackPointerInSlot;
    if (recoveryRsp != 0u && in_slot(slot.plan, recoveryRsp)) return Result::LiveContinuation;
    {
        // A walk that cannot even start (wrong CR3, unsupported paging) is a
        // caller error, not evidence about the holes: change nothing.
        page_editor::LeafView view{};
        if (page_editor::query(policy, p, slot.plan.stackBase, view) != page_editor::Status::Committed) {
            return Result::WrongAddressSpace;
        }
    }
    if (!detail::holes_intact(slot, policy, p)) {
        slot.lastEditorStatus = page_editor::Status::InterveningModification;
        slot.state = SlotState::Unsafe;
        return Result::Unsafe;
    }
    if (detail::restore_holes(slot, static_cast<uint32_t>(kGuardPages), policy, p) != Result::Ok) {
        return Result::Unsafe;
    }
    if (!detail::usable_intact(slot, policy, p) || !detail::neighbours_unchanged(slot, policy, p)) {
        slot.state = SlotState::Unsafe;
        return Result::Unsafe;
    }
    for (uint32_t h = 0; h < kGuardPages; ++h) {
        uint64_t e = 0;
        if (!detail::leaf_entry(policy, p, slot.plan.holes[h], e) ||
            (e & ~detail::kAccessedDirty) != (slot.txs[h].originalEntry & ~detail::kAccessedDirty)) {
            slot.state = SlotState::Unsafe;
            return Result::Unsafe;
        }
    }
    ++slot.releases;
    slot.owner = 0u;
    slot.state = SlotState::Reserved;
    lease.state = LeaseState::Released;
    return Result::Ok;
}

} // namespace runtime_stack
} // namespace memory
} // namespace kernel

#endif // KERNEL_AMD64_NATIVE_ELF_STACK_H
