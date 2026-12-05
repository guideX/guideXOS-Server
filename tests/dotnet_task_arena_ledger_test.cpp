// RECOVERY3-R3A hosted regression: the task arena against the real .NET
// general frame ledger (kernel/core/address_space.cpp, unmodified).
//
// The ledger enrolls only UEFI boot-services and conventional ranges. The
// kernel image, and therefore the arena inside it, is EfiLoaderData. This test
// drives the production ledger with a synthetic firmware map and proves that
// no general-allocator path can return, release or claim an arena frame, and
// that the adapter's layout check rejects an arena the ledger does enroll.
// Host addresses stand in for physical ones; no frame is dereferenced except
// the metadata block and the empty CR3 page.

#include <cstdio>
#include <cstdint>
#include <cstring>

#include "../kernel/core/include/kernel/address_space.h"
#include "../kernel/core/include/kernel/dotnet_task_memory.h"
#include "../guideXOSBootLoader/guidexOSBootInfo.h"

using namespace kernel::memory;
namespace as = kernel::memory::address_space;
namespace dtm = kernel::memory::dotnet_task_memory;

// The linked kernel range used by reserveCurrentKernelImage().
asm(".data\n.balign 4096\n.globl __kernel_start\n__kernel_start:\n.space 16384\n"
    ".globl __kernel_end\n__kernel_end:\n.byte 0\n.text\n");

alignas(4096) static uint64_t s_emptyRoot[512];
static uint64_t s_cr0 = 0u;

namespace kernel { namespace arch { namespace amd64 {
uint64_t read_cr0() { return s_cr0; }
void write_cr0(uint64_t value) { s_cr0 = value; }
uint64_t read_cr3() { return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(s_emptyRoot)); }
}}}

namespace {

static const uint64_t kPage = 4096u;
static const uint64_t kKernelPhys = 0x30000000ull;
static const uint32_t kKernelPages = 1024u;
static const uint64_t kConventional = 0x40000000ull;
static const uint32_t kConventionalPages = 512u;
static const uint64_t kBootServices = 0x48000000ull;
static const uint32_t kBootServicesPages = 256u;
static const uint64_t kArenaPhys = kKernelPhys + 256u * kPage;
static const uint32_t kArenaFrames = 512u;
static const uint32_t kStride = 48u;

alignas(8) static uint8_t s_map[8 * kStride];
alignas(4096) static uint8_t s_metadata[2 * 4096];
static guideXOS::BootInfo s_bootInfo;
static uint32_t s_checks = 0u;
static uint32_t s_failures = 0u;

static void expect(bool condition, const char* label)
{
    ++s_checks;
    if (!condition) {
        std::printf("FAIL: %s\n", label);
        ++s_failures;
    }
}

static void put(uint32_t index, uint32_t type, uint64_t base, uint64_t pages)
{
    uint8_t* raw = &s_map[index * kStride];
    std::memset(raw, 0, kStride);
    std::memcpy(raw, &type, 4);
    std::memcpy(raw + 8, &base, 8);
    std::memcpy(raw + 24, &pages, 8);
}

static uint32_t build_map(uint32_t kernelType, bool overlapLastArenaFrame)
{
    std::memset(s_map, 0, sizeof(s_map));
    uint32_t n = 0u;
    put(n++, 0u, 0u, 256u);                                  // reserved low memory
    put(n++, 7u, kConventional, kConventionalPages);        // conventional
    put(n++, 4u, kBootServices, kBootServicesPages);        // boot-services data
    put(n++, kernelType, kKernelPhys, kKernelPages);        // kernel image
    put(n++, 2u, 0x10000000ull, 32u);                       // bootloader page tables
    put(n++, 5u, 0xE0000000ull, 16u);                       // runtime services code
    if (overlapLastArenaFrame) {
        put(n++, 7u, kArenaPhys + (kArenaFrames - 1u) * kPage, 1u);
    }
    return n;
}

static void boot(uint32_t kernelType, bool overlapLastArenaFrame)
{
    as::destroyCurrent();
    std::memset(&s_bootInfo, 0, sizeof(s_bootInfo));
    s_bootInfo.MemoryMap = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(s_map));
    s_bootInfo.MemoryMapEntryCount = build_map(kernelType, overlapLastArenaFrame);
    s_bootInfo.MemoryMapDescriptorSize = kStride;
    s_bootInfo.KernelPhysicalBase = kKernelPhys;
    s_bootInfo.PhysicalFrameMetadataBase = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(s_metadata));
    s_bootInfo.PhysicalFrameMetadataPages = 2u;
}

static bool in_ledger(void*, uint64_t physical)
{
    return as::frameIndexForPhysical(physical) != UINT64_MAX;
}

static const uint64_t* no_tables(void*, uint64_t) { return nullptr; }

static dtm::LayoutFault validate_with_ledger()
{
    dtm::ArenaLayoutInput input{};
    // Only the ledger stage matters here; the simulated image range keeps the
    // geometry checks satisfied and the later page-table stage unreadable.
    input.kernelVirtualStart = 0x100000ull;
    input.kernelVirtualEnd = 0x100000ull + kKernelPages * kPage;
    input.kernelPhysicalBase = kKernelPhys;
    input.arenaVirtualBase = 0x100000ull + 256u * kPage;
    input.arenaBytes = kArenaFrames * kPage;
    input.accessWindowBase = as::physicalAccessWindowBase();
    input.accessWindowEnd = as::physicalAccessWindowBase() + as::physicalAccessWindowBytes();
    input.kernelRootPhysical = 0x10000000ull;
    input.readTable = &no_tables;
    input.inGeneralAllocator = &in_ledger;
    dtm::ArenaLayout layout{};
    return dtm::validate_arena_layout(input, &layout);
}

static bool in_arena(uint64_t physical)
{
    return physical >= kArenaPhys && physical < kArenaPhys + kArenaFrames * kPage;
}

static bool in_kernel(uint64_t physical)
{
    return physical >= kKernelPhys && physical < kKernelPhys + kKernelPages * kPage;
}

static void drain(as::FrameOwner owner, const char* label)
{
    static uint64_t frames[kConventionalPages + kBootServicesPages + 8u];
    uint32_t count = 0u;
    bool outside = true;
    for (;;) {
        const uint64_t frame = as::allocateFrame(owner);
        if (frame == 0u) break;
        if (count >= sizeof(frames) / sizeof(frames[0])) { outside = false; break; }
        outside = outside && !in_kernel(frame);
        frames[count++] = frame;
    }
    std::printf("  drain %s frames=%u\n", label, count);
    expect(count == kConventionalPages + kBootServicesPages, "ledger hands out exactly its usable frames");
    expect(outside, "no general allocation lands in the kernel image or arena");
    for (uint32_t i = 0; i < count; ++i) {
        expect(as::releaseFrame(frames[i], owner, as::FrameReleaseReason::Other), "release drained frame");
    }
}

} // namespace

int main()
{
    boot(2u, false);
    expect(as::initialize(&s_bootInfo), "ledger initializes from the synthetic map");
    const as::FrameAccounting initial = as::accounting();
    expect(initial.totalKnownFrames == kConventionalPages + kBootServicesPages,
           "ledger enrolls conventional and boot-services frames only");
    bool excluded = true;
    for (uint32_t i = 0; i < kKernelPages; ++i) {
        excluded = excluded && as::frameIndexForPhysical(kKernelPhys + i * kPage) == UINT64_MAX;
    }
    expect(excluded, "every kernel-image (and arena) frame is outside the ledger");
    expect(validate_with_ledger() == dtm::LayoutFault::PageTableUnreadable,
           "layout passes the real ledger check (stops at the simulated tables)");

    drain(as::FrameOwner::VmRegion, "vm-region");
    drain(as::FrameOwner::PageTable, "page-table");
    drain(as::FrameOwner::Kernel, "kernel");
    bool refused = true;
    const as::FrameOwner owners[3] = {as::FrameOwner::VmRegion, as::FrameOwner::PageTable,
                                      as::FrameOwner::Kernel};
    for (uint32_t i = 0; i < kArenaFrames; i += 37u) {
        for (uint32_t o = 0; o < 3u; ++o) {
            refused = refused && !as::releaseFrame(kArenaPhys + i * kPage, owners[o],
                                                   as::FrameReleaseReason::Release);
        }
    }
    expect(refused, "ledger refuses to release any arena frame under any owner");
    expect(!as::zeroFrame(kArenaPhys), "ledger refuses to zero an arena frame");
    expect(as::reserveCurrentKernelImage(), "kernel-image claim succeeds");
    const as::FrameAccounting afterClaim = as::accounting();
    expect(afterClaim.kernelOwnedFrames == 0u && afterClaim.allocatedFrames == 0u,
           "kernel-image claim does not touch the LoaderData image or arena");
    expect(in_arena(kArenaPhys) && as::frameIndexForPhysical(kArenaPhys) == UINT64_MAX,
           "arena still outside the ledger after the claim");

    boot(7u, false);
    expect(as::initialize(&s_bootInfo), "ledger re-initializes with a conventional kernel range");
    expect(as::frameIndexForPhysical(kArenaPhys) != UINT64_MAX, "a mis-typed image is enrolled");
    expect(validate_with_ledger() == dtm::LayoutFault::ArenaInGeneralAllocator,
           "layout rejects an arena the ledger can hand out");

    boot(4u, false);
    expect(as::initialize(&s_bootInfo), "ledger re-initializes with a boot-services kernel range");
    expect(validate_with_ledger() == dtm::LayoutFault::ArenaInGeneralAllocator,
           "layout rejects an arena typed boot-services data");

    boot(2u, true);
    expect(as::initialize(&s_bootInfo), "ledger re-initializes with one overlapping conventional frame");
    expect(validate_with_ledger() == dtm::LayoutFault::ArenaInGeneralAllocator,
           "layout rejects an arena with a single enrolled frame");

    std::printf("DOTNET_TASK_ARENA_LEDGER checks=%u failures=%u\n", s_checks, s_failures);
    return s_failures == 0u ? 0 : 1;
}
