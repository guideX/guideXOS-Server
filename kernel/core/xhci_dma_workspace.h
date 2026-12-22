#pragma once
#include "dma_pool_internal.h"
#include "vtd_backend.h"

namespace kernel { namespace dma_authority {
// DMA storage adapter for the existing xHCI layout. This owns allocations only.
// Controller submission and hardware programming remain the driver's job.
// All methods are called by the serialized kernel controller dispatcher.
class XhciDmaWorkspace {
public:
    enum Region : unsigned {
        Command, Event, Erst, Dcbaa, InputContext, OutputContext, Ep0Ring,
        HidRing, ControlBuffer, HidReport, ScratchArray, ScratchStorage, Count
    };
    struct View { void* cpu; uint64_t iova; uint64_t bytes; };
private:
    struct Allocation {
        OwnedPages::Token token{};
        Buffer buffer{};
        void* cpu=nullptr;
        uint64_t bytes=0;
        bool allocated=false, mapped=false;
    };
    Allocation regions_[Count]{};
    Handle handle_{};
    uint64_t owner_=0;
    unsigned width_=0;
    bool used_=false, complete_=false, revoked_=false;
    bool add(Region region,uint64_t bytes,Direction direction,uint64_t alignment) {
        if (!bytes || bytes>UINT64_MAX-4095 || !alignment ||
            (alignment & (alignment-1)) || alignment>vtd_image::SlotBytes) return false;
        const uint64_t rounded=(bytes+4095)&~4095ULL;
        auto& a=regions_[region];
        uint64_t physical=0;
        const uint64_t endpoint=uint64_t(region)+1;
        if (!allocate_dma_pages(owner_,endpoint,rounded,direction,a.token,physical,a.cpu))
            return false;
        a.allocated=true; a.bytes=bytes;
        const uint64_t iova=next_vtd_iova();
        if (!iova || (iova & (alignment-1)) || iova>UINT64_MAX-rounded ||
            (width_==32 && iova+rounded>0x100000000ULL)) return false;
        a.buffer={physical,iova,rounded,owner_,endpoint,direction};
        if (!map_vtd_buffer(handle_,owner_,a.buffer)) return false;
        a.mapped=true; return true;
    }
public:
    XhciDmaWorkspace()=default;
    XhciDmaWorkspace(const XhciDmaWorkspace&)=delete;
    XhciDmaWorkspace& operator=(const XhciDmaWorkspace&)=delete;
    // Layout sizes follow the Modern Input workspace. Scratchpad count and
    // page size must come from validated controller capabilities.
    bool prepare(Handle h,uint64_t owner,unsigned width,unsigned scratchCount,
                 uint64_t scratchPage,bool context64) {
        if (used_ || !h.generation || !owner || (width!=32 && width!=64) ||
            scratchCount>512 || (scratchCount && (scratchPage<4096 ||
            scratchPage>65536 || (scratchPage & (scratchPage-1))))) return false;
        used_=true; handle_=h; owner_=owner; width_=width;
        const uint64_t context=context64 ? 64 : 32;
        const bool ok=add(Command,64*16,Direction::DeviceRead,64) &&
            add(Event,64*16,Direction::DeviceWrite,64) &&
            add(Erst,16,Direction::DeviceRead,64) &&
            add(Dcbaa,256*8,Direction::DeviceRead,64) &&
            add(InputContext,33*context,Direction::DeviceRead,64) &&
            add(OutputContext,32*context,Direction::Both,64) &&
            add(Ep0Ring,8*16,Direction::DeviceRead,64) &&
            add(HidRing,8*16,Direction::DeviceRead,64) &&
            add(ControlBuffer,256,Direction::Both,64) &&
            add(HidReport,64,Direction::DeviceWrite,64) &&
            (!scratchCount || (add(ScratchArray,scratchCount*8ULL,Direction::DeviceRead,64) &&
                add(ScratchStorage,scratchCount*scratchPage,Direction::Both,scratchPage)));
        if (!ok) return false; // close() must establish safe revocation first
        if (scratchCount) {
            auto* entries=static_cast<uint64_t*>(regions_[ScratchArray].cpu);
            for (unsigned i=0;i<scratchCount;++i)
                entries[i]=regions_[ScratchStorage].buffer.iova+i*scratchPage;
            static_cast<uint64_t*>(regions_[Dcbaa].cpu)[0]=regions_[ScratchArray].buffer.iova;
        }
        complete_=true; return true;
    }
    bool view(Region region,View& out) const {
        out={};
        if (!complete_ || unsigned(region)>=Count || !regions_[region].mapped) return false;
        const auto& a=regions_[region]; out={a.cpu,a.buffer.iova,a.bytes}; return true;
    }
    // Validate each device-visible descriptor target after activation.
    bool permits(Region region,uint64_t offset,uint64_t bytes,Direction direction) const {
        if (!complete_ || unsigned(region)>=Count) return false;
        const auto& a=regions_[region];
        return a.mapped && bytes && offset<=a.bytes && bytes<=a.bytes-offset &&
            permits_vtd_buffer(handle_,owner_,a.buffer.endpoint,a.buffer.iova+offset,bytes,direction);
    }
    // A failure retains every allocation. No destructor implicitly frees DMA.
    bool close() {
        if (!used_) return false;
        complete_=false;
        if (!revoked_ && !revoke_vtd_requester(handle_)) return false;
        revoked_=true;
        // The PCI dispatcher retains the revoked handle until it releases
        // the matching PCI claim through release_pci_xhci().
        bool ok=true;
        for (auto& a:regions_) if (a.allocated) {
            if (release_dma_pages(a.token)) a={}; else ok=false;
        }
        if (ok) { used_=false; revoked_=false; handle_={}; owner_=0; width_=0; }
        return ok;
    }
};
} }
