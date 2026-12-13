#include <cstdio>
#include <cstdint>
#include <cassert>
#include <cstdlib>

#include "../kernel/core/include/kernel/amd64_exception_contract.h"
#include "../kernel/core/include/kernel/amd64_recovery7_exception_entry.h"
#include "../kernel/core/include/kernel/boot_page_table_validation.h"
#include "../kernel/core/include/kernel/physical_frame_owner.h"
#include "../kernel/core/include/kernel/guarded_supervisor_stack.h"
#include "../kernel/core/include/kernel/protected_task.h"
#include "../kernel/core/include/kernel/task_address_space.h"

using namespace kernel::memory;
using kernel::amd64_exception::NormalizedFrame;
using kernel::amd64_protected_task::UserExitFrame;

extern "C" {
extern uint64_t gxos_protected_task_kernel_resume_rsp;
extern uint64_t gxos_protected_task_kernel_resume_rip;
extern uint64_t gxos_protected_task_kernel_resume_rflags;
extern uint8_t gxos_task_lifecycle_stack_bottom[];
void gxos_amd64_user_kernel_resume() {}
uint32_t gxos_amd64_protected_task_context_active();
uint32_t gxos_amd64_record_user_fault(const NormalizedFrame*, uint64_t, uint64_t);
void gxos_amd64_user_exit_dispatch(const UserExitFrame*);
}

// Supply the linker symbols used by the runtime. CPU entry and continuation
// are simulated below, while task and address-space code are linked unchanged.
asm(".bss\n.balign 16\n"
    ".globl gxos_amd64_user_entry_stack_bottom, gxos_amd64_user_entry_stack_top\n"
    "gxos_amd64_user_entry_stack_bottom:\n.zero 16384\n"
    "gxos_amd64_user_entry_stack_top:\n"
    ".globl gxos_task_lifecycle_stack_bottom, gxos_task_lifecycle_stack_top\n"
    "gxos_task_lifecycle_stack_bottom:\n.zero 16384\n"
    "gxos_task_lifecycle_stack_top:\n.text\n");

namespace {

static const uint64_t kArenaBase = 0x20000000ull;
static const uint32_t kArenaPages = 320u;
static const uint64_t kKernelBase = 0x10000000ull;
static const uint64_t kMapBufferPhysical = 0x30000000ull;
static const uint64_t kPresent = 1ull;
static const uint64_t kWritable = 2ull;
static const uint64_t kUser = 4ull;
static const uint64_t kPageSize = 1ull << 7;
static const uint32_t kPdptIndex = 508u;
static const uint64_t kNoExecute = 1ull << 63;
static const uint64_t kSyntheticPageTableBase = 0x40000000ull;
static const uint32_t kSyntheticPageTableCount = 525u;

alignas(4096) static uint8_t s_arena[kArenaPages * kOwnedFrameBytes];
alignas(4096) static uint8_t s_kernelPages[8 * kOwnedFrameBytes];
alignas(4096) static uint8_t s_syntheticPageTables[
    kSyntheticPageTableCount * kOwnedFrameBytes];
alignas(8) static FirmwareMemoryDescriptor s_memoryMap[4];
static uint64_t s_currentCr3 = kKernelBase;
static uint32_t s_invalidations = 0u;
static bool s_nxSupported = true;
static bool s_tlbSafe = true;
static bool s_invalidationFails = false;
static uint64_t s_unmappablePhysical = UINT64_MAX;
static bool s_lifecycleTest = false;
static bool s_inDispatch = false;
static bool s_entryStackSet = false;
static uint32_t s_nextTaskId = 0u;
static uint64_t s_reusedRoot = 0u;

static void expect(bool condition, const char* label, uint32_t* failures)
{
    if (!condition) {
        std::printf("FAIL: %s\n", label);
        ++*failures;
    }
}

static bool test_recovery7_exception_entry(uint32_t* failures)
{
    using namespace kernel::amd64_exception_entry;
    expect(ist_for_exception_vector(14u) == kPageFaultEmergencyIst,
           "#PF selects its independent emergency IST", failures);
    expect(ist_for_exception_vector(8u) == kDoubleFaultEmergencyIst,
           "#DF selects its independent emergency IST", failures);
    expect(ist_for_exception_vector(2u) == kNmiEmergencyIst &&
           ist_for_exception_vector(18u) == kMachineCheckEmergencyIst,
           "NMI and machine check select independent emergency ISTs", failures);
    expect(ist_for_exception_vector(0u) == kGeneralExceptionEntryIst &&
           ist_for_exception_vector(13u) == kGeneralExceptionEntryIst &&
           ist_for_exception_vector(31u) == kGeneralExceptionEntryIst,
           "remaining CPU exceptions select the bounded general entry IST", failures);

    struct TssIstFixture {
        uint64_t rsp0;
        uint64_t ist1;
        uint64_t ist2;
        uint64_t ist3;
        uint64_t ist4;
        uint64_t ist5;
        uint64_t ist6;
        uint64_t ist7;
    } tss = {0x1008u, 0x2008u, 0x3008u, 0u, 0u, 0u, 0u, 0u};
    configure_rexx_exception_ists(tss, 0x400Fu, 0x500Fu, 0x600Fu,
                                  0x700Fu, 0x800Fu);
    expect(tss.rsp0 == 0x1008u && tss.ist1 == 0x2008u && tss.ist2 == 0x3008u &&
           tss.ist3 == 0x4000u && tss.ist4 == 0x5000u && tss.ist5 == 0x6000u &&
           tss.ist6 == 0x7000u && tss.ist7 == 0x8000u,
           "emergency IST tops are aligned while RSP0, IST1, and IST2 stay intact",
           failures);

    expect(rexx_guard_fault_matches(0x9000u, 0x9000u, true) &&
           rexx_guard_fault_matches(0x9FFFu, 0x9000u, true) &&
           !rexx_guard_fault_matches(0xA000u, 0x9000u, true) &&
           !rexx_guard_fault_matches(0x9000u, 0x9000u, false),
           "guard-fault classifier accepts only an active lower guard page", failures);
    return *failures == 0u;
}

static void* map_physical(void*, uint64_t physicalAddress)
{
    if (physicalAddress == s_unmappablePhysical) return nullptr;
    if (physicalAddress >= kArenaBase &&
        physicalAddress < kArenaBase + sizeof(s_arena)) {
        return &s_arena[physicalAddress - kArenaBase];
    }
    if (physicalAddress >= kKernelBase &&
        physicalAddress < kKernelBase + sizeof(s_kernelPages)) {
        return &s_kernelPages[physicalAddress - kKernelBase];
    }
    return nullptr;
}

static void* map_synthetic_page_table(void*, uint64_t physicalAddress)
{
    if (physicalAddress < kSyntheticPageTableBase ||
        physicalAddress >= kSyntheticPageTableBase + sizeof(s_syntheticPageTables)) {
        return nullptr;
    }
    return &s_syntheticPageTables[physicalAddress - kSyntheticPageTableBase];
}

static bool test_boot_page_table_validation(uint32_t* failures)
{
    for (uint32_t i = 0; i < sizeof(s_syntheticPageTables); ++i) {
        s_syntheticPageTables[i] = 0u;
    }

    uint64_t* root = static_cast<uint64_t*>(
        map_synthetic_page_table(nullptr, kSyntheticPageTableBase));
    for (uint32_t i = 0; i < 512u; ++i) {
        const uint64_t pdptPhysical =
            kSyntheticPageTableBase + (1u + i) * kOwnedFrameBytes;
        root[i] = pdptPhysical | kPresent | kWritable;
        if (i < 12u) {
            uint64_t* pdpt = static_cast<uint64_t*>(
                map_synthetic_page_table(nullptr, pdptPhysical));
            const uint64_t pdPhysical =
                kSyntheticPageTableBase + (513u + i) * kOwnedFrameBytes;
            pdpt[0] = pdPhysical | kPresent | kWritable;
        }
    }

    uint32_t visitedPages = 0u;
    BootPageTableValidationFailure failure = BootPageTableValidationFailure::None;
    const bool acceptedAtConfiguredLimit = boot_page_table_tree_avoids_range(
               kSyntheticPageTableBase, 0u, 0x1000000000ull, 0x1000001000ull,
               &map_synthetic_page_table, nullptr, &visitedPages,
               kMaximumBootPageTablePages, &failure);
    expect(acceptedAtConfiguredLimit && visitedPages == kSyntheticPageTableCount &&
           failure == BootPageTableValidationFailure::None &&
           kMaximumBootPageTablePages >= kSyntheticPageTableCount,
           "production boot audit accepts the loader's 525-page tree", failures);

    visitedPages = 0u;
    failure = BootPageTableValidationFailure::None;
    expect(!boot_page_table_tree_avoids_range(
        kSyntheticPageTableBase, 0u, 0x1000000000ull, 0x1000001000ull,
        &map_synthetic_page_table, nullptr, &visitedPages, 512u, &failure) &&
        visitedPages == 513u && failure == BootPageTableValidationFailure::PageCountLimit,
        "the former 512-page bound rejects the boot tree at page 513", failures);

    visitedPages = 0u;
    failure = BootPageTableValidationFailure::None;
    expect(!boot_page_table_tree_avoids_range(
               kSyntheticPageTableBase, 0u,
               kSyntheticPageTableBase + kOwnedFrameBytes,
               kSyntheticPageTableBase + 2u * kOwnedFrameBytes,
               &map_synthetic_page_table, nullptr, &visitedPages,
               kMaximumBootPageTablePages, &failure) &&
           failure == BootPageTableValidationFailure::ProtectedRangeOverlap,
           "boot page-table audit distinguishes protected-range overlap", failures);
    return *failures == 0u;
}

static uint64_t current_cr3(void*) { return s_currentCr3; }
static bool ensure_nx(void*) { return s_nxSupported; }
static bool supports_safe_tlb(void*) { return s_tlbSafe; }
static uint64_t enter_critical(void*) { return 0u; }
static void leave_critical(void*, uint64_t) {}
static bool invalidate_page(void*, uint64_t)
{
    if (s_lifecycleTest) {
        assert(!s_inDispatch && s_currentCr3 == kKernelBase);
        assert(gxos_amd64_protected_task_context_active() == 0u);
    }
    ++s_invalidations;
    return !s_invalidationFails;
}

static AddressSpacePlatform make_platform()
{
    AddressSpacePlatform platform{};
    platform.mapPhysicalAddress = &map_physical;
    platform.readCurrentCr3 = &current_cr3;
    platform.ensureNxEnabled = &ensure_nx;
    platform.supportsSafeTlbInvalidation = &supports_safe_tlb;
    platform.invalidatePage = &invalidate_page;
    platform.enterCriticalSection = &enter_critical;
    platform.leaveCriticalSection = &leave_critical;
    return platform;
}

static void set_descriptor(FirmwareMemoryDescriptor* descriptor, uint32_t type,
                           uint64_t base, uint64_t pages)
{
    descriptor->type = type;
    descriptor->alignmentPadding = 0u;
    descriptor->physicalStart = base;
    descriptor->virtualStart = 0u;
    descriptor->numberOfPages = pages;
    descriptor->attributes = 0u;
}

static FrameOwnerConfig make_config(const FirmwareMemoryDescriptor* map,
                                   uint64_t entryCount = 4u,
                                   uint64_t descriptorSize = sizeof(FirmwareMemoryDescriptor))
{
    FrameOwnerConfig config{};
    config.memoryMapBytes = map;
    config.memoryMapPhysicalAddress = kMapBufferPhysical;
    config.memoryMapEntryCount = entryCount;
    config.memoryMapDescriptorSize = descriptorSize;
    config.taskArenaPhysicalBase = kArenaBase;
    config.taskArenaBytes = sizeof(s_arena);
    config.mapPhysicalAddress = &map_physical;
    config.enterCriticalSection = &enter_critical;
    config.leaveCriticalSection = &leave_critical;
    return config;
}

static bool accounting_equal(const FrameAccounting& a, const FrameAccounting& b)
{
    return a.capacityFrames == b.capacityFrames && a.freeFrames == b.freeFrames &&
           a.reservedFrames == b.reservedFrames && a.kernelOwnedFrames == b.kernelOwnedFrames &&
           a.sharedKernelFrames == b.sharedKernelFrames && a.taskDataFrames == b.taskDataFrames &&
           a.supervisorStackFrames == b.supervisorStackFrames &&
           a.taskCodeFrames == b.taskCodeFrames && a.taskStackFrames == b.taskStackFrames &&
           a.pageTableFrames == b.pageTableFrames && a.mappedTaskFrames == b.mappedTaskFrames;
}

static uint64_t* table_at(uint64_t physicalAddress)
{
    return static_cast<uint64_t*>(map_physical(nullptr, physicalAddress));
}

static void initialize_kernel_page_tables()
{
    for (uint32_t i = 0; i < sizeof(s_kernelPages); ++i) s_kernelPages[i] = 0;
    uint64_t* root = table_at(kKernelBase);
    uint64_t* pdpt = table_at(kKernelBase + 0x1000u);
    uint64_t* pd = table_at(kKernelBase + 0x2000u);
    uint64_t* pt = table_at(kKernelBase + 0x3000u);
    uint64_t* largePdpt = table_at(kKernelBase + 0x5000u);
    uint64_t* largePd = table_at(kKernelBase + 0x6000u);
    root[0] = (kKernelBase + 0x1000u) | kPresent | kWritable; // U/S clear
    pdpt[0] = (kKernelBase + 0x2000u) | kPresent | kWritable;
    pd[0] = (kKernelBase + 0x3000u) | kPresent | kWritable;
    pt[0] = (kKernelBase + 0x4000u) | kPresent | kWritable;
    root[2] = (kKernelBase + 0x5000u) | kPresent | kWritable;
    largePdpt[0] = (kKernelBase + 0x6000u) | kPresent | kWritable;
    largePd[0] = 0x40000000ull | kPresent | kWritable | kPageSize; // 2 MiB leaf.
}

static bool test_invalid_boot_maps(uint32_t* failures)
{
    uint64_t beforeInitialize = 0xDEADBEEFull;
    expect(allocate_task_frame(FrameKind::TaskPrivateData, 1u, &beforeInitialize) ==
           FrameStatus::NotInitialized && beforeInitialize == 0xDEADBEEFull,
           "allocation is unavailable before initialization", failures);

    FrameOwnerConfig config = make_config(s_memoryMap);
    config.memoryMapEntryCount = 0u;
    expect(initialize_frame_owner(config) == FrameStatus::InvalidMemoryMap,
           "missing firmware memory ranges rejected", failures);

    config = make_config(s_memoryMap);
    FirmwareMemoryDescriptor overlap[4] = {};
    for (uint32_t i = 0; i < 4u; ++i) overlap[i] = s_memoryMap[i];
    overlap[0].numberOfPages = (kKernelBase / kOwnedFrameBytes) + 1u;
    config = make_config(overlap);
    expect(initialize_frame_owner(config) == FrameStatus::OverlappingMemoryMap,
           "overlapping firmware descriptors rejected", failures);

    FirmwareMemoryDescriptor malformed[4] = {};
    for (uint32_t i = 0; i < 4u; ++i) malformed[i] = s_memoryMap[i];
    malformed[1].physicalStart += 1u;
    config = make_config(malformed);
    expect(initialize_frame_owner(config) == FrameStatus::InvalidMemoryMap,
           "unaligned firmware range rejected", failures);

    config = make_config(s_memoryMap, 4u, sizeof(FirmwareMemoryDescriptor) - 8u);
    expect(initialize_frame_owner(config) == FrameStatus::InvalidMemoryMap,
           "short descriptor stride rejected", failures);

    FirmwareMemoryDescriptor noArena[4] = {};
    for (uint32_t i = 0; i < 4u; ++i) noArena[i] = s_memoryMap[i];
    noArena[2].type = 7u; // Conventional memory is not this boot-owned arena.
    config = make_config(noArena);
    expect(initialize_frame_owner(config) == FrameStatus::ArenaNotReservedByFirmware,
           "arena must be explicitly EFI loader data", failures);

    config = make_config(s_memoryMap);
    config.taskArenaPhysicalBase = UINT64_MAX - 0xFFFu;
    config.taskArenaBytes = 0x2000u;
    expect(initialize_frame_owner(config) == FrameStatus::InvalidRange,
           "overflowing arena rejected", failures);
    return *failures == 0u;
}

static bool test_frames(uint32_t* failures)
{
    FrameOwnerConfig config = make_config(s_memoryMap);
    expect(initialize_frame_owner(config) == FrameStatus::Ok,
           "validated firmware map initializes frame owner", failures);
    expect(frame_owner_initialized(), "frame owner becomes authoritative", failures);

    FrameAccounting initial{};
    get_frame_accounting(&initial);
    expect(initial.capacityFrames == kArenaPages && initial.freeFrames == kArenaPages,
           "bounded arena capacity accounting", failures);

    expect(reserve_frame_range(kArenaBase, kOwnedFrameBytes, FrameKind::KernelOwned) == FrameStatus::Ok,
           "reserve one arena frame for the kernel", failures);
    FrameInfo info{};
    expect(query_frame(kArenaBase, &info) == FrameStatus::Ok &&
           info.kind == FrameKind::KernelOwned,
           "reserved kernel frame reports its owner", failures);
    expect(reserve_frame_range(kArenaBase, kOwnedFrameBytes, FrameKind::Reserved) ==
           FrameStatus::OwnershipMismatch,
           "overlapping reservation rejected", failures);
    expect(reserve_frame_range(kArenaBase + 2u * kOwnedFrameBytes, kOwnedFrameBytes,
                               FrameKind::Reserved) == FrameStatus::Ok &&
           reserve_frame_range(kArenaBase + 3u * kOwnedFrameBytes, kOwnedFrameBytes,
                               FrameKind::SharedKernelMapping) == FrameStatus::Ok,
           "reserved and shared-kernel owner categories are supported", failures);
    FrameInfo reservedInfo{};
    FrameInfo sharedInfo{};
    expect(query_frame(kArenaBase + 2u * kOwnedFrameBytes, &reservedInfo) == FrameStatus::Ok &&
           reservedInfo.kind == FrameKind::Reserved &&
           query_frame(kArenaBase + 3u * kOwnedFrameBytes, &sharedInfo) == FrameStatus::Ok &&
           sharedInfo.kind == FrameKind::SharedKernelMapping,
           "reserved owner categories are queryable", failures);
    expect(reserve_frame_range(kArenaBase + 1u, kOwnedFrameBytes, FrameKind::Reserved) ==
           FrameStatus::InvalidRange,
           "unaligned reservation rejected", failures);
    expect(reserve_frame_range(kArenaBase + sizeof(s_arena), kOwnedFrameBytes,
                               FrameKind::Reserved) == FrameStatus::InvalidRange,
           "out-of-arena reservation rejected", failures);

    uint64_t unavailableOut = 0xDEADBEEFull;
    s_unmappablePhysical = kArenaBase + kOwnedFrameBytes;
    expect(allocate_task_frame(FrameKind::TaskPrivateData, 10u, &unavailableOut) ==
           FrameStatus::PhysicalMappingUnavailable && unavailableOut == 0u,
           "unavailable backing fails without ownership transfer", failures);
    s_unmappablePhysical = UINT64_MAX;
    expect(query_frame(kArenaBase + kOwnedFrameBytes, &info) == FrameStatus::Ok &&
           info.kind == FrameKind::Free,
           "failed backing leaves the frame free", failures);

    uint64_t frame = 0u;
    expect(allocate_task_frame(FrameKind::TaskPrivateData, 10u, &frame) == FrameStatus::Ok,
           "allocate an owned data frame", failures);
    expect(frame != kArenaBase, "allocator skips kernel-owned frame", failures);
    expect(query_frame(frame, &info) == FrameStatus::Ok &&
           info.kind == FrameKind::TaskPrivateData && info.taskId == 10u && !info.mapped,
           "allocation has one explicit task owner", failures);
    uint8_t* page = static_cast<uint8_t*>(map_physical(nullptr, frame));
    for (uint32_t i = 0; i < kOwnedFrameBytes; ++i) page[i] = 0xA5u;
    expect(release_task_frame(frame, FrameKind::TaskPrivateData, 11u) ==
           FrameStatus::OwnershipMismatch,
           "foreign task cannot release a frame", failures);
    expect(release_task_frame(frame, FrameKind::TaskPrivateData, 10u) == FrameStatus::Ok,
           "owner can release its frame", failures);
    expect(release_task_frame(frame, FrameKind::TaskPrivateData, 10u) == FrameStatus::DoubleRelease,
           "double release is detected", failures);
    uint64_t reused = 0u;
    expect(allocate_task_frame(FrameKind::TaskPrivateData, 12u, &reused) == FrameStatus::Ok,
           "reallocate cleared frame", failures);
    expect(reused == frame, "released frame is reusable", failures);
    page = static_cast<uint8_t*>(map_physical(nullptr, reused));
    bool allZero = true;
    for (uint32_t i = 0; i < kOwnedFrameBytes; ++i) allZero = allZero && page[i] == 0u;
    expect(allZero, "reused frame contents are cleared", failures);
    expect(transfer_frame_ownership(reused, FrameKind::TaskPrivateData,
                                   FrameKind::TaskPrivateCode, 99u) ==
           FrameStatus::OwnershipMismatch,
           "foreign task cannot transfer ownership", failures);
    expect(transfer_frame_ownership(reused, FrameKind::TaskPrivateData,
                                   FrameKind::TaskPrivateCode, 12u) == FrameStatus::Ok,
           "explicit private-owner transfer succeeds", failures);
    expect(release_task_frame(reused, FrameKind::TaskPrivateData, 12u) ==
           FrameStatus::OwnershipMismatch,
           "old owner category cannot release after transfer", failures);
    expect(release_task_frame(reused, FrameKind::TaskPrivateCode, 12u) == FrameStatus::Ok,
           "new owner category can release transferred frame", failures);

    uint64_t allocations[kArenaPages] = {};
    uint32_t allocated = 0u;
    while (allocated < kArenaPages &&
           allocate_task_frame(FrameKind::TaskPrivateData, 77u,
                               &allocations[allocated]) == FrameStatus::Ok) {
        ++allocated;
    }
    uint64_t exhaustedOut = 0xDEADBEEFull;
    expect(allocated == kArenaPages - 3u,
           "all and only free arena frames allocate", failures);
    expect(allocate_task_frame(FrameKind::TaskPrivateData, 77u, &exhaustedOut) ==
           FrameStatus::OutOfFrames && exhaustedOut == 0u,
           "exhaustion is explicit and clears output", failures);
    for (uint32_t i = 0; i < allocated; ++i) {
        expect(release_task_frame(allocations[i], FrameKind::TaskPrivateData, 77u) ==
               FrameStatus::Ok, "exhaustion cleanup releases exact owner", failures);
    }
    FrameAccounting after{};
    get_frame_accounting(&after);
    expect(after.freeFrames == kArenaPages - 3u && after.kernelOwnedFrames == 1u &&
           after.reservedFrames == 1u && after.sharedKernelFrames == 1u,
           "frame accounting returns after exhaustion", failures);
    return *failures == 0u;
}

static bool test_address_spaces(uint32_t* failures)
{
    const AddressSpacePlatform platform = make_platform();
    FrameAccounting baseline{};
    FrameAccounting after{};
    get_frame_accounting(&baseline);

    for (uint32_t repetition = 0; repetition < 24u; ++repetition) {
        DiagnosticFixtureResult result{};
        const uint32_t invalidationsBefore = s_invalidations;
        const AddressSpaceStatus status = run_task_address_space_fixture(
            platform, 100u + repetition, &result);
        expect(status == AddressSpaceStatus::Ok && result.mappingsCreated == 3u,
               "real address-space fixture builds code/data/stack mappings", failures);
        expect(result.kernelMappingStayedSupervisor && result.guardPageStayedUnmapped,
               "fixture preserves supervisor mapping and unmapped guard", failures);
        expect(result.ownershipReturnedToBaseline,
               "fixture teardown restores frame accounting", failures);
        expect(result.invalidationsIssued == 3u,
               "teardown invalidates every user translation", failures);
        expect(s_invalidations - invalidationsBefore == 3u,
               "real invalidation callback ran for each mapped address", failures);
    }

    TaskAddressSpace space{};
    expect(create_task_address_space(&space, 300u, kKernelBase, platform) ==
           AddressSpaceStatus::Ok, "create private page-table root", failures);
    uint64_t* taskRoot = table_at(space.rootPhysicalAddress);
    uint64_t* kernelRoot = table_at(kKernelBase);
    expect(taskRoot && taskRoot[0] == kernelRoot[0],
           "kernel page-table branch is shared without transfer", failures);
    MappingPermissions largeKernelMapping{};
    const uint64_t largeKernelAddress = (2ull << 39) + 0x1234u;
    expect(query_task_mapping(&space, largeKernelAddress, &largeKernelMapping, platform) ==
           AddressSpaceStatus::Ok && largeKernelMapping.present &&
           !largeKernelMapping.userAccessible &&
           largeKernelMapping.physicalAddress == 0x40001234ull,
           "shared supervisor 2 MiB mappings retain effective permissions", failures);

    uint64_t code = 0u;
    uint64_t data = 0u;
    expect(allocate_task_frame(FrameKind::TaskPrivateCode, 300u, &code) == FrameStatus::Ok &&
           allocate_task_frame(FrameKind::TaskPrivateData, 300u, &data) == FrameStatus::Ok,
           "allocate task code and data", failures);
    expect(map_task_frame(&space, kTaskUserCodeAddress, code, platform) == AddressSpaceStatus::Ok,
           "map non-writable executable user code", failures);
    expect(map_task_frame(&space, kTaskUserCodeAddress, data, platform) ==
           AddressSpaceStatus::MappingCollision,
           "duplicate virtual mapping is rejected", failures);
    expect(map_task_frame(&space, kTaskUserDataAddress, data, platform) ==
           AddressSpaceStatus::Ok,
           "map writable non-executable user data", failures);
    expect(release_task_frame(data, FrameKind::TaskPrivateData, 300u) ==
           FrameStatus::FrameMapped,
           "mapped task frame cannot be released early", failures);
    expect(map_task_frame(&space, kTaskUserDataAddress, code, platform) ==
           AddressSpaceStatus::OwnershipMismatch,
           "a task frame cannot be aliased at another address", failures);
    expect(map_task_frame(&space, kTaskUserStackAddress, data, platform) ==
           AddressSpaceStatus::OwnershipMismatch,
           "a mapped frame cannot be aliased at a second user address", failures);
    expect(map_task_frame(&space, kTaskUserDataAddress, 0x10004000u, platform) ==
           AddressSpaceStatus::OwnershipMismatch,
           "kernel-owned frame cannot receive a user alias", failures);
    expect(map_task_frame(&space, 0x0000800000000000ull, data, platform) ==
           AddressSpaceStatus::InvalidAddress,
           "noncanonical user address is rejected", failures);

    MappingPermissions codePermissions{};
    expect(query_task_mapping(&space, kTaskUserCodeAddress, &codePermissions, platform) ==
           AddressSpaceStatus::Ok && codePermissions.userAccessible &&
           !codePermissions.writable && codePermissions.executable,
           "effective code permissions are user read/execute", failures);
    expect(verify_task_access(&space, kTaskUserCodeAddress, UserAccess::Write, platform) ==
           AddressSpaceStatus::AccessDenied,
           "user code write is denied", failures);

    const uint64_t rootEntry = taskRoot[kTaskUserPml4Index];
    uint64_t* pdpt = table_at(rootEntry & 0x000FFFFFFFFFF000ull);
    uint64_t* pd = table_at(pdpt[0] & 0x000FFFFFFFFFF000ull);
    uint64_t* pt = table_at(pd[0] & 0x000FFFFFFFFFF000ull);
    const uint64_t rootSaved = taskRoot[kTaskUserPml4Index];
    taskRoot[kTaskUserPml4Index] &= ~kUser;
    expect(verify_task_access(&space, kTaskUserCodeAddress, UserAccess::Read, platform) ==
           AddressSpaceStatus::AccessDenied,
           "effective U/S permission includes PML4", failures);
    taskRoot[kTaskUserPml4Index] = rootSaved;
    const uint64_t pdptSaved = pdpt[0];
    pdpt[0] &= ~kWritable;
    expect(verify_task_access(&space, kTaskUserDataAddress, UserAccess::Write, platform) ==
           AddressSpaceStatus::AccessDenied,
           "effective writable permission includes PDPT", failures);
    pdpt[0] = pdptSaved;
    const uint64_t pdSaved = pd[0];
    pd[0] |= kNoExecute;
    expect(verify_task_access(&space, kTaskUserCodeAddress, UserAccess::Execute, platform) ==
           AddressSpaceStatus::AccessDenied,
           "effective execute permission includes PDE NX", failures);
    pd[0] = pdSaved;
    pd[0] |= kPageSize;
    MappingPermissions hugePage{};
    expect(query_task_mapping(&space, kTaskUserCodeAddress, &hugePage, platform) ==
           AddressSpaceStatus::UnsupportedConfiguration,
           "unsupported large-page path is rejected", failures);
    pd[0] = pdSaved;
    (void)pt;

    const uint64_t sharedKernelEntry = taskRoot[0];
    s_currentCr3 = space.rootPhysicalAddress;
    expect(destroy_task_address_space(&space, platform) == AddressSpaceStatus::AddressSpaceActive,
           "active address space cannot be torn down", failures);
    s_currentCr3 = kKernelBase;
    expect(destroy_task_address_space(&space, platform) == AddressSpaceStatus::Ok,
           "inactive address space tears down safely", failures);
    expect(kernelRoot[0] == sharedKernelEntry,
           "teardown preserves shared kernel page tables", failures);

    kernelRoot[5] = kKernelBase | kPresent | kUser;
    TaskAddressSpace exposedKernel{};
    expect(create_task_address_space(&exposedKernel, 302u, kKernelBase, platform) ==
           AddressSpaceStatus::KernelMappingNotSupervisor,
           "task root rejects a user-enabled kernel PML4 entry", failures);
    kernelRoot[5] = 0u;
    kernelRoot[kTaskUserPml4Index] = kPresent | kWritable;
    TaskAddressSpace occupiedWindow{};
    expect(create_task_address_space(&occupiedWindow, 303u, kKernelBase, platform) ==
           AddressSpaceStatus::UserWindowAlreadyMapped,
           "task root rejects a preoccupied user window", failures);
    kernelRoot[kTaskUserPml4Index] = 0u;

    TaskAddressSpace invalidationSpace{};
    expect(create_task_address_space(&invalidationSpace, 304u, kKernelBase, platform) ==
           AddressSpaceStatus::Ok,
           "create invalidation rollback fixture", failures);
    uint64_t invalidationCode = 0u;
    expect(allocate_task_frame(FrameKind::TaskPrivateCode, 304u, &invalidationCode) ==
           FrameStatus::Ok &&
           map_task_frame(&invalidationSpace, kTaskUserCodeAddress,
                          invalidationCode, platform) == AddressSpaceStatus::Ok,
           "map invalidation rollback code", failures);
    FrameAccounting beforeInvalidationFailure{};
    get_frame_accounting(&beforeInvalidationFailure);
    s_invalidationFails = true;
    expect(destroy_task_address_space(&invalidationSpace, platform) ==
           AddressSpaceStatus::InvalidationFailure,
           "failed TLB invalidation prevents frame reuse", failures);
    s_invalidationFails = false;
    get_frame_accounting(&after);
    expect(accounting_equal(beforeInvalidationFailure, after),
           "invalidation failure leaves ownership intact", failures);
    expect(destroy_task_address_space(&invalidationSpace, platform) ==
           AddressSpaceStatus::Ok,
           "address space can be reclaimed after invalidation recovery", failures);
    get_frame_accounting(&after);
    expect(accounting_equal(baseline, after),
           "mapping collision and teardown leak no frames", failures);

    s_nxSupported = false;
    TaskAddressSpace unsupported{};
    expect(create_task_address_space(&unsupported, 301u, kKernelBase, platform) ==
           AddressSpaceStatus::UnsupportedConfiguration,
           "unsupported NX configuration fails closed", failures);
    s_nxSupported = true;
    s_tlbSafe = false;
    TaskAddressSpace pcidUnsupported{};
    expect(create_task_address_space(&pcidUnsupported, 305u, kKernelBase, platform) ==
           AddressSpaceStatus::UnsupportedConfiguration,
           "PCID without safe invalidation support fails closed", failures);
    s_tlbSafe = true;

    uint64_t held[kArenaPages] = {};
    uint32_t heldCount = 0u;
    FrameAccounting beforePartial{};
    get_frame_accounting(&beforePartial);
    while (beforePartial.freeFrames - heldCount > 6u) {
        if (allocate_task_frame(FrameKind::TaskPrivateData, 900u,
                                &held[heldCount]) != FrameStatus::Ok) break;
        ++heldCount;
    }
    DiagnosticFixtureResult partial{};
    expect(run_task_address_space_fixture(platform, 901u, &partial) ==
           AddressSpaceStatus::AllocationFailure,
           "intermediate table exhaustion fails fixture", failures);
    expect(partial.ownershipReturnedToBaseline,
           "partial root and page-table construction rolls back", failures);
    for (uint32_t i = 0; i < heldCount; ++i) {
        expect(release_task_frame(held[i], FrameKind::TaskPrivateData, 900u) == FrameStatus::Ok,
               "release allocation pressure frames", failures);
    }
    get_frame_accounting(&after);
    expect(accounting_equal(baseline, after),
           "partial construction leaves no owner metadata behind", failures);
    return *failures == 0u;
}

static bool test_guarded_supervisor_stacks(uint32_t* failures)
{
    const AddressSpacePlatform platform = make_platform();
    FrameAccounting baseline{};
    get_frame_accounting(&baseline);

    TaskAddressSpace space{};
    expect(create_task_address_space(&space, 880u, kKernelBase, platform) ==
           AddressSpaceStatus::Ok,
           "create a task root that shares the kernel mapping branch", failures);
    uint64_t* taskRoot = table_at(space.rootPhysicalAddress);
    uint64_t* kernelRoot = table_at(kKernelBase);
    expect(taskRoot && kernelRoot && taskRoot[0] == kernelRoot[0],
           "task root shares the supervisor-only PML4[0] branch", failures);
    FrameAccounting taskRootBaseline{};
    get_frame_accounting(&taskRootBaseline);

    for (uint32_t repetition = 0u; repetition < 3u; ++repetition) {
        GuardedSupervisorStack stack{};
        expect(reserve_rexx_supervisor_stack(0x52580001u, platform, &stack) ==
               GuardedStackStatus::Ok,
               "reserve a 1 MiB guarded supervisor stack", failures);
        expect(stack.active && stack.ownerId == 0x52580001u &&
               stack.guardBase == kRexxGuardedStackWindowBase &&
               stack.usableBase == stack.guardBase + kSupervisorStackPageBytes &&
               stack.usableBytes == kRexxGuardedStackUsableBytes &&
               stack.usableTop == stack.usableBase + stack.usableBytes &&
               stack.mappedPages == kRexxGuardedStackPages,
               "reservation reports exact guard and usable boundaries", failures);

        MappingPermissions guard{};
        MappingPermissions first{};
        MappingPermissions last{};
        expect(query_task_mapping(&space, stack.guardBase, &guard, platform) ==
               AddressSpaceStatus::MappingNotFound,
               "lower guard remains non-present in a cloned task root", failures);
        expect(query_task_mapping(&space, stack.usableBase, &first, platform) ==
               AddressSpaceStatus::Ok && first.present && !first.userAccessible &&
               first.writable && !first.executable,
               "usable stack mapping is supervisor writable and non-executable", failures);
        expect(query_task_mapping(&space, stack.usableTop - 1u, &last, platform) ==
               AddressSpaceStatus::Ok && last.present && !last.userAccessible &&
               last.writable && !last.executable,
               "top usable page is mapped supervisor-only", failures);
        FrameInfo firstFrame{};
        expect(query_frame(first.pagePhysicalAddress, &firstFrame) == FrameStatus::Ok &&
               firstFrame.kind == FrameKind::KernelSupervisorStack &&
               firstFrame.taskId == stack.ownerId && firstFrame.mapped,
               "mapped stack frame has explicit kernel-stack ownership", failures);

        GuardedSupervisorStack duplicate{};
        expect(reserve_rexx_supervisor_stack(0x52580002u, platform, &duplicate) ==
               GuardedStackStatus::AlreadyActive && !duplicate.active,
               "a second guarded reservation is rejected while the owner is active", failures);

        s_currentCr3 = space.rootPhysicalAddress;
        expect(release_rexx_supervisor_stack(&stack, platform) ==
               GuardedStackStatus::ActiveAddressSpaceMismatch,
               "teardown is rejected under a different active CR3", failures);
        s_currentCr3 = kKernelBase;

        const uint32_t invalidationsBefore = s_invalidations;
        expect(release_rexx_supervisor_stack(&stack, platform) == GuardedStackStatus::Ok,
               "unmap and release after the caller has left the private stack", failures);
        expect(s_invalidations - invalidationsBefore ==
               2u * (kRexxGuardedStackPages + 1u),
               "mapping and teardown invalidate the guard plus every usable page", failures);
        expect(query_task_mapping(&space, kRexxGuardedStackWindowBase, &guard, platform) ==
               AddressSpaceStatus::MappingNotFound &&
               query_task_mapping(&space, kRexxGuardedStackWindowBase +
                   kSupervisorStackPageBytes, &first, platform) ==
                   AddressSpaceStatus::MappingNotFound,
               "guard and stack mappings are absent after teardown", failures);
        expect(!stack.active,
               "successful teardown invalidates the caller's reservation handle", failures);
        FrameAccounting after{};
        get_frame_accounting(&after);
        expect(accounting_equal(taskRootBaseline, after),
               "repeated stack allocation returns every frame to baseline", failures);
    }

    FrameAccounting beforeMappingFailure{};
    get_frame_accounting(&beforeMappingFailure);
    uint64_t firstFreePhysical = 0u;
    for (uint32_t page = 0u; page < kArenaPages; ++page) {
        const uint64_t physical = kArenaBase +
            static_cast<uint64_t>(page) * kOwnedFrameBytes;
        FrameInfo info{};
        if (query_frame(physical, &info) == FrameStatus::Ok &&
            info.kind == FrameKind::Free) {
            firstFreePhysical = physical;
            break;
        }
    }
    expect(firstFreePhysical != 0u,
           "mapping-failure fixture finds a free owned frame", failures);
    s_unmappablePhysical = firstFreePhysical;
    GuardedSupervisorStack mappingFailure{};
    expect(reserve_rexx_supervisor_stack(0x52580005u, platform, &mappingFailure) ==
           GuardedStackStatus::PhysicalMappingUnavailable && !mappingFailure.active,
           "unavailable physical mapping fails before entering the stack", failures);
    s_unmappablePhysical = UINT64_MAX;
    FrameAccounting afterMappingFailure{};
    get_frame_accounting(&afterMappingFailure);
    expect(accounting_equal(beforeMappingFailure, afterMappingFailure),
           "physical mapping failure releases every acquired frame", failures);

    GuardedSupervisorStack invalidationFailure{};
    s_invalidationFails = true;
    const GuardedStackStatus reserveInvalidationStatus =
        reserve_rexx_supervisor_stack(0x52580006u, platform, &invalidationFailure);
    s_invalidationFails = false;
    expect(reserveInvalidationStatus == GuardedStackStatus::TlbInvalidationFailure &&
           invalidationFailure.active,
           "failed map invalidation returns a retryable quarantined handle", failures);
    expect(release_rexx_supervisor_stack(&invalidationFailure, platform) ==
           GuardedStackStatus::Ok,
           "retry after failed map invalidation safely tears down the reservation", failures);
    FrameAccounting afterReserveInvalidationFailure{};
    get_frame_accounting(&afterReserveInvalidationFailure);
    expect(accounting_equal(beforeMappingFailure, afterReserveInvalidationFailure),
           "retryable map invalidation cleanup returns frame accounting to baseline", failures);

    GuardedSupervisorStack releaseInvalidationFailure{};
    expect(reserve_rexx_supervisor_stack(0x52580007u, platform,
                                         &releaseInvalidationFailure) ==
           GuardedStackStatus::Ok,
           "reserve stack for teardown-invalidation retry", failures);
    s_invalidationFails = true;
    expect(release_rexx_supervisor_stack(&releaseInvalidationFailure, platform) ==
           GuardedStackStatus::TlbInvalidationFailure,
           "failed teardown invalidation keeps stack frames quarantined", failures);
    s_invalidationFails = false;
    expect(release_rexx_supervisor_stack(&releaseInvalidationFailure, platform) ==
           GuardedStackStatus::Ok,
           "teardown invalidation failure can be retried without double release", failures);
    FrameAccounting afterReleaseInvalidationFailure{};
    get_frame_accounting(&afterReleaseInvalidationFailure);
    expect(accounting_equal(beforeMappingFailure, afterReleaseInvalidationFailure),
           "teardown retry releases frames exactly once", failures);

    // Exhaust all but fewer than 258 frames. A partial 1 MiB reservation must
    // roll back every acquired stack frame and preserve the existing owner.
    uint64_t held[kArenaPages] = {};
    uint32_t heldCount = 0u;
    while (heldCount < 70u &&
           allocate_task_frame(FrameKind::TaskPrivateData, 881u,
                               &held[heldCount]) == FrameStatus::Ok) {
        ++heldCount;
    }
    FrameAccounting beforePartial{};
    get_frame_accounting(&beforePartial);
    GuardedSupervisorStack partial{};
    expect(reserve_rexx_supervisor_stack(0x52580003u, platform, &partial) ==
           GuardedStackStatus::OutOfFrames && !partial.active,
           "partial frame allocation fails closed when the arena is short", failures);
    FrameAccounting afterPartial{};
    get_frame_accounting(&afterPartial);
    expect(accounting_equal(beforePartial, afterPartial),
           "partial allocation rollback restores frame accounting", failures);
    for (uint32_t i = 0u; i < heldCount; ++i) {
        expect(release_task_frame(held[i], FrameKind::TaskPrivateData, 881u) ==
               FrameStatus::Ok,
               "rollback leaves unrelated frame owners releasable", failures);
    }

    FrameAccounting beforeCollision{};
    get_frame_accounting(&beforeCollision);
    uint64_t* pdpt = table_at(kKernelBase + 0x1000u);
    const uint64_t savedWindowEntry = pdpt[kPdptIndex];
    pdpt[kPdptIndex] = (kKernelBase + 0x5000u) | kPresent | kWritable;
    GuardedSupervisorStack collision{};
    expect(reserve_rexx_supervisor_stack(0x52580004u, platform, &collision) ==
           GuardedStackStatus::VirtualRangeCollision && !collision.active,
           "existing page-table mappings reject the reserved stack window", failures);
    pdpt[kPdptIndex] = savedWindowEntry;
    FrameAccounting afterCollision{};
    get_frame_accounting(&afterCollision);
    expect(accounting_equal(beforeCollision, afterCollision),
           "mapping collision rolls back all stack and table frames", failures);

    expect(destroy_task_address_space(&space, platform) == AddressSpaceStatus::Ok,
           "destroy the task root after guarded-stack tests", failures);
    FrameAccounting final{};
    get_frame_accounting(&final);
    expect(accounting_equal(baseline, final),
           "guarded-stack and task-root fixtures leave no owned frames", failures);
    return *failures == 0u;
}

static void test_protected_task_lifecycle()
{
    using kernel::cpl3_fault_recovery_diagnostic::FaultStage;
    using namespace kernel::protected_task;
    initialize_kernel_page_tables();
    // Model a shared supervisor-only mapping over the host executable's BSS.
    const uint64_t address = reinterpret_cast<uintptr_t>(&gxos_protected_task_kernel_resume_rsp);
    const uint64_t rootIndex = (address >> 39u) & 0x1FFu;
    assert(rootIndex != kTaskUserPml4Index);
    table_at(kKernelBase)[rootIndex] = (kKernelBase + 0x7000u) | kPresent | kWritable;
    table_at(kKernelBase + 0x7000u)[(address >> 30u) & 0x1FFu] =
        (address & ~((1ull << 30u) - 1u)) | kPresent | kWritable | kPageSize;

    FrameAccounting baseline{};
    get_frame_accounting(&baseline);
    const uint32_t initialInvalidations = s_invalidations;
    s_lifecycleTest = true;
    s_nextTaskId = 0x522800u;
    assert(run_cpl3_diagnostic());
    assert(s_nextTaskId == 0x522803u);
    s_nextTaskId = 0x522900u;
    const FaultStage stages[] = {FaultStage::PageFault, FaultStage::InvalidOpcode,
                                 FaultStage::GeneralProtection, FaultStage::RepeatedPageFault};
    for (FaultStage stage : stages) {
        assert(run_cpl3_fault_recovery_diagnostic(stage));
        FrameAccounting after{};
        get_frame_accounting(&after);
        assert(accounting_equal(baseline, after));
    }
    assert(s_nextTaskId == 0x522908u);
    assert(s_invalidations - initialInvalidations == 11u * 3u);
    s_lifecycleTest = false;
}

} // namespace

namespace kernel {
namespace memory {
AddressSpacePlatform amd64_address_space_platform() { return make_platform(); }
}
namespace arch {
namespace amd64 {
uint64_t read_cr3() { return s_currentCr3; }
void write_cr3(uint64_t value) { s_currentCr3 = value; }
void disable_interrupts() {}
void halt() { std::abort(); }
uint8_t inb(uint16_t) { return 0x20u; }
void outb(uint16_t, uint8_t value) { std::fputc(value, stderr); }
}
}
namespace interrupts {
bool set_user_entry_stack(uint64_t, uint64_t bytes)
{
    s_entryStackSet = bytes == 16384u;
    return s_entryStackSet;
}
bool user_selectors_valid() { return true; }
bool user_exit_gate_valid() { return true; }
}
}

extern "C" void gxos_amd64_call_on_lifecycle_stack(void (*entry)(void*), void* context)
{
    assert(s_currentCr3 == kKernelBase && !s_inDispatch);
    entry(context);
}

extern "C" void gxos_amd64_enter_user(uint64_t entry, uint64_t rsp)
{
    using namespace kernel::amd64_protected_task;
    assert(s_entryStackSet && gxos_amd64_protected_task_context_active() == 1u);
    s_entryStackSet = false;
    const uint64_t taskCr3 = s_currentCr3;
    assert(taskCr3 != kKernelBase);
    FrameInfo root{};
    assert(query_frame(taskCr3, &root) == FrameStatus::Ok);
    assert(root.kind == FrameKind::PageTableStorage && root.taskId == s_nextTaskId++);
    if (s_reusedRoot == 0u) s_reusedRoot = taskCr3;
    assert(taskCr3 == s_reusedRoot); // A reused CR3 still has a distinct owner.

    gxos_protected_task_kernel_resume_rsp =
        reinterpret_cast<uintptr_t>(gxos_task_lifecycle_stack_bottom) + 0x808u;
    gxos_protected_task_kernel_resume_rip = reinterpret_cast<uintptr_t>(&gxos_amd64_user_kernel_resume);
    gxos_protected_task_kernel_resume_rflags = 0x202u;
    s_inDispatch = true;

    if (root.taskId >= 0x522900u && (root.taskId & 1u) == 0u) {
        const bool pageFault = root.taskId == 0x522900u || root.taskId == 0x522906u;
        const bool gp = root.taskId == 0x522904u;
        const uint64_t cr2 = pageFault ? kernel::memory::kTaskUserStackGuardAddress : 0u;
        NormalizedFrame frame{};
        frame.vector = pageFault ? 14u : (gp ? 13u : 6u);
        frame.errorCode = pageFault ? 4u : (gp ? 0x40Au : 0u);
        frame.rip = entry + (pageFault ? 10u : 0u);
        frame.cs = kUserCodeSelector;
        frame.rflags = 0x10002u;
        frame.userRsp = rsp;
        frame.userSs = kUserDataSelector;
        assert(gxos_amd64_record_user_fault(&frame, cr2, kKernelBase) == 0u);
        assert(gxos_amd64_record_user_fault(&frame, cr2 + 1u, taskCr3) == 0u);
        assert(s_currentCr3 == taskCr3 && gxos_amd64_protected_task_context_active() == 1u);
        assert(gxos_amd64_record_user_fault(&frame, cr2, taskCr3) == root.taskId);
        assert(gxos_amd64_record_user_fault(&frame, cr2, taskCr3) == 0u);
    } else {
        TaskAddressSpace task{taskCr3, root.taskId, 3u, true};
        MappingPermissions mapping{};
        assert(query_task_mapping(&task, kernel::memory::kTaskUserDataAddress, &mapping,
                                  make_platform()) == AddressSpaceStatus::Ok);
        auto* data = static_cast<uint64_t*>(task_frame_pointer(
            mapping.pagePhysicalAddress, FrameKind::TaskPrivateData, root.taskId));
        assert(data && data[0] == 41u);
        ++data[0];
        data[1] = kUserCodeSelector;
        UserExitFrame frame{};
        frame.rax = kExitRequestOperation;
        frame.rdi = kExitRequestMagic;
        frame.rip = entry + 50u;
        frame.cs = kUserCodeSelector;
        frame.rflags = kUserRflags;
        frame.userRsp = rsp;
        frame.userSs = kUserDataSelector;
        gxos_amd64_user_exit_dispatch(&frame);
    }
    assert(s_currentCr3 == kKernelBase && gxos_amd64_protected_task_context_active() == 0u);
    assert(query_frame(taskCr3, &root) == FrameStatus::Ok && root.kind == FrameKind::PageTableStorage);
    s_inDispatch = false;
}

int main()
{
    uint32_t failures = 0u;
    test_recovery7_exception_entry(&failures);
    set_descriptor(&s_memoryMap[0], 0u, 0u, 256u); // Reserved low memory.
    set_descriptor(&s_memoryMap[1], 1u, kKernelBase, 8u); // Kernel and page tables.
    set_descriptor(&s_memoryMap[2], kEfiLoaderDataMemoryType, kArenaBase, kArenaPages);
    set_descriptor(&s_memoryMap[3], kEfiLoaderDataMemoryType, kMapBufferPhysical, 1u);
    initialize_kernel_page_tables();
    test_boot_page_table_validation(&failures);

    test_invalid_boot_maps(&failures);
    if (failures == 0u) test_frames(&failures);
    if (failures == 0u) test_address_spaces(&failures);
    if (failures == 0u) test_guarded_supervisor_stacks(&failures);
    if (failures == 0u) {
        test_protected_task_lifecycle();
        std::printf("PASS: kernel-owned guarded supervisor stacks, shared supervisor mappings, rollback, and repeated teardown\n");
        std::printf("PASS: bounded frame ownership, rollback, effective AMD64 permissions, shared kernel mappings, and repeated teardown\n");
        std::printf("PASS: protected task publication, exception-time ownership, kernel restore, off-dispatch reaping, and result 42 after each fault\n");
        std::printf("LIMIT: hosted lifecycle and memory code with simulated CPU entry\n");
        return 0;
    }
    std::printf("FAILURES=%u\n", failures);
    return 1;
}
