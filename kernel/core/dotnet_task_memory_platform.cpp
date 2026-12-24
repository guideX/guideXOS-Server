// Kernel glue for the .NET task-memory adapter (RECOVERY3-R3A).
//
// Linked only with TASK_ADDRESS_SPACE_PORT=1. It reads CR3, CR4, CPUID and
// EFER, and it writes only the linked arena below plus INVLPG of private-window
// addresses that were never active. It never writes CR3, CR4 or EFER, never
// edits the live kernel page tables, installs no gate and arms no TSS.RSP0.

#if !defined(GXOS_ENABLE_TASK_ADDRESS_SPACE_PORT)
#error "dotnet_task_memory_platform.cpp is linked only with TASK_ADDRESS_SPACE_PORT=1"
#endif
#if !defined(__x86_64__)
#error "TASK_ADDRESS_SPACE_PORT is AMD64 only"
#endif

#include "include/kernel/dotnet_task_memory.h"
#include "include/kernel/address_space.h"
#include "include/kernel/arch.h"
#include "include/kernel/serial_debug.h"
#include "../../guideXOSBootLoader/guidexOSBootInfo.h"

extern "C" unsigned char __kernel_start[];
extern "C" unsigned char __kernel_end[];

namespace kernel {
namespace memory {
namespace dotnet_task_memory {
namespace {

static const uint32_t kIa32Efer = 0xC0000080u;
static const uint64_t kEferNxEnable = 1ull << 11;
static const uint64_t kCr4Pcide = 1ull << 17;
static const uint64_t kRflagsInterrupt = 1ull << 9;
static const uint32_t kFixtureCycles = 4u;
static const uint32_t kLifecycleCycles = 4u; // RECOVERY3-R3B1

// The arena is part of the kernel image: one EfiLoaderData allocation, mapped
// linearly at __kernel_start by the bootloader and absent from the general
// frame ledger. validate_arena_layout() proves each of these on this boot.
alignas(4096) static uint8_t s_taskArena[kPortArenaFrames * kArenaPageBytes];
static ProtectedRange s_protectedRanges[kMaxProtectedRanges];

static const uint64_t* identity_table(void*, uint64_t physicalAddress)
{
    // The same identity assumption address_space.cpp makes for CR3 and the
    // bootloader tables; validate_arena_layout() refuses tables whose identity
    // address the kernel image overlays.
    return reinterpret_cast<const uint64_t*>(static_cast<uintptr_t>(physicalAddress));
}

static bool in_general_allocator(void*, uint64_t physicalAddress)
{
    return address_space::frameIndexForPhysical(physicalAddress) != UINT64_MAX;
}

static uint64_t current_cr3(void*)
{
    return arch::amd64::read_cr3();
}

static void cpuid(uint32_t leaf, uint32_t* eax, uint32_t* edx)
{
    uint32_t a = leaf, b = 0u, c = 0u, d = 0u;
    asm volatile("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
    *eax = a;
    *edx = d;
}

// Read-only: NX must already be enabled (by firmware, as the runtime VM layer
// relies on today). Enabling EFER.NXE is a live CPU change left to guest work.
static bool nx_already_enabled(void*)
{
    uint32_t eax = 0u, edx = 0u;
    cpuid(0x80000000u, &eax, &edx);
    if (eax < 0x80000001u) return false;
    cpuid(0x80000001u, &eax, &edx);
    if ((edx & (1u << 20)) == 0u) return false;
    return (arch::amd64::read_msr(kIa32Efer) & kEferNxEnable) != 0u;
}

static bool supports_safe_tlb_invalidation(void*)
{
    return (arch::amd64::read_cr4() & kCr4Pcide) == 0u;
}

static bool invalidate_page(void*, uint64_t virtualAddress)
{
    asm volatile("invlpg (%0)" : : "r"(virtualAddress) : "memory");
    return true;
}

static uint64_t enter_critical_section(void*)
{
    uint64_t flags = 0u;
    asm volatile("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    return flags;
}

static void leave_critical_section(void*, uint64_t savedFlags)
{
    if ((savedFlags & kRflagsInterrupt) != 0u) asm volatile("sti" : : : "memory");
}

static AddressSpacePlatform make_platform()
{
    AddressSpacePlatform platform{};
    platform.mapPhysicalAddress = &map_arena_or_kernel_root;
    platform.readCurrentCr3 = &current_cr3;
    platform.ensureNxEnabled = &nx_already_enabled;
    platform.supportsSafeTlbInvalidation = &supports_safe_tlb_invalidation;
    platform.invalidatePage = &invalidate_page;
    platform.enterCriticalSection = &enter_critical_section;
    platform.leaveCriticalSection = &leave_critical_section;
    return platform;
}

static void report_disabled(const char* stage, const char* reason)
{
    serial::puts("[TASK-MEMORY] port=disabled stage=");
    serial::puts(stage);
    serial::puts(" reason=");
    serial::puts(reason);
    serial::puts(" cr3-loaded=no cpl3=disabled\n");
}

static uint32_t add_range(uint32_t count, uint64_t base, uint64_t bytes)
{
    if (bytes == 0u || count >= kMaxProtectedRanges) return count;
    s_protectedRanges[count].base = base;
    s_protectedRanges[count].bytes = bytes;
    return count + 1u;
}

} // namespace

bool initialize_task_memory_port(const void* bootInfoPointer)
{
    const guideXOS::BootInfo* bootInfo = static_cast<const guideXOS::BootInfo*>(bootInfoPointer);
    if (!bootInfo || !address_space::isInitialized()) {
        report_disabled("ledger", "frame-ledger-unavailable");
        return false;
    }
    if (bootInfo->MemoryMap == 0u || bootInfo->MemoryMapEntryCount == 0u ||
        bootInfo->MemoryMapDescriptorSize == 0u ||
        bootInfo->MemoryMapEntryCount > UINT64_MAX / bootInfo->MemoryMapDescriptorSize) {
        report_disabled("bootinfo", "memory-map-invalid");
        return false;
    }

    uint32_t count = 0u;
    count = add_range(count, 0u, 0x100000u); // legacy low memory
    count = add_range(count, reinterpret_cast<uintptr_t>(bootInfo), kArenaPageBytes);
    count = add_range(count, bootInfo->MemoryMap,
                      bootInfo->MemoryMapEntryCount * bootInfo->MemoryMapDescriptorSize);
    if (bootInfo->PhysicalFrameMetadataPages <= UINT64_MAX / kArenaPageBytes) {
        count = add_range(count, bootInfo->PhysicalFrameMetadataBase,
                          bootInfo->PhysicalFrameMetadataPages * kArenaPageBytes);
    }
    count = add_range(count, bootInfo->RamdiskBase, bootInfo->RamdiskSize);
    count = add_range(count, bootInfo->FramebufferBase, bootInfo->FramebufferSize);

    ArenaLayoutInput input{};
    input.kernelVirtualStart = reinterpret_cast<uintptr_t>(__kernel_start);
    input.kernelVirtualEnd = reinterpret_cast<uintptr_t>(__kernel_end);
    input.kernelPhysicalBase = bootInfo->KernelPhysicalBase;
    input.arenaVirtualBase = reinterpret_cast<uintptr_t>(s_taskArena);
    input.arenaBytes = sizeof(s_taskArena);
    input.accessWindowBase = address_space::physicalAccessWindowBase();
    input.accessWindowEnd = input.accessWindowBase + address_space::physicalAccessWindowBytes();
    input.protectedRanges = s_protectedRanges;
    input.protectedRangeCount = count;
    input.kernelRootPhysical = arch::amd64::read_cr3() & kPageTableAddressMask;
    input.readTable = &identity_table;
    input.inGeneralAllocator = &in_general_allocator;
    input.context = nullptr;

    TaskMemoryEnvironment environment{};
    const LayoutFault fault = validate_arena_layout(input, &environment.layout);
    if (fault != LayoutFault::None) {
        report_disabled("layout", layout_fault_name(fault));
        return false;
    }
    environment.memoryMapBytes = reinterpret_cast<const void*>(
        static_cast<uintptr_t>(bootInfo->MemoryMap));
    environment.memoryMapPhysicalAddress = bootInfo->MemoryMap;
    environment.memoryMapEntryCount = bootInfo->MemoryMapEntryCount;
    environment.memoryMapDescriptorSize = bootInfo->MemoryMapDescriptorSize;
    environment.platform = make_platform();

    const TaskMemoryStatus status = initialize_task_memory(environment);
    if (status != TaskMemoryStatus::Ok) {
        TaskMemoryDiagnostics diagnostics{};
        get_task_memory_diagnostics(&diagnostics);
        report_disabled(task_memory_status_name(status),
                        frame_status_name(diagnostics.lastFrameStatus));
        return false;
    }

    TaskMemoryFixtureReport report{};
    const TaskMemoryStatus fixture = run_task_memory_fixture(kFixtureCycles, &report);
    if (fixture != TaskMemoryStatus::Ok) {
        TaskMemoryDiagnostics diagnostics{};
        get_task_memory_diagnostics(&diagnostics);
        serial::puts("[TASK-MEMORY] fixture=failed status=");
        serial::puts(task_memory_status_name(fixture));
        serial::puts(" address-space=");
        serial::puts(address_space_status_name(diagnostics.lastAddressStatus));
        serial::puts(" cr3-loaded=no cpl3=disabled\n");
        return false;
    }

    // RECOVERY3-R3B1: allocation, ownership, contents, reclamation, reuse,
    // stale refusal and budget, across kLifecycleCycles A/B generations with
    // a sentinel task live throughout. Kernel-side writes only; no CR3 load.
    TaskLifecycleReport lifecycle{};
    const TaskMemoryStatus life = run_task_lifecycle_fixture(kLifecycleCycles, &lifecycle);
    serial::puts("[TASK-MEMORY-R3B1] lifecycle=");
    serial::puts(life == TaskMemoryStatus::Ok ? "pass" : "fail");
    serial::puts(" status=");
    serial::puts(task_memory_status_name(life));
    serial::puts(" cycles=0x");
    serial::put_hex32(lifecycle.cyclesCompleted);
    serial::puts(" failed-cycle=0x");
    serial::put_hex32(lifecycle.failedCycle);
    serial::puts(" failed-check=0x");
    serial::put_hex32(lifecycle.failedCheck);
    serial::puts(" task-a=0x");
    serial::put_hex32(lifecycle.firstTaskA);
    serial::puts(" task-b=0x");
    serial::put_hex32(lifecycle.firstTaskB);
    serial::puts(" sentinel=0x");
    serial::put_hex32(lifecycle.sentinelTask);
    serial::puts("\n[TASK-MEMORY-R3B1] ownership=");
    serial::puts(lifecycle.ownershipVerified ? "verified" : "unverified");
    serial::puts(" contents=");
    serial::puts(lifecycle.contentsVerified ? "verified" : "unverified");
    serial::puts(" pattern-words=0x");
    serial::put_hex32(lifecycle.patternWordsVerified);
    serial::puts(" quiesced=");
    serial::puts(lifecycle.quiescedBeforeReclaim ? "root-inactive" : "unverified");
    serial::puts(" reclaimed=");
    serial::puts(lifecycle.reclaimed ? "free-and-zero" : "unverified");
    serial::puts(" scrubbed-frames=0x");
    serial::put_hex32(lifecycle.reclaimedFramesScrubbed);
    serial::puts(" reused-by-b=0x");
    serial::put_hex32(lifecycle.framesReusedByB);
    serial::puts("\n[TASK-MEMORY-R3B1] stale=");
    serial::puts(lifecycle.staleRejected ? "rejected" : "unverified");
    serial::puts(" stale-refusals=0x");
    serial::put_hex32(lifecycle.staleRefusals);
    serial::puts(" budget=");
    serial::puts(lifecycle.budgetEnforced ? "enforced" : "unverified");
    serial::puts(" budget-frames=0x");
    serial::put_hex32(lifecycle.budgetFrames);
    serial::puts(" budget-filled=0x");
    serial::put_hex32(lifecycle.budgetFilledFrames);
    serial::puts(" incomplete-startup=");
    serial::puts(lifecycle.incompleteStartupReclaimed ? "reclaimed" : "unverified");
    serial::puts(" sentinel=");
    serial::puts(lifecycle.sentinelIntact ? "intact" : "damaged");
    serial::puts(" accounting=");
    serial::puts(lifecycle.accountingReturnedToBaseline ? "baseline" : "drift");
    serial::puts(" kernel-root=");
    serial::puts(lifecycle.kernelRootUnchanged ? "unchanged" : "changed");
    serial::puts(" isolation=software-walk cr3-loaded=no cpl3=disabled\n");
    if (life != TaskMemoryStatus::Ok) return false;

    serial::puts("[TASK-MEMORY] port=ready arena-virtual=0x");
    serial::put_hex64(environment.layout.virtualBase);
    serial::puts(" arena-physical=0x");
    serial::put_hex64(environment.layout.physicalBase);
    serial::puts(" frames=0x");
    serial::put_hex32(environment.layout.frames);
    serial::puts(" tables-checked=0x");
    serial::put_hex32(environment.layout.tablePagesChecked);
    serial::puts(" fixture-cycles=0x");
    serial::put_hex32(report.cyclesCompleted);
    serial::puts(" kernel-root=unchanged cr3-loaded=no cpl3=disabled user-execution=none\n");
    return true;
}

// RECOVERY3-R3B2. 'context=kernel-trusted' is a statement of fact: managed
// code runs in ring 0 on the kernel root through the supervisor alias of
// task-owned frames. Ownership is enforced in software, not by hardware.
void report_task_arena_begin(TaskMemoryStatus status, const TaskArenaSession& session)
{
    serial::puts("[TASK-ARENA-R3B2] begin=");
    serial::puts(status == TaskMemoryStatus::Ok ? "pass" : "fail");
    serial::puts(" status=");
    serial::puts(task_memory_status_name(status));
    serial::puts(" task-a=0x");
    serial::put_hex32(session.taskAId);
    serial::puts(" slot=0x");
    serial::put_hex32(session.taskA.slot);
    serial::puts(" generation=0x");
    serial::put_hex32(session.taskA.generation);
    serial::puts(" sentinel=0x");
    serial::put_hex32(session.sentinelTask);
    serial::puts(" owned-frames=0x");
    serial::put_hex32(session.ownedFrames);
    serial::puts(" budget-frames=0x");
    serial::put_hex32(session.budgetFrames);
    serial::puts("\n[TASK-ARENA-R3B2] arena-base=0x");
    serial::put_hex64(session.arena.kernelVirtualBase);
    serial::puts(" task-virtual=0x");
    serial::put_hex64(session.arena.taskVirtualBase);
    serial::puts(" physical=0x");
    serial::put_hex64(session.arena.physicalBase);
    serial::puts(" bytes=0x");
    serial::put_hex64(session.arena.bytes);
    serial::puts(" frames=0x");
    serial::put_hex32(session.arena.pageCount);
    serial::puts(" alignment=0x");
    serial::put_hex32(session.arena.alignment);
    serial::puts(" lease=0x");
    serial::put_hex32(session.arena.lease);
    serial::puts(status == TaskMemoryStatus::Ok
        ? " ownership=verified zeroed=verified state=bound\n"
        : " ownership=unverified zeroed=unverified state=none\n");
}

void report_task_arena_finish(const TaskArenaSession& session,
                              const TaskArenaExecution& execution,
                              const TaskArenaSessionReport& report)
{
    serial::puts("[TASK-ARENA-R3B2] managed-return=0x");
    serial::put_hex32(static_cast<uint32_t>(execution.managedReturn));
    serial::puts(" returned=");
    serial::puts(execution.managedReturned ? "yes" : "no");
    serial::puts(" transition-frames=");
    serial::puts(execution.transitionFramesBalanced ? "balanced" : "live");
    serial::puts(" cursor=0x");
    serial::put_hex64(execution.allocationCursor);
    serial::puts(" limit=0x");
    serial::put_hex64(execution.allocationLimit);
    serial::puts(" managed=");
    serial::puts(report.managedVerified ? "verified" : "unverified");
    serial::puts(" objects=0x");
    serial::put_hex32(report.objectsVerified);
    serial::puts(" consumed=0x");
    serial::put_hex32(report.consumedBytes);
    serial::puts(" checksum=0x");
    serial::put_hex32(report.checksum);
    serial::puts(" context=kernel-trusted\n[TASK-ARENA-R3B2] teardown references=0x");
    serial::put_hex32(execution.outstandingReferences);
    serial::puts(" runtime-shutdown=unsupported unbind=");
    serial::puts(task_memory_status_name(report.unbindDecision));
    serial::puts(" destroy=");
    serial::puts(task_memory_status_name(report.destroyDecision));
    serial::puts(" managed-arena=");
    serial::puts(report.arenaReclaimed ? "reclaimed"
        : report.arenaRetained ? "retained" : "unverified");
    serial::puts(" retained-frames=0x");
    serial::put_hex32(report.retainedFrames);
    serial::puts("\n[TASK-ARENA-R3B2] native-task=0x");
    serial::put_hex32(report.nativeTask);
    serial::puts(" native-arena=");
    serial::puts(report.nativeArenaReclaimed ? "reclaimed-free-and-zero" : "unverified");
    serial::puts(" task-b=0x");
    serial::put_hex32(report.taskB);
    serial::puts(" b-arena=");
    serial::puts(report.taskBFresh ? "fresh-and-zero" : "unverified");
    serial::puts(" reused-by-b=0x");
    serial::put_hex32(report.framesReusedByB);
    serial::puts(" b-managed-execution=none stale-refusals=0x");
    serial::put_hex32(report.staleRefusals);
    serial::puts(" budget=");
    serial::puts(report.budgetEnforced ? "enforced" : "unverified");
    serial::puts(" sentinel=");
    serial::puts(report.sentinelIntact ? "intact" : "damaged");
    serial::puts(" kernel-root=");
    serial::puts(report.kernelRootUnchanged ? "unchanged" : "changed");
    serial::puts("\n[TASK-ARENA-R3B2] session=");
    serial::puts(report.status == TaskMemoryStatus::Ok ? "pass" : "fail");
    serial::puts(" status=");
    serial::puts(task_memory_status_name(report.status));
    serial::puts(" failed-check=0x");
    serial::put_hex32(report.failedCheck);
    serial::puts(" task-a=0x");
    serial::put_hex32(session.taskAId);
    serial::puts(" isolation=software-ownership cr3-loaded=no cpl3=disabled\n");
}

} // namespace dotnet_task_memory

// Main's task_address_space.h declares this; .NET supplies its own bound
// platform so a future protected_task.cpp port can call it unchanged.
AddressSpacePlatform amd64_address_space_platform()
{
    const AddressSpacePlatform* platform = dotnet_task_memory::task_memory_platform();
    return platform ? *platform : AddressSpacePlatform{};
}

} // namespace memory
} // namespace kernel
