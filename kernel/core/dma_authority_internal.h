#pragma once
#include "kernel/dma_authority.h"
#include "kernel/dma_policy.h"

// Kernel service internals. Drivers receive handles and read-only decisions.
// Only a kernel-owned backend may supply observations or install mappings.
namespace kernel { namespace dma_authority {
struct Identity {
    uint16_t segment;
    uint8_t bus, device, function;
    uint16_t vendor, deviceId;
    uint32_t classCode; // PCI base class, subclass and programming interface
    uint64_t enumeration, owner;
};
inline bool same(const Identity& a, const Identity& b) {
    return a.segment==b.segment && a.bus==b.bus && a.device==b.device &&
        a.function==b.function && a.vendor==b.vendor && a.deviceId==b.deviceId && a.classCode==b.classCode &&
        a.enumeration==b.enumeration && a.owner==b.owner;
}
enum class Direction : uint8_t { DeviceRead=1, DeviceWrite=2, Both=3 };
enum class Install { Complete, FailedClean, Partial };
enum class State { Empty, Prepared, Admitted, Active, Quiescing, Revoked, Quarantined };
struct Buffer { uint64_t physical, iova, bytes, owner, endpoint; Direction direction; };
// This interface is never exposed to device drivers. A backend must establish
// requester-specific hardware permissions and invalidate translation caches.
// install must validate pinned page ownership, coherency and reserved ranges.
struct Backend {
    void* context;
    bool (*observe)(void*, uint16_t, uint8_t, uint8_t, uint8_t, Identity&, unsigned& width);
    bool (*isolation_ready)(void*, const Identity&);
    bool (*ready_to_enable)(void*, const Identity&); // owned, halted, BME off, routing verified
    Install (*install)(void*, const Identity&, const Buffer&);
    bool (*drain)(void*, const Identity&);
    bool (*remove)(void*, const Identity&, const Buffer&);
};
class Registry {
    static constexpr unsigned Devices=16, Mappings=32;
    struct Device { Identity id; uint64_t generation; unsigned width; State state; };
    struct Mapping { Buffer buffer; Handle device; bool live; };
    Device devices_[Devices]{};
    Mapping mappings_[Mappings]{};
    const Backend* backend_;
    uint64_t serial_=0;
    Device* get(Handle h) {
        if (h.slot>=Devices || !h.generation) return nullptr;
        Device& d=devices_[h.slot];
        return d.generation==h.generation && d.state!=State::Empty ? &d : nullptr;
    }
    bool current(Device& d) {
        Identity observed{}; unsigned width=0;
        const Identity& a=d.id;
        bool valid=backend_ && backend_->observe &&
            backend_->observe(backend_->context,a.segment,a.bus,a.device,a.function,observed,width) &&
            same(a,observed) && width==d.width;
        if (!valid) d.state=State::Quarantined;
        return valid;
    }
    bool belongs(const Mapping& m, Handle h) const {
        return m.live && m.device.slot==h.slot && m.device.generation==h.generation;
    }
    bool policy_allows(Device& d, uint64_t claimant) {
        if (claimant!=d.id.owner || !current(d) || !backend_->isolation_ready ||
            !backend_->isolation_ready(backend_->context,d.id) || !backend_->ready_to_enable ||
            !backend_->ready_to_enable(backend_->context,d.id)) return false;
        const uint32_t requester=(uint32_t(d.id.segment)<<16u) | (uint32_t(d.id.bus)<<8u) |
            (uint32_t(d.id.device)<<3u) | d.id.function;
        const uint32_t generation=static_cast<uint32_t>(d.generation);
        const dma_policy::Evidence evidence{dma_policy::Check::Verified,dma_policy::Check::Verified,
            dma_policy::Isolation::Verified,requester,requester,generation,generation,false,true};
        return dma_policy::evaluate(evidence)==dma_policy::Decision::Authorized;
    }
public:
    constexpr explicit Registry(const Backend* backend=nullptr) : backend_(backend) {}
    // Called by the kernel enumerator. The backend obtains identity and owner.
    Handle discover(uint16_t segment,uint8_t bus,uint8_t device,uint8_t function) {
        if (!backend_ || !backend_->observe || device>=32 || function>=8 || serial_==UINT32_MAX) return {};
        Identity id{}; unsigned width=0;
        if (!backend_->observe(backend_->context,segment,bus,device,function,id,width) ||
            id.segment!=segment || id.bus!=bus || id.device!=device || id.function!=function ||
            !id.enumeration || !id.owner || !id.vendor || id.vendor==0xffff ||
            id.classCode!=0x0c0330u ||
            (width!=32 && width!=64)) return {};
        for (const auto& d: devices_) if (d.state!=State::Empty && d.id.segment==segment &&
            d.id.bus==bus && d.id.device==device && d.id.function==function) return {};
        for (unsigned i=0;i<Devices;++i) if (devices_[i].state==State::Empty) {
            devices_[i]={id,++serial_,width,State::Prepared}; return {i,serial_};
        }
        return {};
    }
    bool map(Handle h, uint64_t claimant, const Buffer& b) {
        Device* d=get(h);
        unsigned flags=unsigned(b.direction);
        if (!d || d->state!=State::Prepared || claimant!=d->id.owner || b.owner!=claimant ||
            !current(*d) || !backend_->isolation_ready || !backend_->isolation_ready(backend_->context,d->id) ||
            !backend_->ready_to_enable || !backend_->ready_to_enable(backend_->context,d->id) ||
            !backend_->install || !b.endpoint || !b.bytes || ((b.physical|b.iova|b.bytes)&4095u) ||
            flags<1 || flags>3 || b.physical>UINT64_MAX-b.bytes || b.iova>UINT64_MAX-b.bytes ||
            (d->width==32 && b.iova+b.bytes>0x100000000ull)) return false;
        unsigned slot=0;
        while (slot<Mappings && mappings_[slot].live) ++slot;
        if (slot==Mappings) return false;
        // No overlapping IOVAs or physical pages across live records.
        for (const auto& m: mappings_) if (m.live &&
            ((b.iova<m.buffer.iova+m.buffer.bytes && m.buffer.iova<b.iova+b.bytes &&
              m.device.slot==h.slot && m.device.generation==h.generation) ||
             (b.physical<m.buffer.physical+m.buffer.bytes && m.buffer.physical<b.physical+b.bytes))) return false;
        Install result=backend_->install(backend_->context,d->id,b);
        if (result==Install::FailedClean) return false;
        mappings_[slot]={b,h,true};
        if (result!=Install::Complete) { d->state=State::Quarantined; return false; }
        return true;
    }
    bool admit(Handle h,uint64_t claimant) {
        Device* d=get(h);
        if (!d || d->state!=State::Prepared || !policy_allows(*d,claimant)) return false;
        for (const auto& m: mappings_) if (belongs(m,h)) { d->state=State::Admitted; return true; }
        return false;
    }
    // A caller must use this check immediately before the kernel enables BME.
    bool may_enable(Handle h,uint64_t claimant) {
        Device* d=get(h);
        return d && d->state==State::Admitted && policy_allows(*d,claimant);
    }
    // Commit the transition before the kernel writes BME. A failed write must
    // enter revocation, which still requires a drain.
    bool active(Handle h,uint64_t claimant) {
        if (!may_enable(h,claimant)) return false;
        get(h)->state=State::Active; return true;
    }
    bool permits(Handle h,uint64_t claimant,uint64_t endpoint,uint64_t iova,uint64_t bytes,Direction access) {
        Device* d=get(h); unsigned flags=unsigned(access);
        if (!d || d->state!=State::Active || claimant!=d->id.owner || !current(*d) ||
            !backend_->isolation_ready || !backend_->isolation_ready(backend_->context,d->id) ||
            !bytes || iova>UINT64_MAX-bytes || flags<1 || flags>3) return false;
        for (const auto& m: mappings_) if (belongs(m,h) && endpoint==m.buffer.endpoint && iova>=m.buffer.iova &&
            iova+bytes<=m.buffer.iova+m.buffer.bytes && (unsigned(m.buffer.direction)&flags)==flags) return true;
        return false;
    }
    // Stop accepting descriptors first. Drain must prove controller quiescence;
    // BME clear alone is insufficient. Removal must complete invalidation.
    bool revoke(Handle h) {
        Device* d=get(h);
        if (!d || d->state==State::Revoked || d->state==State::Quarantined || d->state==State::Quiescing) return false;
        State prior=d->state; d->state=State::Quiescing;
        bool mapped=false;
        for (const auto& m: mappings_) if (belongs(m,h)) mapped=true;
        // A mapped device may have become accessible even before activation.
        if ((mapped || prior==State::Active || prior==State::Admitted) &&
            (!current(*d) || !backend_->drain || !backend_->drain(backend_->context,d->id))) {
            d->state=State::Quarantined; return false;
        }
        if (!current(*d)) { d->state=State::Quarantined; return false; }
        for (auto& m: mappings_) if (belongs(m,h)) {
            if (!backend_->remove || !backend_->remove(backend_->context,d->id,m.buffer)) {
                d->state=State::Quarantined; return false;
            }
            m.live=false;
        }
        d->state=State::Revoked; return true;
    }
    // Used by the PCI dispatcher while holding the service lock.
    bool revoked_for(Handle h,const Identity& id) {
        Device* d=get(h);
        return d && d->state==State::Revoked && same(d->id,id);
    }
    bool release(Handle h) {
        Device* d=get(h);
        if (!d || d->state!=State::Revoked) return false;
        d->state=State::Empty; return true;
    }
    // Lifecycle notifications invalidate authority even when PCI IDs match.
    // Retain all backing until a separate recovery procedure proves it safe.
    bool invalidate(Handle h) {
        Device* d=get(h);
        if (!d || d->state==State::Revoked || d->state==State::Quarantined) return false;
        d->state=State::Quarantined; return true;
    }
    State state(Handle h) { Device* d=get(h); return d ? d->state : State::Empty; }
};
} }
