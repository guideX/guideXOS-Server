// CPU7D3 hosted tests for the guarded Native ELF runtime stack slot.
//
// The production slot code (amd64_native_elf_stack.h) runs over the
// production CPU7D1 page editor, against page tables built by the production
// boot loader builder (guideXOSBootLoader/paging.cpp): a kernel virtual alias
// at 0x100000 plus a physical identity alias of the same frames. The layout
// copies the linked shape: reserved BSS, a fixed guard just below the slot,
// the 16 KiB runtime guard, the 128 KiB usable stack, ordinary BSS above it
// and a heap range further up. Nothing here is hardware evidence: INVLPG is an
// event in a log.

#include <cstdio>
#include <cstring>
#include <cstdint>
#include <vector>
#include "guideXOSBootLoader/paging.h"
#include "kernel/core/include/kernel/amd64_native_elf_stack.h"

EFI_SYSTEM_TABLE* gST = nullptr;

namespace {

using namespace kernel::memory::page_editor;
namespace rs = kernel::memory::runtime_stack;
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

constexpr uint64_t P = 4096;
constexpr uint64_t kImageBase = 0x100000;
constexpr uint64_t kFramePhysical = 0x594CE000;  // never dereferenced
constexpr uint64_t kImagePages = 128;
constexpr uint64_t kBssPage = 16;                // pages 0-15: code, rodata, data
constexpr uint64_t kFixedGuardPage = 18;         // a CPU7D2-style guard, 4 pages
constexpr uint64_t kSlotGuardPage = 22;          // runtime guard 22-25, stack 26-57
constexpr uint64_t kHeapPage = 64;               // heap 64-119
constexpr uint64_t kHeapPages = 56;

rs::Layout make_layout(const ProtectedRange* foreign, uint32_t count)
{
    rs::Layout in{};
    in.imageBase = kImageBase;
    in.imageEnd = kImageBase + kImagePages * P;
    in.bssStart = kImageBase + kBssPage * P;
    in.kernelPhysical = kFramePhysical;
    in.guardBase = kImageBase + kSlotGuardPage * P;
    in.stackBase = in.guardBase + rs::kGuardBytes;
    in.stackTop = in.stackBase + rs::kUsableBytes;
    in.foreign = foreign;
    in.foreignCount = count;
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
    uint64_t rsp = 0x7000000;  // the kernel stack: outside the image
    int depth = 0;
    int enters = 0;
    int leaves = 0;
    WriteMode writeMode = WriteMode::Normal;
    int writeLimit = 0;
    int writeCalls = 0;
    int sideEffectAt = -1;           // on this write call, also perform the side effect
    uint64_t* sideEffectEntry = nullptr;
    uint64_t sideEffectValue = 0;
    std::vector<Event> events;
    ProtectedRange foreign[3]{};
    ProtectedRange protectedRanges[3]{};
    rs::Layout layout{};
    rs::Slot slot{};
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
    if (call == g.sideEffectAt && g.sideEffectEntry) *g.sideEffectEntry = g.sideEffectValue;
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

// Qword offsets that differ.
std::vector<size_t> diff_qwords(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b)
{
    std::vector<size_t> out;
    for (size_t i = 0; i + 8 <= a.size() && i + 8 <= b.size(); i += 8) {
        if (std::memcmp(&a[i], &b[i], 8) != 0) out.push_back(i);
    }
    if (a.size() != b.size()) out.push_back(~static_cast<size_t>(0));
    return out;
}

void bind_policy()
{
    g.policy = Policy{g.root, kImageBase, kImageBase + kImagePages * P, 1ull << 47,
                      &g.slot.plan.region, 1u, g.protectedRanges, 3u};
}

void reset_model(bool planSlot = true)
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
    g.foreign[0] = ProtectedRange{kImageBase + kHeapPage * P, kImageBase + (kHeapPage + kHeapPages) * P};  // heap
    g.foreign[1] = ProtectedRange{kImageBase + kFixedGuardPage * P, kImageBase + (kFixedGuardPage + 4) * P};
    g.foreign[2] = ProtectedRange{kImageBase + (kFixedGuardPage - 2) * P, kImageBase + kFixedGuardPage * P};
    g.layout = make_layout(g.foreign, 3);
    g.protectedRanges[0] = ProtectedRange{kImageBase, g.layout.bssStart};
    g.protectedRanges[1] = ProtectedRange{g.layout.stackBase, g.layout.stackTop};
    g.protectedRanges[2] = g.foreign[0];
    if (planSlot) {
        rs::PlanStatus ps = rs::PlanStatus::Ok;
        if (rs::plan_slot(g.slot, g.layout, ps) != rs::Result::Ok) std::printf("FAIL model plan\n");
    }
    bind_policy();
}

// Defeats constant folding so a mutated constant fails a check, not -Werror.
uint64_t runtime(uint64_t v) { volatile uint64_t x = v; return x; }

bool balanced() { return g.depth == 0 && g.enters == g.leaves; }

uint64_t frame_of(uint64_t va) { return kFramePhysical + (va - kImageBase); }

bool hole_ok(uint64_t va)
{
    const uint64_t* l = oracle_leaf(g.root, va);
    return l && (*l & kPresent) == 0 && (*l & kHoleMarker) != 0 && (*l & kFrameMask) == frame_of(va);
}

bool mapped_ok(uint64_t va)
{
    const uint64_t* l = oracle_leaf(g.root, va);
    return l && (*l & kPresent) != 0 && (*l & kWritable) != 0 && (*l & kHoleMarker) == 0 &&
           (*l & kFrameMask) == frame_of(va);
}

bool all_holes(bool expectHole)
{
    for (uint64_t pg = 0; pg < rs::kGuardPages; ++pg) {
        const uint64_t va = g.layout.guardBase + pg * P;
        if (expectHole ? !hole_ok(va) : !mapped_ok(va)) return false;
    }
    return true;
}

bool usable_mapped()
{
    for (uint64_t va = g.layout.stackBase; va < g.layout.stackTop; va += P) {
        if (!mapped_ok(va)) return false;
    }
    return true;
}

int count_events(char kind)
{
    int n = 0;
    for (const Event& e : g.events) n += e.kind == kind ? 1 : 0;
    return n;
}

rs::Result acquire(rs::Lease& lease, uint64_t owner = 7)
{
    const Platform p = platform();
    return rs::acquire(g.slot, g.policy, p, owner, lease);
}

rs::Result release(rs::Lease& lease, uint64_t recovery = 0x6FFF000)
{
    const Platform p = platform();
    return rs::release(g.slot, lease, g.policy, p, recovery);
}

// ---------------------------------------------------------------- groups

void group_plan()
{
    g_group = "plan";
    reset_model();
    const rs::Plan& plan = g.slot.plan;
    check(plan.valid && g.slot.state == rs::SlotState::Reserved, "the linked layout plans; slot Reserved");
    check(runtime(rs::kUsableBytes) == 131072 && runtime(rs::kUsablePages) == 32, "128 KiB usable, 32 pages");
    check(runtime(rs::kGuardBytes) == 16384 && runtime(rs::kGuardPages) == 4, "16 KiB guard, 4 pages");
    check(plan.stackTop - plan.stackBase == runtime(131072), "exact usable capacity");
    check(plan.guardBase + runtime(rs::kGuardBytes) == plan.stackBase, "guard directly below the usable stack");
    check((plan.guardBase & 0xFFFu) == 0 && (plan.stackBase & 0xFFFu) == 0 && (plan.stackTop & 0xFFFu) == 0,
          "page aligned");
    const AuthorizedRegion& r = plan.region;
    check(r.virtualBase == plan.guardBase && r.pageCount == runtime(4) &&
          r.physicalBase == frame_of(plan.guardBase) && r.allowed == kAllowClearPresent &&
          r.mappingClass == MappingClass::RuntimeStackGuard,
          "one ClearPresent-only RuntimeStackGuard region naming the guard's own frames");
    check(plan.guardPhysical == frame_of(plan.guardBase) && plan.stackPhysical == frame_of(plan.stackBase),
          "frame provenance: kernel image frames, relocated by the image offset");
    bool holesOk = true;
    for (uint32_t pg = 0; pg < rs::kGuardPages; ++pg) holesOk = holesOk && plan.holes[pg] == plan.guardBase + pg * P;
    check(holesOk, "every guard page listed in order");
    // Microsoft x64: RSP is 16-aligned before CALL, so the callee sees 8 mod 16,
    // and the 32-byte home space lies inside the usable stack.
    const uint64_t callRsp = rs::entry_call_rsp(plan.stackTop);
    check((callRsp & 15u) == 0 && ((callRsp - 8u) & 15u) == 8u, "16-byte alignment at the entry CALL");
    check(callRsp + runtime(32) == plan.stackTop && callRsp >= plan.stackBase, "32-byte shadow space inside the stack");
    check(rs::entry_call_rsp(plan.stackTop + 7) == callRsp, "an unaligned top is rounded down");
    check(rs::in_slot(plan, plan.guardBase) && rs::in_slot(plan, plan.stackTop - 1) &&
          !rs::in_slot(plan, plan.stackTop) && !rs::in_slot(plan, plan.guardBase - 1), "slot bounds");
}

void group_plan_rejections()
{
    g_group = "plan-rejections";
    reset_model(false);
    rs::Plan plan{};
    rs::Layout in = g.layout;
    in.guardBase += 8;
    check(rs::build_plan(in, plan) == rs::PlanStatus::Misaligned && !plan.valid, "unaligned guard");
    in = g.layout; in.stackTop += 8;
    check(rs::build_plan(in, plan) == rs::PlanStatus::Misaligned, "unaligned top");
    in = g.layout; in.guardBase += P;
    check(rs::build_plan(in, plan) == rs::PlanStatus::NotAdjacent, "guard one page short (3-page guard)");
    in = g.layout; in.guardBase -= P;
    check(rs::build_plan(in, plan) == rs::PlanStatus::NotAdjacent, "gap between guard and stack");
    in = g.layout; in.stackTop -= P;
    check(rs::build_plan(in, plan) == rs::PlanStatus::WrongCapacity, "usable stack one page short");
    in = g.layout; in.stackTop += P;
    check(rs::build_plan(in, plan) == rs::PlanStatus::WrongCapacity, "usable stack one page long");
    in = g.layout; in.guardBase = in.bssStart - 2 * P; in.stackBase = in.guardBase + rs::kGuardBytes;
    in.stackTop = in.stackBase + rs::kUsableBytes;
    check(rs::build_plan(in, plan) == rs::PlanStatus::OutsideBss, "guard in initialized data");
    in = g.layout; in.guardBase = in.imageEnd - rs::kGuardBytes - rs::kUsableBytes + P;
    in.stackBase = in.guardBase + rs::kGuardBytes; in.stackTop = in.stackBase + rs::kUsableBytes;
    check(rs::build_plan(in, plan) == rs::PlanStatus::OutsideBss, "slot past the image end");
    in = g.layout; in.guardBase = ~0ull - 0xFFFu - rs::kGuardBytes; in.stackBase = in.guardBase + rs::kGuardBytes;
    in.stackTop = 0;
    check(rs::build_plan(in, plan) == rs::PlanStatus::AddressOverflow, "address arithmetic wraps");
    in = g.layout; in.stackTop = in.stackBase - P;
    check(rs::build_plan(in, plan) == rs::PlanStatus::AddressOverflow, "top below base");
    ProtectedRange heapOnGuard[1] = {{g.layout.guardBase + P, g.layout.guardBase + 2 * P}};
    in = g.layout; in.foreign = heapOnGuard; in.foreignCount = 1;
    check(rs::build_plan(in, plan) == rs::PlanStatus::SharedAllocation, "heap sharing a guard frame");
    ProtectedRange heapOnStack[1] = {{g.layout.stackTop - 8, g.layout.stackTop + 64}};
    in = g.layout; in.foreign = heapOnStack; in.foreignCount = 1;
    check(rs::build_plan(in, plan) == rs::PlanStatus::SharedAllocation, "heap metadata on the last stack page");
    ProtectedRange rsp0Stack[1] = {{g.layout.guardBase - P, g.layout.guardBase + 1}};
    in = g.layout; in.foreign = rsp0Stack; in.foreignCount = 1;
    check(rs::build_plan(in, plan) == rs::PlanStatus::SharedAllocation, "a fixed (RSP0) stack reaching into the slot");
    ProtectedRange touching[2] = {{g.layout.guardBase - P, g.layout.guardBase}, {g.layout.stackTop, g.layout.stackTop + P}};
    in = g.layout; in.foreign = touching; in.foreignCount = 2;
    check(rs::build_plan(in, plan) == rs::PlanStatus::Ok, "neighbours that only touch the slot are allowed");
    ProtectedRange inverted[1] = {{g.layout.stackTop, g.layout.guardBase}};
    in = g.layout; in.foreign = inverted; in.foreignCount = 1;
    check(rs::build_plan(in, plan) == rs::PlanStatus::InvalidImage, "an inverted foreign range");
    in = g.layout; in.foreign = nullptr; in.foreignCount = 2;
    check(rs::build_plan(in, plan) == rs::PlanStatus::InvalidImage, "foreign count without ranges");
    in = g.layout; in.imageBase += 8;
    check(rs::build_plan(in, plan) == rs::PlanStatus::InvalidImage, "unaligned image");
    in = g.layout; in.kernelPhysical = 0;
    check(rs::build_plan(in, plan) == rs::PlanStatus::InvalidImage, "no frame");
    check(!plan.valid && plan.region.pageCount == 0, "a rejected plan authorizes nothing");
    rs::Slot slot{};
    rs::PlanStatus ps = rs::PlanStatus::Ok;
    in = g.layout; in.stackTop -= P;
    check(rs::plan_slot(slot, in, ps) == rs::Result::NotPlanned && ps == rs::PlanStatus::WrongCapacity &&
          slot.state == rs::SlotState::Unallocated, "a failed plan leaves the slot Unallocated");
    check(rs::plan_slot(slot, g.layout, ps) == rs::Result::Ok && slot.state == rs::SlotState::Reserved,
          "plan once");
    check(rs::plan_slot(slot, g.layout, ps) == rs::Result::Busy, "plan twice is refused");
}

void group_acquire()
{
    g_group = "acquire";
    reset_model();
    const auto before = snapshot();
    rs::Lease lease{};
    const rs::Result r = acquire(lease);
    check(r == rs::Result::Ok && g.slot.state == rs::SlotState::GuardActive, "acquire commits; GuardActive");
    check(all_holes(true), "four non-present marked holes on the guard's own frames");
    check(usable_mapped(), "every usable page still present, writable, own frame");
    check(lease.state == rs::LeaseState::GuardActive && lease.generation == 1 && lease.owner == 7 &&
          lease.guardBase == g.layout.guardBase && lease.stackBase == g.layout.stackBase &&
          lease.stackTop == g.layout.stackTop, "lease names the slot, owner and generation");
    check(g.slot.acquisitions == 1 && g.slot.owner == 7, "ownership recorded");
    // Exactly the four hole leaves changed, nothing else in any table.
    const auto after = snapshot();
    const auto d = diff_qwords(before, after);
    bool onlyHoles = d.size() == 4;
    for (size_t off : d) {
        bool isHole = false;
        for (uint32_t pg = 0; pg < rs::kGuardPages; ++pg) {
            const uint64_t* l = oracle_leaf(g.root, g.layout.guardBase + pg * P);
            isHole = isHole || reinterpret_cast<uintptr_t>(l) == g_fw.base + off;
        }
        onlyHoles = onlyHoles && isHole;
    }
    check(onlyHoles, "no unrelated page-table entry modified");
    int inv = 0;
    for (const Event& e : g.events) {
        if (e.kind == 'I') inv += (e.va >= g.layout.guardBase && e.va < g.layout.stackBase) ? 1 : 100;
    }
    check(inv == 4, "one INVLPG per hole, none elsewhere");
    check(balanced(), "critical sections balanced");
    check(rs::classify(g.slot, g.layout.guardBase) && rs::classify(g.slot, g.layout.stackBase - 1) &&
          !rs::classify(g.slot, g.layout.stackBase) && !rs::classify(g.slot, g.layout.guardBase - 1),
          "classify: exactly the guard while active");
    // Alias inventory: the virtual alias holds exactly the 4 holes, the identity alias none.
    const auto virt = check_kernel_leaf_range(g.root, kImageBase, kImagePages, kFramePhysical,
                                              g.slot.plan.holes, 4u, &map_arena, nullptr);
    const auto ident = check_kernel_leaf_range(g.root, kFramePhysical, kImagePages, kFramePhysical,
                                               nullptr, 0u, &map_arena, nullptr);
    check(virt.status == LeafRangeStatus::Ok && virt.authorizedHoles == 4 && virt.pagesChecked == kImagePages,
          "virtual alias: exactly the listed holes");
    check(ident.status == LeafRangeStatus::Ok && ident.authorizedHoles == 0, "identity alias untouched");
    const auto unlisted = check_kernel_leaf_range(g.root, kImageBase, kImagePages, kFramePhysical,
                                                  g.slot.plan.holes, 3u, &map_arena, nullptr);
    check(unlisted.status != LeafRangeStatus::Ok, "an unlisted hole fails the inventory");
    // Task roots copy the kernel PML4 entries and see the same holes.
    auto* kernelRoot = static_cast<uint64_t*>(map_arena(nullptr, g.root));
    uint64_t taskRootPhys = 0;
    check(fw_allocate(AllocateAnyPages, EfiLoaderData, 1, &taskRootPhys) == EFI_SUCCESS, "task root page");
    auto* taskRoot = static_cast<uint64_t*>(map_arena(nullptr, taskRootPhys));
    for (int i = 0; i < 512; ++i) taskRoot[i] = kernelRoot[i];
    bool taskSees = true;
    for (uint32_t pg = 0; pg < rs::kGuardPages; ++pg) {
        const uint64_t* l = oracle_leaf(taskRootPhys, g.layout.guardBase + pg * P);
        taskSees = taskSees && l && (*l & kPresent) == 0 && (*l & kHoleMarker) != 0;
    }
    check(taskSees, "a task root sharing the kernel tables sees the runtime holes");
}

void group_acquire_refusals()
{
    g_group = "acquire-refusals";
    reset_model(false);
    rs::Lease lease{};
    check(acquire(lease) == rs::Result::NotPlanned && g.writeCalls == 0, "unplanned slot: allocation failure");
    reset_model();
    check(acquire(lease, 0) == rs::Result::InvalidArgument && g.writeCalls == 0, "owner 0 refused");
    Policy unbound = g.policy;
    unbound.regionCount = 2;
    const Platform p = platform();
    check(rs::acquire(g.slot, unbound, p, 7, lease) == rs::Result::InvalidArgument && g.writeCalls == 0,
          "a policy authorizing more than the guard is refused");
    rs::Plan other = g.slot.plan;
    unbound = g.policy;
    unbound.regions = &other.region;
    check(rs::acquire(g.slot, unbound, p, 7, lease) == rs::Result::InvalidArgument, "a policy not bound to the slot");
    check(acquire(lease) == rs::Result::Ok, "acquire");
    rs::Lease second{};
    const int writes = g.writeCalls;
    check(acquire(second, 8) == rs::Result::Busy && g.writeCalls == writes && second.generation == 0,
          "a second runtime is refused: one slot, sequential use");
    // Active root mismatch: no write, slot unchanged.
    reset_model();
    g.cr3 = g.root + 0x1000;
    check(acquire(lease) == rs::Result::WrongAddressSpace && g.writeCalls == 0 &&
          g.slot.state == rs::SlotState::Reserved, "active CR3 is not the kernel root");
    g.cr3 = g.root;
    g.cr4 |= kCr4Pcide;
    check(acquire(lease) == rs::Result::WrongAddressSpace && g.writeCalls == 0, "PCIDE refused");
    g.cr4 = kCr4Pae;
    // Physical-frame ownership: a usable page mapping a foreign frame.
    reset_model();
    uint64_t* l = oracle_leaf(g.root, g.layout.stackBase + 5 * P);
    *l = (*l & ~kFrameMask) | (frame_of(g.layout.stackBase + 5 * P) + 0x200000);
    check(acquire(lease) == rs::Result::VerifyFailed && g.writeCalls == 0 && all_holes(false),
          "a usable page on a foreign frame: refused before any edit");
    reset_model();
    l = oracle_leaf(g.root, g.layout.stackBase);
    *l &= ~kPresent;
    check(acquire(lease) == rs::Result::VerifyFailed && g.writeCalls == 0, "a non-present usable page: refused");
    reset_model();
    l = oracle_leaf(g.root, g.layout.guardBase + 2 * P);
    *l = (*l & ~kFrameMask) | (frame_of(g.layout.guardBase + 2 * P) + 0x1000);
    const auto before = snapshot();
    check(acquire(lease) == rs::Result::InstallRejected && g.slot.failedHole == 2 &&
          g.slot.lastEditorStatus == Status::FrameMismatch, "a guard page on the wrong frame: rejected at hole 2");
    check(diff_qwords(before, snapshot()).empty() && g.slot.state == rs::SlotState::Reserved &&
          lease.generation == 0, "partial install rolled back exactly; slot Reserved, no lease");
    check(count_events('W') == 4, "two applies and two restores, nothing more");
    check(balanced(), "balanced");
    *l = (*l & ~kFrameMask) | frame_of(g.layout.guardBase + 2 * P);
    check(acquire(lease) == rs::Result::Ok && all_holes(true), "after the fix the slot acquires");
    reset_model();
    g.rsp = g.layout.guardBase + 3 * P + 0x40;  // running on the guard page itself
    check(acquire(lease) == rs::Result::InstallRejected && g.slot.failedHole == 3 &&
          g.slot.lastEditorStatus == Status::Protected && all_holes(false),
          "the current stack page is never made a hole; rolled back");
    reset_model();
    g.protectedRanges[1] = ProtectedRange{g.layout.guardBase, g.layout.stackTop};
    check(acquire(lease) == rs::Result::InstallRejected && g.slot.lastEditorStatus == Status::Protected &&
          g.writeCalls == 0, "a protected range over the guard refuses the edit");
}

void group_unsafe()
{
    g_group = "unsafe";
    reset_model();
    rs::Lease lease{};
    g.writeMode = WriteMode::WrongAfter;
    g.writeLimit = 2;  // the third apply writes a wrong leaf, and so does its rollback
    check(acquire(lease) == rs::Result::Unsafe && g.slot.state == rs::SlotState::Unsafe,
          "an unverifiable apply: Unsafe");
    check(g.writeCalls == 4, "Unsafe stops writing at once");
    g.writeMode = WriteMode::Normal;
    const int writes = g.writeCalls;
    check(acquire(lease) == rs::Result::Unsafe && g.writeCalls == writes, "an Unsafe slot is never used again");
    // A rollback restore that cannot be verified.
    reset_model();
    uint64_t* l = oracle_leaf(g.root, g.layout.guardBase + 2 * P);
    *l = (*l & ~kFrameMask) | (frame_of(g.layout.guardBase + 2 * P) + 0x1000);
    g.writeMode = WriteMode::WrongAfter;
    g.writeLimit = 2;  // applies 0,1 fine; hole 2 rejected; the restore of hole 1 is wrong
    check(acquire(lease) == rs::Result::Unsafe && g.slot.state == rs::SlotState::Unsafe,
          "unsafe partial rollback: Unsafe (kernel fail-stops)");
    check(g.writeCalls == 3, "no write after the failed restore");
    // Post-install verification failure: something changed a neighbour.
    reset_model();
    uint64_t* above = oracle_leaf(g.root, g.layout.stackTop);
    g.sideEffectAt = 3;
    g.sideEffectEntry = above;
    g.sideEffectValue = *above & ~kWritable;
    check(acquire(lease) == rs::Result::VerifyFailed && all_holes(false) && g.slot.state == rs::SlotState::Reserved,
          "a neighbour changed during install: verify fails, holes restored");
}

void group_enter()
{
    g_group = "enter";
    reset_model();
    uint64_t top = 1;
    rs::Lease none{};
    check(rs::enter(g.slot, none, top) == rs::Result::StaleLease && top == 0, "use without a lease");
    rs::Lease forged{rs::LeaseState::GuardActive, 1, 7, g.layout.guardBase, g.layout.stackBase, g.layout.stackTop};
    check(rs::enter(g.slot, forged, top) == rs::Result::StaleLease && top == 0,
          "use before the guard is active (forged lease on a Reserved slot)");
    rs::Lease lease{};
    check(acquire(lease) == rs::Result::Ok, "acquire");
    check(rs::enter(g.slot, lease, top) == rs::Result::Ok && top == g.layout.stackTop &&
          g.slot.state == rs::SlotState::InUse && lease.state == rs::LeaseState::InUse, "enter: InUse");
    check(rs::enter(g.slot, lease, top) == rs::Result::NotActive && top == 0, "enter twice");
    check(rs::classify(g.slot, g.layout.guardBase + 0x800), "classify while InUse");
}

void group_release()
{
    g_group = "release";
    reset_model();
    const auto baseline = snapshot();
    rs::Lease lease{};
    uint64_t top = 0;
    check(acquire(lease) == rs::Result::Ok && rs::enter(g.slot, lease, top) == rs::Result::Ok, "acquire+enter");
    // The application dirtied its stack (A/D on the usable leaves).
    for (uint64_t va = g.layout.stackBase; va < g.layout.stackTop; va += P) *oracle_leaf(g.root, va) |= kAccessed | kDirty;
    const auto running = snapshot();
    g.rsp = g.layout.stackTop - 0x100;
    int writes = g.writeCalls;
    check(release(lease) == rs::Result::StackPointerInSlot && g.writeCalls == writes &&
          g.slot.state == rs::SlotState::InUse, "release while RSP is on the slot: refused, nothing changes");
    g.rsp = g.layout.guardBase + 8;
    check(release(lease) == rs::Result::StackPointerInSlot, "RSP in the guard counts as on the slot");
    g.rsp = 0x7000000;
    check(release(lease, g.layout.stackTop - 0x200) == rs::Result::LiveContinuation && g.writeCalls == writes,
          "a recovery continuation in the slot: refused");
    g.cr3 = g.root + 0x1000;
    check(release(lease) == rs::Result::WrongAddressSpace && g.writeCalls == writes &&
          g.slot.state == rs::SlotState::InUse, "release under a task CR3: refused, slot unchanged");
    g.cr3 = g.root;
    check(diff_qwords(running, snapshot()).empty(), "refused releases change nothing");
    check(release(lease) == rs::Result::Ok && g.slot.state == rs::SlotState::Reserved &&
          lease.state == rs::LeaseState::Released && g.slot.releases == 1 && g.slot.owner == 0,
          "normal release after an application fault or exit");
    check(all_holes(false) && usable_mapped(), "guard restored; usable pages intact");
    const auto d = diff_qwords(baseline, snapshot());
    check(d.size() == 32, "only the 32 usable leaves differ from boot (their A/D bits)");
    check(count_events('W') == 8 && count_events('I') == 8, "four applies, four restores, one INVLPG each");
    check(!rs::classify(g.slot, g.layout.guardBase), "no classification once released");
    writes = g.writeCalls;
    check(release(lease) == rs::Result::DoubleRelease && g.writeCalls == writes, "double release");
    rs::Lease copy = lease;
    copy.state = rs::LeaseState::InUse;
    check(release(copy) == rs::Result::StaleLease && g.writeCalls == writes,
          "a stale copy of the released lease is refused (owner cleared)");
    rs::Lease next{};
    check(acquire(next, 9) == rs::Result::Ok && next.generation == 2, "reacquire: generation 2");
    check(release(copy) == rs::Result::StaleLease && g.slot.state == rs::SlotState::GuardActive,
          "a lease from generation 1 cannot release generation 2");
    check(rs::enter(g.slot, copy, top) == rs::Result::StaleLease, "nor enter it");
    rs::Lease wrongOwner = next;
    wrongOwner.owner = 7;
    check(release(wrongOwner) == rs::Result::StaleLease, "another owner's lease is refused");
    check(release(next) == rs::Result::Ok, "the current lease releases (from GuardActive)");
    rs::Lease again{};
    check(acquire(again, 9) == rs::Result::Ok && again.generation == 3, "the same owner reacquires: generation 3");
    rs::Lease previous = again;
    previous.generation = 2;
    writes = g.writeCalls;
    check(release(previous) == rs::Result::StaleLease && g.writeCalls == writes,
          "the same owner's previous-generation lease is refused");
    check(release(again) == rs::Result::Ok, "release generation 3");
    check(balanced(), "balanced");
}

void group_intervening()
{
    g_group = "intervening";
    reset_model();
    rs::Lease lease{};
    uint64_t top = 0;
    check(acquire(lease) == rs::Result::Ok && rs::enter(g.slot, lease, top) == rs::Result::Ok, "acquire+enter");
    uint64_t* l = oracle_leaf(g.root, g.layout.guardBase + P);
    const uint64_t foreign = (*l | kPresent) & ~kHoleMarker;  // someone mapped the hole
    *l = foreign;
    const int writes = g.writeCalls;
    check(release(lease) == rs::Result::Unsafe && g.slot.state == rs::SlotState::Unsafe,
          "an intervening modification: Unsafe (kernel fail-stops)");
    check(g.writeCalls == writes && *l == foreign, "the modified leaf is not overwritten");
}

void group_cycles()
{
    g_group = "cycles";
    reset_model();
    const auto baseline = snapshot();
    bool ok = true;
    for (uint64_t i = 1; i <= 64; ++i) {
        rs::Lease lease{};
        uint64_t top = 0;
        ok = ok && acquire(lease, 100 + i) == rs::Result::Ok && lease.generation == i &&
             rs::enter(g.slot, lease, top) == rs::Result::Ok && top == g.layout.stackTop &&
             all_holes(true) && release(lease) == rs::Result::Ok && all_holes(false);
    }
    check(ok, "64 launch/cleanup cycles");
    check(diff_qwords(baseline, snapshot()).empty(), "page tables identical to boot after the cycles");
    check(g.slot.acquisitions == 64 && g.slot.releases == 64 && g.slot.rejections == 0, "accounting");
    check(count_events('W') == 64 * 8 && count_events('I') == 64 * 8, "8 writes and 8 INVLPG per cycle");
    check(balanced(), "balanced");
}

} // namespace

int main()
{
    g_fw.base = (reinterpret_cast<uint64_t>(g_arena) + 4095u) & ~uint64_t{4095u};
    g_fw.services.AllocatePages = &fw_allocate;
    g_fw.services.FreePages = &fw_free;
    group_plan();
    group_plan_rejections();
    group_acquire();
    group_acquire_refusals();
    group_unsafe();
    group_enter();
    group_release();
    group_intervening();
    group_cycles();
    delete g.tables;
    std::printf("amd64_native_elf_stack_test checks=%d failures=%d\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
