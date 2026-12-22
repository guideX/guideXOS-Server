#pragma once
#include "xhci_ownership.h"
#include "dma_service_lock.h"

namespace kernel { namespace dma_authority {
// Kernel PCI dispatcher owns this object. A claim is reserved before any BAR
// mapping or controller register access. Enumeration and reset notifications
// invalidate the associated operational authority even when IDs are unchanged.
class PciXhciOwner {
public:
    struct Function {
        uint16_t segment;
        uint8_t bus,device,function;
        uint16_t vendor,deviceId;
        uint32_t classCode;
        uint64_t enumeration;
    };
    enum class State { Available, Claiming, Owned, Quarantined };
    using Read = bool (*)(void*,uint16_t,uint8_t,uint8_t,uint8_t,uint8_t,uint32_t&);
private:
    ServiceLock lock_;
    Function function_{};
    Identity identity_{};
    State state_=State::Available;
    uint64_t operation_=0;
    unsigned width_=0;
    Read read_=nullptr;
    void* context_=nullptr;
    bool observed() const {
        uint32_t id=0,cls=0;
        const auto& f=function_;
        return read_ && f.enumeration && f.device<32 && f.function<8 &&
            read_(context_,f.segment,f.bus,f.device,f.function,0,id) &&
            read_(context_,f.segment,f.bus,f.device,f.function,8,cls) &&
            (id&0xffff)!=0xffff && (id&0xffff)!=0 &&
            uint16_t(id)==f.vendor && uint16_t(id>>16)==f.deviceId &&
            (cls>>8)==f.classCode && f.classCode==0x0c0330;
    }
    bool matches(const Identity& id) {
        if ((state_!=State::Claiming && state_!=State::Owned) || !same(identity_,id))
            return false;
        if (!observed()) { state_=State::Quarantined; return false; }
        return true;
    }
public:
    // Only the kernel enumerator may publish a function. A new enumeration
    // cannot make an unresolved previous owner available.
    bool publish(Function f,Read read,void* context) {
        ServiceLock::Guard guard(lock_);
        if (state_!=State::Available || !f.enumeration ||
            f.enumeration<=function_.enumeration) return false;
        const auto old=function_; const auto oldRead=read_; auto* oldContext=context_;
        function_=f; read_=read; context_=context;
        if (!observed()) { function_=old; read_=oldRead; context_=oldContext; return false; }
        return true;
    }
    // owner is a kernel driver identity supplied by the dispatcher.
    bool claim(const Function& f,uint64_t owner,Identity& out,uint64_t& operation) {
        ServiceLock::Guard guard(lock_);
        if (!owner || state_!=State::Available || !observed() ||
            f.segment!=function_.segment || f.bus!=function_.bus ||
            f.device!=function_.device || f.function!=function_.function ||
            f.vendor!=function_.vendor || f.deviceId!=function_.deviceId ||
            f.classCode!=function_.classCode || f.enumeration!=function_.enumeration ||
            operation_==UINT64_MAX) return false;
        identity_={f.segment,f.bus,f.device,f.function,f.vendor,f.deviceId,
                   f.classCode,f.enumeration,owner};
        state_=State::Claiming; out=identity_; operation=++operation_; return true;
    }
    // The controller protocol rechecks the mapped registers and firmware
    // semaphore. Its current callback may take lock_, so check it before
    // acquiring the lock and revalidate the claim afterwards.
    bool complete(const Identity& id,uint64_t operation,XhciOwnership& controller) {
        {
            ServiceLock::Guard guard(lock_);
            if (operation!=operation_ || state_!=State::Claiming || !matches(id)) return false;
        }
        const unsigned width=controller.address_width(id);
        ServiceLock::Guard guard(lock_);
        if (!matches(id) || operation!=operation_ || state_!=State::Claiming) return false;
        if (width!=32 && width!=64) { state_=State::Quarantined; return false; }
        width_=width; state_=State::Owned; return true;
    }
    bool observe(uint16_t s,uint8_t b,uint8_t d,uint8_t f,Identity& id,unsigned& width) {
        ServiceLock::Guard guard(lock_);
        if (state_==State::Owned && !observed()) state_=State::Quarantined;
        if (state_!=State::Owned || s!=identity_.segment ||
            b!=identity_.bus || d!=identity_.device || f!=identity_.function) return false;
        id=identity_; width=width_; return true;
    }
    bool current(const Identity& id,uint64_t operation) {
        ServiceLock::Guard guard(lock_);
        if (operation!=operation_ || !same(identity_,id) ||
            (state_!=State::Owned && state_!=State::Claiming)) return false;
        if (!observed()) { state_=State::Quarantined; return false; }
        return true;
    }
    // Reset and enumeration changes invalidate the token and retain ownership
    // until a separate recovery procedure proves DMA is no longer reachable.
    bool invalidate(const Identity& id,uint64_t operation) {
        ServiceLock::Guard guard(lock_);
        if (operation!=operation_ || !same(identity_,id) ||
            (state_!=State::Owned && state_!=State::Claiming)) return false;
        state_=State::Quarantined; return true;
    }
    // Called by the kernel dispatcher only after registry revocation and release.
    bool release(const Identity& id,uint64_t operation,Registry& registry,Handle handle) {
        // The caller holds the DMA service lock through this operation and
        // subsequent registry release. A caller-supplied Boolean is insufficient.
        if (!registry.revoked_for(handle,id)) return false;
        ServiceLock::Guard guard(lock_);
        if (state_!=State::Owned || operation!=operation_ || !matches(id)) return false;
        state_=State::Available; identity_={}; width_=0; return true;
    }
    State state() {
        ServiceLock::Guard guard(lock_); return state_;
    }
};
} }
