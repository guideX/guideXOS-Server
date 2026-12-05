// CPU7D1 hosted tests for the AMD64 transactional kernel page editor.
//
// The page tables are built by the production boot loader builder
// (guideXOSBootLoader/paging.cpp) into host memory, exactly as the loader
// builds them before ExitBootServices: a kernel virtual alias at 0x100000 and
// a physical identity alias of the same frames, 4 KiB leaves, self-mapped
// tables. The production editor (amd64_kernel_page_editor.h) and the CPU4
// leaf audit (amd64_boot_page_tables.h) then run against that tree with a
// recording platform. Nothing here is hardware evidence: the TLB is a model
// and INVLPG is an event in a log.

#include <cstdio>
#include <cstring>
#include <cstdint>
#include <vector>
#include "guideXOSBootLoader/paging.h"
#include "kernel/core/include/kernel/amd64_kernel_page_editor.h"

EFI_SYSTEM_TABLE* gST = nullptr;

namespace {

using namespace kernel::memory::page_editor;
using guideXOS::paging::IdentityRange;
using guideXOS::paging::PageTables;
using kernel::memory::BootPageTableStatus;
using kernel::memory::LeafRangeStatus;
using kernel::memory::check_boot_page_tables;
using kernel::memory::check_kernel_leaf_range;

int g_checks = 0;
int g_failures = 0;
const char* g_group = "";

void check(bool ok, const char* what)
{
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::printf("FAIL [%s] %s\n", g_group, what);
    }
}

// ---------------------------------------------------------------- firmware

constexpr uint64_t kArenaPages = 256;
alignas(4096) uint8_t g_arena[(kArenaPages + 1) * 4096];

struct Firmware {
    uint64_t base = 0;
    UINTN active = 0;
    UINTN allocations = 0;
    EFI_BOOT_SERVICES services{};
} g_fw;

EFI_STATUS fw_allocate(EFI_ALLOCATE_TYPE, EFI_MEMORY_TYPE, UINTN pages, EFI_PHYSICAL_ADDRESS* address)
{
    if (pages != 1 || g_fw.active >= kArenaPages) return EFI_OUT_OF_RESOURCES;
    *address = g_fw.base + g_fw.active * 4096u;
    ++g_fw.active;
    ++g_fw.allocations;
    return EFI_SUCCESS;
}

EFI_STATUS fw_free(EFI_PHYSICAL_ADDRESS, UINTN) { return EFI_SUCCESS; }

void* map_arena(void*, uint64_t physical)
{
    if (physical < g_fw.base || physical >= g_fw.base + g_fw.active * 4096u) return nullptr;
    return reinterpret_cast<void*>(static_cast<uintptr_t>(physical));
}

// ---------------------------------------------------------------- model

constexpr uint64_t kImageBase = 0x100000;
constexpr uint64_t kFramePhysical = 0x594CE000;   // CPU3R1-like placement, never dereferenced
constexpr uint64_t kImagePages = 32;
constexpr uint64_t kTargetPage = 5;
constexpr uint64_t kTarget = kImageBase + kTargetPage * 4096;
constexpr uint64_t kTargetFrame = kFramePhysical + kTargetPage * 4096;

enum class WriteMode { Normal, DropFirst, WrongFirst, AlwaysWrong, DropAll };

struct Event {
    char kind;          // 'W' write, 'I' invalidate
    uint64_t va;        // invalidate
    uint64_t* entry;    // write
    uint64_t value;     // write value, or the watched leaf at invalidate time
    int depth;
};

struct Model {
    PageTables* tables = nullptr;
    uint64_t root = 0;
    uint64_t cr0 = kCr0Paging | kCr0WriteProtect | 1u;
    uint64_t cr3 = 0;
    uint64_t cr4 = kCr4Pae;
    uint64_t efer = kEferLma | (1u << 8) | (1u << 11);
    uint64_t rsp = 0x7000000;
    int depth = 0;
    int enters = 0;
    int leaves = 0;
    WriteMode writeMode = WriteMode::Normal;
    int writeCalls = 0;
    std::vector<Event> events;
    uint64_t* watched = nullptr;
    int failStops = 0;
    const char* failReason = "";
    AuthorizedRegion regions[4]{};
    ProtectedRange protectedRanges[4]{};
    Policy policy{};
} g;

uint64_t* p_map(void*, uint64_t physical) { return static_cast<uint64_t*>(map_arena(nullptr, physical)); }
uint64_t p_cr0(void*) { return g.cr0; }
uint64_t p_cr3(void*) { return g.cr3; }
uint64_t p_cr4(void*) { return g.cr4; }
uint64_t p_efer(void*) { return g.efer; }
uint64_t p_rsp(void*) { return g.rsp; }
void p_write(void*, uint64_t* entry, uint64_t value)
{
    const int call = g.writeCalls++;
    g.events.push_back(Event{'W', 0, entry, value, g.depth});
    switch (g.writeMode) {
    case WriteMode::Normal: *entry = value; break;
    case WriteMode::DropFirst: if (call != 0) *entry = value; break;
    case WriteMode::WrongFirst: *entry = call == 0 ? (value ^ (1ull << 10)) : value; break;
    case WriteMode::AlwaysWrong: *entry = value ^ (1ull << 10); break;
    case WriteMode::DropAll: break;
    }
}
void p_invalidate(void*, uint64_t va)
{
    g.events.push_back(Event{'I', va, nullptr, g.watched ? *g.watched : 0u, g.depth});
}
uint64_t p_enter(void*) { ++g.depth; ++g.enters; return 0x200u; }
void p_leave(void*, uint64_t saved) { if (saved == 0x200u) { --g.depth; ++g.leaves; } }
void p_fail(void*, const char* reason) { ++g.failStops; g.failReason = reason; }

Platform platform()
{
    Platform p{};
    p.context = &g;
    p.mapTable = &p_map;
    p.readCr0 = &p_cr0;
    p.readCr3 = &p_cr3;
    p.readCr4 = &p_cr4;
    p.readEfer = &p_efer;
    p.readStackPointer = &p_rsp;
    p.writeEntry = &p_write;
    p.invalidatePage = &p_invalidate;
    p.enterCritical = &p_enter;
    p.leaveCritical = &p_leave;
    p.failStop = &p_fail;
    return p;
}

// Independent oracle walk (not the editor's).
uint64_t* oracle_leaf(uint64_t root, uint64_t va)
{
    uint64_t table = root;
    for (unsigned shift : {39u, 30u, 21u}) {
        auto* t = static_cast<uint64_t*>(map_arena(nullptr, table));
        if (!t) return nullptr;
        const uint64_t e = t[(va >> shift) & 0x1FFu];
        if ((e & kPresent) == 0 || (e & kLargeOrPat) != 0) return nullptr;
        table = e & kFrameMask;
    }
    auto* t = static_cast<uint64_t*>(map_arena(nullptr, table));
    return t ? &t[(va >> 12) & 0x1FFu] : nullptr;
}

uint64_t* oracle_table(uint64_t root, uint64_t va, unsigned level)
{
    uint64_t table = root;
    const unsigned shifts[3] = {39u, 30u, 21u};
    for (unsigned l = 0; l < level; ++l) {
        auto* t = static_cast<uint64_t*>(map_arena(nullptr, table));
        table = t[(va >> shifts[l]) & 0x1FFu] & kFrameMask;
    }
    return static_cast<uint64_t*>(map_arena(nullptr, table));
}

std::vector<uint8_t> snapshot() { return std::vector<uint8_t>(reinterpret_cast<uint8_t*>(g_fw.base),
                                                              reinterpret_cast<uint8_t*>(g_fw.base) + g_fw.active * 4096u); }

uint32_t diff_qwords(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b)
{
    uint32_t n = 0;
    for (size_t i = 0; i + 8 <= a.size() && i + 8 <= b.size(); i += 8) {
        if (std::memcmp(&a[i], &b[i], 8) != 0) ++n;
    }
    return n + static_cast<uint32_t>(a.size() > b.size() ? a.size() - b.size() : b.size() - a.size());
}

void reset_model()
{
    delete g.tables;
    std::memset(g_arena, 0, sizeof(g_arena));
    g_fw.active = 0;
    g_fw.allocations = 0;
    Model fresh;
    g = fresh;
    g.tables = new PageTables();
    const IdentityRange ranges[] = {{kFramePhysical, kImagePages * 4096}};
    const EFI_STATUS s = g.tables->Build(&g_fw.services, ranges, 1, kImageBase, kFramePhysical,
                                         kImagePages * 4096);
    if (s != EFI_SUCCESS) { std::printf("FAIL model build %llu\n", static_cast<unsigned long long>(s)); }
    g.root = g.tables->Root();
    g.cr3 = g.root;
    g.regions[0] = AuthorizedRegion{kTarget, 1, kTargetFrame, MappingClass::DiagnosticTestPage,
                                    kAllowClearWritable | kAllowClearPresent | kAllowAccessedProbe};
    // A two-page region used for multi-page and neighbour tests.
    g.regions[1] = AuthorizedRegion{kImageBase + 10 * 4096, 2, kFramePhysical + 10 * 4096,
                                    MappingClass::DiagnosticTestPage, kAllowClearPresent};
    g.protectedRanges[0] = ProtectedRange{kImageBase, kImageBase + 2 * 4096};  // "text"
    g.policy = Policy{g.root, kImageBase, kImageBase + kImagePages * 4096, 1ull << 47,
                      g.regions, 2, g.protectedRanges, 1};
    g.watched = oracle_leaf(g.root, kTarget);
    // Model a page the kernel has used: A and D set, as the CPU leaves them.
    *oracle_leaf(g.root, kTarget) |= kAccessed | kDirty;
    *oracle_leaf(g.root, kImageBase + 10 * 4096) |= kAccessed | kDirty;
}

bool balanced() { return g.depth == 0 && g.enters == g.leaves; }

bool all_inside_critical()
{
    for (const Event& e : g.events) if (e.depth <= 0) return false;
    return true;
}

// ---------------------------------------------------------------- groups

void group_lookup()
{
    g_group = "lookup";
    reset_model();
    const Platform p = platform();
    LeafView v{};
    check(query(g.policy, p, kTarget, v) == Status::Committed, "query valid kernel leaf");
    check((v.entry & kFrameMask) == kTargetFrame, "virtual leaf maps the owned frame");
    check((v.entry & (kPresent | kWritable | kUser)) == (kPresent | kWritable), "kernel leaf is present, writable, supervisor");
    check(v.tables[0] == g.root && v.leaf == oracle_leaf(g.root, kTarget), "walk matches the oracle");
    check(query(g.policy, p, kTargetFrame, v) == Status::Committed && (v.entry & kFrameMask) == kTargetFrame,
          "identity alias maps the same frame");
    check(query(g.policy, p, kTarget + 0x123, v) == Status::Committed && (v.entry & kFrameMask) == kTargetFrame,
          "query rounds an interior address down");
    check(query(g.policy, p, 0x0000800000000000ull, v) == Status::NonCanonical, "query rejects non-canonical");
    check(query(g.policy, p, 0x40000000000ull, v) == Status::MissingAncestor, "query of an unmapped address");
    check(balanced() && g.events.empty(), "queries write nothing and balance the critical section");
}

void group_alignment_canonical()
{
    g_group = "alignment-canonical";
    reset_model();
    const Platform p = platform();
    Transaction tx{};
    check(apply(tx, g.policy, p, kTarget + 8, Operation::ClearPresent, false) == Status::NotPageAligned, "unaligned");
    check(apply(tx, g.policy, p, kTarget + 0xFFF, Operation::ClearPresent, false) == Status::NotPageAligned, "last byte");
    check(apply(tx, g.policy, p, 0x0000800000000000ull, Operation::ClearPresent, false) == Status::NonCanonical, "first non-canonical");
    check(apply(tx, g.policy, p, 0xFFFF7FFFFFFFF000ull, Operation::ClearPresent, false) == Status::NonCanonical, "last non-canonical");
    check(apply(tx, g.policy, p, 0xFFFF800000000000ull, Operation::ClearPresent, false) == Status::NotAuthorized, "canonical upper half, unauthorized");
    check(apply(tx, g.policy, p, 0xFFFFFFFFFFFFF000ull, Operation::ClearPresent, false) == Status::NotAuthorized, "top page, unauthorized");
    check(apply(tx, g.policy, p, kTarget, Operation::None, false) == Status::InvalidArgument, "operation none");
    check(apply(tx, g.policy, p, kTarget, static_cast<Operation>(7), false) == Status::InvalidArgument, "unknown operation");
    check(apply(tx, g.policy, p, kTarget, Operation::ClearPresent, true) == Status::InvalidArgument, "probe only with ClearWritable");
    check(g.events.empty() && tx.state == TxState::Idle, "no write on any rejection");
}

void group_ancestors_and_large_pages()
{
    g_group = "ancestors";
    reset_model();
    const Platform p = platform();
    Transaction tx{};
    // Authorized, but no tables: image span extends past what the tree maps.
    AuthorizedRegion far{kImageBase + 0x40000000ull, 1, kFramePhysical + 0x40000000ull,
                         MappingClass::DiagnosticTestPage, kAllowClearPresent};
    Policy wide = g.policy;
    wide.imageVirtualEnd = kImageBase + 0x80000000ull;
    wide.regions = &far;
    wide.regionCount = 1;
    check(apply(tx, wide, p, far.virtualBase, Operation::ClearPresent, false) == Status::MissingAncestor, "missing PDPT/PD entry");
    far.virtualBase = kImageBase + 0x200000ull;   // next 2 MiB window: PD entry absent
    far.physicalBase = kFramePhysical + 0x200000ull;
    check(apply(tx, wide, p, far.virtualBase, Operation::ClearPresent, false) == Status::MissingAncestor, "missing PT");
    far.virtualBase = kImageBase + kImagePages * 4096;   // same PT, leaf absent
    far.physicalBase = kFramePhysical + kImagePages * 4096;
    check(apply(tx, wide, p, far.virtualBase, Operation::ClearPresent, false) == Status::LeafNotPresent, "missing leaf");

    uint64_t* pd = oracle_table(g.root, kTarget, 2);
    uint64_t& pde = pd[(kTarget >> 21) & 0x1FFu];
    const uint64_t savedPde = pde;
    pde = (savedPde & kFrameMask) | kPresent | kWritable | kLargeOrPat;
    check(apply(tx, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::LargePage, "2 MiB page is not split");
    pde = savedPde;
    uint64_t* pdpt = oracle_table(g.root, kTarget, 1);
    uint64_t& pdpte = pdpt[(kTarget >> 30) & 0x1FFu];
    const uint64_t savedPdpte = pdpte;
    pdpte |= kLargeOrPat;
    check(apply(tx, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::LargePage, "1 GiB page is not split");
    pdpte = savedPdpte;
    uint64_t* pml4 = oracle_table(g.root, kTarget, 0);
    uint64_t& pml4e = pml4[(kTarget >> 39) & 0x1FFu];
    const uint64_t savedPml4e = pml4e;
    pml4e |= kLargeOrPat;
    check(apply(tx, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::AncestorPolicy, "PS in a PML4E is malformed");
    pml4e = savedPml4e;

    const uint64_t bad[] = {kUser, kNoExecute, kCacheDisable, kWriteThrough};
    const char* names[] = {"ancestor user bit", "ancestor NX", "ancestor PCD", "ancestor PWT"};
    for (int i = 0; i < 4; ++i) {
        pde = savedPde | bad[i];
        check(apply(tx, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::AncestorPolicy, names[i]);
        pde = savedPde;
    }
    pdpte = savedPdpte & ~kWritable;
    check(apply(tx, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::AncestorPolicy, "read-only ancestor");
    pdpte = savedPdpte;

    // Table reachable only through an identity address inside the kernel
    // virtual alias: that identity address would hit the kernel image.
    Policy aliased = g.policy;
    aliased.imageVirtualBase = kImageBase;
    aliased.imageVirtualEnd = (g_fw.base + g_fw.active * 4096u + 0xFFFu) & ~0xFFFull;
    check(apply(tx, aliased, p, kTarget, Operation::ClearPresent, false) == Status::TableNotAccessible,
          "table inside the kernel virtual span");
    Policy lowLimit = g.policy;
    lowLimit.physicalLimit = g.root;   // the root itself is beyond MAXPHYADDR
    check(apply(tx, lowLimit, p, kTarget, Operation::ClearPresent, false) == Status::InvalidArgument ||
          apply(tx, lowLimit, p, kTarget, Operation::ClearPresent, false) == Status::TableNotAccessible,
          "table beyond MAXPHYADDR");
    check(g.events.empty() && tx.state == TxState::Idle && balanced(), "no write, balanced");
}

void group_ownership()
{
    g_group = "ownership";
    reset_model();
    const Platform p = platform();
    Transaction tx{};
    check(apply(tx, g.policy, p, kTarget + 4096, Operation::ClearPresent, false) == Status::NotAuthorized, "neighbour above");
    check(apply(tx, g.policy, p, kTarget - 4096, Operation::ClearPresent, false) == Status::NotAuthorized, "neighbour below");
    check(apply(tx, g.policy, p, kTargetFrame, Operation::ClearPresent, false) == Status::NotAuthorized, "identity alias is never editable");
    check(apply(tx, g.policy, p, kImageBase + 12 * 4096, Operation::ClearPresent, false) == Status::NotAuthorized, "past a two-page region");

    // A writable, present, supervisor kernel page is not thereby editable.
    Policy none = g.policy;
    none.regionCount = 0;
    check(apply(tx, none, p, kTarget, Operation::ClearPresent, false) == Status::NotAuthorized, "empty authorization (stock)");

    // Malformed regions authorize nothing.
    AuthorizedRegion r = g.regions[0];
    Policy one = g.policy;
    one.regions = &r;
    one.regionCount = 1;
    r.mappingClass = MappingClass::None;
    check(apply(tx, one, p, kTarget, Operation::ClearPresent, false) == Status::NotAuthorized, "class none");
    r = g.regions[0]; r.pageCount = 0;
    check(apply(tx, one, p, kTarget, Operation::ClearPresent, false) == Status::NotAuthorized, "zero pages");
    r = g.regions[0]; r.virtualBase = kTarget + 1;
    check(apply(tx, one, p, kTarget, Operation::ClearPresent, false) == Status::NotAuthorized, "unaligned region");
    r = g.regions[0]; r.physicalBase = kTargetFrame + 1;
    check(apply(tx, one, p, kTarget, Operation::ClearPresent, false) == Status::NotAuthorized, "unaligned region frame");
    r = g.regions[0]; r.pageCount = UINT64_MAX;
    check(apply(tx, one, p, kTarget, Operation::ClearPresent, false) == Status::NotAuthorized, "region page count overflow");
    r = g.regions[0];
    Policy shifted = one;
    shifted.imageVirtualBase = kTarget + 4096;
    check(apply(tx, shifted, p, kTarget, Operation::ClearPresent, false) == Status::NotAuthorized, "region outside the image span");
    r = g.regions[0]; r.physicalBase = (1ull << 47);
    check(apply(tx, one, p, kTarget, Operation::ClearPresent, false) == Status::NotAuthorized, "frame beyond MAXPHYADDR");

    // Protected memory wins over authorization.
    r = g.regions[0];
    r.virtualBase = kImageBase; r.physicalBase = kFramePhysical;
    check(apply(tx, one, p, kImageBase, Operation::ClearPresent, false) == Status::Protected, "region on protected text");
    r = AuthorizedRegion{kImageBase + 1 * 4096, 2, kFramePhysical + 4096, MappingClass::DiagnosticTestPage, kAllowClearPresent};
    check(apply(tx, one, p, kImageBase + 2 * 4096, Operation::ClearPresent, false) == Status::Protected,
          "region partly overlapping a protected range");
    r = g.regions[0];
    g.rsp = kTarget + 0x800;
    check(apply(tx, one, p, kTarget, Operation::ClearPresent, false) == Status::Protected, "current stack page");
    g.rsp = kTarget + 4096;   // empty stack whose next push lands in the page
    check(apply(tx, one, p, kTarget, Operation::ClearPresent, false) == Status::Protected, "next push lands in the page");
    g.rsp = kTarget + 4096 + 8;
    check(apply(tx, one, p, kTarget, Operation::ClearPresent, false) == Status::Committed, "stack above the page is fine");
    check(restore(tx, one, p) == Status::Restored, "restore");
    g.rsp = 0x7000000;

    // A mapping whose frame is a page-table page on the walk is refused.
    LeafView v{};
    (void)query(g.policy, p, kTarget, v);
    r = g.regions[0];
    r.physicalBase = v.tables[3];
    Transaction t2{};
    check(apply(t2, one, p, kTarget, Operation::ClearPresent, false) == Status::Protected, "frame is the leaf table");
    r.physicalBase = g.root;
    check(apply(t2, one, p, kTarget, Operation::ClearPresent, false) == Status::Protected, "frame is the root");
    check(balanced(), "balanced");
}

void group_leaf_policy()
{
    g_group = "leaf-policy";
    reset_model();
    const Platform p = platform();
    uint64_t* leaf = oracle_leaf(g.root, kTarget);
    const uint64_t saved = *leaf;
    struct Case { uint64_t set; uint64_t clear; Status expected; const char* name; };
    const Case cases[] = {
        {kUser, 0, Status::LeafPolicy, "user leaf (never expose supervisor memory)"},
        {kGlobal, 0, Status::LeafPolicy, "global leaf"},
        {kCacheDisable, 0, Status::LeafPolicy, "PCD leaf"},
        {kWriteThrough, 0, Status::LeafPolicy, "PWT leaf"},
        {kLargeOrPat, 0, Status::LeafPolicy, "PAT leaf"},
        {1ull << 10, 0, Status::LeafPolicy, "software bit 10"},
        {1ull << 59, 0, Status::LeafPolicy, "protection key"},
        {kHoleMarker, 0, Status::AlreadyEdited, "present leaf already marked"},
        {0, kWritable, Status::AlreadyEdited, "read-only leaf"},
        {0, kPresent, Status::LeafNotPresent, "plain hole"},
        {kHoleMarker, kPresent, Status::AlreadyEdited, "authorized hole"},
    };
    for (const Case& c : cases) {
        for (Operation op : {Operation::ClearPresent, Operation::ClearWritable}) {
            *leaf = (saved | c.set) & ~c.clear;
            Transaction tx{};
            check(apply(tx, g.policy, p, kTarget, op, false) == c.expected, c.name);
            check(*leaf == ((saved | c.set) & ~c.clear) && tx.state == TxState::Idle, "leaf untouched");
        }
    }
    *leaf = saved;
    // NX is preserved, never cleared.
    *leaf = saved | kNoExecute;
    Transaction tx{};
    check(apply(tx, g.policy, p, kTarget, Operation::ClearWritable, false) == Status::Committed, "NX leaf may be made read-only");
    check((*leaf & kNoExecute) != 0 && (*leaf & kWritable) == 0, "NX kept, W cleared");
    check(restore(tx, g.policy, p) == Status::Restored && *leaf == (saved | kNoExecute), "exact NX restore");
    *leaf = saved;

    g.cr0 &= ~kCr0WriteProtect;
    Transaction t2{};
    check(apply(t2, g.policy, p, kTarget, Operation::ClearWritable, false) == Status::WriteProtectDisabled,
          "supervisor read-only needs CR0.WP");
    check(apply(t2, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::Committed,
          "a hole does not depend on CR0.WP");
    check(restore(t2, g.policy, p) == Status::Restored, "restore");
    g.cr0 |= kCr0WriteProtect;

    AuthorizedRegion r = g.regions[0];
    Policy one = g.policy;
    one.regions = &r;
    one.regionCount = 1;
    r.allowed = kAllowClearWritable;
    Transaction t3{};
    check(apply(t3, one, p, kTarget, Operation::ClearPresent, false) == Status::OperationNotAllowed, "hole not allowed");
    r.allowed = kAllowClearPresent;
    check(apply(t3, one, p, kTarget, Operation::ClearWritable, false) == Status::OperationNotAllowed, "read-only not allowed");
    r.allowed = kAllowClearWritable;
    check(apply(t3, one, p, kTarget, Operation::ClearWritable, true) == Status::OperationNotAllowed, "accessed probe not allowed");
    check(balanced(), "balanced");
}

// Every derived leaf only removes access, for a sweep of originals.
void group_monotonic()
{
    g_group = "monotonic";
    reset_model();
    const Platform p = platform();
    uint64_t* leaf = oracle_leaf(g.root, kTarget);
    const uint64_t base = *leaf & (kFrameMask | kPresent | kWritable);
    int committed = 0;
    for (uint64_t bits = 0; bits < 8; ++bits) {
        const uint64_t original = base | ((bits & 1) ? kAccessed : 0) | ((bits & 2) ? kDirty : 0) |
                                  ((bits & 4) ? kNoExecute : 0);
        for (int variant = 0; variant < 3; ++variant) {
            *leaf = original;
            const Operation op = variant == 0 ? Operation::ClearPresent : Operation::ClearWritable;
            const bool probe = variant == 2;
            Transaction tx{};
            if (apply(tx, g.policy, p, kTarget, op, probe) != Status::Committed) {
                check(false, "commit in sweep");
                continue;
            }
            ++committed;
            const uint64_t applied = *leaf;
            check((applied & ~original & ~kHoleMarker) == 0, "nothing but the hole marker is added");
            check((applied & kFrameMask) == (original & kFrameMask), "frame unchanged");
            check((applied & (kNoExecute | kUser | kGlobal | kCacheDisable | kWriteThrough | kLargeOrPat)) ==
                  (original & (kNoExecute | kUser | kGlobal | kCacheDisable | kWriteThrough | kLargeOrPat)),
                  "NX, U, G and cache attributes unchanged");
            if (op == Operation::ClearPresent) {
                check(applied == ((original & ~kPresent) | kHoleMarker), "exact hole encoding");
            } else {
                check(applied == (original & ~kWritable & ~(probe ? kAccessed : 0ull)), "exact read-only encoding");
            }
            check(tx.originalEntry == original && tx.appliedEntry == applied, "transaction records both entries");
            check(restore(tx, g.policy, p) == Status::Restored && *leaf == original, "exact restore");
        }
    }
    check(committed == 24, "all sweep cases committed");
}

void group_commit_and_neighbours()
{
    g_group = "commit";
    reset_model();
    const Platform p = platform();
    const auto before = snapshot();
    uint64_t* leaf = oracle_leaf(g.root, kTarget);
    const uint64_t original = *leaf;
    LeafView v{};
    (void)query(g.policy, p, kTarget, v);
    Transaction tx{};
    check(apply(tx, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::Committed, "commit");
    check(tx.state == TxState::Applied && tx.lastStatus == Status::Committed, "applied state");
    check(tx.originalEntry == original, "original captured exactly");
    for (int i = 0; i < 4; ++i) check(tx.tables[i] == v.tables[i], "walk recorded");
    check(tx.leafIndex == ((kTarget >> 12) & 0x1FFu) && tx.virtualAddress == kTarget &&
          tx.expectedFrame == kTargetFrame && tx.rootPhysical == g.root, "transaction identity");
    check(diff_qwords(before, snapshot()) == 1, "exactly one qword of all table memory changed");
    const uint64_t* pt = oracle_table(g.root, kTarget, 3);
    const uint64_t* ptBefore = reinterpret_cast<const uint64_t*>(&before[reinterpret_cast<uint64_t>(pt) - g_fw.base]);
    for (uint32_t i = 0; i < 512; ++i) {
        if (i == tx.leafIndex) continue;
        if (pt[i] != ptBefore[i]) { check(false, "neighbouring leaf changed"); break; }
    }
    check(g_fw.allocations == static_cast<UINTN>(g.tables->Count()), "editor allocated no table page");
    check(restore(tx, g.policy, p) == Status::Restored, "restore");
    check(diff_qwords(before, snapshot()) == 0, "table memory byte-identical after restore");
    check(tx.writes == 2 && tx.invalidations == 2, "one write and one INVLPG each way");
    check(balanced() && all_inside_critical(), "all writes and INVLPGs inside the critical section");
}

void group_tlb_ordering()
{
    g_group = "tlb-ordering";
    reset_model();
    const Platform p = platform();
    uint64_t* leaf = oracle_leaf(g.root, kTarget);
    const uint64_t original = *leaf;
    Transaction tx{};
    check(apply(tx, g.policy, p, kTarget, Operation::ClearWritable, true) == Status::Committed, "commit");
    check(g.events.size() == 2 && g.events[0].kind == 'W' && g.events[1].kind == 'I', "write, then invalidate");
    check(g.events.size() == 2 && g.events[0].entry == leaf && g.events[1].va == kTarget, "the right leaf and page");
    check(g.events.size() == 2 && g.events[1].value == tx.appliedEntry, "the new leaf is in memory before INVLPG");
    // The CPU walks the new leaf and sets A: restorable.
    *leaf |= kAccessed;
    g.events.clear();
    check(restore(tx, g.policy, p) == Status::Restored, "restore after hardware set A");
    check(g.events.size() == 2 && g.events[0].kind == 'W' && g.events[0].value == original &&
          g.events[1].kind == 'I' && g.events[1].value == original, "restore: write original, then invalidate");
    check(*leaf == original, "original back");

    // Model TLB: a translation cached before the edit survives without INVLPG.
    struct Tlb { bool valid = false; uint64_t entry = 0; } tlb;
    auto access = [&](uint64_t va) {
        if (!tlb.valid) { tlb.entry = *oracle_leaf(g.root, va); tlb.valid = (tlb.entry & kPresent) != 0; }
        return tlb.entry;
    };
    (void)access(kTarget);
    g.events.clear();
    Transaction t2{};
    check(apply(t2, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::Committed, "hole");
    for (const Event& e : g.events) if (e.kind == 'I' && e.va == kTarget) tlb.valid = false;
    check(!tlb.valid, "the INVLPG drops the cached translation");
    check((access(kTarget) & kPresent) == 0 && !tlb.valid, "next access sees the hole");
    check(restore(t2, g.policy, p) == Status::Restored, "restore");
}

void group_rollback()
{
    g_group = "rollback";
    for (WriteMode mode : {WriteMode::DropFirst, WriteMode::WrongFirst}) {
        reset_model();
        const Platform p = platform();
        uint64_t* leaf = oracle_leaf(g.root, kTarget);
        const uint64_t original = *leaf;
        g.writeMode = mode;
        Transaction tx{};
        check(apply(tx, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::RolledBack, "rolled back");
        check(*leaf == original, "original verified in memory");
        check(tx.state == TxState::Idle && tx.lastStatus == Status::RolledBack, "transaction idle again");
        check(g.events.size() == 4 && g.events[1].kind == 'I' && g.events[3].kind == 'I' &&
              g.events[2].value == original, "invalidate again after the rollback write");
        check(restore(tx, g.policy, p) == Status::NotApplied, "nothing to restore");
        g.writeMode = WriteMode::Normal;
        check(apply(tx, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::Committed, "retry commits");
        check(restore(tx, g.policy, p) == Status::Restored && *leaf == original, "and restores");
        check(balanced(), "balanced");
    }
    // A write that never lands leaves the original in place: still verified.
    reset_model();
    {
        const Platform p = platform();
        g.writeMode = WriteMode::DropAll;
        Transaction tx{};
        check(apply(tx, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::RolledBack, "dropped write rolls back");
    }
}

void group_fail_closed()
{
    g_group = "fail-closed";
    reset_model();
    const Platform p = platform();
    uint64_t* leaf = oracle_leaf(g.root, kTarget);
    g.writeMode = WriteMode::AlwaysWrong;
    Transaction tx{};
    check(apply(tx, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::Unsafe, "failed rollback is unsafe");
    check(tx.state == TxState::Unsafe, "unsafe state latched");
    g.writeMode = WriteMode::Normal;
    check(apply(tx, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::Unsafe, "no further apply");
    check(restore(tx, g.policy, p) == Status::Unsafe, "no restore claim");
    check(balanced(), "balanced");

    // Failed restore.
    reset_model();
    const Platform p2 = platform();
    leaf = oracle_leaf(g.root, kTarget);
    Transaction t2{};
    check(apply(t2, g.policy, p2, kTarget, Operation::ClearPresent, false) == Status::Committed, "commit");
    g.writeMode = WriteMode::AlwaysWrong;
    check(restore(t2, g.policy, p2) == Status::Unsafe && t2.state == TxState::Unsafe, "unverified restore is unsafe");
    g.writeMode = WriteMode::Normal;

    // Scoped edits fail-stop rather than leave an edit behind.
    reset_model();
    {
        const Platform p3 = platform();
        {
            ScopedEdit e(g.policy, p3);
            check(e.apply(kTarget, Operation::ClearPresent, false) == Status::Committed, "scoped commit");
            *oracle_leaf(g.root, kTarget) |= (1ull << 10);   // someone else changed it
        }
        check(g.failStops == 1, "scope exit over a modified leaf fail-stops");
        check((*oracle_leaf(g.root, kTarget) & (1ull << 10)) != 0, "the foreign change was not overwritten");
    }
    reset_model();
    {
        const Platform p4 = platform();
        {
            ScopedEdit e(g.policy, p4);
            g.writeMode = WriteMode::AlwaysWrong;
            check(e.apply(kTarget, Operation::ClearPresent, false) == Status::Unsafe, "scoped unsafe");
        }
        check(g.failStops == 1, "scope exit while unsafe fail-stops");
    }
    (void)leaf;
}

void group_intervening()
{
    g_group = "intervening";
    struct Case { Operation op; uint64_t flip; bool expectRestored; const char* name; };
    const Case cases[] = {
        {Operation::ClearPresent, 1ull << 10, false, "software bit set on the hole"},
        {Operation::ClearPresent, kHoleMarker, false, "hole marker cleared"},
        {Operation::ClearPresent, kPresent, false, "hole made present again"},
        {Operation::ClearPresent, 1ull << 12, false, "frame changed"},
        {Operation::ClearWritable, kWritable, false, "made writable again"},
        {Operation::ClearWritable, kDirty, false, "dirty bit changed on the read-only leaf"},
        {Operation::ClearWritable, kUser, false, "user bit set"},
        {Operation::ClearWritable, kAccessed, true, "accessed set by the CPU walk"},
    };
    for (const Case& c : cases) {
        reset_model();
        const Platform p = platform();
        uint64_t* leaf = oracle_leaf(g.root, kTarget);
        const uint64_t original = *leaf;
        Transaction tx{};
        if (apply(tx, g.policy, p, kTarget, c.op, true && c.op == Operation::ClearWritable) != Status::Committed) {
            check(false, "commit");
            continue;
        }
        *leaf ^= c.flip;
        const uint64_t modified = *leaf;
        const Status s = restore(tx, g.policy, p);
        if (c.expectRestored) {
            check(s == Status::Restored && *leaf == original, c.name);
        } else {
            check(s == Status::InterveningModification, c.name);
            check(*leaf == modified && tx.state == TxState::Applied, "modified leaf kept, still applied");
            *leaf ^= c.flip;
            check(restore(tx, g.policy, p) == Status::Restored && *leaf == original, "restorable after the undo");
        }
    }
    // D set on a read-only leaf whose original was clean: only a write the
    // leaf no longer permits could do that, so it is not a CPU walk.
    reset_model();
    {
        const Platform p = platform();
        uint64_t* leaf = oracle_leaf(g.root, kTarget);
        *leaf &= ~kDirty;
        Transaction tx{};
        check(apply(tx, g.policy, p, kTarget, Operation::ClearWritable, true) == Status::Committed, "commit clean leaf");
        *leaf |= kDirty | kAccessed;
        check(restore(tx, g.policy, p) == Status::InterveningModification, "dirty set on a clean read-only leaf");
        *leaf &= ~kDirty;
        check(restore(tx, g.policy, p) == Status::Restored, "restorable once D is clear");
    }
    // An ancestor swapped for a copy: same contents, different table.
    reset_model();
    const Platform p = platform();
    Transaction tx{};
    check(apply(tx, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::Committed, "commit");
    EFI_PHYSICAL_ADDRESS copy = 0;
    fw_allocate(AllocateAnyPages, EfiLoaderData, 1, &copy);
    uint64_t* pd = oracle_table(g.root, kTarget, 2);
    uint64_t& pde = pd[(kTarget >> 21) & 0x1FFu];
    std::memcpy(reinterpret_cast<void*>(copy), oracle_table(g.root, kTarget, 3), 4096);
    const uint64_t savedPde = pde;
    pde = copy | (savedPde & ~kFrameMask);
    check(restore(tx, g.policy, p) == Status::InterveningModification, "leaf table replaced");
    pde = savedPde;
    check(restore(tx, g.policy, p) == Status::Restored, "restorable once the walk is the recorded one");
}

void group_repeat()
{
    g_group = "repeat";
    reset_model();
    const Platform p = platform();
    Transaction never{};
    check(restore(never, g.policy, p) == Status::NotApplied, "restore without apply");
    Transaction tx{};
    check(apply(tx, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::Committed, "commit");
    check(apply(tx, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::Busy, "busy transaction");
    Transaction other{};
    check(apply(other, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::AlreadyEdited, "second edit of a hole");
    check(apply(other, g.policy, p, kTarget, Operation::ClearWritable, false) == Status::AlreadyEdited, "read-only edit of a hole");
    check(restore(tx, g.policy, p) == Status::Restored, "restore");
    const size_t events = g.events.size();
    check(restore(tx, g.policy, p) == Status::AlreadyRestored, "idempotent restore");
    check(restore(tx, g.policy, p) == Status::AlreadyRestored, "and again");
    check(g.events.size() == events, "repeated restore writes nothing");
    check(apply(tx, g.policy, p, kTarget, Operation::ClearWritable, false) == Status::Committed, "a restored transaction may be reused");
    check(apply(other, g.policy, p, kTarget, Operation::ClearWritable, false) == Status::AlreadyEdited, "second read-only edit");
    check(restore(tx, g.policy, p) == Status::Restored, "restore");

    // Two regions edited by two transactions, restored out of order.
    Transaction a{}, b{};
    check(apply(a, g.policy, p, kImageBase + 10 * 4096, Operation::ClearPresent, false) == Status::Committed, "first page");
    check(apply(b, g.policy, p, kImageBase + 11 * 4096, Operation::ClearPresent, false) == Status::Committed, "second page");
    check(restore(a, g.policy, p) == Status::Restored && restore(b, g.policy, p) == Status::Restored, "both restored");
    const uint64_t* l10 = oracle_leaf(g.root, kImageBase + 10 * 4096);
    const uint64_t* l11 = oracle_leaf(g.root, kImageBase + 11 * 4096);
    check((*l10 & kPresent) && (*l11 & kPresent) && (*l11 & kFrameMask) == kFramePhysical + 11 * 4096, "both present again");
    check(balanced(), "balanced");
}

void group_active_root()
{
    g_group = "active-root";
    reset_model();
    const Platform p = platform();
    Transaction tx{};
    LeafView v{};
    g.cr3 = g.root ^ 0x1000;
    check(apply(tx, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::RootMismatch, "apply on a foreign root");
    check(query(g.policy, p, kTarget, v) == Status::RootMismatch, "query on a foreign root");
    g.cr3 = g.root | 0x18;   // PWT/PCD hint bits in CR3 with PCIDE=0
    check(apply(tx, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::Committed, "CR3 control bits ignored");
    g.cr3 = g.root ^ 0x1000;
    check(restore(tx, g.policy, p) == Status::RootMismatch && tx.state == TxState::Applied, "restore refused on a foreign root");
    g.cr3 = g.root;
    Policy moved = g.policy;
    moved.kernelRoot = g.root ^ 0x1000;
    check(restore(tx, moved, p) == Status::RootMismatch, "restore refused for another policy root");
    check(restore(tx, g.policy, p) == Status::Restored, "restored on the kernel root");

    struct Mode { uint64_t* reg; uint64_t bit; bool set; const char* name; };
    const Mode modes[] = {
        {&g.cr4, kCr4Pcide, true, "PCIDE"},
        {&g.cr4, kCr4La57, true, "five-level paging"},
        {&g.cr4, kCr4Pae, false, "PAE clear"},
        {&g.cr0, kCr0Paging, false, "paging off"},
        {&g.efer, kEferLma, false, "not long mode"},
    };
    for (const Mode& m : modes) {
        const uint64_t saved = *m.reg;
        *m.reg = m.set ? (saved | m.bit) : (saved & ~m.bit);
        Transaction t{};
        check(apply(t, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::PagingModeUnsupported, m.name);
        *m.reg = saved;
    }
    check(balanced() && all_inside_critical(), "balanced");
}

void group_multi_root()
{
    g_group = "multi-root";
    reset_model();
    const Platform p = platform();
    // A protected-task root copies all 512 kernel PML4 entries
    // (create_task_address_space), so it shares every lower table.
    EFI_PHYSICAL_ADDRESS taskRoot = 0;
    fw_allocate(AllocateAnyPages, EfiLoaderData, 1, &taskRoot);
    std::memcpy(reinterpret_cast<void*>(taskRoot), reinterpret_cast<void*>(g.root), 4096);
    Transaction tx{};
    check(apply(tx, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::Committed, "edit through the kernel root");
    check(oracle_leaf(taskRoot, kTarget) == oracle_leaf(g.root, kTarget), "task root reaches the same leaf");
    check((*oracle_leaf(taskRoot, kTarget) & kPresent) == 0, "the task root sees the hole");
    check(restore(tx, g.policy, p) == Status::Restored, "restore");
    check(*oracle_leaf(taskRoot, kTarget) == *oracle_leaf(g.root, kTarget), "and the restore");

    // The editor never runs on a task root.
    g.cr3 = taskRoot;
    Transaction t2{};
    check(apply(t2, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::RootMismatch, "task root active: refused");
    g.cr3 = g.root;

    // Limitation pinned: a root with its own copy of the PDPT does not see it.
    EFI_PHYSICAL_ADDRESS privatePdpt = 0;
    fw_allocate(AllocateAnyPages, EfiLoaderData, 1, &privatePdpt);
    uint64_t* tr = reinterpret_cast<uint64_t*>(taskRoot);
    const uint32_t slot = static_cast<uint32_t>((kTarget >> 39) & 0x1FFu);
    std::memcpy(reinterpret_cast<void*>(privatePdpt), reinterpret_cast<void*>(tr[slot] & kFrameMask), 4096);
    // Deep-copy the PD and PT too so the private root holds its own leaf.
    uint64_t* pdpt = reinterpret_cast<uint64_t*>(privatePdpt);
    const uint32_t pdptIndex = static_cast<uint32_t>((kTarget >> 30) & 0x1FFu);
    EFI_PHYSICAL_ADDRESS pd = 0, pt = 0;
    fw_allocate(AllocateAnyPages, EfiLoaderData, 1, &pd);
    fw_allocate(AllocateAnyPages, EfiLoaderData, 1, &pt);
    std::memcpy(reinterpret_cast<void*>(pd), reinterpret_cast<void*>(pdpt[pdptIndex] & kFrameMask), 4096);
    const uint32_t pdIndex = static_cast<uint32_t>((kTarget >> 21) & 0x1FFu);
    std::memcpy(reinterpret_cast<void*>(pt), reinterpret_cast<void*>(reinterpret_cast<uint64_t*>(pd)[pdIndex] & kFrameMask), 4096);
    reinterpret_cast<uint64_t*>(pd)[pdIndex] = pt | kPresent | kWritable;
    pdpt[pdptIndex] = pd | kPresent | kWritable;
    tr[slot] = privatePdpt | kPresent | kWritable;
    Transaction t3{};
    check(apply(t3, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::Committed, "kernel-root edit");
    check((*oracle_leaf(taskRoot, kTarget) & kPresent) != 0, "a deep-copied root keeps the old leaf (unsupported, documented)");
    check(restore(t3, g.policy, p) == Status::Restored, "restore");
}

void group_alias()
{
    g_group = "alias";
    reset_model();
    const Platform p = platform();
    AuthorizedRegion r = g.regions[0];
    Policy one = g.policy;
    one.regions = &r;
    one.regionCount = 1;
    r.physicalBase = kTargetFrame + 4096;
    Transaction tx{};
    check(apply(tx, one, p, kTarget, Operation::ClearPresent, false) == Status::FrameMismatch, "authorization names another frame");
    // Two virtual pages, one frame: the second alias is not the owner.
    uint64_t* other = oracle_leaf(g.root, kImageBase + 6 * 4096);
    const uint64_t saved = *other;
    *other = (saved & ~kFrameMask) | kTargetFrame;
    r = AuthorizedRegion{kImageBase + 6 * 4096, 1, kFramePhysical + 6 * 4096, MappingClass::DiagnosticTestPage, kAllowClearPresent};
    check(apply(tx, one, p, kImageBase + 6 * 4096, Operation::ClearPresent, false) == Status::FrameMismatch,
          "virtual page aliasing another frame");
    *other = saved;

    check(apply(tx, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::Committed, "virtual hole");
    LeafView id{};
    check(query(g.policy, p, kTargetFrame, id) == Status::Committed && (id.entry & kPresent) &&
          (id.entry & kWritable) && (id.entry & kFrameMask) == kTargetFrame,
          "identity alias still present and writable (bypass remains)");
    check(restore(tx, g.policy, p) == Status::Restored, "restore");
}

void group_budget()
{
    g_group = "budget";
    reset_model();
    const Platform p = platform();
    uint32_t before = 0;
    check(check_boot_page_tables(g.root, 0, 0, &map_arena, nullptr, before) == BootPageTableStatus::Ok, "CPU4 walk");
    check(before == g.tables->Count(), "walk counts every table");
    const UINTN allocations = g_fw.allocations;
    Transaction tx{};
    check(apply(tx, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::Committed, "hole");
    uint32_t during = 0;
    check(check_boot_page_tables(g.root, 0, 0, &map_arena, nullptr, during) == BootPageTableStatus::Ok && during == before,
          "a hole keeps the CPU4 walk and count");
    check(restore(tx, g.policy, p) == Status::Restored, "restore");
    uint32_t after = 0;
    check(check_boot_page_tables(g.root, 0, 0, &map_arena, nullptr, after) == BootPageTableStatus::Ok && after == before,
          "count unchanged");
    check(g_fw.allocations == allocations, "no allocation by the editor");
    check(before <= guideXOS::amd64_boot_paging::kMaxTablePages, "within the 1,024-page ceiling");
}

void group_cpu4_leaf_audit()
{
    g_group = "cpu4-leaf-audit";
    reset_model();
    const Platform p = platform();
    auto audit = [](uint64_t va, uint64_t pages, uint64_t phys, const uint64_t* holes, uint32_t n) {
        return check_kernel_leaf_range(g.root, va, pages, phys, holes, n, &map_arena, nullptr);
    };
    auto r = audit(kImageBase, kImagePages, kFramePhysical, nullptr, 0);
    check(r.status == LeafRangeStatus::Ok && r.pagesChecked == kImagePages, "virtual alias");
    r = audit(kFramePhysical, kImagePages, kFramePhysical, nullptr, 0);
    check(r.status == LeafRangeStatus::Ok && r.pagesChecked == kImagePages, "identity alias");
    r = audit(kImageBase, kImagePages + 1, kFramePhysical, nullptr, 0);
    check(r.status == LeafRangeStatus::UnexpectedHole && r.firstBadVirtual == kImageBase + kImagePages * 4096,
          "an unmapped page past the image is a hole");
    r = audit(kImageBase, kImagePages, kFramePhysical + 4096, nullptr, 0);
    check(r.status == LeafRangeStatus::FrameMismatch && r.firstBadVirtual == kImageBase, "wrong frame");

    Transaction tx{};
    check(apply(tx, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::Committed, "hole");
    const uint64_t holes[] = {kTarget};
    r = audit(kImageBase, kImagePages, kFramePhysical, nullptr, 0);
    check(r.status == LeafRangeStatus::UnexpectedHole && r.firstBadVirtual == kTarget, "unlisted hole rejected");
    r = audit(kImageBase, kImagePages, kFramePhysical, holes, 1);
    check(r.status == LeafRangeStatus::Ok && r.authorizedHoles == 1 && r.pagesChecked == kImagePages, "listed hole accepted");
    uint64_t* leaf = oracle_leaf(g.root, kTarget);
    const uint64_t hole = *leaf;
    *leaf = hole & ~kHoleMarker;
    r = audit(kImageBase, kImagePages, kFramePhysical, holes, 1);
    check(r.status == LeafRangeStatus::MalformedHole, "listed hole without the marker");
    *leaf = (hole & ~kFrameMask) | (kTargetFrame + 4096);
    r = audit(kImageBase, kImagePages, kFramePhysical, holes, 1);
    check(r.status == LeafRangeStatus::MalformedHole, "listed hole naming another frame");
    *leaf = hole;
    check(restore(tx, g.policy, p) == Status::Restored, "restore");
    r = audit(kImageBase, kImagePages, kFramePhysical, holes, 1);
    check(r.status == LeafRangeStatus::Ok && r.authorizedHoles == 0, "a permitted hole need not be applied");

    const uint64_t original = *leaf;
    *leaf = original | kUser;
    check(audit(kImageBase, kImagePages, kFramePhysical, nullptr, 0).status == LeafRangeStatus::PermissionMismatch, "user leaf");
    *leaf = original & ~kWritable;
    check(audit(kImageBase, kImagePages, kFramePhysical, nullptr, 0).status == LeafRangeStatus::PermissionMismatch, "read-only leaf");
    *leaf = original | kHoleMarker;
    check(audit(kImageBase, kImagePages, kFramePhysical, nullptr, 0).status == LeafRangeStatus::PermissionMismatch, "marker on a present leaf");
    *leaf = original;
    uint64_t* pd = oracle_table(g.root, kTarget, 2);
    uint64_t& pde = pd[(kTarget >> 21) & 0x1FFu];
    const uint64_t savedPde = pde;
    pde |= kLargeOrPat;
    check(audit(kImageBase, kImagePages, kFramePhysical, nullptr, 0).status == LeafRangeStatus::LargePage, "large page");
    pde = savedPde & ~kPresent;
    check(audit(kImageBase, kImagePages, kFramePhysical, nullptr, 0).status == LeafRangeStatus::MissingAncestor, "missing ancestor");
    pde = savedPde | kUser;
    check(audit(kImageBase, kImagePages, kFramePhysical, nullptr, 0).status == LeafRangeStatus::PermissionMismatch, "user ancestor");
    pde = savedPde;
    check(audit(kImageBase + 1, 1, kFramePhysical + 1, nullptr, 0).status == LeafRangeStatus::Invalid, "unaligned");
    check(audit(kImageBase, 0, kFramePhysical, nullptr, 0).status == LeafRangeStatus::Invalid, "zero pages");
    check(audit(kImageBase, 1, kFramePhysical, nullptr, 1).status == LeafRangeStatus::Invalid, "hole count without list");
    check(audit((1ull << 47) - 4096, 2, kFramePhysical, nullptr, 0).status == LeafRangeStatus::Invalid, "range overflow");
    check(audit(kImageBase, kImagePages, kFramePhysical, nullptr, 0).status == LeafRangeStatus::Ok, "tree intact at the end");
}

void group_platform_and_policy()
{
    g_group = "platform-policy";
    reset_model();
    Platform p = platform();
    Transaction tx{};
    p.invalidatePage = nullptr;
    check(apply(tx, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::InvalidArgument, "missing INVLPG callback");
    p = platform();
    p.failStop = nullptr;
    check(apply(tx, g.policy, p, kTarget, Operation::ClearPresent, false) == Status::InvalidArgument, "missing fail-stop callback");
    p = platform();
    Policy bad = g.policy;
    bad.kernelRoot = g.root + 8;
    check(apply(tx, bad, p, kTarget, Operation::ClearPresent, false) == Status::InvalidArgument, "unaligned root");
    bad = g.policy; bad.imageVirtualEnd = bad.imageVirtualBase;
    check(apply(tx, bad, p, kTarget, Operation::ClearPresent, false) == Status::InvalidArgument, "empty image span");
    bad = g.policy; bad.imageVirtualEnd = (1ull << 47) + 4096;
    check(apply(tx, bad, p, kTarget, Operation::ClearPresent, false) == Status::InvalidArgument, "image span above the lower half");
    bad = g.policy; bad.regions = nullptr;
    check(apply(tx, bad, p, kTarget, Operation::ClearPresent, false) == Status::InvalidArgument, "region count without list");
    bad = g.policy; bad.protectedRanges = nullptr;
    check(apply(tx, bad, p, kTarget, Operation::ClearPresent, false) == Status::InvalidArgument, "protected count without list");
    check(g.events.empty(), "nothing written");
}

void group_scoped()
{
    g_group = "scoped";
    reset_model();
    const Platform p = platform();
    const uint64_t original = *oracle_leaf(g.root, kTarget);
    auto early = [&]() -> bool {
        ScopedEdit e(g.policy, p);
        if (e.apply(kTarget, Operation::ClearPresent, false) != Status::Committed) return false;
        return (*oracle_leaf(g.root, kTarget) & kPresent) == 0;   // early return with the edit active
    };
    check(early(), "edit active inside the scope");
    check(*oracle_leaf(g.root, kTarget) == original && g.failStops == 0, "restored at scope exit");
    {
        ScopedEdit e(g.policy, p);
        check(e.apply(kTarget, Operation::ClearWritable, false) == Status::Committed, "apply");
        check(e.restore() == Status::Restored, "explicit restore");
        check(e.restore() == Status::AlreadyRestored, "idempotent");
    }
    check(*oracle_leaf(g.root, kTarget) == original && g.failStops == 0, "no double restore at scope exit");
    {
        ScopedEdit e(g.policy, p);
        check(e.apply(kTarget + 4096, Operation::ClearPresent, false) == Status::NotAuthorized, "rejected edit");
    }
    check(g.failStops == 0, "a rejected edit needs no restore");
}

} // namespace

int main()
{
    g_fw.base = (reinterpret_cast<uint64_t>(g_arena) + 4095u) & ~4095ull;
    g_fw.services.AllocatePages = fw_allocate;
    g_fw.services.FreePages = fw_free;
    if (g_fw.base >= (1ull << 47)) { std::puts("FAIL host arena above the lower half"); return 2; }

    group_lookup();
    group_alignment_canonical();
    group_ancestors_and_large_pages();
    group_ownership();
    group_leaf_policy();
    group_monotonic();
    group_commit_and_neighbours();
    group_tlb_ordering();
    group_rollback();
    group_fail_closed();
    group_intervening();
    group_repeat();
    group_active_root();
    group_multi_root();
    group_alias();
    group_budget();
    group_cpu4_leaf_audit();
    group_platform_and_policy();
    group_scoped();
    delete g.tables;
    std::printf("amd64 kernel page editor: checks=%d failures=%d\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
