#pragma once

// RECOVERY3-R3B2 hosted rig: a simulated kernel image, linear page tables and
// firmware map around the production task-memory adapter and the shared frame
// owner, with the port profile's real 512-frame task arena. "Physical"
// addresses are synthetic; only the adapter's mapper turns them into pointers.

#include <cstdint>
#include <cstdio>
#include <cstring>

#include "../kernel/core/include/kernel/dotnet_task_arena_contract.h"
#include "../kernel/core/include/kernel/dotnet_task_memory.h"

namespace arena_rig {

using namespace kernel::memory;
using namespace kernel::memory::dotnet_task_memory;

static const uint64_t kPage = 4096u;
static const uint64_t kKernelPhysBase = 0x30000000ull;
static const uint64_t kTablePhysBase = 0x10000000ull;
static const uint64_t kMemoryMapPhys = 0x50000000ull;
static const uint32_t kTablePages = 32u;
static const uint32_t kImagePages = 1024u;
static const uint32_t kArenaOffsetPages = 256u;
static const uint32_t kStride = 48u;

alignas(4096) static uint8_t s_image[kImagePages * kPage];
alignas(4096) static uint8_t s_tables[kTablePages * kPage];
alignas(8) static uint8_t s_memoryMap[3u * kStride];
static uint32_t s_tablesUsed = 0u;
static uint64_t s_root = 0u;
static uint32_t s_mapCalls = 0u;
static uint32_t s_failMapAt = 0u;

static uint64_t* table(uint64_t physical)
{
    return reinterpret_cast<uint64_t*>(&s_tables[physical - kTablePhysBase]);
}

static uint64_t new_table()
{
    return kTablePhysBase + static_cast<uint64_t>(s_tablesUsed++) * kPage;
}

static void map_page(uint64_t va, uint64_t physical)
{
    uint64_t* current = table(s_root);
    for (int shift = 39; shift > 12; shift -= 9) {
        uint64_t& entry = current[(va >> shift) & 0x1FFu];
        if ((entry & 1u) == 0u) entry = new_table() | 3u;
        current = table(entry & kPageTableAddressMask);
    }
    current[(va >> 12) & 0x1FFu] = physical | 3u;
}

static const uint64_t* read_table(void*, uint64_t physical)
{
    if (physical < kTablePhysBase || physical >= kTablePhysBase + sizeof(s_tables)) return nullptr;
    return table(physical);
}
static bool in_general(void*, uint64_t) { return false; }
static void* map_physical(void* context, uint64_t physical)
{
    ++s_mapCalls;
    if (s_failMapAt != 0u && s_mapCalls == s_failMapAt) return nullptr;
    return map_arena_or_kernel_root(context, physical);
}
static uint64_t read_cr3(void*) { return s_root; }
static bool yes(void*) { return true; }
static bool invalidate(void*, uint64_t) { return true; }
static uint64_t enter(void*) { return 0u; }
static void leave(void*, uint64_t) {}

static void descriptor(uint32_t index, uint64_t base, uint64_t pages)
{
    FirmwareMemoryDescriptor d{};
    d.type = kEfiLoaderDataMemoryType;
    d.physicalStart = base;
    d.numberOfPages = pages;
    std::memcpy(&s_memoryMap[index * kStride], &d, sizeof(d));
}

static bool initialize()
{
    s_root = new_table();
    const uint64_t image = reinterpret_cast<uintptr_t>(s_image);
    for (uint32_t i = 0; i < kImagePages; ++i) map_page(image + i * kPage, kKernelPhysBase + i * kPage);
    descriptor(0, kTablePhysBase, kTablePages);
    descriptor(1, kKernelPhysBase, kImagePages);
    descriptor(2, kMemoryMapPhys, 1u);

    ArenaLayoutInput input{};
    input.kernelVirtualStart = image;
    input.kernelVirtualEnd = image + sizeof(s_image);
    input.kernelPhysicalBase = kKernelPhysBase;
    input.arenaVirtualBase = image + kArenaOffsetPages * kPage;
    input.arenaBytes = kPortArenaFrames * kPage;
    input.accessWindowBase = 0x07F00000ull;
    input.accessWindowEnd = 0x07F08000ull;
    input.kernelRootPhysical = s_root;
    input.readTable = &read_table;
    input.inGeneralAllocator = &in_general;

    TaskMemoryEnvironment environment{};
    const LayoutFault fault = validate_arena_layout(input, &environment.layout);
    if (fault != LayoutFault::None) {
        std::printf("rig layout: %s\n", layout_fault_name(fault));
        return false;
    }
    environment.memoryMapBytes = s_memoryMap;
    environment.memoryMapPhysicalAddress = kMemoryMapPhys;
    environment.memoryMapEntryCount = 3u;
    environment.memoryMapDescriptorSize = kStride;
    environment.platform.mapPhysicalAddress = &map_physical;
    environment.platform.readCurrentCr3 = &read_cr3;
    environment.platform.ensureNxEnabled = &yes;
    environment.platform.supportsSafeTlbInvalidation = &yes;
    environment.platform.invalidatePage = &invalidate;
    environment.platform.enterCriticalSection = &enter;
    environment.platform.leaveCriticalSection = &leave;
    const TaskMemoryStatus status = initialize_task_memory(environment);
    if (status != TaskMemoryStatus::Ok) std::printf("rig init: %s\n", task_memory_status_name(status));
    return status == TaskMemoryStatus::Ok;
}

static FrameAccounting accounting()
{
    FrameAccounting a{};
    get_frame_accounting(&a);
    return a;
}

static bool same_accounting(const FrameAccounting& a, const FrameAccounting& b)
{
    return std::memcmp(&a, &b, sizeof(a)) == 0;
}

} // namespace arena_rig
