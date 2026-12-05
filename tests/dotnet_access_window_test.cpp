// RECOVERY3-R3A1 hosted regression: the .NET physical-access window.
//
// address_space.cpp reaches physical frames by rewriting the leaf PTEs of a
// small kernel virtual window. The window used to be the fixed range
// 0x07F00000, which the grown kernel image placed inside the runtime VM's
// region table. It is now a dedicated page-aligned block of the image.
//
// This test runs the unmodified address_space.cpp against simulated 4-level
// tables (host addresses stand in for physical ones) and proves that a frame
// access rewrites exactly the leaf PTE of the dedicated block's slot, and no
// other entry. Host paging is not affected: the window block is ordinary host
// memory and the simulated PTE only records what the kernel would install.
// The privileged INVLPG is stepped over by a vectored exception handler.

#include <windows.h>

#include <cstdio>
#include <cstdint>
#include <cstring>

#include "../kernel/core/include/kernel/address_space.h"
#include "../guideXOSBootLoader/guidexOSBootInfo.h"

namespace as = kernel::memory::address_space;

alignas(4096) static uint64_t s_pml4[512];
alignas(4096) static uint64_t s_pdpt[512];
alignas(4096) static uint64_t s_pd[512];
alignas(4096) static uint64_t s_pt[512];
static uint64_t s_cr0 = 0u;

asm(".data\n.balign 4096\n.globl __kernel_start\n__kernel_start:\n.space 16384\n"
    ".globl __kernel_end\n__kernel_end:\n.byte 0\n.text\n");

namespace kernel { namespace arch { namespace amd64 {
uint64_t read_cr0() { return s_cr0; }
void write_cr0(uint64_t value) { s_cr0 = value; }
uint64_t read_cr3() { return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(s_pml4)); }
}}}

namespace {

static const uint64_t kPage = 4096u;
static const uint64_t kP = 1u, kW = 2u, kPs = 1u << 7;
static const uint64_t kConventional = 0x40000000ull;
static const uint32_t kConventionalPages = 64u;
static const uint32_t kStride = 48u;
static uint32_t s_checks = 0u, s_failures = 0u;
static uint32_t s_invlpgSkipped = 0u;
static uintptr_t s_lastInvlpgTarget = 0u;

alignas(8) static uint8_t s_map[4 * kStride];
alignas(4096) static uint8_t s_metadata[4096];
static guideXOS::BootInfo s_bootInfo;

static void expect(bool condition, const char* label)
{
    ++s_checks;
    if (!condition) { std::printf("FAIL: %s\n", label); ++s_failures; }
}

static uint64_t phys(const void* p) { return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(p)); }

// Steps over "invlpg (%reg)" (0F 01 /7, mod=00, optional REX).
static LONG CALLBACK skip_invlpg(EXCEPTION_POINTERS* info)
{
    if (info->ExceptionRecord->ExceptionCode != EXCEPTION_PRIV_INSTRUCTION) return EXCEPTION_CONTINUE_SEARCH;
    const uint8_t* ip = reinterpret_cast<const uint8_t*>(info->ContextRecord->Rip);
    uint32_t n = 0u;
    uint8_t rex = 0u;
    if ((ip[0] & 0xF0u) == 0x40u) { rex = ip[0]; n = 1u; }
    if (ip[n] != 0x0Fu || ip[n + 1u] != 0x01u) return EXCEPTION_CONTINUE_SEARCH;
    const uint8_t modrm = ip[n + 2u];
    const uint32_t mod = modrm >> 6, reg = (modrm >> 3) & 7u, rm = modrm & 7u;
    if (mod != 0u || reg != 7u || rm == 4u || rm == 5u) return EXCEPTION_CONTINUE_SEARCH;
    const DWORD64* regs = &info->ContextRecord->Rax; // Rax, Rcx, Rdx, Rbx, Rsp, Rbp, Rsi, Rdi, R8..R15
    s_lastInvlpgTarget = static_cast<uintptr_t>(regs[rm + ((rex & 1u) ? 8u : 0u)]);
    info->ContextRecord->Rip += n + 3u;
    ++s_invlpgSkipped;
    return EXCEPTION_CONTINUE_EXECUTION;
}

static void put(uint32_t index, uint32_t type, uint64_t base, uint64_t pages)
{
    uint8_t* raw = &s_map[index * kStride];
    std::memset(raw, 0, kStride);
    std::memcpy(raw, &type, 4);
    std::memcpy(raw + 8, &base, 8);
    std::memcpy(raw + 24, &pages, 8);
}

static uint32_t idx(uintptr_t va, int shift) { return static_cast<uint32_t>((va >> shift) & 0x1FFu); }

} // namespace

int main()
{
    AddVectoredExceptionHandler(1, &skip_invlpg);

    const uintptr_t base = as::physicalAccessWindowBase();
    const uint64_t bytes = as::physicalAccessWindowBytes();
    std::printf("WINDOW base=0x%llx bytes=0x%llx\n", static_cast<unsigned long long>(base),
                static_cast<unsigned long long>(bytes));
    expect(base != 0u && (base % kPage) == 0u, "window is page aligned");
    expect(bytes == 8u * kPage, "window has eight slots");
    expect(base + bytes <= 0x07F00000u || base >= 0x08000000u || base > 0xFFFFFFFFu,
           "window is a linked block, not the fixed 0x07F00000 range");
    expect(idx(base, 21) == idx(base + bytes - 1u, 21), "window shares one page table (simulation precondition)");

    // Simulated tables reach exactly the window's page table.
    s_pml4[idx(base, 39)] = phys(s_pdpt) | kP | kW;
    s_pdpt[idx(base, 30)] = phys(s_pd) | kP | kW;
    s_pd[idx(base, 21)] = phys(s_pt) | kP | kW;
    const uint64_t sentinel = 0x00ABC000ull | kP;
    for (uint32_t i = 0; i < 512u; ++i) s_pt[i] = sentinel + i * kPage;
    uint64_t before[512];
    std::memcpy(before, s_pt, sizeof(before));

    std::memset(&s_bootInfo, 0, sizeof(s_bootInfo));
    put(0, 7u, kConventional, kConventionalPages);
    put(1, 2u, 0x30000000ull, 256u);
    s_bootInfo.MemoryMap = phys(s_map);
    s_bootInfo.MemoryMapEntryCount = 2u;
    s_bootInfo.MemoryMapDescriptorSize = kStride;
    s_bootInfo.KernelPhysicalBase = 0x30000000ull;
    s_bootInfo.PhysicalFrameMetadataBase = phys(s_metadata);
    s_bootInfo.PhysicalFrameMetadataPages = 1u;
    expect(as::initialize(&s_bootInfo), "ledger initializes");

    const uint32_t dataSlot = 7u;
    const uintptr_t slotVa = base + dataSlot * kPage;
    const uint64_t frame = kConventional + 5u * kPage;
    std::memset(reinterpret_cast<void*>(slotVa), 0x5A, kPage);
    const uint32_t invlpgBefore = s_invlpgSkipped;
    expect(as::zeroFrame(frame), "zeroFrame succeeds through the window");
    expect(s_pt[idx(slotVa, 12)] == (frame | kP | kW), "data slot leaf PTE now addresses the frame");
    bool othersUnchanged = true;
    for (uint32_t i = 0; i < 512u; ++i) {
        if (i != idx(slotVa, 12) && s_pt[i] != before[i]) othersUnchanged = false;
    }
    expect(othersUnchanged, "no other PTE in the window's table changed");
    expect(s_invlpgSkipped == invlpgBefore + 1u && s_lastInvlpgTarget == slotVa,
           "exactly the data slot was invalidated");
    bool zeroed = true;
    for (uint64_t i = 0; i < kPage; ++i) zeroed = zeroed && reinterpret_cast<const uint8_t*>(slotVa)[i] == 0u;
    expect(zeroed, "the store went to the window slot's virtual address");
    expect((s_pt[idx(slotVa, 12)] & kPs) == 0u, "leaf entry is a 4 KiB mapping");

    const uint64_t frame2 = kConventional + 9u * kPage;
    expect(as::zeroFrame(frame2) && s_pt[idx(slotVa, 12)] == (frame2 | kP | kW),
           "the slot is reused for the next frame");
    expect(!as::zeroFrame(0x30000000ull), "a frame outside the ledger is never mapped");
    expect(s_pt[idx(slotVa, 12)] == (frame2 | kP | kW), "refused access leaves the slot unchanged");

    // A large-page PD entry over the window is refused, not written through.
    s_pd[idx(base, 21)] = phys(s_pt) | kP | kW | kPs;
    expect(!as::zeroFrame(frame), "large-page window mapping refused");
    s_pd[idx(base, 21)] = phys(s_pt) | kP | kW;

    std::printf("DOTNET_ACCESS_WINDOW checks=%u failures=%u invlpg-stepped=%u\n", s_checks, s_failures,
                s_invlpgSkipped);
    std::printf("LIMIT: simulated page tables on the host; the guest boot is the hardware evidence\n");
    return s_failures == 0u ? 0 : 1;
}
