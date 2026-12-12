// CPU7D2 hosted tests for AMD64 kernel stack guard pages.
//
// The production plan/install/verify/classify code
// (amd64_kernel_guard_pages.h) runs over the production CPU7D1 page editor,
// against page tables built by the production boot loader builder
// (guideXOSBootLoader/paging.cpp): a kernel virtual alias at 0x100000 plus a
// physical identity alias of the same frames. The kernel layout below copies
// the linked order (boot guard+stack, the CPU7C2 block, RSP0 and lifecycle).
// Nothing here is hardware evidence: INVLPG is an event in a log.

#include <cstdio>
#include <cstring>
#include <cstdint>
#include <vector>
#include "guideXOSBootLoader/paging.h"
#include "kernel/core/include/kernel/amd64_kernel_guard_pages.h"

EFI_SYSTEM_TABLE* gST = nullptr;

namespace {

using namespace kernel::memory::page_editor;
using namespace kernel::memory::guard_pages;
using guideXOS::paging::IdentityRange;
using guideXOS::paging::PageTables;
using kernel::memory::LeafRangeStatus;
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

constexpr uint64_t kArenaPages = 64;
alignas(4096) uint8_t g_arena[(kArenaPages + 1) * 4096];

struct Firmware {
    uint64_t base = 0;
    UINTN active = 0;
    EFI_BOOT_SERVICES services{};
} g_fw;

EFI_STATUS fw_allocate(EFI_ALLOCATE_TYPE, EFI_MEMORY_TYPE, UINTN pages, EFI_PHYSICAL_ADDRESS* address)
{
    if (pages != 1 || g_fw.active >= kArenaPages) return EFI_OUT_OF_RESOURCES;
    *address = g_fw.base + g_fw.active * 4096u;
    ++g_fw.active;
    return EFI_SUCCESS;
}
EFI_STATUS fw_free(EFI_PHYSICAL_ADDRESS, UINTN) { return EFI_SUCCESS; }

void* map_arena(void*, uint64_t physical)
{
    if (physical < g_fw.base || physical >= g_fw.base + g_fw.active * 4096u) return nullptr;
    return reinterpret_cast<void*>(static_cast<uintptr_t>(physical));
}

// ---------------------------------------------------------------- layout

constexpr uint64_t kImageBase = 0x100000;
constexpr uint64_t kFramePhysical = 0x594CE000;  // never dereferenced
constexpr uint64_t kImagePages = 128;
constexpr uint64_t kBssPage = 16;                // pages 0-15: code, rodata, data
constexpr uint64_t P = 4096;

// Pages of each stack above guard i (trailing guard: none of its own).
constexpr uint64_t kStackPages[kGuardCount] = {4, 4, 2, 4, 2, 2, 2, 0, 4, 4};

LayoutInput make_layout()
{
    LayoutInput in{};
    in.imageBase = kImageBase;
    in.imageEnd = kImageBase + kImagePages * P;
    in.bssStart = kImageBase + kBssPage * P;
    in.kernelPhysical = kFramePhysical;
    uint64_t cursor = in.bssStart + 2 * P;  // some ordinary BSS first
    for (uint32_t i = 0; i < kGuardCount; ++i) {
        in.guardBase[i] = cursor;
        cursor += kGuardBytes;
        if (i == kInterruptTrailingGuard) {
            in.stacks[i] = in.stacks[kMachineCheckGuard];
            cursor += P;  // block state words
            continue;
        }
        in.stacks[i] = StackSpan{cursor, cursor + kStackPages[i] * P};
        cursor += kStackPages[i] * P;
        if (i == kBootStackGuard || i == kUserEntryGuard) cursor += P;  // unrelated BSS between
    }
    return in;
}

// ---------------------------------------------------------------- model

enum class WriteMode { Normal, DropAfter, WrongAfter };

struct Event {
    char kind;
    uint64_t va;
    uint64_t* entry;
    uint64_t value;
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
    int writeLimit = 0;
    int writeCalls = 0;
    std::vector<Event> events;
    LayoutInput layout{};
    Plan plan{};
    ProtectedRange protectedRanges[12]{};
    Policy policy{};
    Transaction txs[kHoleCount]{};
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
    if (g.writeMode == WriteMode::DropAfter && call >= g.writeLimit) return;
    if (g.writeMode == WriteMode::WrongAfter && call >= g.writeLimit) { *entry = value ^ (1ull << 10); return; }
    *entry = value;
}
void p_invalidate(void*, uint64_t va) { g.events.push_back(Event{'I', va, nullptr, 0, g.depth}); }
uint64_t p_enter(void*) { ++g.depth; ++g.enters; return 0x200u; }
void p_leave(void*, uint64_t saved) { if (saved == 0x200u) { --g.depth; ++g.leaves; } }
void p_fail(void*, const char*) {}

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

std::vector<uint8_t> snapshot()
{
    return std::vector<uint8_t>(reinterpret_cast<uint8_t*>(g_fw.base),
                                reinterpret_cast<uint8_t*>(g_fw.base) + g_fw.active * 4096u);
}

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
    Model fresh;
    g = fresh;
    g.tables = new PageTables();
    const IdentityRange ranges[] = {{kFramePhysical, kImagePages * 4096}};
    if (g.tables->Build(&g_fw.services, ranges, 1, kImageBase, kFramePhysical, kImagePages * 4096) != EFI_SUCCESS) {
        std::printf("FAIL model build\n");
    }
    g.root = g.tables->Root();
    g.cr3 = g.root;
    g.layout = make_layout();
    // Model pages the kernel has used: A and D set on the stacks.
    for (uint32_t i = 0; i < kGuardCount; ++i) {
        for (uint64_t va = g.layout.stacks[i].base; va < g.layout.stacks[i].top; va += P) {
            *oracle_leaf(g.root, va) |= kAccessed | kDirty;
        }
    }
    if (build_plan(g.layout, g.plan) != PlanStatus::Ok) std::printf("FAIL model plan\n");
    g.protectedRanges[0] = ProtectedRange{kImageBase, g.layout.bssStart};
    for (uint32_t i = 0, slot = 1; i < kGuardCount; ++i) {
        if (i == kInterruptTrailingGuard) continue;
        g.protectedRanges[slot++] = ProtectedRange{g.layout.stacks[i].base, g.layout.stacks[i].top};
    }
    g.policy = Policy{g.root, kImageBase, kImageBase + kImagePages * P, 1ull << 47,
                      g.plan.regions, kGuardCount, g.protectedRanges, 10};
}

// Defeats constant folding so a mutated constant fails a check, not -Werror.
uint64_t runtime(uint64_t v) { volatile uint64_t x = v; return x; }

bool balanced() { return g.depth == 0 && g.enters == g.leaves; }

bool hole_ok(uint64_t va)
{
    const uint64_t* l = oracle_leaf(g.root, va);
    return l && (*l & kPresent) == 0 && (*l & kHoleMarker) != 0 &&
           (*l & kFrameMask) == kFramePhysical + (va - kImageBase);
}

LeafRangeStatus audit_virtual(const uint64_t* holes, uint32_t count, uint64_t* authorized = nullptr,
                              uint64_t* firstBad = nullptr)
{
    const auto r = check_kernel_leaf_range(g.root, kImageBase, kImagePages, kFramePhysical, holes, count,
                                           &map_arena, nullptr);
    if (authorized) *authorized = r.authorizedHoles;
    if (firstBad) *firstBad = r.firstBadVirtual;
    return r.status;
}

// ---------------------------------------------------------------- groups

void group_plan()
{
    g_group = "plan";
    reset_model();
    const Plan& plan = g.plan;
    check(plan.valid, "the linked layout plans");
    check(runtime(kGuardBytes) == 16384 && runtime(kHoleCount) == 40, "10 guards of 4 pages");
    check(runtime(kMaxStackStepBytes) < runtime(kGuardBytes) && runtime(kMaxStackStepBytes) >= 10200 + 1024,
          "step limit below a guard and above the largest measured frame");
    bool regionsOk = true, holesOk = true, classesOk = true;
    for (uint32_t i = 0; i < kGuardCount; ++i) {
        const AuthorizedRegion& r = plan.regions[i];
        regionsOk = regionsOk && r.virtualBase == g.layout.guardBase[i] && r.pageCount == kGuardPages &&
                    r.physicalBase == kFramePhysical + (r.virtualBase - kImageBase) &&
                    r.allowed == kAllowClearPresent;
        classesOk = classesOk && r.mappingClass ==
            ((i >= kExceptionGuard && i <= kInterruptTrailingGuard) ? MappingClass::InterruptStackSeparator
                                                                    : MappingClass::KernelStackGuard);
        for (uint32_t pg = 0; pg < kGuardPages; ++pg) {
            holesOk = holesOk && plan.holes[i * kGuardPages + pg] == g.layout.guardBase[i] + pg * P;
        }
    }
    check(regionsOk, "one ClearPresent-only region per guard, naming the guard's frames");
    check(classesOk, "separators are InterruptStackSeparator, the rest KernelStackGuard");
    check(holesOk, "every guard page is listed, in guard-major order");
    bool adjacent = true;
    for (uint32_t i = 0; i < kGuardCount; ++i) {
        adjacent = adjacent && (i == kInterruptTrailingGuard
            ? g.layout.guardBase[i] == g.layout.stacks[i].top
            : g.layout.guardBase[i] + kGuardBytes == g.layout.stacks[i].base);
    }
    check(adjacent, "each guard ends at its stack's lowest byte (trailing: starts at the #MC top)");
    check(std::strcmp(guard_name(kBootStackGuard), "boot-stack") == 0 &&
          std::strcmp(guard_name(kDoubleFaultGuard), "double-fault-stack") == 0 &&
          std::strcmp(guard_name(kGuardCount), "none") == 0, "names");
}

void group_plan_rejections()
{
    g_group = "plan-rejections";
    reset_model();
    Plan plan{};
    LayoutInput in = g.layout;
    in.guardBase[kIrqGuard] += 8;
    check(build_plan(in, plan) == PlanStatus::Misaligned && !plan.valid, "unaligned guard");
    in = g.layout; in.stacks[kNmiGuard].base += 8;
    check(build_plan(in, plan) == PlanStatus::Misaligned, "unaligned stack");
    in = g.layout; in.guardBase[kBootStackGuard] -= P; in.stacks[kBootStackGuard].base -= P;
    in.guardBase[kBootStackGuard] = in.bssStart - P;
    check(build_plan(in, plan) == PlanStatus::OutsideBss, "guard in initialized data");
    in = g.layout; in.guardBase[kLifecycleGuard] = in.imageEnd - P;
    check(build_plan(in, plan) == PlanStatus::OutsideBss, "guard past the image end");
    in = g.layout; in.guardBase[kDoubleFaultGuard] += P;
    check(build_plan(in, plan) == PlanStatus::NotAdjacent, "guard one page short of its stack");
    in = g.layout; in.guardBase[kDoubleFaultGuard] -= P;
    check(build_plan(in, plan) == PlanStatus::NotAdjacent, "gap between guard and stack");
    in = g.layout; in.guardBase[kInterruptTrailingGuard] += P;
    check(build_plan(in, plan) == PlanStatus::NotAdjacent, "trailing guard detached from the #MC top");
    in = g.layout; in.stacks[kIrqGuard] = in.stacks[kExceptionGuard];
    in.guardBase[kIrqGuard] = in.guardBase[kExceptionGuard];
    check(build_plan(in, plan) == PlanStatus::Overlap, "two guards on one range");
    in = g.layout; in.stacks[kExceptionGuard].top = in.guardBase[kNestedFatalGuard] + P;
    check(build_plan(in, plan) == PlanStatus::OverlapsStack, "a stack running into the next guard");
    in = g.layout; in.imageBase += 8;
    check(build_plan(in, plan) == PlanStatus::InvalidImage, "unaligned image");
    in = g.layout; in.bssStart = in.imageEnd;
    check(build_plan(in, plan) == PlanStatus::InvalidImage, "no BSS");
    in = g.layout; in.kernelPhysical = 0;
    check(build_plan(in, plan) == PlanStatus::InvalidImage, "no frame");
    check(!plan.valid && plan.regions[0].pageCount == 0, "a rejected plan authorizes nothing");
}

void group_classify()
{
    g_group = "classify";
    reset_model();
    bool ok = true;
    for (uint32_t i = 0; i < kGuardCount; ++i) {
        ok = ok && classify(g.plan, g.layout.guardBase[i]) == i &&
             classify(g.plan, g.layout.guardBase[i] + kGuardBytes - 1) == i &&
             classify(g.plan, g.layout.guardBase[i] + kGuardBytes) != i;
    }
    check(ok, "first and last byte of every guard, and not one past it");
    bool stacks = true;
    for (uint32_t i = 0; i < kGuardCount; ++i) {
        stacks = stacks && classify(g.plan, g.layout.stacks[i].base) == kGuardCount &&
                 classify(g.plan, g.layout.stacks[i].top - 1) == kGuardCount;
    }
    check(stacks, "stack bytes are not guards");
    check(classify(g.plan, g.layout.guardBase[kBootStackGuard] - 1) == kGuardCount, "below the first guard");
    check(classify(g.plan, kFramePhysical + (g.layout.guardBase[kIrqGuard] - kImageBase)) == kGuardCount,
          "the identity alias of a guard is not classified (it is not a hole)");
    Plan invalid = g.plan;
    invalid.valid = false;
    check(classify(invalid, g.layout.guardBase[0]) == kGuardCount &&
          classify(invalid, g.layout.guardBase[kIrqGuard] + 8) == kGuardCount, "an invalid plan classifies nothing");
}

void group_install()
{
    g_group = "install";
    reset_model();
    const Platform p = platform();
    const auto before = snapshot();
    const UINTN tablesBefore = g_fw.active;
    const InstallResult r = install(g.txs, g.plan, g.policy, p);
    check(r.status == Status::Committed && r.applied == kHoleCount && r.failedHole == kHoleCount &&
          r.restored == 0, "all 40 holes committed");
    bool holes = true;
    for (uint32_t h = 0; h < kHoleCount; ++h) holes = holes && hole_ok(g.plan.holes[h]);
    check(holes, "every guard page is a marked hole that keeps its frame");
    check(diff_qwords(before, snapshot()) == kHoleCount, "exactly 40 leaves changed, nothing else");
    check(g_fw.active == tablesBefore, "no page-table page allocated");
    bool stacksPresent = true;
    for (uint32_t i = 0; i < kGuardCount; ++i) {
        for (uint64_t va = g.layout.stacks[i].base; va < g.layout.stacks[i].top; va += P) {
            stacksPresent = stacksPresent && (*oracle_leaf(g.root, va) & (kPresent | kWritable)) == (kPresent | kWritable);
        }
    }
    check(stacksPresent, "every stack page stays present and writable");
    // Write then INVLPG of the same page, 40 times, all inside critical sections.
    bool ordered = g.events.size() == 2u * kHoleCount;
    for (uint32_t h = 0; ordered && h < kHoleCount; ++h) {
        const Event& w = g.events[2 * h];
        const Event& i = g.events[2 * h + 1];
        ordered = w.kind == 'W' && i.kind == 'I' && i.va == g.plan.holes[h] && w.depth > 0 && i.depth > 0 &&
                  w.entry == oracle_leaf(g.root, g.plan.holes[h]);
    }
    check(ordered, "write then INVLPG per hole, inside the critical section");
    check(balanced(), "critical sections balanced");

    uint64_t authorized = 0, firstBad = 0;
    check(audit_virtual(g.plan.holes, kHoleCount, &authorized) == LeafRangeStatus::Ok && authorized == kHoleCount,
          "CPU4 audit of the virtual alias accepts exactly the 40 listed holes");
    check(audit_virtual(nullptr, 0, nullptr, &firstBad) == LeafRangeStatus::UnexpectedHole &&
          firstBad == g.plan.holes[0], "an audit without the list still rejects the first hole");
    check(audit_virtual(g.plan.holes, kHoleCount - 1) == LeafRangeStatus::UnexpectedHole,
          "an audit missing one listed hole rejects it");
    const auto ident = check_kernel_leaf_range(g.root, kFramePhysical, kImagePages, kFramePhysical, nullptr, 0,
                                               &map_arena, nullptr);
    check(ident.status == LeafRangeStatus::Ok && ident.authorizedHoles == 0,
          "identity alias unchanged: present and writable (virtual-only coverage)");
    check(verify_installed(g.txs, g.plan, g.policy, p) == kHoleCount, "verify_installed: all intact");

    // Second install over live transactions: refused, nothing written.
    const size_t events = g.events.size();
    const InstallResult again = install(g.txs, g.plan, g.policy, p);
    check(again.status == Status::InvalidArgument && g.events.size() == events, "second install refused, no write");
    Transaction fresh[kHoleCount]{};
    const InstallResult over = install(fresh, g.plan, g.policy, p);
    check(over.status == Status::AlreadyEdited && over.applied == 0 && over.failedHole == 0,
          "fresh transactions over live holes: AlreadyEdited, nothing applied");
    check(verify_installed(g.txs, g.plan, g.policy, p) == kHoleCount, "the live holes survive");
}

void group_task_root()
{
    g_group = "task-root";
    reset_model();
    const Platform p = platform();
    EFI_PHYSICAL_ADDRESS taskRoot = 0;
    fw_allocate(AllocateAnyPages, EfiLoaderData, 1, &taskRoot);
    std::memcpy(reinterpret_cast<void*>(taskRoot), reinterpret_cast<void*>(g.root), 4096);
    check(install(g.txs, g.plan, g.policy, p).status == Status::Committed, "install on the kernel root");
    bool shared = true;
    for (uint32_t h = 0; h < kHoleCount; ++h) {
        const uint64_t* l = oracle_leaf(taskRoot, g.plan.holes[h]);
        shared = shared && l == oracle_leaf(g.root, g.plan.holes[h]) && (*l & kPresent) == 0;
    }
    check(shared, "a protected-task root (copied PML4) sees every hole through the shared PTs");
    g.cr3 = taskRoot;
    Transaction fresh[kHoleCount]{};
    check(install(fresh, g.plan, g.policy, p).status == Status::RootMismatch, "install with a task root active is refused");
}

void group_all_or_nothing()
{
    g_group = "all-or-nothing";
    // A guard page whose leaf maps another frame: rejected mid-install.
    reset_model();
    Platform p = platform();
    const uint32_t bad = kHoleCount / 2u - 3u;  // 17
    *oracle_leaf(g.root, g.plan.holes[bad]) ^= 0x1000;
    auto before = snapshot();
    InstallResult r = install(g.txs, g.plan, g.policy, p);
    check(r.status == Status::FrameMismatch && r.failedHole == bad && r.applied == 0 && r.restored == bad,
          "frame mismatch at hole 17 rolls back the 17 already applied");
    check(diff_qwords(before, snapshot()) == 0, "tree byte-identical after the rollback");
    bool idle = true;
    for (uint32_t h = 0; h < kHoleCount; ++h) {
        idle = idle && (g.txs[h].state == TxState::Idle || g.txs[h].state == TxState::Restored);
    }
    check(idle, "no transaction left applied");
    check(balanced(), "critical sections balanced");

    // A protected range that overlaps one guard region.
    reset_model();
    p = platform();
    g.protectedRanges[10] = ProtectedRange{g.layout.guardBase[kNmiGuard] + P, g.layout.guardBase[kNmiGuard] + 2 * P};
    g.policy.protectedCount = 11;
    before = snapshot();
    r = install(g.txs, g.plan, g.policy, p);
    check(r.status == Status::Protected && r.failedHole == kNmiGuard * kGuardPages && r.applied == 0,
          "a guard overlapping protected memory is refused, the earlier guards rolled back");
    check(diff_qwords(before, snapshot()) == 0, "tree unchanged");

    // RSP on the top page of a guard (a live overflow): refused.
    reset_model();
    p = platform();
    g.rsp = g.layout.stacks[kUserEntryGuard].base;  // stack fully used: RSP at its lowest byte
    before = snapshot();
    r = install(g.txs, g.plan, g.policy, p);
    check(r.status == Status::Protected && r.failedHole == kUserEntryGuard * kGuardPages + kGuardPages - 1,
          "the page below the current RSP page is refused");
    check(diff_qwords(before, snapshot()) == 0, "tree unchanged");

    // A 2 MiB mapping over the guards is never split.
    reset_model();
    p = platform();
    uint64_t* pd = nullptr;
    {
        uint64_t table = g.root;
        for (unsigned shift : {39u, 30u}) {
            table = static_cast<uint64_t*>(map_arena(nullptr, table))[(g.plan.holes[0] >> shift) & 0x1FFu] & kFrameMask;
        }
        pd = static_cast<uint64_t*>(map_arena(nullptr, table));
    }
    uint64_t& pde = pd[(g.plan.holes[0] >> 21) & 0x1FFu];
    const uint64_t savedPde = pde;
    pde |= kLargeOrPat;
    before = snapshot();
    r = install(g.txs, g.plan, g.policy, p);
    check(r.status == Status::LargePage && r.failedHole == 0 && r.applied == 0, "large page: refused, not split");
    check(diff_qwords(before, snapshot()) == 0, "tree unchanged");
    pde = savedPde;
}

void group_unsafe()
{
    g_group = "unsafe";
    reset_model();
    const Platform p = platform();
    // Hole 5 is rejected, and the platform stops honouring writes after the
    // five applied holes: the rollback cannot be verified.
    *oracle_leaf(g.root, g.plan.holes[5]) ^= 0x1000;
    g.writeMode = WriteMode::DropAfter;
    g.writeLimit = 5;
    const InstallResult r = install(g.txs, g.plan, g.policy, p);
    check(r.status == Status::Unsafe, "unverifiable rollback is Unsafe");
    check(g.txs[4].state == TxState::Unsafe, "the failing transaction is latched Unsafe");

    // Apply itself unverifiable (write never lands): rollback cannot be proven either.
    reset_model();
    g.writeMode = WriteMode::DropAfter;
    g.writeLimit = 0;
    const InstallResult r2 = install(g.txs, g.plan, g.policy, platform());
    check(r2.status == Status::RolledBack && r2.failedHole == 0 && r2.applied == 0,
          "a write that never lands but leaves the original: RolledBack, nothing applied");

    // Writes land corrupted from hole 9 on: that apply cannot roll back
    // (Unsafe), and install must stop writing at once, not walk back.
    reset_model();
    g.writeMode = WriteMode::WrongAfter;
    g.writeLimit = 9;
    const InstallResult r3 = install(g.txs, g.plan, g.policy, platform());
    check(r3.status == Status::Unsafe && r3.failedHole == 9, "Unsafe apply at hole 9");
    check(g.writeCalls == 9 + 2, "no write after the Unsafe apply (no rollback attempted)");
    check(r3.applied == 9 && g.txs[8].state == TxState::Applied, "earlier holes reported as still applied");
}

void group_policy_binding()
{
    g_group = "policy-binding";
    reset_model();
    const Platform p = platform();
    Policy other = g.policy;
    AuthorizedRegion copy[kGuardCount];
    std::memcpy(copy, g.plan.regions, sizeof(copy));
    other.regions = copy;
    check(install(g.txs, g.plan, other, p).status == Status::InvalidArgument, "policy regions must be the plan's");
    other = g.policy;
    other.regionCount = kGuardCount - 1;
    check(install(g.txs, g.plan, other, p).status == Status::InvalidArgument, "every guard region must be present");
    Plan invalid = g.plan;
    invalid.valid = false;
    check(install(g.txs, invalid, g.policy, p).status == Status::InvalidArgument, "an invalid plan installs nothing");
    check(g.events.empty(), "nothing written");
}

void group_verify()
{
    g_group = "verify";
    reset_model();
    const Platform p = platform();
    check(install(g.txs, g.plan, g.policy, p).status == Status::Committed, "install");
    const uint32_t hit = kHoleCount / 2u + 3u;  // 23
    uint64_t* leaf = oracle_leaf(g.root, g.plan.holes[hit]);
    const uint64_t saved = *leaf;
    *leaf = (saved | kPresent) & ~kHoleMarker;
    check(verify_installed(g.txs, g.plan, g.policy, p) == hit, "a re-presented guard page is found");
    *leaf = saved & ~kHoleMarker;
    check(verify_installed(g.txs, g.plan, g.policy, p) == hit, "a lost hole marker is found");
    uint64_t authorized = 0;
    check(audit_virtual(g.plan.holes, kHoleCount, &authorized) == LeafRangeStatus::MalformedHole,
          "and the CPU4 audit calls it malformed");
    *leaf = saved;
    check(verify_installed(g.txs, g.plan, g.policy, p) == kHoleCount, "restored leaf verifies");
    Transaction copy[kHoleCount];
    std::memcpy(copy, g.txs, sizeof(copy));
    copy[7].state = TxState::Restored;
    check(verify_installed(copy, g.plan, g.policy, p) == 7, "a transaction no longer applied is found");
    std::memcpy(copy, g.txs, sizeof(copy));
    copy[3].tables[2] ^= 0x1000;
    check(verify_installed(copy, g.plan, g.policy, p) == 3, "a walk through other tables is found");
    g.cr3 = g.root ^ 0x1000;
    check(verify_installed(g.txs, g.plan, g.policy, p) == 0, "wrong active root fails verification");
}

void group_neighbours()
{
    g_group = "neighbours";
    reset_model();
    const Platform p = platform();
    const uint64_t below = g.layout.guardBase[kBootStackGuard] - P;
    const uint64_t belowLeaf = *oracle_leaf(g.root, below);
    const uint64_t firstStack = *oracle_leaf(g.root, g.layout.stacks[kBootStackGuard].base);
    const uint64_t stateWords = g.layout.guardBase[kInterruptTrailingGuard] + kGuardBytes;
    const uint64_t stateLeaf = *oracle_leaf(g.root, stateWords);
    check(install(g.txs, g.plan, g.policy, p).status == Status::Committed, "install");
    check(*oracle_leaf(g.root, below) == belowLeaf, "the page below a guard is untouched");
    check(*oracle_leaf(g.root, g.layout.stacks[kBootStackGuard].base) == firstStack, "the stack's lowest page is untouched");
    check(*oracle_leaf(g.root, stateWords) == stateLeaf && (stateLeaf & kPresent) != 0,
          "the state-word page above the trailing guard is untouched");
}

} // namespace

int main()
{
    g_fw.base = (reinterpret_cast<uint64_t>(g_arena) + 4095u) & ~4095ull;
    g_fw.services.AllocatePages = fw_allocate;
    g_fw.services.FreePages = fw_free;
    if (g_fw.base >= (1ull << 47)) { std::puts("FAIL host arena above the lower half"); return 2; }

    group_plan();
    group_plan_rejections();
    group_classify();
    group_install();
    group_task_root();
    group_all_or_nothing();
    group_unsafe();
    group_policy_binding();
    group_verify();
    group_neighbours();
    delete g.tables;
    std::printf("amd64 kernel guard pages: checks=%d failures=%d\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
