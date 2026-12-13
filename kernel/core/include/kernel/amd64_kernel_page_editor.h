//
// AMD64 transactional kernel page editor (CPU7D1).
//
// Edits exactly one existing 4 KiB leaf of the kernel boot page tables, and
// restores exactly that leaf. It is the shared primitive for future kernel
// stack guard pages (CPU7D2) and, much later, a controlled MMIO mapping. It
// is freestanding so tests/amd64_kernel_page_editor_test.cpp compiles this
// header unchanged; the kernel supplies the Platform callbacks.
//
// What it can do (and nothing else):
//
//   operation       new leaf                         requires
//   ClearWritable   original & ~W  (optionally ~A)   CR0.WP=1, region allows it
//   ClearPresent    (original & ~P) | hole marker    region allows it
//   restore         the exact original               leaf still as applied
//
// The new leaf is always derived from the original by clearing bits, plus
// the software-available hole marker for ClearPresent. It never sets U, W,
// G, PCD, PWT or PAT, never clears NX and never changes the frame, so an
// edit can only remove access. Unsupported targets are rejected, never
// split, extended or allocated: the editor allocates no page-table page and
// cannot change the CPU4 1,024-page budget.
//
// Authorization is positive. A page may be edited only if it lies in an
// AuthorizedRegion of the caller's Policy that permits the operation; the
// region also names the frame the page must map. The current permission
// bits never grant anything. A Policy's ProtectedRanges (live stacks, IDT,
// GDT, TSS, editor code, ...) are refused even inside a region, and so are
// the current stack page and any page-table frame on the walk.
//
// Active root: edits are made only while CR3 selects Policy.kernelRoot.
// Protected-task roots copy the kernel's PML4 entries (task_address_space.cpp),
// so they reach the same PDPT/PD/PT pages and see the same edited leaf.
// Nothing here propagates PML4-level changes, and nothing here edits a task
// root. With CR4.PCIDE=0 (required), and no global kernel leaves (required),
// every CR3 load flushes the translations of the previous root, so a local
// INVLPG on the kernel root is sufficient on the single online processor.
// It is NOT a TLB shootdown: a second processor would need one.
//
// Concurrency: one online processor. Each operation runs with interrupts
// disabled (Platform critical section) between the walk and the verified
// write. NMI and #MC are fatal and never return into an edit.
//
// Transactions: apply() captures the original leaf and its walk, writes the
// derived leaf, invalidates, and reads it back. A failed readback restores
// the original (verified) or reports Unsafe. restore() re-walks, refuses an
// intervening modification instead of overwriting it, writes the original,
// invalidates and verifies. ScopedEdit restores on scope exit and calls
// Platform::failStop if that cannot be done safely.
//

#ifndef KERNEL_AMD64_KERNEL_PAGE_EDITOR_H
#define KERNEL_AMD64_KERNEL_PAGE_EDITOR_H

#include <stdint.h>
#include "amd64_boot_page_tables.h"

namespace kernel {
namespace memory {
namespace page_editor {

constexpr uint64_t kPresent = 1ull << 0;
constexpr uint64_t kWritable = 1ull << 1;
constexpr uint64_t kUser = 1ull << 2;
constexpr uint64_t kWriteThrough = 1ull << 3;
constexpr uint64_t kCacheDisable = 1ull << 4;
constexpr uint64_t kAccessed = 1ull << 5;
constexpr uint64_t kDirty = 1ull << 6;
constexpr uint64_t kLargeOrPat = 1ull << 7;   // PS in PDPTE/PDE, PAT in a PTE
constexpr uint64_t kGlobal = 1ull << 8;
constexpr uint64_t kHoleMarker = kAuthorizedHoleMarker;  // bit 9
constexpr uint64_t kSoftwareLow = 7ull << 9;              // bits 9-11
constexpr uint64_t kHighIgnored = 0x7FF0000000000000ull;  // bits 52-62 (incl. PKEY)
constexpr uint64_t kNoExecute = 1ull << 63;
constexpr uint64_t kFrameMask = 0x000FFFFFFFFFF000ull;
constexpr uint64_t kPageBytes = 4096u;
constexpr uint64_t kPageOffsetMask = kPageBytes - 1u;
constexpr uint64_t kLowerHalfLimit = 1ull << 47;

constexpr uint64_t kCr0WriteProtect = 1ull << 16;
constexpr uint64_t kCr0Paging = 1ull << 31;
constexpr uint64_t kCr4Pae = 1ull << 5;
constexpr uint64_t kCr4La57 = 1ull << 12;
constexpr uint64_t kCr4Pcide = 1ull << 17;
constexpr uint64_t kEferLma = 1ull << 10;

enum class Operation : uint8_t { None = 0, ClearWritable = 1, ClearPresent = 2 };

enum AllowedOperation : uint32_t {
    kAllowClearWritable = 1u << 0,
    kAllowClearPresent = 1u << 1,
    kAllowAccessedProbe = 1u << 2,  // ClearWritable may also clear A (TLB refill evidence)
};

enum class MappingClass : uint8_t {
    None = 0,
    DiagnosticTestPage = 1,       // a page owned by the opt-in CPU7D1 diagnostic
    InterruptStackSeparator = 2,  // CPU7D2 guard below/above a CPU7C2 interrupt stack
    KernelStackGuard = 3,         // CPU7D2 guard below the boot, TSS.RSP0 or lifecycle stack
    RuntimeStackGuard = 4,        // CPU7D3 guard below the Native ELF runtime stack slot
};

// Pages [virtualBase, virtualBase + pageCount * 4 KiB) of the kernel virtual
// alias, mapping frames from physicalBase upward.
struct AuthorizedRegion {
    uint64_t virtualBase;
    uint64_t pageCount;
    uint64_t physicalBase;
    MappingClass mappingClass;
    uint32_t allowed;
};

struct ProtectedRange {
    uint64_t base;  // first byte
    uint64_t end;   // one past the last byte
};

struct Policy {
    uint64_t kernelRoot;          // physical PML4 the edits are made through
    uint64_t imageVirtualBase;    // kernel virtual alias, page aligned
    uint64_t imageVirtualEnd;
    uint64_t physicalLimit;       // 1 << MAXPHYADDR
    const AuthorizedRegion* regions;
    uint32_t regionCount;
    const ProtectedRange* protectedRanges;
    uint32_t protectedCount;
};

struct Platform {
    void* context;
    uint64_t* (*mapTable)(void* context, uint64_t physical);  // identity access to a table page
    uint64_t (*readCr0)(void* context);
    uint64_t (*readCr3)(void* context);
    uint64_t (*readCr4)(void* context);
    uint64_t (*readEfer)(void* context);
    uint64_t (*readStackPointer)(void* context);
    void (*writeEntry)(void* context, uint64_t* entry, uint64_t value);
    void (*invalidatePage)(void* context, uint64_t virtualAddress);
    uint64_t (*enterCritical)(void* context);
    void (*leaveCritical)(void* context, uint64_t saved);
    void (*failStop)(void* context, const char* reason);
};

enum class Status : uint8_t {
    Committed = 0,
    Restored,
    AlreadyRestored,
    RolledBack,
    Unsafe,
    InvalidArgument,
    Busy,
    NotApplied,
    NotPageAligned,
    NonCanonical,
    PagingModeUnsupported,
    RootMismatch,
    NotAuthorized,
    OperationNotAllowed,
    Protected,
    TableNotAccessible,
    MissingAncestor,
    LargePage,
    AncestorPolicy,
    LeafNotPresent,
    LeafPolicy,
    FrameMismatch,
    AlreadyEdited,
    WriteProtectDisabled,
    InterveningModification,
};

inline const char* status_name(Status s)
{
    switch (s) {
    case Status::Committed: return "committed";
    case Status::Restored: return "restored";
    case Status::AlreadyRestored: return "already-restored";
    case Status::RolledBack: return "rolled-back";
    case Status::Unsafe: return "unsafe";
    case Status::InvalidArgument: return "invalid-argument";
    case Status::Busy: return "busy";
    case Status::NotApplied: return "not-applied";
    case Status::NotPageAligned: return "not-page-aligned";
    case Status::NonCanonical: return "non-canonical";
    case Status::PagingModeUnsupported: return "paging-mode-unsupported";
    case Status::RootMismatch: return "root-mismatch";
    case Status::NotAuthorized: return "not-authorized";
    case Status::OperationNotAllowed: return "operation-not-allowed";
    case Status::Protected: return "protected";
    case Status::TableNotAccessible: return "table-not-accessible";
    case Status::MissingAncestor: return "missing-ancestor";
    case Status::LargePage: return "large-page";
    case Status::AncestorPolicy: return "ancestor-policy";
    case Status::LeafNotPresent: return "leaf-not-present";
    case Status::LeafPolicy: return "leaf-policy";
    case Status::FrameMismatch: return "frame-mismatch";
    case Status::AlreadyEdited: return "already-edited";
    case Status::WriteProtectDisabled: return "write-protect-disabled";
    case Status::InterveningModification: return "intervening-modification";
    }
    return "unknown";
}

enum class TxState : uint8_t { Idle = 0, Applied, Restored, Unsafe };

// Zero-initialize. One transaction owns at most one applied edit.
struct Transaction {
    TxState state;
    Operation operation;
    bool accessedProbe;
    uint32_t regionIndex;
    uint64_t virtualAddress;
    uint64_t rootPhysical;
    uint64_t tables[4];           // PML4, PDPT, PD, PT physical addresses
    uint32_t leafIndex;
    uint64_t originalEntry;
    uint64_t appliedEntry;
    uint64_t expectedFrame;
    uint32_t writes;
    uint32_t invalidations;
    Status lastStatus;
};

// Read-only result of a walk to a 4 KiB leaf.
struct LeafView {
    uint64_t tables[4];
    uint32_t leafIndex;
    uint64_t entry;
    uint64_t* leaf;
};

namespace detail {

inline bool platform_complete(const Platform& p)
{
    return p.mapTable && p.readCr0 && p.readCr3 && p.readCr4 && p.readEfer &&
           p.readStackPointer && p.writeEntry && p.invalidatePage &&
           p.enterCritical && p.leaveCritical && p.failStop;
}

inline bool canonical(uint64_t address)
{
    const uint64_t upper = address >> 47;
    return upper == 0u || upper == 0x1FFFFu;
}

inline bool overlaps(uint64_t base, uint64_t end, const ProtectedRange& r)
{
    return r.base < r.end && base < r.end && r.base < end;
}

struct CriticalSection {
    const Platform& p;
    uint64_t saved;
    explicit CriticalSection(const Platform& platform)
        : p(platform), saved(platform.enterCritical(platform.context)) {}
    ~CriticalSection() { p.leaveCritical(p.context, saved); }
    CriticalSection(const CriticalSection&) = delete;
    CriticalSection& operator=(const CriticalSection&) = delete;
};

inline Status check_paging_mode(const Policy& policy, const Platform& p)
{
    const uint64_t cr0 = p.readCr0(p.context);
    const uint64_t cr4 = p.readCr4(p.context);
    const uint64_t efer = p.readEfer(p.context);
    if ((cr0 & kCr0Paging) == 0u || (cr4 & kCr4Pae) == 0u || (efer & kEferLma) == 0u ||
        (cr4 & kCr4La57) != 0u || (cr4 & kCr4Pcide) != 0u) {
        return Status::PagingModeUnsupported;
    }
    if ((p.readCr3(p.context) & kFrameMask) != policy.kernelRoot) return Status::RootMismatch;
    return Status::Committed;
}

inline bool policy_valid(const Policy& policy)
{
    if (policy.kernelRoot == 0u || (policy.kernelRoot & ~kFrameMask) != 0u ||
        policy.physicalLimit == 0u || policy.physicalLimit > (1ull << 52) ||
        policy.kernelRoot >= policy.physicalLimit ||
        (policy.imageVirtualBase & kPageOffsetMask) != 0u ||
        (policy.imageVirtualEnd & kPageOffsetMask) != 0u ||
        policy.imageVirtualEnd <= policy.imageVirtualBase ||
        policy.imageVirtualEnd > kLowerHalfLimit ||
        (policy.regionCount != 0u && !policy.regions) ||
        (policy.protectedCount != 0u && !policy.protectedRanges)) {
        return false;
    }
    return true;
}

// A table page is reached through its identity mapping. Inside the kernel
// virtual alias that address would translate to kernel image memory instead.
inline uint64_t* table_at(const Policy& policy, const Platform& p, uint64_t physical)
{
    if (physical == 0u || (physical & ~kFrameMask) != 0u ||
        physical >= kLowerHalfLimit || physical >= policy.physicalLimit ||
        (physical < policy.imageVirtualEnd && physical + kPageBytes > policy.imageVirtualBase)) {
        return nullptr;
    }
    uint64_t* table = p.mapTable(p.context, physical);
    if (!table || (reinterpret_cast<uintptr_t>(table) & kPageOffsetMask) != 0u) return nullptr;
    return table;
}

// Walks the active root to the 4 KiB leaf for va. Every ancestor must be the
// boot loader's kernel form: present, writable, supervisor, executable,
// not large. The leaf itself is returned unchecked.
inline Status walk(const Policy& policy, const Platform& p, uint64_t va, LeafView& out)
{
    out = LeafView{};
    uint64_t physical = policy.kernelRoot;
    for (uint32_t level = 0; level < 4u; ++level) {
        uint64_t* table = table_at(policy, p, physical);
        if (!table) return Status::TableNotAccessible;
        out.tables[level] = physical;
        const uint32_t index = static_cast<uint32_t>((va >> (39u - 9u * level)) & 0x1FFu);
        if (level == 3u) {
            out.leafIndex = index;
            out.leaf = &table[index];
            out.entry = *const_cast<volatile uint64_t*>(out.leaf);
            return Status::Committed;
        }
        const uint64_t entry = *const_cast<volatile uint64_t*>(&table[index]);
        if ((entry & kPresent) == 0u) return Status::MissingAncestor;
        if ((entry & kLargeOrPat) != 0u) {
            return level == 0u ? Status::AncestorPolicy : Status::LargePage;
        }
        if ((entry & kUser) != 0u || (entry & kWritable) == 0u ||
            (entry & kNoExecute) != 0u || (entry & (kWriteThrough | kCacheDisable)) != 0u) {
            return Status::AncestorPolicy;
        }
        physical = entry & kFrameMask;
    }
    return Status::InvalidArgument;
}

inline bool page_in_stack(uint64_t va, uint64_t rsp)
{
    const uint64_t page = va & ~kPageOffsetMask;
    return (rsp & ~kPageOffsetMask) == page || ((rsp - 1u) & ~kPageOffsetMask) == page;
}

inline bool entries_equal_except(uint64_t current, uint64_t expected, uint64_t hardwareMayClear0To1)
{
    // Bits in hardwareMayClear0To1 may have been set by the CPU since the
    // expected value was written (A, and D on a writable leaf); every other
    // bit must match, and the CPU never clears them.
    if (((current ^ expected) & ~hardwareMayClear0To1) != 0u) return false;
    return (expected & ~current & hardwareMayClear0To1) == 0u;
}

} // namespace detail

// Read-only lookup through the active kernel root. It authorizes nothing.
inline Status query(const Policy& policy, const Platform& p, uint64_t va, LeafView& out)
{
    out = LeafView{};
    if (!detail::platform_complete(p) || !detail::policy_valid(policy)) return Status::InvalidArgument;
    if (!detail::canonical(va)) return Status::NonCanonical;
    detail::CriticalSection cs(p);
    const Status mode = detail::check_paging_mode(policy, p);
    if (mode != Status::Committed) return mode;
    return detail::walk(policy, p, va & ~kPageOffsetMask, out);
}

// Applies one authorized change to the leaf mapping va. Returns Committed,
// RolledBack or Unsafe once a write happened, and a rejection otherwise (no
// write, transaction unchanged).
inline Status apply(Transaction& tx, const Policy& policy, const Platform& p,
                    uint64_t va, Operation op, bool accessedProbe)
{
    if (!detail::platform_complete(p) || !detail::policy_valid(policy) ||
        (op != Operation::ClearWritable && op != Operation::ClearPresent) ||
        (accessedProbe && op != Operation::ClearWritable)) {
        return Status::InvalidArgument;
    }
    if (tx.state == TxState::Applied) return Status::Busy;
    if (tx.state == TxState::Unsafe) return Status::Unsafe;
    if ((va & kPageOffsetMask) != 0u) return Status::NotPageAligned;
    if (!detail::canonical(va)) return Status::NonCanonical;

    // Positive authorization first: a region of the kernel virtual alias
    // that permits this operation and names the frame va must map.
    uint32_t regionIndex = policy.regionCount;
    uint64_t expectedFrame = 0u;
    for (uint32_t i = 0; i < policy.regionCount; ++i) {
        const AuthorizedRegion& r = policy.regions[i];
        if (r.pageCount == 0u || (r.virtualBase & kPageOffsetMask) != 0u ||
            (r.physicalBase & kPageOffsetMask) != 0u || r.mappingClass == MappingClass::None ||
            r.virtualBase < policy.imageVirtualBase || r.virtualBase >= policy.imageVirtualEnd ||
            r.pageCount > ((policy.imageVirtualEnd - r.virtualBase) >> 12) ||
            r.physicalBase >= policy.physicalLimit ||
            r.pageCount > ((policy.physicalLimit - r.physicalBase) >> 12)) {
            continue;  // malformed regions authorize nothing
        }
        if (va < r.virtualBase || ((va - r.virtualBase) >> 12) >= r.pageCount) continue;
        bool regionProtected = false;
        const uint64_t regionEnd = r.virtualBase + (r.pageCount << 12);
        for (uint32_t j = 0; j < policy.protectedCount; ++j) {
            if (detail::overlaps(r.virtualBase, regionEnd, policy.protectedRanges[j])) {
                regionProtected = true;
                break;
            }
        }
        if (regionProtected) return Status::Protected;
        regionIndex = i;
        expectedFrame = r.physicalBase + (va - r.virtualBase);
        break;
    }
    if (regionIndex == policy.regionCount) return Status::NotAuthorized;
    const AuthorizedRegion& region = policy.regions[regionIndex];
    const uint32_t need = (op == Operation::ClearWritable ? kAllowClearWritable : kAllowClearPresent) |
                          (accessedProbe ? kAllowAccessedProbe : 0u);
    if ((region.allowed & need) != need) return Status::OperationNotAllowed;

    detail::CriticalSection cs(p);
    const Status mode = detail::check_paging_mode(policy, p);
    if (mode != Status::Committed) return mode;
    if (op == Operation::ClearWritable && (p.readCr0(p.context) & kCr0WriteProtect) == 0u) {
        return Status::WriteProtectDisabled;
    }
    if (detail::page_in_stack(va, p.readStackPointer(p.context))) return Status::Protected;

    LeafView view{};
    const Status walked = detail::walk(policy, p, va, view);
    if (walked != Status::Committed) return walked;
    for (uint32_t level = 0; level < 4u; ++level) {
        if (view.tables[level] == expectedFrame) return Status::Protected;
    }

    const uint64_t original = view.entry;
    if ((original & kPresent) == 0u) {
        return (original & kHoleMarker) != 0u ? Status::AlreadyEdited : Status::LeafNotPresent;
    }
    if ((original & kHoleMarker) != 0u) return Status::AlreadyEdited;
    if ((original & kWritable) == 0u) return Status::AlreadyEdited;
    if ((original & (kUser | kLargeOrPat | kGlobal | kWriteThrough | kCacheDisable |
                     kSoftwareLow | kHighIgnored)) != 0u) {
        return Status::LeafPolicy;
    }
    if ((original & kFrameMask) != expectedFrame) return Status::FrameMismatch;

    uint64_t applied = original;
    if (op == Operation::ClearWritable) {
        applied &= ~kWritable;
        if (accessedProbe) applied &= ~kAccessed;
    } else {
        applied = (applied & ~kPresent) | kHoleMarker;
    }
    // The derived leaf may only lose access: nothing but the hole marker is
    // ever added, and the frame, NX and cache attributes are unchanged.
    if ((applied & ~original & ~kHoleMarker) != 0u ||
        (applied & kFrameMask) != (original & kFrameMask) ||
        (applied & (kNoExecute | kUser | kWriteThrough | kCacheDisable | kLargeOrPat | kGlobal)) !=
            (original & (kNoExecute | kUser | kWriteThrough | kCacheDisable | kLargeOrPat | kGlobal))) {
        return Status::InvalidArgument;
    }

    tx = Transaction{};
    tx.operation = op;
    tx.accessedProbe = accessedProbe;
    tx.regionIndex = regionIndex;
    tx.virtualAddress = va;
    tx.rootPhysical = policy.kernelRoot;
    for (uint32_t level = 0; level < 4u; ++level) tx.tables[level] = view.tables[level];
    tx.leafIndex = view.leafIndex;
    tx.originalEntry = original;
    tx.appliedEntry = applied;
    tx.expectedFrame = expectedFrame;

    p.writeEntry(p.context, view.leaf, applied);
    ++tx.writes;
    p.invalidatePage(p.context, va);
    ++tx.invalidations;

    const uint64_t mayChange = op == Operation::ClearWritable ? kAccessed : 0u;
    const uint64_t readback = *const_cast<volatile uint64_t*>(view.leaf);
    if (detail::entries_equal_except(readback, applied, mayChange)) {
        tx.state = TxState::Applied;
        tx.lastStatus = Status::Committed;
        return Status::Committed;
    }

    // The write did not take. Put the original back and prove it.
    p.writeEntry(p.context, view.leaf, original);
    ++tx.writes;
    p.invalidatePage(p.context, va);
    ++tx.invalidations;
    const uint64_t rolledBack = *const_cast<volatile uint64_t*>(view.leaf);
    if (detail::entries_equal_except(rolledBack, original, kAccessed | kDirty)) {
        tx.state = TxState::Idle;
        tx.lastStatus = Status::RolledBack;
        return Status::RolledBack;
    }
    tx.state = TxState::Unsafe;
    tx.lastStatus = Status::Unsafe;
    return Status::Unsafe;
}

// Restores the exact original leaf of an applied transaction. A leaf that no
// longer holds what apply() wrote is left alone (InterveningModification).
inline Status restore(Transaction& tx, const Policy& policy, const Platform& p)
{
    if (!detail::platform_complete(p) || !detail::policy_valid(policy)) return Status::InvalidArgument;
    if (tx.state == TxState::Restored) return Status::AlreadyRestored;
    if (tx.state == TxState::Unsafe) return Status::Unsafe;
    if (tx.state != TxState::Applied) return Status::NotApplied;
    if (tx.rootPhysical != policy.kernelRoot) return Status::RootMismatch;

    detail::CriticalSection cs(p);
    const Status mode = detail::check_paging_mode(policy, p);
    if (mode != Status::Committed) return mode;

    LeafView view{};
    const Status walked = detail::walk(policy, p, tx.virtualAddress, view);
    if (walked != Status::Committed) return Status::InterveningModification;
    for (uint32_t level = 0; level < 4u; ++level) {
        if (view.tables[level] != tx.tables[level]) return Status::InterveningModification;
    }
    if (view.leafIndex != tx.leafIndex) return Status::InterveningModification;
    const uint64_t mayChange = tx.operation == Operation::ClearWritable ? kAccessed : 0u;
    if (!detail::entries_equal_except(view.entry, tx.appliedEntry, mayChange)) {
        tx.lastStatus = Status::InterveningModification;
        return Status::InterveningModification;
    }

    p.writeEntry(p.context, view.leaf, tx.originalEntry);
    ++tx.writes;
    p.invalidatePage(p.context, tx.virtualAddress);
    ++tx.invalidations;
    const uint64_t readback = *const_cast<volatile uint64_t*>(view.leaf);
    if (detail::entries_equal_except(readback, tx.originalEntry, kAccessed | kDirty)) {
        tx.state = TxState::Restored;
        tx.lastStatus = Status::Restored;
        return Status::Restored;
    }
    tx.state = TxState::Unsafe;
    tx.lastStatus = Status::Unsafe;
    return Status::Unsafe;
}

// Lifetime contract: the edit lasts until restore() or the end of the
// enclosing scope, whichever comes first. If the scope ends with an edit
// that cannot be restored safely, the platform fail-stops.
class ScopedEdit {
public:
    ScopedEdit(const Policy& policy, const Platform& platform)
        : policy_(policy), platform_(platform), tx_() {}
    ScopedEdit(const ScopedEdit&) = delete;
    ScopedEdit& operator=(const ScopedEdit&) = delete;
    ~ScopedEdit()
    {
        if (tx_.state == TxState::Applied) {
            const Status s = page_editor::restore(tx_, policy_, platform_);
            if (s != Status::Restored) {
                platform_.failStop(platform_.context, "page-editor-scope-restore-failed");
            }
        } else if (tx_.state == TxState::Unsafe) {
            platform_.failStop(platform_.context, "page-editor-unsafe-at-scope-exit");
        }
    }
    Status apply(uint64_t va, Operation op, bool accessedProbe)
    {
        return page_editor::apply(tx_, policy_, platform_, va, op, accessedProbe);
    }
    Status restore() { return page_editor::restore(tx_, policy_, platform_); }
    const Transaction& transaction() const { return tx_; }

private:
    const Policy& policy_;
    const Platform& platform_;
    Transaction tx_;
};

} // namespace page_editor
} // namespace memory
} // namespace kernel

#endif // KERNEL_AMD64_KERNEL_PAGE_EDITOR_H
