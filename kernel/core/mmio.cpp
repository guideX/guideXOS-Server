//
// Kernel MMIO Mapping Implementation
//
// AMD64 runtime MMIO mapping for PCI/device access. The path installs
// supervisor-only, NX, UC mappings in a reserved high virtual MMIO window
// and keeps the unmap path conservative.
//
// Copyright (c) 2026 guideXOS Server
//

#include "include/kernel/mmio.h"
#include "include/kernel/arch.h"
#include "include/kernel/serial_debug.h"

#if defined(_MSC_VER)
#include <intrin.h>
#endif

#if defined(_MSC_VER)
#define GXOS_ALIGN_4096 __declspec(align(4096))
#else
#define GXOS_ALIGN_4096 __attribute__((aligned(4096)))
#endif

namespace kernel {
namespace mmio {

namespace {

#if defined(ARCH_AMD64)

static const uint64_t KERNEL_VIRTUAL_BASE = 0x100000ULL;
static const uint64_t PAGE_SHIFT = 12ULL;
static const uint64_t PAGE_MASK = PAGE_SIZE_BYTES - 1ULL;
static const uint64_t PTE_PRESENT = (1ULL << 0);
static const uint64_t PTE_WRITABLE = (1ULL << 1);
static const uint64_t PTE_USER = (1ULL << 2);
static const uint64_t PTE_PWT = (1ULL << 3);
static const uint64_t PTE_PCD = (1ULL << 4);
static const uint64_t PTE_PS = (1ULL << 7);
static const uint64_t PTE_NX = (1ULL << 63);
static const uint32_t IA32_EFER = 0xC0000080U;
static const uint64_t EFER_NXE = (1ULL << 11);
static const uint32_t IA32_PAT = 0x00000277U;
static const uint64_t CR4_LA57 = (1ULL << 12);
static const uint64_t PTE_ADDR_MASK = 0x000FFFFFFFFFF000ULL;
static const uint64_t SUPPORTED_FLAG_MASK =
    MAP_FLAG_NON_USER | MAP_FLAG_NO_EXEC | MAP_FLAG_UNCACHED |
    MAP_FLAG_WRITE_THROUGH | MAP_FLAG_WRITE_COMBINING | MAP_FLAG_READ_ONLY;
static uint64_t s_kernelPhysicalBase = KERNEL_VIRTUAL_BASE;
static bool s_nxEnabled = false;
static bool s_nxStateKnown = false;
static bool s_patStateKnown = false;
static bool s_patAvailable = false;
static uint8_t s_ucPatIndex = 0u;
static uint8_t s_physicalAddressBits = 0u;

static const char* uc_pat_mode_name(uint8_t index)
{
    static const char* const names[8] = {
        "uc(pat-index-0)", "uc(pat-index-1)", "uc(pat-index-2)",
        "uc(pcd+pwt)", "uc(pat-index-4)", "uc(pat-index-5)",
        "uc(pat-index-6)", "uc(pat-index-7)"
    };
    return index < 8u ? names[index] : "uc(pat-index-invalid)";
}

struct PageRecord {
    bool active;
    bool readOnly;
    uint64_t physicalPage;
    uint64_t virtualPage;
    uint32_t refCount;
};

static PageRecord s_windowPages[MMIO_WINDOW_PAGE_COUNT];
static uint64_t s_nextWindowPage = 0;
static unsigned s_mappingLock=0;
struct MappingGuard {
    bool held;
    MappingGuard() : held(!__atomic_exchange_n(&s_mappingLock,1u,__ATOMIC_ACQUIRE)) {}
    ~MappingGuard() { if (held) __atomic_store_n(&s_mappingLock,0u,__ATOMIC_RELEASE); }
};

static const uint64_t kPageTablePoolPages = 64;
GXOS_ALIGN_4096 static uint8_t s_pageTablePool[kPageTablePoolPages][PAGE_SIZE_BYTES];
static bool s_pageTablePoolUsed[kPageTablePoolPages];
struct PageTableRecord {
    bool active;
    uint64_t physicalPage;
    uint64_t virtualPage;
};
static PageTableRecord s_pageTableRecords[kPageTablePoolPages];

static void memzero(void* dst, size_t len)
{
    uint8_t* bytes = static_cast<uint8_t*>(dst);
    for (size_t i = 0; i < len; ++i) {
        bytes[i] = 0;
    }
}

static uint64_t kernel_virtual_to_physical(uint64_t virtualAddress)
{
    if (virtualAddress >= KERNEL_VIRTUAL_BASE) {
        const uint64_t offset = virtualAddress - KERNEL_VIRTUAL_BASE;
        if (offset > (~0ULL - s_kernelPhysicalBase)) return ~0ULL;
        return s_kernelPhysicalBase + offset;
    }

    return virtualAddress;
}

static bool cpu_supports_pat()
{
#if defined(_MSC_VER)
    int regs[4] = {};
    __cpuid(regs, 1);
    return (static_cast<uint32_t>(regs[3]) & (1u << 16)) != 0u;
#elif defined(__GNUC__) || defined(__clang__)
    uint32_t eax = 0u;
    uint32_t ebx = 0u;
    uint32_t ecx = 0u;
    uint32_t edx = 0u;
    __asm__ volatile("cpuid" : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx) : "a"(1u), "c"(0u));
    return (edx & (1u << 16)) != 0u;
#else
    return false;
#endif
}

static uint8_t cpu_physical_address_bits()
{
#if defined(_MSC_VER)
    int regs[4] = {};
    __cpuid(regs, 0x80000000);
    if (static_cast<uint32_t>(regs[0]) < 0x80000008u) return 0u;
    __cpuid(regs, 0x80000008);
    return static_cast<uint8_t>(regs[0] & 0xFF);
#elif defined(__GNUC__) || defined(__clang__)
    uint32_t eax = 0u;
    uint32_t ebx = 0u;
    uint32_t ecx = 0u;
    uint32_t edx = 0u;
    __asm__ volatile("cpuid" : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
                     : "a"(0x80000000u), "c"(0u));
    if (eax < 0x80000008u) return 0u;
    __asm__ volatile("cpuid" : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
                     : "a"(0x80000008u), "c"(0u));
    return static_cast<uint8_t>(eax & 0xFFu);
#else
    return 0u;
#endif
}

static bool ensure_uc_pat_index(const char** reasonOut)
{
    if (s_patStateKnown) return s_patAvailable;
    s_patStateKnown = true;
    if (!cpu_supports_pat()) {
        if (reasonOut != nullptr) *reasonOut = "CPU lacks PAT support for a verified UC MMIO mapping";
        return false;
    }

    const uint64_t pat = kernel::arch::read_msr(IA32_PAT);
    for (uint8_t index = 0u; index < 8u; ++index) {
        if (((pat >> (index * 8u)) & 0xFFu) == 0u) {
            s_ucPatIndex = index;
            s_patAvailable = true;
            return true;
        }
    }
    if (reasonOut != nullptr) *reasonOut = "IA32_PAT has no UC memory type for MMIO";
    return false;
}

static uint64_t* current_cr3_root()
{
    return reinterpret_cast<uint64_t*>(kernel::arch::read_cr3() & ~0xFFFULL);
}

static bool cpu_supports_nx()
{
#if defined(_MSC_VER)
    int regs[4] = {};
    __cpuid(regs, 0x80000000);
    if (static_cast<uint32_t>(regs[0]) < 0x80000001u) {
        return false;
    }

    __cpuid(regs, 0x80000001);
    return (static_cast<uint32_t>(regs[3]) & (1u << 20)) != 0u;
#elif defined(__GNUC__) || defined(__clang__)
    uint32_t eax = 0;
    uint32_t ebx = 0;
    uint32_t ecx = 0;
    uint32_t edx = 0;

    __asm__ volatile(
        "cpuid"
        : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
        : "a"(0x80000000u), "c"(0u));
    if (eax < 0x80000001u) {
        return false;
    }

    __asm__ volatile(
        "cpuid"
        : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
        : "a"(0x80000001u), "c"(0u));
    return (edx & (1u << 20)) != 0u;
#else
    return false;
#endif
}

static bool ensure_nx_enabled(const char** reasonOut)
{
    if (s_nxStateKnown) {
        return s_nxEnabled;
    }

    s_nxStateKnown = true;

    const uint64_t efer = kernel::arch::read_msr(IA32_EFER);
    if ((efer & EFER_NXE) != 0u) {
        s_nxEnabled = true;
        return true;
    }

    if (!cpu_supports_nx()) {
        if (reasonOut != nullptr) {
            *reasonOut = "CPU lacks NXE support for non-executable MMIO mappings";
        }
        s_nxEnabled = false;
        return false;
    }

    kernel::arch::write_msr(IA32_EFER, efer | EFER_NXE);
    s_nxEnabled = true;
    return true;
}

static uint64_t* allocate_page_table_page()
{
    for (uint64_t i = 0; i < kPageTablePoolPages; ++i) {
        if (s_pageTablePoolUsed[i]) {
            continue;
        }

        s_pageTablePoolUsed[i] = true;
        uint8_t* page = &s_pageTablePool[i][0];
        memzero(page, PAGE_SIZE_BYTES);
        const uint64_t virtualPage = reinterpret_cast<uint64_t>(page);
        const uint64_t physicalPage = kernel_virtual_to_physical(virtualPage);
        if (physicalPage == ~0ULL || (physicalPage & PAGE_MASK) != 0u ||
            (physicalPage & ~PTE_ADDR_MASK) != 0u) {
            s_pageTablePoolUsed[i] = false;
            return nullptr;
        }
        s_pageTableRecords[i].active = true;
        s_pageTableRecords[i].physicalPage = physicalPage;
        s_pageTableRecords[i].virtualPage = virtualPage;
        kernel::serial::puts("[MMIO] page-table page slot=0x");
        kernel::serial::put_hex64(i);
        kernel::serial::puts(" virt=0x");
        kernel::serial::put_hex64(virtualPage);
        kernel::serial::puts(" phys=0x");
        kernel::serial::put_hex64(physicalPage);
        kernel::serial::putc('\n');
        return reinterpret_cast<uint64_t*>(page);
    }

    return nullptr;
}

static uint64_t* lookup_page_table_virtual(uint64_t physicalPage)
{
    for (uint64_t i = 0; i < kPageTablePoolPages; ++i) {
        const PageTableRecord& record = s_pageTableRecords[i];
        if (record.active && record.physicalPage == physicalPage) {
            return reinterpret_cast<uint64_t*>(record.virtualPage);
        }
    }

    return reinterpret_cast<uint64_t*>(physicalPage);
}

static uint64_t page_base(uint64_t addr)
{
    return addr & ~PAGE_MASK;
}

static uint64_t page_offset(uint64_t addr)
{
    return addr & PAGE_MASK;
}

static uint64_t slot_to_virtual_page(uint64_t slot)
{
    return MMIO_WINDOW_BASE + (slot * PAGE_SIZE_BYTES);
}

static int find_page_record(uint64_t physicalPage)
{
    for (uint64_t i = 0; i < MMIO_WINDOW_PAGE_COUNT; ++i) {
        const PageRecord& record = s_windowPages[i];
        if (record.active && record.refCount != 0 && record.physicalPage == physicalPage) {
            return static_cast<int>(i);
        }
    }

    return -1;
}

static bool ensure_table_entry(uint64_t* table, uint64_t index, uint64_t** childOut,
                               const char** reasonOut)
{
    if (table == nullptr || childOut == nullptr) {
        if (reasonOut != nullptr) {
            *reasonOut = "MMIO page-table walk received a null table pointer";
        }
        return false;
    }

    uint64_t& entry = table[index];
    if ((entry & PTE_PRESENT) != 0u) {
        if ((entry & PTE_PS) != 0u) {
            if (reasonOut != nullptr) {
                *reasonOut = "conflicting huge-page mapping already occupies the MMIO window";
            }
            return false;
        }

        const uint64_t childPhys = entry & PTE_ADDR_MASK;
        *childOut = lookup_page_table_virtual(childPhys);
        return true;
    }

    uint64_t* child = allocate_page_table_page();
    if (child == nullptr) {
        if (reasonOut != nullptr) {
            *reasonOut = "MMIO page-table page pool exhausted";
        }
        return false;
    }

    // Page-table entries must carry the physical address of the child page,
    // not the kernel virtual address used to access the page in C++.
    const uint64_t childPhys = kernel_virtual_to_physical(reinterpret_cast<uint64_t>(child));
    entry = (childPhys & PTE_ADDR_MASK) | PTE_PRESENT | PTE_WRITABLE;
    *childOut = child;
    return true;
}

static bool walk_to_pt(uint64_t virtualAddress, uint64_t** ptOut, const char** reasonOut)
{
    if (ptOut == nullptr) {
        if (reasonOut != nullptr) {
            *reasonOut = "MMIO page-table walk received a null output pointer";
        }
        return false;
    }

    uint64_t* pml4 = current_cr3_root();
    if (pml4 == nullptr) {
        if (reasonOut != nullptr) {
            *reasonOut = "MMIO CR3 root page table is unavailable";
        }
        return false;
    }

    const uint64_t pml4Index = (virtualAddress >> 39) & 0x1FFULL;
    const uint64_t pdptIndex = (virtualAddress >> 30) & 0x1FFULL;
    const uint64_t pdIndex = (virtualAddress >> 21) & 0x1FFULL;

    uint64_t* pdpt = nullptr;
    if (!ensure_table_entry(pml4, pml4Index, &pdpt, reasonOut)) {
        return false;
    }

    uint64_t* pd = nullptr;
    if (!ensure_table_entry(pdpt, pdptIndex, &pd, reasonOut)) {
        return false;
    }

    uint64_t* pt = nullptr;
    if (!ensure_table_entry(pd, pdIndex, &pt, reasonOut)) {
        return false;
    }

    *ptOut = pt;
    return true;
}

// Check the loader's identity mappings without creating page tables. A
// conflicting identity alias is conservatively rejected for exclusive maps.
static bool identity_is_mapped(uint64_t address)
{
    if (address >= (1ULL<<47)) return true;
    uint64_t* table=current_cr3_root();
    const unsigned shifts[]={39,30,21,12};
    for (unsigned level=0;level<4;++level) {
        if (!table) return true;
        uint64_t entry=table[(address>>shifts[level])&511];
        if (!(entry&PTE_PRESENT)) return false;
        if (level==3 || (level>0 && (entry&PTE_PS))) return true;
        table=lookup_page_table_virtual(entry&PTE_ADDR_MASK);
    }
    return true;
}

// Undo only newly created exclusive slots. Slots are never reused, so a
// failed rollback remains quarantined and cannot alias a future allocation.
static void rollback_exclusive(uint64_t first)
{
    for (uint64_t slot=first;slot<s_nextWindowPage;++slot) {
        PageRecord& r=s_windowPages[slot];
        if (!r.active || !r.readOnly) continue;
        uint64_t* pt=nullptr;
        if (!walk_to_pt(r.virtualPage,&pt,nullptr)) continue;
        uint64_t& leaf=pt[(r.virtualPage>>12)&511];
        if (!(leaf&PTE_PRESENT) || (leaf&PTE_ADDR_MASK)!=r.physicalPage) continue;
        leaf=0;
        kernel::arch::invalidate_tlb_entry(r.virtualPage);
        r.active=false; r.refCount=0;
    }
}

static uint64_t make_mmio_leaf(uint64_t physicalPage, bool readOnly=false)
{
    uint64_t cacheFlags = 0u;
    if ((s_ucPatIndex & 0x1u) != 0u) cacheFlags |= PTE_PWT;
    if ((s_ucPatIndex & 0x2u) != 0u) cacheFlags |= PTE_PCD;
    if ((s_ucPatIndex & 0x4u) != 0u) cacheFlags |= PTE_PS; // PAT bit in a 4-KiB PTE.
    return (physicalPage & PTE_ADDR_MASK) | PTE_PRESENT | (readOnly ? 0 : PTE_WRITABLE) |
           cacheFlags | (s_nxEnabled ? PTE_NX : 0ULL);
}

static bool map_single_page(uint64_t physicalPage, uint64_t* mappedVirtualPageOut,
                            bool* createdNewOut, const char** reasonOut, bool readOnly)
{
    if (mappedVirtualPageOut == nullptr || createdNewOut == nullptr) {
        if (reasonOut != nullptr) {
            *reasonOut = "MMIO single-page mapper received a null output pointer";
        }
        return false;
    }

    const int existingIndex = find_page_record(physicalPage);
    if (existingIndex >= 0) {
        PageRecord& record = s_windowPages[existingIndex];
        // Read-only mappings are exclusive. Never create a writable alias.
        if (readOnly || record.readOnly || record.refCount==UINT32_MAX) {
            if (reasonOut) *reasonOut="MMIO page ownership conflict";
            return false;
        }
        if (record.virtualPage < MMIO_WINDOW_BASE || record.virtualPage >= MMIO_WINDOW_LIMIT) {
            if (reasonOut != nullptr) {
                *reasonOut = "conflicting MMIO mapping already occupies the window slot";
            }
            return false;
        }

        uint64_t* pt = nullptr;
        if (!walk_to_pt(record.virtualPage, &pt, reasonOut)) {
            return false;
        }

        const uint64_t ptIndex = (record.virtualPage >> 12) & 0x1FFULL;
        const uint64_t expectedLeaf = make_mmio_leaf(physicalPage);
        const uint64_t currentLeaf = pt[ptIndex];
        if ((currentLeaf & PTE_PRESENT) != 0u) {
            if ((currentLeaf & PTE_ADDR_MASK) != (expectedLeaf & PTE_ADDR_MASK) ||
                (currentLeaf & (PTE_PRESENT | PTE_WRITABLE | PTE_PCD | PTE_PWT | PTE_PS | PTE_NX | PTE_USER)) !=
                    (expectedLeaf & (PTE_PRESENT | PTE_WRITABLE | PTE_PCD | PTE_PWT | PTE_PS | PTE_NX))) {
                if (reasonOut != nullptr) {
                    *reasonOut = "conflicting MMIO mapping already occupies the window slot";
                }
                return false;
            }
        } else {
            pt[ptIndex] = expectedLeaf;
        }

        kernel::arch::invalidate_tlb_entry(record.virtualPage);
        record.refCount += 1;
        *mappedVirtualPageOut = record.virtualPage;
        *createdNewOut = false;
        return true;
    }

    if (s_nextWindowPage >= MMIO_WINDOW_PAGE_COUNT) {
        if (reasonOut != nullptr) {
            *reasonOut = "reserved MMIO window exhausted";
        }
        return false;
    }

    const uint64_t slot = s_nextWindowPage++;
    const uint64_t virtualPage = slot_to_virtual_page(slot);

    uint64_t* pt = nullptr;
    if (!walk_to_pt(virtualPage, &pt, reasonOut)) {
        return false;
    }

    const uint64_t ptIndex = (virtualPage >> 12) & 0x1FFULL;
    const uint64_t currentLeaf = pt[ptIndex];
    const uint64_t expectedLeaf = make_mmio_leaf(physicalPage,readOnly);
    if ((currentLeaf & PTE_PRESENT) != 0u) {
        if ((currentLeaf & PTE_ADDR_MASK) != (expectedLeaf & PTE_ADDR_MASK) ||
            (currentLeaf & (PTE_PRESENT | PTE_WRITABLE | PTE_PCD | PTE_PWT | PTE_PS | PTE_NX | PTE_USER)) !=
                (expectedLeaf & (PTE_PRESENT | PTE_WRITABLE | PTE_PCD | PTE_PWT | PTE_PS | PTE_NX))) {
            if (reasonOut != nullptr) {
                *reasonOut = "conflicting MMIO mapping already occupies the window slot";
            }
            return false;
        }
    } else {
        pt[ptIndex] = expectedLeaf;
    }

    kernel::arch::invalidate_tlb_entry(virtualPage);

    PageRecord& record = s_windowPages[slot];
    record.active = true;
    record.readOnly = readOnly;
    record.physicalPage = physicalPage;
    record.virtualPage = virtualPage;
    record.refCount = 1;

    *mappedVirtualPageOut = virtualPage;
    *createdNewOut = true;
    return true;
}

static bool map_page_range(uint64_t alignedBase, uint64_t pageCount,
                           uint64_t* virtualBaseOut, bool* createdNewOut,
                           const char** reasonOut, bool readOnly)
{
    if (virtualBaseOut == nullptr || createdNewOut == nullptr) {
        if (reasonOut != nullptr) {
            *reasonOut = "MMIO range mapper received a null output pointer";
        }
        return false;
    }

    *virtualBaseOut = 0;
    *createdNewOut = false;

    if (pageCount == 0) {
        if (reasonOut != nullptr) {
            *reasonOut = "MMIO range length is zero";
        }
        return false;
    }

    const uint64_t firstSlot=s_nextWindowPage;
    if (readOnly) {
        // Exclusive maps cannot reuse any existing window or identity alias.
        if (pageCount>16 || firstSlot>MMIO_WINDOW_PAGE_COUNT-pageCount) {
            if (reasonOut) *reasonOut="exclusive MMIO range exceeds capacity";
            return false;
        }
        for (uint64_t i=0;i<pageCount;++i) {
            uint64_t page=alignedBase+i*PAGE_SIZE_BYTES;
            if (find_page_record(page)>=0 || identity_is_mapped(page)) {
                if (reasonOut) *reasonOut="exclusive MMIO range has an existing alias";
                return false;
            }
        }
    }
    uint64_t firstVirtualPage = 0;
    for (uint64_t i = 0; i < pageCount; ++i) {
        uint64_t mappedVirtualPage = 0;
        bool createdNew = false;
        const uint64_t physicalPage = alignedBase + (i * PAGE_SIZE_BYTES);
        if (!map_single_page(physicalPage, &mappedVirtualPage, &createdNew, reasonOut, readOnly)) {
            if (readOnly) rollback_exclusive(firstSlot);
            return false;
        }

        if (i == 0) {
            firstVirtualPage = mappedVirtualPage;
        } else if (mappedVirtualPage != firstVirtualPage + (i * PAGE_SIZE_BYTES)) {
            if (readOnly) rollback_exclusive(firstSlot);
            if (reasonOut != nullptr) {
                *reasonOut = "physical pages do not form one contiguous virtual MMIO range";
            }
            return false;
        }

        *createdNewOut = *createdNewOut || createdNew;
    }

    *virtualBaseOut = firstVirtualPage;
    return true;
}

#endif // ARCH_AMD64

} // namespace

void set_kernel_physical_base(uint64_t physicalBase)
{
#if defined(ARCH_AMD64)
    if (physicalBase != 0) {
        s_kernelPhysicalBase = physicalBase;
    }
#else
    (void)physicalBase;
#endif
}

bool mapForDevice(uint64_t physicalBase, uint64_t length,
                  uint64_t* mappedVirtualOut,
                  MappingReport* reportOut,
                  uint32_t flags)
{
    MappingReport report = describeRange(physicalBase, length, flags);
    if (mappedVirtualOut != nullptr) {
        *mappedVirtualOut = 0;
    }

    report.success = false;
    report.kernelVirtualBase = 0;
    report.mappedVirtual = 0;
    report.mappedLength = report.alignedLength;

#if defined(ARCH_AMD64)
    MappingGuard mappingGuard;
    if (!mappingGuard.held) {
        report.reason="MMIO mapper busy";
        if (reportOut) *reportOut=report;
        return false;
    }
    if ((flags & ~SUPPORTED_FLAG_MASK) != 0u) {
        report.reason = "MMIO mapping received unknown flags";
        report.nextKernelFeature = "flag validation";
        if (reportOut != nullptr) {
            *reportOut = report;
        }
        return false;
    }
    // Supervisor writes honor a read-only leaf only while CR0.WP is set.
    // Do not silently weaken an exclusive read-only mapping.
    if ((flags & MAP_FLAG_READ_ONLY) && !(kernel::arch::read_cr0() & (1ULL<<16))) {
        report.reason="read-only MMIO requires CR0 write protection";
        report.nextKernelFeature="CR0.WP";
        if (reportOut) *reportOut=report;
        return false;
    }

    if (length == 0) {
        report.reason = "MMIO range length is zero";
        report.nextKernelFeature = "length validation";
        if (reportOut != nullptr) {
            *reportOut = report;
        }
        return false;
    }

    if (range_overflows(physicalBase, length)) {
        report.reason = "MMIO range overflows address space";
        report.nextKernelFeature = "overflow-safe MMIO range validation";
        if (reportOut != nullptr) {
            *reportOut = report;
        }
        return false;
    }

    if ((flags & (MAP_FLAG_NON_USER | MAP_FLAG_NO_EXEC | MAP_FLAG_UNCACHED)) !=
        (MAP_FLAG_NON_USER | MAP_FLAG_NO_EXEC | MAP_FLAG_UNCACHED)) {
        if ((flags & MAP_FLAG_NON_USER) == 0u || (flags & MAP_FLAG_NO_EXEC) == 0u) {
            report.reason = "MMIO mappings must be kernel-only, no-executable, and uncached";
            report.nextKernelFeature = "kernel-only UC MMIO page-table flags";
        } else if ((flags & MAP_FLAG_UNCACHED) == 0u) {
            report.reason = "MMIO mappings must request the UC cache mode";
            report.nextKernelFeature = "UC PCD/PWT MMIO page-table flags";
        } else {
            report.reason = "MMIO cache flags are invalid";
            report.nextKernelFeature = "UC-only MMIO cache policy";
        }
        if (reportOut != nullptr) {
            *reportOut = report;
        }
        return false;
    }

    if (!report.cacheAttributesSupported) {
        report.reason = "safe UC cache mode is unavailable for this build";
        report.nextKernelFeature = "UC cache support";
        if (reportOut != nullptr) {
            *reportOut = report;
        }
        return false;
    }

    if ((kernel::arch::read_cr4() & CR4_LA57) != 0u) {
        report.reason = "five-level paging is active; the reserved MMIO mapper supports four-level paging only";
        report.nextKernelFeature = "five-level page-table support";
        if (reportOut != nullptr) *reportOut = report;
        return false;
    }

    if (s_physicalAddressBits == 0u) {
        s_physicalAddressBits = cpu_physical_address_bits();
    }
    if (s_physicalAddressBits == 0u || s_physicalAddressBits > 52u ||
        !physical_range_fits_bits(report.alignedBase, report.alignedLength,
                                  s_physicalAddressBits)) {
        report.reason = "MMIO range exceeds the CPU or page-table physical address width";
        report.nextKernelFeature = "physical address-width validation";
        if (reportOut != nullptr) *reportOut = report;
        return false;
    }

    const char* patReason = nullptr;
    if (!ensure_uc_pat_index(&patReason)) {
        report.reason = patReason != nullptr ? patReason : "UC memory type is unavailable";
        report.nextKernelFeature = "verified UC PAT mapping";
        if (reportOut != nullptr) *reportOut = report;
        return false;
    }

    const char* nxReason = nullptr;
    if (!ensure_nx_enabled(&nxReason)) {
        report.reason = nxReason != nullptr ? nxReason : "non-executable MMIO mappings require NXE support";
        report.nextKernelFeature = "EFER.NXE support";
        if (reportOut != nullptr) {
            *reportOut = report;
        }
        return false;
    }

    const uint64_t pageCount = report.pageCount;
    const uint64_t offset = report.pageOffset;
    uint64_t virtualBase = 0;
    bool createdNew = false;
    const bool mapped = map_page_range(report.alignedBase, pageCount, &virtualBase, &createdNew,
                                       &report.reason, (flags & MAP_FLAG_READ_ONLY)!=0);
    if (!mapped) {
        if (report.reason == nullptr) {
            report.reason = "reserved MMIO window mapping failed";
        }
        report.nextKernelFeature = "reserved MMIO window expansion";
        if (reportOut != nullptr) {
            *reportOut = report;
        }
        return false;
    }

    report.success = true;
    report.kernelVirtualBase = virtualBase;
    report.mappedVirtual = virtualBase + offset;
    report.mappedLength = report.alignedLength;
    report.withinSafeDirectMap = true;
    report.requiresNewPageTableEntries = createdNew;
    report.cacheAttributesRequested = true;
    report.cacheAttributesSupported = true;
    report.cacheMode = uc_pat_mode_name(s_ucPatIndex);
    report.reason = createdNew ? "mapped into reserved kernel MMIO window"
                               : "reused reserved kernel MMIO page";
    report.nextKernelFeature = "controlled feature negotiation";

    if (mappedVirtualOut != nullptr) {
        *mappedVirtualOut = report.mappedVirtual;
    }
    if (reportOut != nullptr) {
        *reportOut = report;
    }
    kernel::arch::write_cr3(kernel::arch::read_cr3());
    return true;
#else
    (void)physicalBase;
    (void)length;
    (void)flags;
    report.reason = "runtime MMIO mapping is available only on AMD64";
    report.nextKernelFeature = "AMD64 runtime MMIO mapping";
    if (reportOut != nullptr) {
        *reportOut = report;
    }
    return false;
#endif
}

bool unmap(uint64_t mappedVirtual, uint64_t length, const char** reasonOut)
{
#if defined(ARCH_AMD64)
    MappingGuard mappingGuard;
    if (!mappingGuard.held) {
        if (reasonOut) *reasonOut="MMIO mapper busy";
        return false;
    }
    if (reasonOut != nullptr) {
        *reasonOut = nullptr;
    }

    if (length == 0) {
        if (reasonOut != nullptr) {
            *reasonOut = "MMIO unmap length is zero";
        }
        return false;
    }

    const uint64_t pageOffset = page_offset(mappedVirtual);
    const uint64_t firstPage = page_base(mappedVirtual);
    const uint64_t pageSpan = align_up(pageOffset + length);
    const uint64_t pageCount = pageSpan / PAGE_SIZE_BYTES;

    if (firstPage < MMIO_WINDOW_BASE || firstPage >= MMIO_WINDOW_LIMIT) {
        if (reasonOut != nullptr) {
            *reasonOut = "MMIO unmap address is outside the reserved window";
        }
        return false;
    }

    const uint64_t firstSlot = (firstPage - MMIO_WINDOW_BASE) / PAGE_SIZE_BYTES;
    if (firstSlot + pageCount > MMIO_WINDOW_PAGE_COUNT) {
        if (reasonOut != nullptr) {
            *reasonOut = "MMIO unmap extends beyond the reserved window";
        }
        return false;
    }

    for (uint64_t i = 0; i < pageCount; ++i) {
        const uint64_t slot = firstSlot + i;
        PageRecord& record = s_windowPages[slot];
        if (!record.active || record.refCount == 0) {
            if (reasonOut != nullptr) {
                *reasonOut = "MMIO unmap encountered an unmapped window slot";
            }
            return false;
        }

        const uint64_t expectedVirtualPage = slot_to_virtual_page(slot);
        const uint64_t expectedPhysicalPage = record.physicalPage;
        uint64_t* pt = nullptr;
        const char* walkReason = nullptr;
        if (!walk_to_pt(expectedVirtualPage, &pt, &walkReason)) {
            if (reasonOut != nullptr) {
                *reasonOut = walkReason != nullptr ? walkReason : "MMIO unmap could not reach the page table";
            }
            return false;
        }

        const uint64_t ptIndex = (expectedVirtualPage >> 12) & 0x1FFULL;
        uint64_t& leaf = pt[ptIndex];
        const uint64_t expectedLeaf = make_mmio_leaf(expectedPhysicalPage,record.readOnly);
        if ((leaf & PTE_PRESENT) == 0u || (leaf & PTE_ADDR_MASK) != (expectedLeaf & PTE_ADDR_MASK)) {
            if (reasonOut != nullptr) {
                *reasonOut = "MMIO unmap encountered a conflicting leaf mapping";
            }
            return false;
        }

        if (record.refCount > 0) {
            --record.refCount;
        }

        if (record.refCount == 0) {
            leaf = 0;
            kernel::arch::invalidate_tlb_entry(expectedVirtualPage);
            record.active = false;
        }
    }

    return true;
#else
    (void)mappedVirtual;
    (void)length;
    if (reasonOut != nullptr) {
        *reasonOut = "runtime MMIO unmap is available only on AMD64";
    }
    return false;
#endif
}

} // namespace mmio
} // namespace kernel
