#pragma once
#include <stdint.h>
#include "kernel/iommu_manager.h"
#include "kernel/dma_memory.h"

// Software-only records for a dedicated, permanently reserved kernel image span.
// The kernel service verifies the span before initializing this registry.
namespace kernel { namespace iommu_buffers {
static const unsigned Pages = 16, Records = 16;
static const uint64_t PageBytes = 4096;
// Require a single non-runtime loader descriptor covering the complete span.
inline bool verified_loader_span(const dma_memory::MemoryMapView& map, uint64_t base, uint64_t bytes) {
    if (!dma_memory::valid_view(map) || !bytes || (base & (PageBytes-1)) ||
        (bytes & (PageBytes-1)) || base > UINT64_MAX-bytes) return false;
    unsigned covering=0;
    for (uint64_t i=0;i<map.entryCount;++i) {
        const uint8_t* item=dma_memory::descriptor(map,i);
        uint32_t type=0; uint64_t lo=0, hi=0;
        if (!dma_memory::descriptor_range(item,&type,&lo,&hi)) return false;
        if (lo >= base+bytes || hi <= base) continue;
        if (++covering != 1 || lo > base || hi < base+bytes ||
            type != dma_memory::UEFI_MEMORY_LOADER_DATA ||
            (dma_memory::read_u64(item+32) & dma_memory::UEFI_MEMORY_RUNTIME_ATTRIBUTE)) return false;
    }
    return covering==1;
}
struct Handle { uint32_t slot, generation; };
enum class Owner : uint8_t { IommuService };
enum class Lifetime : uint8_t { PermanentKernelImage };
enum class DmaDependency : uint8_t { NeverSubmitted };
struct Record {
    iommu_manager::Handle requester, domain;
    uint64_t physical, bytes, alignment;
    vtd_image::Access access;
    uint64_t iova;
    uint32_t generation;
    bool live, mapped;
    Owner owner;
    Lifetime lifetime;
    DmaDependency dependency;
};
class Pool {
    Record records_[Records]{};
    uint32_t used_ = 0;
    uint64_t base_ = 0;
public:
    bool initialize(uint64_t base) {
        if (base_ || !base || (base & (PageBytes-1)) || base > UINT64_MAX-Pages*PageBytes) return false;
        base_ = base; return true;
    }
    const Record* get(Handle h) const {
        if (h.slot >= Records || !records_[h.slot].live || records_[h.slot].generation != h.generation) return nullptr;
        return &records_[h.slot];
    }
    bool allocate(iommu_manager::Handle requester, iommu_manager::Handle domain,
                  uint64_t bytes, uint64_t alignment, vtd_image::Access access, Handle& out) {
        unsigned flags = unsigned(access);
        if (!base_ || !requester.generation || !domain.generation || !bytes ||
            (bytes & (PageBytes-1)) || bytes > Pages*PageBytes || alignment < PageBytes ||
            alignment > Pages*PageBytes || (alignment & (alignment-1)) || flags < 1 || flags > 3) return false;
        unsigned slot = 0;
        while (slot < Records && (records_[slot].live || records_[slot].generation == UINT32_MAX)) ++slot;
        if (slot == Records) return false;
        unsigned count = unsigned(bytes/PageBytes);
        for (unsigned first=0; first+count<=Pages; ++first) {
            uint64_t physical = base_ + first*PageBytes;
            if (physical & (alignment-1)) continue;
            uint32_t mask = ((uint32_t(1)<<count)-1u)<<first;
            if (used_ & mask) continue;
            uint32_t generation = records_[slot].generation+1;
            records_[slot] = {requester, domain, physical, bytes, alignment, access, 0, generation, true, false,
                Owner::IommuService, Lifetime::PermanentKernelImage, DmaDependency::NeverSubmitted};
            used_ |= mask; out = {slot, generation}; return true;
        }
        return false;
    }
    bool mapped(Handle h, uint64_t iova) {
        if (!get(h) || records_[h.slot].mapped) return false;
        records_[h.slot].mapped = true; records_[h.slot].iova = iova; return true;
    }
    bool unmapped(Handle h) {
        if (!get(h) || !records_[h.slot].mapped) return false;
        records_[h.slot].mapped = false; records_[h.slot].iova = 0; return true;
    }
    bool release(Handle h) {
        const Record* r = get(h);
        if (!r || r->mapped) return false;
        unsigned first = unsigned((r->physical-base_)/PageBytes), count = unsigned(r->bytes/PageBytes);
        used_ &= ~(((uint32_t(1)<<count)-1u)<<first);
        records_[h.slot].live = false; return true;
    }
    bool references(iommu_manager::Handle domain) const {
        for (const auto& r : records_) if (r.live && iommu_manager::same(r.domain, domain)) return true;
        return false;
    }
    unsigned count() const {
        unsigned n=0; for (const auto& r : records_) if (r.live) ++n; return n;
    }
};
} }
