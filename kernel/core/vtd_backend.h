#pragma once
#include "dma_authority_internal.h"
#include "xhci_ownership.h"
#include "kernel/vtd_image.h"
#include "kernel/vtd_unit.h"
#include "kernel/vtd_route.h"

namespace kernel { namespace dma_authority {
// Platform hooks are supplied by the kernel PCI/ACPI owner. authorize must
// establish the exact DRHD route, exclude RMRR and aliases, verify register
// resource ownership, and fence every other requester affected by this unit.
// No driver can supply these hooks.
struct VtdPlatform {
    void* context;
    bool (*observe)(void*,uint16_t,uint8_t,uint8_t,uint8_t,Identity&,unsigned&);
    bool (*authorize)(void*,const Identity&,uint64_t,uint64_t,uint64_t);
    bool (*owns)(void*,const Identity&,uint64_t,uint64_t);
    bool (*ready)(void*,const Identity&);
    bool (*drain)(void*,const Identity&);
    const intel_dmar::Table* dmar;
    intel_dmar::PciPath path;
    vtd::PciRead pciRead;
    // Owned by the serialized PCI dispatcher for the lifetime of the unit.
    // Required by the kernel entry point. The controller independently
    // rechecks identity and registers before admission and during revocation.
    XhciOwnership* controller=nullptr;
    unsigned stopPolls=0;
    // Kernel-owned census validation. Production installs this hook internally.
    bool (*membership)(const Identity&,uint64_t)=nullptr;
};
// Kernel owner only. All calls require the PCI/DMA service lock. The platform
// objects and parsed table must outlive the installed unit.
bool initialize_vtd_backend(const VtdPlatform&,const Identity&,uint64_t registerBase,
                            uint64_t registerBytes,uint8_t hostBits,unsigned polls);
Handle discover_vtd_requester(uint16_t segment,uint8_t bus,uint8_t device,uint8_t function);
uint64_t next_vtd_iova();
bool map_vtd_buffer(Handle,uint64_t claimant,const Buffer&);
bool admit_vtd_requester(Handle,uint64_t claimant);
bool commit_vtd_activation(Handle,uint64_t claimant);
bool permits_vtd_buffer(Handle,uint64_t claimant,uint64_t endpoint,uint64_t iova,
                        uint64_t bytes,Direction);
bool revoke_vtd_requester(Handle);
class VtdBackend {
    VtdPlatform platform_{};
    Identity id_{};
    uint64_t registerBase_=0, tableBase_=0;
    vtd::Unit unit_;
    vtd_image::Builder image_;
    struct Record { Buffer buffer; uint64_t iova; bool live; } records_[vtd_image::Slots]{};
    bool bound_=false;
    bool routed(const Identity& id) const {
        const auto& path=platform_.path;
        if (!platform_.dmar || !path.count || path.count>intel_dmar::MAX_SCOPE_PATH ||
            path.segment!=id.segment) return false;
        const auto& end=path.entries[path.count-1];
        if (end.bus!=id.bus || end.device!=id.device || end.function!=id.function) return false;
        vtd::RouteEvidence evidence{};
        return vtd::resolve(*platform_.dmar,path,id.enumeration,platform_.pciRead,
            platform_.context,evidence) && evidence.route.registerBase==registerBase_ &&
            evidence.pciId==(uint32_t(id.deviceId)<<16 | id.vendor);
    }
    static VtdBackend& self(void* p) { return *static_cast<VtdBackend*>(p); }
    static bool owns_image(void* p,uint64_t base,uint64_t bytes) {
        auto& s=self(p);
        if (base==s.tableBase_ && bytes==vtd_image::TablePages*4096ULL) return true;
        return s.platform_.owns && s.platform_.owns(s.platform_.context,s.id_,base,bytes);
    }
    bool current(const Identity& id) const {
        Identity now{}; unsigned width=0;
        return bound_ && same(id,id_) && platform_.observe &&
            platform_.observe(platform_.context,id.segment,id.bus,id.device,id.function,now,width) &&
            same(now,id) && (width==32 || width==64);
    }
    static bool observe(void* p,uint16_t s,uint8_t b,uint8_t d,uint8_t f,Identity& id,unsigned& w) {
        auto& a=self(p);
        return a.bound_ && a.platform_.observe &&
            a.platform_.observe(a.platform_.context,s,b,d,f,id,w);
    }
    static bool isolated(void* p,const Identity& id) {
        auto& a=self(p);
        return a.current(id) && a.routed(id) && a.unit_.healthy() &&
            a.platform_.membership && a.platform_.membership(id,a.registerBase_) &&
            a.platform_.authorize && a.platform_.authorize(a.platform_.context,id,
                a.registerBase_,a.tableBase_,vtd_image::TablePages*4096ULL);
    }
    static bool ready(void* p,const Identity& id) {
        auto& a=self(p);
        return isolated(p,id) && a.platform_.ready && a.platform_.ready(a.platform_.context,id) &&
            (!a.platform_.controller || a.platform_.controller->ready_for(id));
    }
    static Install install(void* p,const Identity& id,const Buffer& b) {
        auto& a=self(p);
        if (!ready(p,id) || !a.platform_.owns ||
            !a.platform_.owns(a.platform_.context,id,b.physical,b.bytes) ||
            !vtd::excludes_reserved(*a.platform_.dmar,b.physical,b.bytes) ||
            !b.iova || b.iova!=a.image_.next_iova()) return Install::FailedClean;
        unsigned slot=0;
        while (slot<vtd_image::Slots && a.records_[slot].live) ++slot;
        if (slot==vtd_image::Slots) return Install::FailedClean;
        vtd_image::Mapping m{};
        if (!a.image_.map(b.physical,b.bytes,static_cast<vtd_image::Access>(b.direction),m))
            return Install::FailedClean;
        a.records_[slot]={b,m.iova,true};
        // A mismatch or failed invalidation may leave device-visible entries.
        if (m.iova!=b.iova || !a.unit_.synchronize()) return Install::Partial;
        return Install::Complete;
    }
    static bool drain(void* p,const Identity& id) {
        auto& a=self(p);
        // Stop the controller before requesting the platform/unit fence.
        // The platform must still own the whole DRHD for global invalidation.
        return a.current(id) && a.platform_.membership &&
            a.platform_.membership(id,a.registerBase_) && a.platform_.controller &&
            a.platform_.controller->drain_for(id,a.platform_.stopPolls) &&
            a.platform_.drain && a.platform_.drain(a.platform_.context,id) &&
            a.platform_.membership(id,a.registerBase_) && a.platform_.authorize && a.platform_.authorize(a.platform_.context,id,
                a.registerBase_,a.tableBase_,vtd_image::TablePages*4096ULL) &&
            a.unit_.drain_exclusive(true);
    }
    static bool remove(void* p,const Identity& id,const Buffer& b) {
        auto& a=self(p);
        if (!a.current(id) || !a.platform_.membership ||
            !a.platform_.membership(id,a.registerBase_) || !a.platform_.authorize ||
            !a.platform_.authorize(a.platform_.context,id,a.registerBase_,a.tableBase_,
                vtd_image::TablePages*4096ULL)) return false;
        for (auto& r:a.records_) {
            if (!r.live || r.iova!=b.iova || r.buffer.physical!=b.physical ||
                r.buffer.bytes!=b.bytes || r.buffer.owner!=b.owner ||
                r.buffer.endpoint!=b.endpoint || r.buffer.direction!=b.direction) continue;
            if (!a.image_.revoke(r.iova) || !a.unit_.synchronize()) return false;
            r.live=false; return true;
        }
        return false;
    }
public:
    Backend backend{this,observe,isolated,ready,install,drain,remove};
    constexpr VtdBackend()=default;
    VtdBackend(const VtdBackend&)=delete;
    VtdBackend& operator=(const VtdBackend&)=delete;
    // The caller supplies a dedicated, permanently pinned kernel image span.
    // Failure after touching hardware permanently retains the span.
    bool initialize(const VtdPlatform& platform,const Identity& id,uint64_t registerBase,
                    vtd::Registers io,uint64_t (*tables)[512],uint64_t physical,
                    uint8_t hostBits,unsigned polls) {
        if (bound_ || !platform.observe || !platform.authorize || !platform.owns ||
            !platform.membership || !platform.membership(id,registerBase) ||
            !platform.ready || !platform.drain || !platform.controller || !platform.stopPolls || id.segment || id.device>=32 ||
            id.function>=8 || id.classCode!=0x0c0330 || !id.enumeration || !id.owner ||
            !registerBase || (registerBase&4095) || !io.read64 || !io.context ||
            !platform.authorize(platform.context,id,registerBase,physical,
                                vtd_image::TablePages*4096ULL)) return false;
        Identity observed{}; unsigned width=0;
        if (!platform.observe(platform.context,id.segment,id.bus,id.device,id.function,observed,width) ||
            !same(observed,id) || (width!=32 && width!=64) ||
            !platform.ready(platform.context,id) ||
            (platform.controller && !platform.controller->ready_for(id))) return false;
        uint64_t cap=io.read64(io.context,8);
        unsigned mgaw=unsigned((cap>>16)&63)+1;
        unsigned nd=unsigned(cap&7);
        if (cap==UINT64_MAX || nd>6 || mgaw<48 || hostBits>mgaw) return false;
        vtd_image::Caps caps{hostBits,48,true,1u<<(4+2*nd),true};
        platform_=platform; id_=id; registerBase_=registerBase; tableBase_=physical;
        if (!routed(id) || hostBits!=unsigned(platform_.dmar->hostAddressWidth)+1 ||
            !vtd::excludes_reserved(*platform_.dmar,physical,
                vtd_image::TablePages*4096ULL)) return false;
        if (!image_.initialize(tables,physical,caps,id.bus,
                uint8_t((id.device<<3)|id.function),1,owns_image,this)) return false;
        // Once initialized, never recycle the image after a failed takeover.
        bound_=true;
        return unit_.start(io,physical,hostBits,true,polls);
    }
    uint64_t next_iova() const { return image_.next_iova(); }
    uint32_t fault_status() const { return unit_.fault_status(); }
};
} }
