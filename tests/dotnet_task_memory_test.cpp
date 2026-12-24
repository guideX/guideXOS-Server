// RECOVERY3-R3A hosted regression for the .NET task-memory adapter.
//
// Links the production physical_frame_owner.cpp and task_address_space.cpp
// (byte-identical to Main S22R27) with the production dotnet_task_memory.cpp.
// The kernel image, its linear page tables and the firmware map are simulated
// with host memory: "physical" addresses are synthetic and only the adapter's
// mapper turns them into pointers, exactly as in the kernel. This is hosted
// execution of the memory code. It is not hardware-enforced protection.

#include <cstdio>
#include <cstdint>
#include <cstring>

#include "../kernel/core/include/kernel/dotnet_task_memory.h"

using namespace kernel::memory;
using namespace kernel::memory::dotnet_task_memory;

namespace {

static const uint64_t kPresent = 1ull << 0;
static const uint64_t kWritable = 1ull << 1;
static const uint64_t kUser = 1ull << 2;
static const uint64_t kLarge = 1ull << 7;
static const uint64_t kNx = 1ull << 63;
static const uint64_t kMask = 0x000FFFFFFFFFF000ull;
static const uint64_t kPage = 4096u;

static const uint64_t kKernelPhysBase = 0x30000000ull;
static const uint64_t kTablePhysBase = 0x10000000ull;
static const uint32_t kTablePages = 32u;
static const uint64_t kGeneralBase = 0x40000000ull;
static const uint32_t kGeneralPages = 1024u;
static const uint64_t kMemoryMapPhys = 0x50000000ull;
static const uint32_t kImagePages = 1024u;          // 4 MiB simulated kernel image
static const uint32_t kArenaOffsetPages = 256u;
static const uint32_t kArenaFrames = 64u;
static const uint32_t kDescriptorStride = 48u;      // UEFI descriptor size
static const uint32_t kDescriptorCount = 5u;

alignas(4096) static uint8_t s_image[kImagePages * kPage];
alignas(4096) static uint8_t s_tables[kTablePages * kPage];
alignas(4096) static uint8_t s_tablesSnapshot[kTablePages * kPage];
alignas(8) static uint8_t s_memoryMap[kDescriptorCount * kDescriptorStride];
static uint32_t s_tablesUsed = 0u;
static uint64_t s_kernelRoot = 0u;

static uint32_t s_checks = 0u;
static uint32_t s_failures = 0u;

// Platform state and fault injection.
static uint64_t s_cr3 = 0u;
static bool s_nx = true;
static bool s_tlbSafe = true;
static bool s_invalidationFails = false;
static uint32_t s_invalidations = 0u;
static int32_t s_criticalDepth = 0;
static int32_t s_criticalMaxDepth = 0;
static uint32_t s_criticalUnbalanced = 0u;
static uint32_t s_mapCalls = 0u;
static uint32_t s_failMapAt = 0u;          // 0 = never
static uint64_t s_forceGeneral = 0u;       // a frame the ledger claims
static uint32_t s_teardownStranded = 0u;

static void expect(bool condition, const char* label)
{
    ++s_checks;
    if (!condition) {
        std::printf("FAIL: %s\n", label);
        ++s_failures;
    }
}

static uint64_t va(const void* pointer)
{
    return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(pointer));
}

static uint64_t* table(uint64_t physical)
{
    if (physical < kTablePhysBase || physical >= kTablePhysBase + sizeof(s_tables) ||
        (physical & (kPage - 1u)) != 0u) {
        return nullptr;
    }
    return reinterpret_cast<uint64_t*>(&s_tables[physical - kTablePhysBase]);
}

static uint64_t allocate_table()
{
    if (s_tablesUsed >= kTablePages) return 0u;
    return kTablePhysBase + static_cast<uint64_t>(s_tablesUsed++) * kPage;
}

static uint64_t* entry_for(uint64_t virtualAddress, uint32_t level)
{
    const uint64_t indices[4] = {(virtualAddress >> 39) & 0x1FFu, (virtualAddress >> 30) & 0x1FFu,
                                 (virtualAddress >> 21) & 0x1FFu, (virtualAddress >> 12) & 0x1FFu};
    uint64_t* current = table(s_kernelRoot);
    for (uint32_t i = 0; i < level; ++i) {
        current = table(current[indices[i]] & kMask);
        if (!current) return nullptr;
    }
    return &current[indices[level]];
}

static void map_kernel_page(uint64_t virtualAddress, uint64_t physical)
{
    const uint64_t indices[4] = {(virtualAddress >> 39) & 0x1FFu, (virtualAddress >> 30) & 0x1FFu,
                                 (virtualAddress >> 21) & 0x1FFu, (virtualAddress >> 12) & 0x1FFu};
    uint64_t* current = table(s_kernelRoot);
    for (uint32_t level = 0; level < 3u; ++level) {
        uint64_t& e = current[indices[level]];
        if ((e & kPresent) == 0u) e = allocate_table() | kPresent | kWritable;
        current = table(e & kMask);
    }
    current[indices[3]] = physical | kPresent | kWritable;
}

static void build_kernel_tables()
{
    std::memset(s_tables, 0, sizeof(s_tables));
    s_tablesUsed = 0u;
    s_kernelRoot = allocate_table();
    for (uint32_t i = 0; i < kImagePages; ++i) {
        map_kernel_page(va(&s_image[i * kPage]), kKernelPhysBase + i * kPage);
    }
    // A second kernel slot with a supervisor 2 MiB leaf, and a high slot.
    uint64_t* root = table(s_kernelRoot);
    const uint64_t pdpt = allocate_table();
    const uint64_t pd = allocate_table();
    root[2] = pdpt | kPresent | kWritable;
    table(pdpt)[0] = pd | kPresent | kWritable;
    table(pd)[0] = 0x60000000ull | kPresent | kWritable | kLarge;
    root[511] = allocate_table() | kPresent | kWritable;
    s_cr3 = s_kernelRoot;
}

static void set_descriptor(uint32_t index, uint32_t type, uint64_t base, uint64_t pages)
{
    FirmwareMemoryDescriptor d{};
    d.type = type;
    d.physicalStart = base;
    d.numberOfPages = pages;
    std::memcpy(&s_memoryMap[index * kDescriptorStride], &d, sizeof(d));
}

static void build_memory_map(uint32_t kernelImageType)
{
    std::memset(s_memoryMap, 0, sizeof(s_memoryMap));
    set_descriptor(0, 0u, 0u, 256u);
    set_descriptor(1, kEfiLoaderDataMemoryType, kTablePhysBase, kTablePages);
    set_descriptor(2, kernelImageType, kKernelPhysBase, kImagePages);
    set_descriptor(3, 7u, kGeneralBase, kGeneralPages);
    set_descriptor(4, kEfiLoaderDataMemoryType, kMemoryMapPhys, 1u);
}

static const uint64_t* read_table(void*, uint64_t physical)
{
    return table(physical);
}

static bool in_general(void*, uint64_t physical)
{
    if (s_forceGeneral != 0u && physical == s_forceGeneral) return true;
    return physical >= kGeneralBase && physical < kGeneralBase + kGeneralPages * kPage;
}

static void* test_map(void* context, uint64_t physical)
{
    ++s_mapCalls;
    if (s_failMapAt != 0u && s_mapCalls == s_failMapAt) return nullptr;
    return map_arena_or_kernel_root(context, physical);
}

static uint64_t test_cr3(void*) { return s_cr3; }
static bool test_nx(void*) { return s_nx; }
static bool test_tlb(void*) { return s_tlbSafe; }
static bool test_invalidate(void*, uint64_t)
{
    ++s_invalidations;
    return !s_invalidationFails;
}
static uint64_t test_enter(void*)
{
    ++s_criticalDepth;
    if (s_criticalDepth > s_criticalMaxDepth) s_criticalMaxDepth = s_criticalDepth;
    return 0x5A5Au;
}
static void test_leave(void*, uint64_t saved)
{
    if (saved != 0x5A5Au) ++s_criticalUnbalanced;
    --s_criticalDepth;
    if (s_criticalDepth < 0) ++s_criticalUnbalanced;
}

static AddressSpacePlatform make_platform()
{
    AddressSpacePlatform p{};
    p.mapPhysicalAddress = &test_map;
    p.readCurrentCr3 = &test_cr3;
    p.ensureNxEnabled = &test_nx;
    p.supportsSafeTlbInvalidation = &test_tlb;
    p.invalidatePage = &test_invalidate;
    p.enterCriticalSection = &test_enter;
    p.leaveCriticalSection = &test_leave;
    return p;
}

static ProtectedRange s_protected[3];

static ArenaLayoutInput make_input()
{
    s_protected[0] = ProtectedRange{0u, 0x100000u};
    s_protected[1] = ProtectedRange{kMemoryMapPhys, kPage};
    s_protected[2] = ProtectedRange{kGeneralBase, kGeneralPages * kPage};
    ArenaLayoutInput input{};
    input.kernelVirtualStart = va(s_image);
    input.kernelVirtualEnd = va(s_image) + sizeof(s_image);
    input.kernelPhysicalBase = kKernelPhysBase;
    input.arenaVirtualBase = va(&s_image[kArenaOffsetPages * kPage]);
    input.arenaBytes = kArenaFrames * kPage;
    // A simulated access window outside the simulated kernel image.
    input.accessWindowBase = 0x07F00000ull;
    input.accessWindowEnd = 0x07F08000ull;
    input.protectedRanges = s_protected;
    input.protectedRangeCount = 3u;
    input.kernelRootPhysical = s_kernelRoot;
    input.readTable = &read_table;
    input.inGeneralAllocator = &in_general;
    input.context = nullptr;
    return input;
}

static const uint64_t kArenaPhys = kKernelPhysBase + kArenaOffsetPages * kPage;

static void snapshot_tables() { std::memcpy(s_tablesSnapshot, s_tables, sizeof(s_tables)); }
static bool tables_unchanged() { return std::memcmp(s_tablesSnapshot, s_tables, sizeof(s_tables)) == 0; }

static bool accounting_equal(const FrameAccounting& a, const FrameAccounting& b)
{
    return std::memcmp(&a, &b, sizeof(a)) == 0;
}

static FrameAccounting accounting()
{
    FrameAccounting a{};
    get_frame_accounting(&a);
    return a;
}

static AddressSpaceStatus last_address()
{
    TaskMemoryDiagnostics d{};
    get_task_memory_diagnostics(&d);
    return d.lastAddressStatus;
}

static FrameStatus last_frame()
{
    TaskMemoryDiagnostics d{};
    get_task_memory_diagnostics(&d);
    return d.lastFrameStatus;
}

static uint32_t live_tasks()
{
    TaskMemoryDiagnostics d{};
    get_task_memory_diagnostics(&d);
    return d.liveTasks;
}

// ---------------------------------------------------------------------------
// A. Layout validation (before any owner exists)
// ---------------------------------------------------------------------------

static void expect_fault(const ArenaLayoutInput& input, LayoutFault expected, const char* label)
{
    ArenaLayout layout{};
    const LayoutFault fault = validate_arena_layout(input, &layout);
    if (fault != expected) {
        std::printf("  layout: got %s expected %s\n", layout_fault_name(fault),
                    layout_fault_name(expected));
    }
    expect(fault == expected, label);
    if (expected != LayoutFault::None) expect(layout.frames == 0u, "rejected layout is cleared");
}

static void test_layout()
{
    snapshot_tables();
    ArenaLayoutInput input = make_input();
    ArenaLayout layout{};
    expect(validate_arena_layout(input, &layout) == LayoutFault::None, "linked arena validates");
    expect(layout.physicalBase == kArenaPhys && layout.frames == kArenaFrames &&
           layout.virtualBase == input.arenaVirtualBase && layout.bytes == kArenaFrames * kPage,
           "arena physical address is the linear kernel-image translation");
    expect(layout.kernelRootPhysical == s_kernelRoot && layout.kernelRootPointer == table(s_kernelRoot),
           "kernel root recorded");
    expect(layout.tablePagesChecked >= kArenaFrames * 3u, "every arena page walked at three table levels");
    expect(tables_unchanged(), "validation never writes kernel tables");
    expect(validate_arena_layout(input, nullptr) == LayoutFault::InvalidInput, "null output rejected");

    ArenaLayoutInput m = input;
    m.readTable = nullptr;
    expect_fault(m, LayoutFault::InvalidInput, "missing table reader rejected");
    m = input; m.inGeneralAllocator = nullptr;
    expect_fault(m, LayoutFault::InvalidInput, "missing ledger predicate rejected");
    m = input; m.kernelPhysicalBase = 0u;
    expect_fault(m, LayoutFault::InvalidInput, "missing kernel physical base rejected");
    m = input; m.kernelPhysicalBase += 8u;
    expect_fault(m, LayoutFault::InvalidInput, "unaligned kernel physical base rejected");
    m = input; m.protectedRangeCount = kMaxProtectedRanges + 1u;
    expect_fault(m, LayoutFault::InvalidInput, "protected-range overflow rejected");
    m = input; m.arenaVirtualBase += 0x10u;
    expect_fault(m, LayoutFault::ArenaMisaligned, "unaligned arena base rejected");
    m = input; m.arenaBytes += 0x10u;
    expect_fault(m, LayoutFault::ArenaMisaligned, "unaligned arena size rejected");
    m = input; m.arenaBytes = (kMinimumArenaFrames - 1u) * kPage;
    expect_fault(m, LayoutFault::ArenaSizeInvalid, "arena below one task rejected");
    m = input; m.arenaBytes = (kMaxTaskArenaFrames + 1ull) * kPage;
    expect_fault(m, LayoutFault::ArenaSizeInvalid, "arena above owner metadata bound rejected");
    m = input; m.arenaVirtualBase = va(s_image) - kPage;
    expect_fault(m, LayoutFault::ArenaOutsideKernelImage, "arena below kernel image rejected");
    m = input; m.arenaVirtualBase = va(s_image) + sizeof(s_image) - 4u * kPage;
    expect_fault(m, LayoutFault::ArenaOutsideKernelImage, "arena past kernel image end rejected");
    m = input; m.accessWindowBase = input.arenaVirtualBase + 8u * kPage;
    m.accessWindowEnd = m.accessWindowBase + 8u * kPage;
    expect_fault(m, LayoutFault::ArenaOverlapsAccessWindow, "arena in the physical-access window rejected");
    m = input; m.kernelPhysicalBase = (1ull << 52) - kPage;
    expect_fault(m, LayoutFault::PhysicalOverflow, "arena past the physical address limit rejected");
    ProtectedRange overlap[1] = {{kArenaPhys + 5u * kPage, 1u}};
    m = input; m.protectedRanges = overlap; m.protectedRangeCount = 1u;
    expect_fault(m, LayoutFault::ArenaOverlapsProtectedRange, "arena overlapping a boot range rejected");
    s_forceGeneral = kArenaPhys + (kArenaFrames - 1u) * kPage;
    expect_fault(input, LayoutFault::ArenaInGeneralAllocator, "arena frame owned by the general ledger rejected");
    s_forceGeneral = 0u;

    const uint64_t arenaVa = input.arenaVirtualBase + 7u * kPage;
    uint64_t* pte = entry_for(arenaVa, 3u);
    uint64_t* pde = entry_for(arenaVa, 2u);
    uint64_t* pdpte = entry_for(arenaVa, 1u);
    uint64_t* pml4e = entry_for(arenaVa, 0u);
    uint64_t saved = *pte;
    *pte = 0u;
    expect_fault(input, LayoutFault::TranslationMissing, "unmapped arena page rejected");
    *pte = saved + kPage;
    expect_fault(input, LayoutFault::TranslationNotLinear, "non-linear arena translation rejected");
    *pte = saved | kUser;
    expect_fault(input, LayoutFault::TranslationUserAccessible, "user-accessible arena leaf rejected");
    *pte = saved & ~kWritable;
    expect_fault(input, LayoutFault::TranslationNotWritable, "read-only arena leaf rejected");
    *pte = saved;
    saved = *pde;
    *pde = saved | kLarge;
    expect_fault(input, LayoutFault::TranslationLargePage, "large-page arena translation rejected");
    *pde = saved | kUser;
    expect_fault(input, LayoutFault::TranslationUserAccessible, "user-accessible PDE rejected");
    *pde = (saved & ~kMask) | kArenaPhys;
    expect_fault(input, LayoutFault::PageTableInArena, "page table inside the arena rejected");
    *pde = (saved & ~kMask) | (va(s_image) + kPage);
    expect_fault(input, LayoutFault::PageTableInKernelImageSpan,
                 "page table whose identity address the kernel overlays rejected");
    *pde = (saved & ~kMask) | 0x70000000ull;
    expect_fault(input, LayoutFault::PageTableUnreadable, "unreadable page table rejected");
    *pde = saved;
    saved = *pdpte;
    *pdpte = saved & ~kWritable;
    expect_fault(input, LayoutFault::TranslationNotWritable, "read-only PDPTE rejected");
    *pdpte = saved;
    saved = *pml4e;
    *pml4e = saved | kUser;
    expect_fault(input, LayoutFault::KernelRootUserEntry, "user-enabled kernel PML4 entry rejected");
    *pml4e = saved;
    table(s_kernelRoot)[kTaskUserPml4Index] = kPresent | kWritable;
    expect_fault(input, LayoutFault::KernelRootWindowOccupied, "occupied private window rejected");
    table(s_kernelRoot)[kTaskUserPml4Index] = 0u;
    m = input; m.kernelRootPhysical = 0u;
    expect_fault(m, LayoutFault::KernelRootInvalid, "missing kernel root rejected");
    m = input; m.kernelRootPhysical = s_kernelRoot | 0x10u;
    expect_fault(m, LayoutFault::KernelRootInvalid, "unaligned kernel root rejected");
    m = input; m.kernelRootPhysical = kArenaPhys;
    expect_fault(m, LayoutFault::PageTableInArena, "kernel root inside the arena rejected");
    expect(tables_unchanged(), "every layout mutation restored");
    for (uint32_t fault = 0; fault <= static_cast<uint32_t>(LayoutFault::KernelRootWindowOccupied); ++fault) {
        expect(std::strcmp(layout_fault_name(static_cast<LayoutFault>(fault)), "unknown") != 0,
               "every layout fault is named");
    }
    expect(std::strcmp(layout_fault_name(static_cast<LayoutFault>(200)), "unknown") == 0,
           "unknown layout fault named");
}

// ---------------------------------------------------------------------------
// B/C. Premature use and initialization
// ---------------------------------------------------------------------------

static TaskMemoryEnvironment make_environment()
{
    TaskMemoryEnvironment environment{};
    ArenaLayoutInput input = make_input();
    (void)validate_arena_layout(input, &environment.layout);
    environment.memoryMapBytes = s_memoryMap;
    environment.memoryMapPhysicalAddress = kMemoryMapPhys;
    environment.memoryMapEntryCount = kDescriptorCount;
    environment.memoryMapDescriptorSize = kDescriptorStride;
    environment.platform = make_platform();
    return environment;
}

static void test_initialization()
{
    TaskMemoryHandle handle{};
    expect(create_task_memory(&handle) == TaskMemoryStatus::NotInitialized,
           "create refused before initialization");
    TaskMemoryFixtureReport report{};
    expect(run_task_memory_fixture(1u, &report) == TaskMemoryStatus::NotInitialized,
           "fixture refused before initialization");
    expect(destroy_task_memory(TaskMemoryHandle{0u, 1u}) == TaskMemoryStatus::NotInitialized,
           "destroy refused before initialization");
    expect(!task_memory_initialized() && !frame_owner_initialized() && task_memory_platform() == nullptr,
           "nothing is bound before initialization");
    TaskLifecycleReport lifecycle{};
    expect(run_task_lifecycle_fixture(1u, &lifecycle) == TaskMemoryStatus::NotInitialized &&
           lifecycle.status == TaskMemoryStatus::NotInitialized,
           "R3B1: lifecycle fixture refused before initialization");
    expect(task_memory_usage(TaskMemoryHandle{0u, 1u}, nullptr, nullptr) == TaskMemoryStatus::NotInitialized &&
           task_frame_budget() == 0u, "R3B1: usage and budget unavailable before initialization");

    TaskMemoryEnvironment environment = make_environment();
    TaskMemoryEnvironment broken = environment;
    broken.platform.invalidatePage = nullptr;
    expect(initialize_task_memory(broken) == TaskMemoryStatus::InvalidArgument,
           "incomplete platform rejected");
    broken = environment;
    broken.layout.frames = 0u;
    expect(initialize_task_memory(broken) == TaskMemoryStatus::InvalidArgument,
           "unvalidated layout rejected");

    build_memory_map(7u);
    expect(initialize_task_memory(environment) == TaskMemoryStatus::FrameOwnerRejected &&
           last_frame() == FrameStatus::ArenaNotReservedByFirmware,
           "shared owner refuses an arena the firmware calls conventional memory");
    build_memory_map(kEfiLoaderDataMemoryType);
    set_descriptor(3, 7u, kKernelPhysBase + kPage, 4u);
    expect(initialize_task_memory(environment) == TaskMemoryStatus::FrameOwnerRejected &&
           last_frame() == FrameStatus::OverlappingMemoryMap,
           "shared owner refuses an overlapping firmware map");
    build_memory_map(kEfiLoaderDataMemoryType);
    expect(!task_memory_initialized() && !frame_owner_initialized(),
           "rejected initialization leaves no owner behind");

    expect(initialize_task_memory(environment) == TaskMemoryStatus::Ok,
           "arena binds to the shared frame owner");
    expect(task_memory_initialized() && frame_owner_initialized(), "owner initialized once");
    expect(initialize_task_memory(environment) == TaskMemoryStatus::AlreadyInitialized,
           "second initialization rejected");
    const FrameAccounting a = accounting();
    expect(a.capacityFrames == kArenaFrames && a.freeFrames == kArenaFrames,
           "owner capacity equals the arena");
    const AddressSpacePlatform* platform = task_memory_platform();
    expect(platform && platform->mapPhysicalAddress(platform->context, kArenaPhys) ==
           static_cast<void*>(&s_image[kArenaOffsetPages * kPage]),
           "arena frames map to their kernel-image addresses");
    expect(platform->mapPhysicalAddress(platform->context, s_kernelRoot) == table(s_kernelRoot),
           "kernel root maps to the validated pointer");
    bool total = true;
    for (uint32_t i = 0; i < kArenaFrames; ++i) {
        total = total && map_arena_or_kernel_root(platform->context, kArenaPhys + i * kPage) ==
                         static_cast<void*>(&s_image[(kArenaOffsetPages + i) * kPage]);
    }
    expect(total, ".NET mapper is total and linear over the arena (teardown cannot hit a mapper failure)");
    expect(platform->mapPhysicalAddress(platform->context, kGeneralBase) == nullptr &&
           platform->mapPhysicalAddress(platform->context, kKernelPhysBase) == nullptr &&
           platform->mapPhysicalAddress(platform->context, kArenaPhys + kArenaFrames * kPage) == nullptr &&
           platform->mapPhysicalAddress(platform->context, kArenaPhys + 8u) == nullptr &&
           platform->mapPhysicalAddress(platform->context, table(s_kernelRoot)[0] & kMask) == nullptr,
           "mapper refuses ledger, image, past-arena, unaligned and shared kernel tables");
}

// ---------------------------------------------------------------------------
// D. Boot fixture and repeated cycles
// ---------------------------------------------------------------------------

static void test_fixture()
{
    snapshot_tables();
    const FrameAccounting baseline = accounting();
    const uint32_t invalidationsBefore = s_invalidations;
    TaskMemoryFixtureReport report{};
    expect(run_task_memory_fixture(24u, &report) == TaskMemoryStatus::Ok, "fixture runs 24 cycles");
    expect(report.cyclesCompleted == 24u && report.mappingsCreated == 72u,
           "fixture maps code, data and stack each cycle");
    expect(report.codeReadExecuteOnly && report.dataReadWriteNoExecute &&
           report.stackReadWriteNoExecute && report.guardPageAbsent,
           "fixture: RX code, RW/NX data and stack, absent guard");
    expect(report.kernelHalfSupervisor && report.kernelRootUnchanged,
           "fixture: kernel half shared and supervisor, kernel root unchanged");
    expect(report.pageTableFramesPeak == 4u, "one root and three private tables per task");
    expect(report.accountingReturnedToBaseline && accounting_equal(baseline, accounting()),
           "fixture returns accounting to baseline");
    expect(s_invalidations - invalidationsBefore == 72u, "teardown invalidates every user page");
    expect(tables_unchanged(), "fixture never writes kernel page tables");
    expect(live_tasks() == 0u, "fixture leaves no live task");
    expect(run_task_memory_fixture(0u, &report) == TaskMemoryStatus::InvalidArgument,
           "zero-cycle fixture rejected");
    expect(run_task_memory_fixture(1u, nullptr) == TaskMemoryStatus::InvalidArgument,
           "fixture without report rejected");
}

// ---------------------------------------------------------------------------
// D2. RECOVERY3-R3B1 per-task frame budget
// ---------------------------------------------------------------------------

static uint32_t owned_frames(TaskMemoryHandle handle)
{
    uint32_t owned = 0u;
    return task_memory_usage(handle, &owned, nullptr) == TaskMemoryStatus::Ok ? owned : 0xFFFFFFFFu;
}

static void test_budget()
{
    snapshot_tables();
    const FrameAccounting baseline = accounting();
    const uint32_t budget = task_frame_budget();
    expect(budget == kArenaFrames / kMaxTaskMemorySlots, "R3B1: budget is an equal share of the arena");

    TaskMemoryHandle a{};
    expect(create_task_memory(&a) == TaskMemoryStatus::Ok && owned_frames(a) == 1u,
           "R3B1: a new task owns exactly its root");
    uint32_t reported = 0u;
    expect(task_memory_usage(a, nullptr, &reported) == TaskMemoryStatus::Ok && reported == budget,
           "R3B1: usage reports the budget");
    expect(map_task_page(a, kTaskUserCodeAddress, FrameKind::TaskPrivateCode, nullptr) == TaskMemoryStatus::Ok &&
           owned_frames(a) == 5u, "R3B1: first page charges the leaf and three private tables");
    expect(map_task_page(a, kTaskUserDataAddress, FrameKind::TaskPrivateData, nullptr) == TaskMemoryStatus::Ok &&
           owned_frames(a) == 6u, "R3B1: a page in an existing table charges one frame");
    expect(map_task_page(a, kTaskUserWindowBase + 0x200000u, FrameKind::TaskPrivateData, nullptr) ==
           TaskMemoryStatus::Ok && owned_frames(a) == 8u, "R3B1: a new 2 MiB region charges its page table");
    expect(map_task_page(a, kTaskUserWindowBase + 0x40000000u, FrameKind::TaskPrivateData, nullptr) ==
           TaskMemoryStatus::Ok && owned_frames(a) == 11u, "R3B1: a new 1 GiB region charges PD and PT");
    const FrameAccounting used = accounting();
    expect(baseline.freeFrames - used.freeFrames == owned_frames(a),
           "R3B1: charged frames equal the frames the owner handed out");

    // Fill to the budget exactly, then refuse.
    uint32_t page = 0u;
    while (owned_frames(a) < budget) {
        if (map_task_page(a, kTaskUserWindowBase + 0x10000u + page * kPage, FrameKind::TaskPrivateData, nullptr) !=
            TaskMemoryStatus::Ok) break;
        ++page;
    }
    expect(owned_frames(a) == budget, "R3B1: a task can use its whole budget");
    const FrameAccounting full = accounting();
    expect(map_task_page(a, kTaskUserWindowBase + 0x10000u + page * kPage, FrameKind::TaskPrivateData, nullptr) ==
           TaskMemoryStatus::BudgetExceeded, "R3B1: allocation beyond the budget refused");
    expect(map_task_page(a, kTaskUserWindowBase + 0x80000000u, FrameKind::TaskPrivateStack, nullptr) ==
           TaskMemoryStatus::BudgetExceeded, "R3B1: a mapping needing new tables refused at the budget");
    expect(accounting_equal(full, accounting()) && owned_frames(a) == budget,
           "R3B1: a refused mapping allocates nothing and charges nothing");

    // Another task still gets its full budget; a third still builds.
    TaskMemoryHandle b{};
    expect(create_task_memory(&b) == TaskMemoryStatus::Ok, "R3B1: second task created beside a full one");
    page = 0u;
    TaskMemoryStatus fill = TaskMemoryStatus::Ok;
    while (fill == TaskMemoryStatus::Ok && page <= budget) {
        fill = map_task_page(b, kTaskUserWindowBase + page * kPage, FrameKind::TaskPrivateData, nullptr);
        ++page;
    }
    expect(fill == TaskMemoryStatus::BudgetExceeded && owned_frames(b) == budget,
           "R3B1: second task reaches its own budget, not the first task's leftovers");
    TaskMemoryHandle c{};
    expect(create_task_memory(&c) == TaskMemoryStatus::Ok &&
           map_task_page(c, kTaskUserCodeAddress, FrameKind::TaskPrivateCode, nullptr) == TaskMemoryStatus::Ok &&
           map_task_page(c, kTaskUserDataAddress, FrameKind::TaskPrivateData, nullptr) == TaskMemoryStatus::Ok &&
           map_task_page(c, kTaskUserStackAddress, FrameKind::TaskPrivateStack, nullptr) == TaskMemoryStatus::Ok,
           "R3B1: two full tasks cannot starve a third");

    // Arena exhaustion below the budget is still the frame owner's refusal.
    uint64_t held[kArenaFrames] = {};
    uint32_t heldCount = 0u;
    while (allocate_task_frame(FrameKind::TaskPrivateData, 0x7100u, &held[heldCount]) == FrameStatus::Ok) ++heldCount;
    const uint32_t cOwned = owned_frames(c);
    expect(cOwned < budget &&
           map_task_page(c, kTaskUserWindowBase + 0x10000u, FrameKind::TaskPrivateData, nullptr) ==
           TaskMemoryStatus::FrameAllocationFailure && last_frame() == FrameStatus::OutOfFrames &&
           owned_frames(c) == cOwned, "R3B1: an empty arena under budget fails as allocation failure, uncharged");
    for (uint32_t i = 0; i < heldCount; ++i) (void)release_task_frame(held[i], FrameKind::TaskPrivateData, 0x7100u);

    // Invalid size/alignment and stale usage.
    expect(map_task_page(c, kTaskUserWindowBase + 0x10008u, FrameKind::TaskPrivateData, nullptr) ==
           TaskMemoryStatus::MappingFailure && last_address() == AddressSpaceStatus::InvalidAddress &&
           owned_frames(c) == cOwned, "R3B1: misaligned mapping refused uncharged");
    expect(destroy_task_memory(a) == TaskMemoryStatus::Ok && destroy_task_memory(b) == TaskMemoryStatus::Ok &&
           destroy_task_memory(c) == TaskMemoryStatus::Ok, "R3B1: budget tasks destroyed");
    expect(task_memory_usage(a, nullptr, nullptr) == TaskMemoryStatus::StaleHandle,
           "R3B1: usage through a destroyed handle refused");
    TaskMemoryHandle again{};
    expect(create_task_memory(&again) == TaskMemoryStatus::Ok && again.slot == a.slot && owned_frames(again) == 1u,
           "R3B1: a reused slot starts a fresh charge");
    expect(destroy_task_memory(again) == TaskMemoryStatus::Ok, "R3B1: destroy reused slot");
    expect(accounting_equal(baseline, accounting()) && tables_unchanged() && live_tasks() == 0u,
           "R3B1: budget test leaks nothing");
}

// ---------------------------------------------------------------------------
// D3. RECOVERY3-R3B1 lifecycle fixture (the guest runs the same code)
// ---------------------------------------------------------------------------

static void test_lifecycle()
{
    snapshot_tables();
    const FrameAccounting baseline = accounting();
    TaskLifecycleReport r{};
    const TaskMemoryStatus status = run_task_lifecycle_fixture(6u, &r);
    std::printf("LIFECYCLE status=%s cycles=%u failed-cycle=%u failed-check=%u a=0x%X b=0x%X s=0x%X "
                "words=%u scrubbed=%u reused=%u stale=%u budget=%u filled=%u\n",
                task_memory_status_name(status), r.cyclesCompleted, r.failedCycle, r.failedCheck,
                r.firstTaskA, r.firstTaskB, r.sentinelTask, r.patternWordsVerified,
                r.reclaimedFramesScrubbed, r.framesReusedByB, r.staleRefusals, r.budgetFrames,
                r.budgetFilledFrames);
    expect(status == TaskMemoryStatus::Ok && r.status == TaskMemoryStatus::Ok && r.cyclesCompleted == 6u,
           "R3B1: lifecycle fixture passes 6 cycles");
    expect(r.ownershipVerified && r.contentsVerified && r.quiescedBeforeReclaim && r.reclaimed,
           "R3B1: ownership, contents, quiescence and reclamation verified");
    expect(r.patternWordsVerified == 6u * 6u * 512u, "R3B1: every A and B page pattern verified word by word");
    expect(r.reclaimedFramesScrubbed == 6u * 7u, "R3B1: every A frame proven free and zero");
    expect(r.framesReusedByB > 0u, "R3B1: B actually received frames A owned (reuse exercised, not avoided)");
    expect(r.staleRejected && r.staleRefusals == 6u * 6u, "R3B1: stale handle and frame references refused");
    expect(r.budgetEnforced && r.budgetFrames == kArenaFrames / kMaxTaskMemorySlots &&
           r.budgetFilledFrames == r.budgetFrames, "R3B1: budget filled exactly and then enforced");
    expect(r.incompleteStartupReclaimed, "R3B1: incomplete startup reclaimed");
    expect(r.sentinelIntact, "R3B1: concurrent sentinel task untouched by A/B teardown");
    expect(r.firstTaskA != 0u && r.firstTaskB > r.firstTaskA && r.sentinelTask < r.firstTaskA,
           "R3B1: identities are distinct and monotonic");
    expect(r.kernelRootUnchanged && r.accountingReturnedToBaseline && accounting_equal(baseline, accounting()),
           "R3B1: kernel root unchanged and accounting at baseline");
    expect(tables_unchanged() && live_tasks() == 0u, "R3B1: no kernel table write, no live task left");

    expect(run_task_lifecycle_fixture(0u, &r) == TaskMemoryStatus::InvalidArgument,
           "R3B1: zero-cycle lifecycle fixture refused");
    expect(run_task_lifecycle_fixture(1u, nullptr) == TaskMemoryStatus::InvalidArgument,
           "R3B1: lifecycle fixture without report refused");

    // Fail closed: a foreign active root stops the fixture before anything is
    // reclaimed, and nothing is left behind.
    s_cr3 = kTablePhysBase + 5u * kPage;
    expect(run_task_lifecycle_fixture(1u, &r) == TaskMemoryStatus::KernelRootChanged &&
           !r.ownershipVerified && !r.reclaimed && !r.budgetEnforced,
           "R3B1: lifecycle fixture fails closed when the kernel root is not active");
    s_cr3 = s_kernelRoot;
    expect(accounting_equal(baseline, accounting()) && live_tasks() == 0u,
           "R3B1: failed lifecycle fixture leaks nothing");

    // Fail closed with live tasks: a mapper failure injected at sampled points
    // of one lifecycle cycle (construction, pattern checks, teardown, scrub
    // reads) must be reported as a failure, never as a pass.
    s_failMapAt = 0u;
    s_mapCalls = 0u;
    (void)run_task_lifecycle_fixture(1u, &r);
    const uint32_t mapsBefore = s_mapCalls;
    expect(mapsBefore > 0u && accounting_equal(baseline, accounting()), "R3B1: reference lifecycle run");
    uint32_t injected = 0u;
    uint32_t injectedLeaks = 0u;
    uint32_t injectedPasses = 0u;
    for (uint32_t at = 1u; at <= mapsBefore; at += 7u) {
        s_mapCalls = 0u;
        s_failMapAt = at;
        const TaskMemoryStatus s = run_task_lifecycle_fixture(1u, &r);
        s_failMapAt = 0u;
        ++injected;
        if (s == TaskMemoryStatus::Ok) ++injectedPasses;
        // A stranded teardown keeps frames owned by design (see test G); the
        // regression recovers them so later checks start from the baseline.
        for (uint32_t i = 0; i < kArenaFrames; ++i) {
            const uint64_t frame = kArenaPhys + i * kPage;
            FrameInfo fi{};
            (void)query_frame(frame, &fi);
            if (fi.kind == FrameKind::Free) continue;
            ++injectedLeaks;
            if (fi.mapped) (void)set_task_frame_mapped(frame, fi.kind, fi.taskId, false);
            (void)release_task_frame(frame, fi.kind, fi.taskId);
        }
        for (uint32_t slot = 0; slot < kMaxTaskMemorySlots; ++slot) test_abandon_slot(slot);
    }
    std::printf("LIFECYCLE-INJECTION points=%u passes=%u stranded-frames=%u\n", injected, injectedPasses,
                injectedLeaks);
    expect(injected > 10u && injectedPasses < injected,
           "R3B1: mapper failures inside the lifecycle fixture are reported, not passed");
    expect(accounting_equal(baseline, accounting()), "R3B1: injection recovery returns to baseline");
}

// ---------------------------------------------------------------------------
// E. Ownership, generations, stale handles and identities
// ---------------------------------------------------------------------------

static void test_generations()
{
    snapshot_tables();
    const FrameAccounting baseline = accounting();
    TaskMemoryHandle first{};
    expect(create_task_memory(&first) == TaskMemoryStatus::Ok && first.generation != 0u,
           "create first task root");
    uint32_t firstId = 0u;
    uint64_t firstRoot = 0u;
    expect(task_identity(first, &firstId, &firstRoot) == TaskMemoryStatus::Ok &&
           firstId >= kFirstTaskIdentity && firstRoot != s_kernelRoot,
           "task has a private root and an identity");
    FrameInfo info{};
    expect(query_frame(firstRoot, &info) == FrameStatus::Ok && info.kind == FrameKind::PageTableStorage &&
           info.taskId == firstId && !info.mapped,
           "root frame is task-owned page-table storage");
    const uint64_t* root = static_cast<const uint64_t*>(
        task_frame_pointer(firstRoot, FrameKind::PageTableStorage, firstId));
    bool copied = root != nullptr;
    for (uint32_t i = 0; copied && i < 512u; ++i) copied = root[i] == table(s_kernelRoot)[i];
    expect(copied, "new root copies the kernel PML4 exactly");
    expect(tables_unchanged(), "creation never writes the kernel root or its tables");

    uint64_t code = 0u;
    expect(map_task_page(first, kTaskUserCodeAddress, FrameKind::TaskPrivateCode, &code) ==
           TaskMemoryStatus::Ok && code >= kArenaPhys && code < kArenaPhys + kArenaFrames * kPage,
           "code page mapped from the arena");
    // A stale copy of the descriptor, as a buggy caller might keep.
    TaskAddressSpace stale{};
    stale.rootPhysicalAddress = firstRoot;
    stale.taskId = firstId;
    stale.mappingCount = 1u;
    stale.initialized = true;

    expect(destroy_task_memory(first) == TaskMemoryStatus::Ok, "destroy first task");
    expect(accounting_equal(baseline, accounting()), "destroy returns every frame");
    expect(destroy_task_memory(first) == TaskMemoryStatus::StaleHandle, "double destroy rejected");
    expect(map_task_page(first, kTaskUserDataAddress, FrameKind::TaskPrivateData, nullptr) ==
           TaskMemoryStatus::StaleHandle, "map through a destroyed handle rejected");
    MappingPermissions permissions{};
    expect(query_task_page(first, kTaskUserCodeAddress, &permissions) == TaskMemoryStatus::StaleHandle,
           "query through a destroyed handle rejected");
    expect(accounting_equal(baseline, accounting()), "stale calls allocate nothing");

    TaskMemoryHandle second{};
    expect(create_task_memory(&second) == TaskMemoryStatus::Ok && second.slot == first.slot &&
           second.generation == first.generation + 1u,
           "slot reuse requires a new generation");
    uint32_t secondId = 0u;
    uint64_t secondRoot = 0u;
    (void)task_identity(second, &secondId, &secondRoot);
    expect(secondId == firstId + 1u, "frame-owner identity is never reused");
    expect(secondRoot == firstRoot, "the old root frame is recycled (worst case for stale copies)");
    expect(verify_kernel_half(first) == TaskMemoryStatus::StaleHandle &&
           task_identity(first, nullptr, nullptr) == TaskMemoryStatus::StaleHandle,
           "old generation stays stale after reuse");

    uint64_t secondCode = 0u;
    expect(allocate_task_frame(FrameKind::TaskPrivateCode, secondId, &secondCode) == FrameStatus::Ok,
           "frame for the new task");
    expect(map_task_frame(&stale, kTaskUserCodeAddress, secondCode, *task_memory_platform()) ==
           AddressSpaceStatus::OwnershipMismatch,
           "stale descriptor cannot map into the recycled root");
    expect(destroy_task_address_space(&stale, *task_memory_platform()) ==
           AddressSpaceStatus::OwnershipMismatch,
           "stale descriptor cannot tear down the recycled root");
    expect(release_task_frame(secondCode, FrameKind::TaskPrivateCode, secondId) == FrameStatus::Ok,
           "release the probe frame");
    expect(destroy_task_memory(second) == TaskMemoryStatus::Ok, "destroy second task");
    expect(accounting_equal(baseline, accounting()), "generation test leaks nothing");

    TaskMemoryHandle forged{first.slot, first.generation + 1u};
    expect(destroy_task_memory(forged) == TaskMemoryStatus::StaleHandle, "dead slot rejects any generation");
    expect(destroy_task_memory(TaskMemoryHandle{kMaxTaskMemorySlots, 1u}) == TaskMemoryStatus::StaleHandle,
           "out-of-range slot rejected");
    expect(destroy_task_memory(TaskMemoryHandle{0u, 0u}) == TaskMemoryStatus::StaleHandle,
           "generation zero rejected");
    expect(create_task_memory(nullptr) == TaskMemoryStatus::InvalidArgument, "null handle output rejected");
}

// ---------------------------------------------------------------------------
// F. Kernel protection, permissions, aliases and cross-task isolation
// ---------------------------------------------------------------------------

static void test_isolation()
{
    snapshot_tables();
    const FrameAccounting baseline = accounting();
    const AddressSpacePlatform& platform = *task_memory_platform();
    TaskMemoryHandle a{};
    TaskMemoryHandle b{};
    expect(create_task_memory(&a) == TaskMemoryStatus::Ok && create_task_memory(&b) == TaskMemoryStatus::Ok &&
           a.slot != b.slot, "two live tasks");
    uint32_t idA = 0u, idB = 0u;
    uint64_t rootA = 0u, rootB = 0u;
    (void)task_identity(a, &idA, &rootA);
    (void)task_identity(b, &idB, &rootB);
    expect(idA != idB && rootA != rootB, "distinct identities and roots");

    uint64_t codeA = 0u, dataA = 0u, stackA = 0u, dataB = 0u;
    expect(map_task_page(a, kTaskUserCodeAddress, FrameKind::TaskPrivateCode, &codeA) == TaskMemoryStatus::Ok &&
           map_task_page(a, kTaskUserDataAddress, FrameKind::TaskPrivateData, &dataA) == TaskMemoryStatus::Ok &&
           map_task_page(a, kTaskUserStackAddress, FrameKind::TaskPrivateStack, &stackA) == TaskMemoryStatus::Ok &&
           map_task_page(b, kTaskUserDataAddress, FrameKind::TaskPrivateData, &dataB) == TaskMemoryStatus::Ok,
           "map task pages");
    const uint64_t* taskRootA = static_cast<const uint64_t*>(
        task_frame_pointer(rootA, FrameKind::PageTableStorage, idA));
    const uint64_t* taskRootB = static_cast<const uint64_t*>(
        task_frame_pointer(rootB, FrameKind::PageTableStorage, idB));
    expect(taskRootA && taskRootB &&
           (taskRootA[kTaskUserPml4Index] & kMask) != (taskRootB[kTaskUserPml4Index] & kMask),
           "each task has its own private PDPT");
    expect(task_frame_pointer(rootA, FrameKind::PageTableStorage, idB) == nullptr,
           "task B cannot reach task A's root");
    expect(tables_unchanged() && table(s_kernelRoot)[kTaskUserPml4Index] == 0u,
           "kernel root window stays empty while tasks are mapped");

    // Effective permissions (W^X by frame kind).
    MappingPermissions p{};
    expect(query_task_page(a, kTaskUserCodeAddress, &p) == TaskMemoryStatus::Ok && p.present &&
           p.userAccessible && !p.writable && p.executable && p.pagePhysicalAddress == codeA,
           "code is user R+X, not W");
    expect(query_task_page(a, kTaskUserDataAddress + 0x123u, &p) == TaskMemoryStatus::Ok &&
           p.userAccessible && p.writable && !p.executable && p.physicalAddress == dataA + 0x123u,
           "data is user RW and NX");
    expect(query_task_page(a, kTaskUserStackAddress, &p) == TaskMemoryStatus::Ok &&
           p.userAccessible && p.writable && !p.executable, "stack is user RW and NX");
    expect(query_task_page(a, kTaskUserStackGuardAddress, &p) == TaskMemoryStatus::AddressSpaceFailure &&
           last_address() == AddressSpaceStatus::MappingNotFound && !p.present, "guard page is absent");
    expect(verify_task_page_access(a, kTaskUserStackGuardAddress, UserAccess::Read) ==
           TaskMemoryStatus::AddressSpaceFailure, "guard page denies access");
    expect(query_task_page(b, kTaskUserCodeAddress, &p) == TaskMemoryStatus::AddressSpaceFailure &&
           last_address() == AddressSpaceStatus::MappingNotFound,
           "task B does not see task A's code");
    expect(query_task_page(b, kTaskUserDataAddress, &p) == TaskMemoryStatus::Ok &&
           p.pagePhysicalAddress == dataB && dataB != dataA, "same address, different frames");

    // Kernel half.
    expect(verify_kernel_half(a) == TaskMemoryStatus::Ok && verify_kernel_half(b) == TaskMemoryStatus::Ok,
           "kernel half shared and supervisor-only in both roots");
    expect(query_task_page(a, va(s_image), &p) == TaskMemoryStatus::AddressSpaceFailure &&
           last_address() == AddressSpaceStatus::CorruptPageTables && !p.present,
           ".NET mapper refuses to walk shared kernel tables (fail-closed)");
    expect(verify_task_page_access(a, va(s_image), UserAccess::Read) == TaskMemoryStatus::AddressSpaceFailure,
           "kernel image not user readable through a task");
    uint64_t* mutableRootA = static_cast<uint64_t*>(
        task_frame_pointer(rootA, FrameKind::PageTableStorage, idA));
    const uint64_t kernelSlot = mutableRootA[0];
    mutableRootA[0] = kernelSlot | kUser;
    expect(verify_kernel_half(a) == TaskMemoryStatus::KernelHalfMismatch,
           "user bit on a copied kernel PML4 entry detected");
    mutableRootA[0] = kernelSlot & ~kWritable;
    expect(verify_kernel_half(a) == TaskMemoryStatus::KernelHalfMismatch, "diverged kernel entry detected");
    mutableRootA[0] = kernelSlot;
    mutableRootA[7] = kPresent;
    expect(verify_kernel_half(a) == TaskMemoryStatus::KernelHalfMismatch, "extra kernel-half entry detected");
    mutableRootA[7] = 0u;
    const uint64_t window = mutableRootA[kTaskUserPml4Index];
    mutableRootA[kTaskUserPml4Index] = (window & ~kMask) | (taskRootB[kTaskUserPml4Index] & kMask);
    expect(verify_kernel_half(a) == TaskMemoryStatus::KernelHalfMismatch,
           "window pointing at another task's table detected");
    mutableRootA[kTaskUserPml4Index] = window;
    expect(verify_kernel_half(a) == TaskMemoryStatus::Ok, "root restored");

    // User mappings may not reach kernel addresses, alias or take foreign frames.
    const FrameAccounting beforeRejects = accounting();
    expect(map_task_page(a, va(s_image), FrameKind::TaskPrivateData, nullptr) == TaskMemoryStatus::MappingFailure &&
           last_address() == AddressSpaceStatus::InvalidAddress, "kernel-image address refused");
    expect(map_task_page(a, 0x0000000000100000ull, FrameKind::TaskPrivateData, nullptr) ==
           TaskMemoryStatus::MappingFailure && last_address() == AddressSpaceStatus::InvalidAddress,
           "low kernel slot refused");
    expect(map_task_page(a, 0xFFFF800000000000ull, FrameKind::TaskPrivateData, nullptr) ==
           TaskMemoryStatus::MappingFailure && last_address() == AddressSpaceStatus::InvalidAddress,
           "higher-half address refused");
    expect(map_task_page(a, 0x0000800000000000ull, FrameKind::TaskPrivateData, nullptr) ==
           TaskMemoryStatus::MappingFailure && last_address() == AddressSpaceStatus::InvalidAddress,
           "noncanonical address refused");
    expect(map_task_page(a, kTaskUserDataAddress + 8u, FrameKind::TaskPrivateData, nullptr) ==
           TaskMemoryStatus::MappingFailure && last_address() == AddressSpaceStatus::InvalidAddress,
           "unaligned address refused");
    expect(map_task_page(a, kTaskUserCodeAddress, FrameKind::TaskPrivateData, nullptr) ==
           TaskMemoryStatus::MappingFailure && last_address() == AddressSpaceStatus::MappingCollision,
           "mapping collision refused");
    expect(map_task_page(a, kTaskUserDataAddress, FrameKind::PageTableStorage, nullptr) ==
           TaskMemoryStatus::InvalidArgument, "page-table kind cannot be mapped to user");
    expect(accounting_equal(beforeRejects, accounting()), "every refused map released its frame");

    TaskAddressSpace viewA{};
    viewA.rootPhysicalAddress = rootA;
    viewA.taskId = idA;
    viewA.mappingCount = 3u;
    viewA.initialized = true;
    expect(map_task_frame(&viewA, kTaskUserWindowBase + 0x10000u, dataA, platform) ==
           AddressSpaceStatus::OwnershipMismatch, "mapped frame cannot be aliased");
    expect(map_task_frame(&viewA, kTaskUserWindowBase + 0x10000u, dataB, platform) ==
           AddressSpaceStatus::OwnershipMismatch, "foreign task's frame cannot be mapped");
    expect(map_task_frame(&viewA, kTaskUserWindowBase + 0x10000u, rootA, platform) ==
           AddressSpaceStatus::OwnershipMismatch, "own page-table frame cannot be mapped");
    expect(map_task_frame(&viewA, kTaskUserWindowBase + 0x10000u, s_kernelRoot, platform) ==
           AddressSpaceStatus::OwnershipMismatch, "kernel root cannot be mapped");
    expect(map_task_frame(&viewA, kTaskUserWindowBase + 0x10000u, kKernelPhysBase, platform) ==
           AddressSpaceStatus::OwnershipMismatch, "kernel image frame cannot be mapped");
    expect(map_task_frame(&viewA, kTaskUserWindowBase + 0x10000u, kGeneralBase, platform) ==
           AddressSpaceStatus::OwnershipMismatch, "general-ledger frame cannot be mapped");
    expect(release_task_frame(dataA, FrameKind::TaskPrivateData, idA) == FrameStatus::FrameMapped,
           "mapped frame cannot be released early");
    expect(release_task_frame(dataA, FrameKind::TaskPrivateData, idB) == FrameStatus::OwnershipMismatch,
           "foreign task cannot release a frame");
    expect(transfer_frame_ownership(codeA, FrameKind::TaskPrivateCode, FrameKind::TaskPrivateData, idA) ==
           FrameStatus::FrameMapped, "mapped code cannot be retyped writable");
    expect(accounting_equal(beforeRejects, accounting()), "alias attempts change nothing");

    // Intermediate permission propagation and corruption detection.
    uint64_t* pdpt = static_cast<uint64_t*>(task_frame_pointer(
        mutableRootA[kTaskUserPml4Index] & kMask, FrameKind::PageTableStorage, idA));
    uint64_t* pd = static_cast<uint64_t*>(task_frame_pointer(pdpt[0] & kMask, FrameKind::PageTableStorage, idA));
    uint64_t* pt = static_cast<uint64_t*>(task_frame_pointer(pd[0] & kMask, FrameKind::PageTableStorage, idA));
    expect(pdpt && pd && pt, "private tables are task-owned");
    uint64_t saved = mutableRootA[kTaskUserPml4Index];
    mutableRootA[kTaskUserPml4Index] = saved & ~kUser;
    expect(verify_task_page_access(a, kTaskUserDataAddress, UserAccess::Read) == TaskMemoryStatus::AddressSpaceFailure &&
           last_address() == AddressSpaceStatus::AccessDenied, "U/S propagates from PML4");
    mutableRootA[kTaskUserPml4Index] = saved;
    saved = pdpt[0];
    pdpt[0] = saved & ~kWritable;
    expect(verify_task_page_access(a, kTaskUserDataAddress, UserAccess::Write) == TaskMemoryStatus::AddressSpaceFailure &&
           last_address() == AddressSpaceStatus::AccessDenied, "R/W propagates from PDPT");
    pdpt[0] = saved;
    saved = pd[0];
    pd[0] = saved | kNx;
    expect(verify_task_page_access(a, kTaskUserCodeAddress, UserAccess::Execute) == TaskMemoryStatus::AddressSpaceFailure &&
           last_address() == AddressSpaceStatus::AccessDenied, "NX propagates from PD");
    const FrameAccounting beforeCorrupt = accounting();
    expect(destroy_task_memory(a) == TaskMemoryStatus::TeardownFailure &&
           last_address() == AddressSpaceStatus::CorruptPageTables,
           "teardown refuses a corrupted intermediate entry");
    expect(accounting_equal(beforeCorrupt, accounting()), "refused teardown releases nothing");
    pd[0] = saved | kLarge;
    expect(query_task_page(a, kTaskUserCodeAddress, &p) == TaskMemoryStatus::AddressSpaceFailure &&
           last_address() == AddressSpaceStatus::UnsupportedConfiguration, "large page in the window refused");
    pd[0] = saved;
    saved = pt[0];
    pt[0] = saved | kWritable;
    expect(query_task_page(a, kTaskUserCodeAddress, &p) == TaskMemoryStatus::AddressSpaceFailure &&
           last_address() == AddressSpaceStatus::OwnershipMismatch, "writable code leaf detected");
    pt[0] = saved;
    saved = pt[1];
    pt[1] = saved & ~kNx;
    expect(destroy_task_memory(a) == TaskMemoryStatus::TeardownFailure &&
           last_address() == AddressSpaceStatus::CorruptPageTables, "executable data leaf blocks teardown");
    pt[1] = saved;
    expect(accounting_equal(beforeCorrupt, accounting()), "corruption probes release nothing");

    // Teardown of one task leaves the other intact.
    expect(destroy_task_memory(b) == TaskMemoryStatus::Ok, "destroy task B");
    expect(query_task_page(a, kTaskUserDataAddress, &p) == TaskMemoryStatus::Ok && p.pagePhysicalAddress == dataA,
           "task A unaffected by task B teardown");
    FrameInfo infoB{};
    expect(query_frame(dataB, &infoB) == FrameStatus::Ok && infoB.kind == FrameKind::Free,
           "task B frames returned");
    s_cr3 = rootA;
    expect(destroy_task_memory(a) == TaskMemoryStatus::TeardownFailure &&
           last_address() == AddressSpaceStatus::AddressSpaceActive, "active root cannot be destroyed");
    s_cr3 = s_kernelRoot;
    expect(destroy_task_memory(a) == TaskMemoryStatus::Ok, "destroy task A");
    expect(accounting_equal(baseline, accounting()), "isolation test leaks nothing");
    expect(tables_unchanged(), "kernel tables unchanged by isolation test");
}

// ---------------------------------------------------------------------------
// G. Fault injection: exhaustion at every construction stage, mapper failure
//    at every call, invalidation failure and unsupported CPU configuration.
// ---------------------------------------------------------------------------

struct BuildResult {
    TaskMemoryStatus stage[4]; // create, code, data, stack
    uint32_t failedStage;      // 4 = all succeeded
};

static BuildResult build_task(TaskMemoryHandle* handle)
{
    BuildResult r{};
    r.failedStage = 4u;
    r.stage[0] = create_task_memory(handle);
    if (r.stage[0] != TaskMemoryStatus::Ok) { r.failedStage = 0u; return r; }
    const uint64_t addresses[3] = {kTaskUserCodeAddress, kTaskUserDataAddress, kTaskUserStackAddress};
    const FrameKind kinds[3] = {FrameKind::TaskPrivateCode, FrameKind::TaskPrivateData, FrameKind::TaskPrivateStack};
    for (uint32_t i = 0; i < 3u; ++i) {
        r.stage[i + 1u] = map_task_page(*handle, addresses[i], kinds[i], nullptr);
        if (r.stage[i + 1u] != TaskMemoryStatus::Ok) { r.failedStage = i + 1u; return r; }
    }
    return r;
}

static void test_exhaustion()
{
    const FrameAccounting baseline = accounting();
    uint64_t held[kArenaFrames] = {};
    // Expected failing stage for k free frames: root(1); code needs 3 tables+1.
    const uint32_t expectedStage[8] = {0u, 1u, 1u, 1u, 1u, 2u, 3u, 4u};
    for (uint32_t freeFrames = 0; freeFrames <= 7u; ++freeFrames) {
        uint32_t heldCount = 0u;
        while (accounting().freeFrames > freeFrames) {
            if (allocate_task_frame(FrameKind::TaskPrivateData, 0x7000u, &held[heldCount]) != FrameStatus::Ok) break;
            ++heldCount;
        }
        const FrameAccounting pressured = accounting();
        TaskMemoryHandle handle{};
        const BuildResult r = build_task(&handle);
        if (r.failedStage != expectedStage[freeFrames]) {
            std::printf("  exhaustion free=%u failed-stage=%u expected=%u\n", freeFrames, r.failedStage,
                        expectedStage[freeFrames]);
        }
        expect(r.failedStage == expectedStage[freeFrames], "exhaustion fails at the predicted stage");
        if (r.failedStage == 0u) {
            expect(r.stage[0] == TaskMemoryStatus::AddressSpaceFailure &&
                   last_address() == AddressSpaceStatus::AllocationFailure, "root allocation failure reported");
        } else if (r.failedStage < 4u) {
            expect(r.stage[r.failedStage] == TaskMemoryStatus::FrameAllocationFailure ||
                   (r.stage[r.failedStage] == TaskMemoryStatus::MappingFailure &&
                    last_address() == AddressSpaceStatus::AllocationFailure),
                   "map failure is an allocation failure");
        }
        if (r.failedStage != 0u) {
            expect(destroy_task_memory(handle) == TaskMemoryStatus::Ok, "partial task destroyed");
        }
        expect(accounting_equal(pressured, accounting()), "partial construction rolls back exactly");
        for (uint32_t i = 0; i < heldCount; ++i) {
            (void)release_task_frame(held[i], FrameKind::TaskPrivateData, 0x7000u);
        }
        expect(accounting_equal(baseline, accounting()), "pressure frames released");
    }
}

static void test_mapper_injection()
{
    const FrameAccounting baseline = accounting();
    // Count mapper calls of one full build + teardown.
    s_mapCalls = 0u;
    TaskMemoryHandle handle{};
    BuildResult r = build_task(&handle);
    const uint32_t buildCalls = s_mapCalls;
    expect(r.failedStage == 4u && destroy_task_memory(handle) == TaskMemoryStatus::Ok, "reference build");
    const uint32_t totalCalls = s_mapCalls;
    expect(buildCalls > 10u && totalCalls > buildCalls, "mapper is exercised during build and teardown");

    uint32_t constructionFailures = 0u;
    uint32_t constructionLeaks = 0u;
    uint32_t teardownRefusals = 0u;
    uint32_t teardownRecovered = 0u;
    uint32_t teardownStranded = 0u;
    for (uint32_t at = 1u; at <= totalCalls; ++at) {
        s_mapCalls = 0u;
        s_failMapAt = at;
        TaskMemoryHandle h{};
        r = build_task(&h);
        bool live = r.failedStage != 0u;
        if (r.failedStage < 4u) ++constructionFailures;
        TaskMemoryStatus teardown = TaskMemoryStatus::Ok;
        if (live) teardown = destroy_task_memory(h);
        s_failMapAt = 0u;
        if (r.failedStage < 4u) {
            if (live && teardown != TaskMemoryStatus::Ok) teardown = destroy_task_memory(h);
            if (!accounting_equal(baseline, accounting())) ++constructionLeaks;
            continue;
        }
        if (teardown == TaskMemoryStatus::Ok) {
            expect(accounting_equal(baseline, accounting()), "uninjected teardown returns baseline");
            continue;
        }
        ++teardownRefusals;
        // Retry teardown without injection.
        const TaskMemoryStatus retry = destroy_task_memory(h);
        if (retry == TaskMemoryStatus::Ok && accounting_equal(baseline, accounting())) {
            ++teardownRecovered;
            continue;
        }
        ++teardownStranded;
        // A stranded task keeps its frames owned: no other owner may take or
        // map them, and the slot stays live with the same handle.
        uint32_t id = 0u;
        uint64_t root = 0u;
        expect(task_identity(h, &id, &root) == TaskMemoryStatus::Ok, "stranded task keeps its handle");
        FrameInfo rootInfo{};
        expect(query_frame(root, &rootInfo) == FrameStatus::Ok && rootInfo.taskId == id &&
               rootInfo.kind == FrameKind::PageTableStorage, "stranded root stays owned");
        TaskMemoryHandle other{};
        expect(create_task_memory(&other) == TaskMemoryStatus::Ok, "other tasks still build");
        uint64_t otherFrame = 0u;
        expect(map_task_page(other, kTaskUserDataAddress, FrameKind::TaskPrivateData, &otherFrame) ==
               TaskMemoryStatus::Ok && otherFrame != root, "other tasks never receive stranded frames");
        expect(destroy_task_memory(other) == TaskMemoryStatus::Ok, "other task destroyed");
        // Recover the arena for the remaining injections: the regression knows
        // exactly which frames are stranded because it owns the whole arena.
        for (uint32_t i = 0; i < kArenaFrames; ++i) {
            const uint64_t frame = kArenaPhys + i * kPage;
            FrameInfo fi{};
            (void)query_frame(frame, &fi);
            if (fi.taskId != id) continue;
            if (fi.mapped) (void)set_task_frame_mapped(frame, fi.kind, id, false);
            (void)release_task_frame(frame, fi.kind, id);
        }
        test_abandon_slot(h.slot); // the domain keeps a stranded slot live by design
        expect(accounting_equal(baseline, accounting()), "stranded frames recovered by the regression");
    }
    s_failMapAt = 0u;
    std::printf("INJECTION mapper-points=%u construction-failures=%u construction-leaks=%u "
                "teardown-refusals=%u teardown-recovered=%u teardown-stranded=%u\n",
                totalCalls, constructionFailures, constructionLeaks, teardownRefusals,
                teardownRecovered, teardownStranded);
    expect(constructionFailures > 0u, "mapper failures reach construction");
    expect(constructionLeaks == 0u, "no construction-stage mapper failure leaks a frame");
    expect(teardownRefusals > 0u, "mapper failures reach teardown");
    s_teardownStranded = teardownStranded;
}

static void test_platform_failures()
{
    const FrameAccounting baseline = accounting();
    TaskMemoryHandle h{};
    expect(build_task(&h).failedStage == 4u, "build for invalidation test");
    const FrameAccounting built = accounting();
    s_invalidationFails = true;
    expect(destroy_task_memory(h) == TaskMemoryStatus::TeardownFailure &&
           last_address() == AddressSpaceStatus::InvalidationFailure, "invalidation failure blocks reuse");
    s_invalidationFails = false;
    expect(accounting_equal(built, accounting()), "invalidation failure releases nothing");
    expect(destroy_task_memory(h) == TaskMemoryStatus::Ok && accounting_equal(baseline, accounting()),
           "teardown completes after invalidation recovers");

    s_nx = false;
    expect(create_task_memory(&h) == TaskMemoryStatus::AddressSpaceFailure &&
           last_address() == AddressSpaceStatus::UnsupportedConfiguration, "NX unavailable fails closed");
    s_nx = true;
    s_tlbSafe = false;
    expect(create_task_memory(&h) == TaskMemoryStatus::AddressSpaceFailure &&
           last_address() == AddressSpaceStatus::UnsupportedConfiguration, "PCID fails closed");
    s_tlbSafe = true;
    s_cr3 = kTablePhysBase + 5u * kPage;
    expect(create_task_memory(&h) == TaskMemoryStatus::KernelRootChanged, "changed CR3 refused");
    s_cr3 = s_kernelRoot;
    // A kernel PML4 entry that becomes user-accessible after initialization is
    // refused by the shared builder before any task frame is taken.
    const uint64_t savedEntry = table(s_kernelRoot)[0];
    table(s_kernelRoot)[0] = savedEntry | kUser;
    expect(create_task_memory(&h) == TaskMemoryStatus::AddressSpaceFailure &&
           last_address() == AddressSpaceStatus::KernelMappingNotSupervisor,
           "user-accessible kernel PML4 entry refused at task creation");
    table(s_kernelRoot)[0] = savedEntry;
    expect(accounting_equal(baseline, accounting()), "platform failures leak nothing");
}

// ---------------------------------------------------------------------------
// H. Frame identifiers, slots, generations and identities
// ---------------------------------------------------------------------------

static void test_frames_and_limits()
{
    const FrameAccounting baseline = accounting();
    FrameInfo info{};
    expect(query_frame(kArenaPhys + 1u, &info) == FrameStatus::InvalidRange, "unaligned frame id rejected");
    expect(query_frame(kGeneralBase, &info) == FrameStatus::Ok && info.kind == FrameKind::Unavailable,
           "frame outside the arena is unavailable");
    expect(release_task_frame(kArenaPhys + kArenaFrames * kPage, FrameKind::TaskPrivateData, 1u) ==
           FrameStatus::InvalidRange, "release past the arena rejected");
    expect(release_task_frame(kKernelPhysBase, FrameKind::TaskPrivateData, 1u) == FrameStatus::InvalidRange,
           "release of a kernel frame rejected");
    expect(release_task_frame(kArenaPhys, FrameKind::TaskPrivateData, 1u) == FrameStatus::DoubleRelease,
           "release of a free frame is a double release");
    uint64_t frame = 0u;
    expect(allocate_task_frame(FrameKind::TaskPrivateData, 0u, &frame) == FrameStatus::InvalidOwner,
           "task identity zero rejected");
    expect(allocate_task_frame(FrameKind::Free, 5u, &frame) == FrameStatus::InvalidOwner,
           "non-task kind rejected");

    TaskMemoryHandle handles[kMaxTaskMemorySlots] = {};
    for (uint32_t i = 0; i < kMaxTaskMemorySlots; ++i) {
        expect(create_task_memory(&handles[i]) == TaskMemoryStatus::Ok, "fill task slots");
    }
    TaskMemoryHandle extra{};
    expect(create_task_memory(&extra) == TaskMemoryStatus::NoFreeSlot, "slot exhaustion explicit");
    for (uint32_t i = 0; i < kMaxTaskMemorySlots; ++i) (void)destroy_task_memory(handles[i]);
    expect(accounting_equal(baseline, accounting()), "slot test leaks nothing");

    // Generation exhaustion retires a slot; all retired is explicit.
    test_set_slot_generation(0u, UINT32_MAX - 1u);
    TaskMemoryHandle last{};
    expect(create_task_memory(&last) == TaskMemoryStatus::Ok && last.slot == 0u &&
           last.generation == UINT32_MAX, "final generation issued");
    expect(destroy_task_memory(last) == TaskMemoryStatus::Ok, "final generation destroyed");
    TaskMemoryHandle next{};
    expect(create_task_memory(&next) == TaskMemoryStatus::Ok && next.slot != 0u, "exhausted slot retired");
    expect(destroy_task_memory(next) == TaskMemoryStatus::Ok, "destroy");
    expect(destroy_task_memory(last) == TaskMemoryStatus::StaleHandle, "retired generation stays stale");
    for (uint32_t i = 1u; i < kMaxTaskMemorySlots; ++i) test_set_slot_generation(i, UINT32_MAX);
    expect(create_task_memory(&next) == TaskMemoryStatus::GenerationExhausted, "all slots retired is explicit");
    expect(accounting_equal(baseline, accounting()), "generation exhaustion leaks nothing");
}

static void test_identity_exhaustion()
{
    // Run after the slot tests: re-open one slot by resetting its generation
    // is not offered, so exercise identity exhaustion through a fresh value.
    test_set_slot_generation(1u, 5u);
    test_set_next_identity(UINT32_MAX);
    TaskMemoryHandle h{};
    expect(create_task_memory(&h) == TaskMemoryStatus::Ok, "final identity issued");
    uint32_t id = 0u;
    (void)task_identity(h, &id, nullptr);
    expect(id == UINT32_MAX, "final identity is the maximum");
    expect(destroy_task_memory(h) == TaskMemoryStatus::Ok, "destroy final identity");
    expect(create_task_memory(&h) == TaskMemoryStatus::IdentityExhausted, "identity exhaustion explicit");
}

static void test_names()
{
    for (uint32_t s = 0; s <= static_cast<uint32_t>(TaskMemoryStatus::LifecycleMismatch); ++s) {
        expect(std::strcmp(task_memory_status_name(static_cast<TaskMemoryStatus>(s)), "unknown") != 0,
               "every task-memory status is named");
    }
    expect(std::strcmp(task_memory_status_name(static_cast<TaskMemoryStatus>(200)), "unknown") == 0,
           "unknown status named");
}

} // namespace

int main()
{
    const uint64_t imagePml4 = (va(s_image) >> 39) & 0x1FFu;
    if (imagePml4 == kTaskUserPml4Index) {
        std::printf("FAIL: hosted image lies in the private PML4 slot; link with a low image base\n");
        return 2;
    }
    build_kernel_tables();
    build_memory_map(kEfiLoaderDataMemoryType);

    test_layout();
    test_initialization();
    if (s_failures == 0u) {
        test_fixture();
        test_budget();
        test_lifecycle();
        test_generations();
        test_isolation();
        test_exhaustion();
        test_mapper_injection();
        test_platform_failures();
        test_frames_and_limits();
        test_identity_exhaustion();
    }
    test_names();
    expect(s_criticalDepth == 0 && s_criticalUnbalanced == 0u && s_criticalMaxDepth >= 1,
           "critical sections balanced");
    std::printf("CRITICAL max-depth=%d\n", s_criticalMaxDepth);
    std::printf("FINDING teardown-stranded=%u\n", s_teardownStranded);
    std::printf("DOTNET_TASK_MEMORY checks=%u failures=%u\n", s_checks, s_failures);
    std::printf("LIMIT: hosted execution of the production memory code; no CR3 load, no CPL3, no guest evidence\n");
    return s_failures == 0u ? 0 : 1;
}
