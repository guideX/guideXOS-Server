#pragma once
#include "dma_authority_internal.h"

namespace kernel { namespace dma_authority {
// Internal xHCI register protocol. The PCI owner must serialize every call
// with configuration, submission and device lifetime changes. No platform
// implementation is registered by this file.
struct XhciAccess {
    void* context;
    bool (*current)(void*, const Identity&); // exclusive claim and boot handoff verified
    bool (*read32)(void*, uint32_t offset, uint32_t&);
    bool (*write32)(void*, uint32_t offset, uint32_t);
    bool (*command)(void*, uint16_t&); // PCI command only
    bool (*write_command)(void*, uint16_t); // 16-bit write, never PCI status
    bool (*close_submissions)(void*);
    bool (*settle)(void*); // accounts for commands, endpoints, events and inherited rings
    bool (*fence)(void*); // independent platform proof of prior DMA completion
    uint32_t aperture;
};
// Adapter for a validated, kernel-only uncached BAR mapping supplied by the
// PCI owner. It never maps a BAR or discovers a device. The owner must keep
// the mapping and this adapter alive and serialize access for their lifetime.
class XhciMmioAccess {
    volatile uint32_t* registers_;
    XhciAccess owner_;
    static XhciMmioAccess& self(void* p) { return *static_cast<XhciMmioAccess*>(p); }
    static bool current(void* p,const Identity& id) {
        auto& a=self(p);
        return a.registers_ && a.owner_.current && a.owner_.current(a.owner_.context,id);
    }
    bool range(uint32_t o) const {
        return registers_ && !(reinterpret_cast<uintptr_t>(registers_)&3u) &&
            !(o&3u) && owner_.aperture>=4 && o<=owner_.aperture-4;
    }
    static bool read(void* p,uint32_t o,uint32_t& v) {
        auto& a=self(p);
        if (!a.range(o)) return false;
        v=a.registers_[o/4]; return true;
    }
    static bool write(void* p,uint32_t o,uint32_t v) {
        auto& a=self(p);
        if (!a.range(o)) return false;
        a.registers_[o/4]=v; return true;
    }
    static bool command(void* p,uint16_t& v) {
        auto& a=self(p); return a.owner_.command && a.owner_.command(a.owner_.context,v);
    }
    static bool write_command(void* p,uint16_t v) {
        auto& a=self(p); return a.owner_.write_command && a.owner_.write_command(a.owner_.context,v);
    }
    static bool close(void* p) {
        auto& a=self(p); return a.owner_.close_submissions && a.owner_.close_submissions(a.owner_.context);
    }
    static bool settle(void* p) {
        auto& a=self(p); return a.owner_.settle && a.owner_.settle(a.owner_.context);
    }
    static bool fence(void* p) {
        auto& a=self(p); return a.owner_.fence && a.owner_.fence(a.owner_.context);
    }
public:
    XhciMmioAccess(volatile uint32_t* registers,XhciAccess owner)
        : registers_(registers),owner_(owner) {}
    XhciMmioAccess(const XhciMmioAccess&)=delete;
    XhciMmioAccess& operator=(const XhciMmioAccess&)=delete;
    XhciAccess access() {
        return {this,current,read,write,command,write_command,close,settle,fence,owner_.aperture};
    }
};
enum class XhciResult : uint8_t {
    Discovered, RequesterUnverified, InvalidRegisters, InvalidCapabilities,
    HandoffTimeout, LegacyControlFailure, NotReady, OwnershipVerified,
    StopFailed, HaltTimeout, TransferUnsettled, BusMasterFailed, FenceFailed,
    Quiescent
};
struct XhciSnapshot {
    uint32_t capLength, legacyOffset, legacySupport, legacyControl, command, status, crcrLow;
    uint16_t pciCommand;
    bool hasLegacy;
};
// Register protocol adapted from Server Modern Input xhci ownership checks.
// An OS semaphore is only one part of the platform's exclusive claim.
class XhciOwnership {
    XhciAccess io_;
    Identity id_;
    XhciSnapshot snapshot_{};
    XhciResult result_=XhciResult::Discovered;
    bool owned_=false, quiet_=false;
    uint32_t op_=0;
    bool current() const {
        return io_.current && io_.current(io_.context,id_);
    }
    bool read(uint32_t o,uint32_t& v) const {
        return io_.read32 && !(o&3) && io_.aperture>=4 && o<=io_.aperture-4 &&
            io_.read32(io_.context,o,v) && v!=UINT32_MAX;
    }
    bool write(uint32_t o,uint32_t v) {
        return current() && io_.write32 && !(o&3) && io_.aperture>=4 &&
            o<=io_.aperture-4 && io_.write32(io_.context,o,v);
    }
    bool refresh() {
        return current() && io_.command && io_.command(io_.context,snapshot_.pciCommand) &&
            read(op_,snapshot_.command) && read(op_+4,snapshot_.status) &&
            read(op_+0x18,snapshot_.crcrLow);
    }
    static bool acquired(uint32_t v) { return (v&0x01010000u)==0x01000000u; }
public:
    XhciOwnership(XhciAccess io,Identity id) : io_(io),id_(id) {}
    XhciResult result() const { return result_; }
    const XhciSnapshot& snapshot() const { return snapshot_; }
    // Called only after the platform proves firmware no longer depends on USB
    // and grants the sole PCI claim. A missing callback fails closed.
    bool acquire(unsigned polls) {
        owned_=quiet_=false; snapshot_={};
        if (!polls || !current() || id_.classCode!=0x0c0330 || !id_.owner || !id_.enumeration)
            return fail(XhciResult::RequesterUnverified);
        uint32_t cap=0,hcc=0;
        if (!read(0,cap) || !read(0x10,hcc)) return fail(XhciResult::InvalidRegisters);
        op_=cap&255u;
        if (op_<0x20 || (op_&3) || op_>io_.aperture || io_.aperture-op_<0x20)
            return fail(XhciResult::InvalidRegisters);
        snapshot_.capLength=op_;
        uint32_t off=(hcc>>16)*4u;
        for (unsigned n=0;off && n<64;++n) {
            uint32_t h=0;
            if (off<op_+0x20 || !read(off,h) || !(h&255u))
                return fail(XhciResult::InvalidCapabilities);
            if ((h&255u)==1) {
                uint32_t ctl=0;
                if (snapshot_.hasLegacy || !read(off+4,ctl))
                    return fail(XhciResult::InvalidCapabilities);
                snapshot_.hasLegacy=true; snapshot_.legacyOffset=off;
                snapshot_.legacySupport=h; snapshot_.legacyControl=ctl;
            }
            uint32_t next=(h>>8)&255u;
            if (!next) { off=0; break; }
            if (next==1 && (h&255u)==1) return fail(XhciResult::InvalidCapabilities);
            if (off>UINT32_MAX-next*4u) return fail(XhciResult::InvalidCapabilities);
            off+=next*4u;
        }
        if (off) return fail(XhciResult::InvalidCapabilities);
        if (snapshot_.hasLegacy) {
            uint32_t h=snapshot_.legacySupport;
            if (!acquired(h) && !write(snapshot_.legacyOffset,h|0x01000000u))
                return fail(XhciResult::LegacyControlFailure);
            bool ok=false;
            for (unsigned i=0;i<polls;++i) {
                if (!current() || !read(snapshot_.legacyOffset,h)) break;
                snapshot_.legacySupport=h;
                if (acquired(h)) { ok=true; break; }
            }
            if (!ok) return fail(XhciResult::HandoffTimeout);
            uint32_t ctl=0;
            if (!read(snapshot_.legacyOffset+4,ctl) ||
                !write(snapshot_.legacyOffset+4,ctl&0x000e1feeu) ||
                !read(snapshot_.legacyOffset+4,ctl) || (ctl&0x0000e011u))
                return fail(XhciResult::LegacyControlFailure);
            snapshot_.legacyControl=ctl;
        }
        if (!refresh()) return fail(XhciResult::InvalidRegisters);
        if (snapshot_.status&(1u<<11)) return fail(XhciResult::NotReady);
        owned_=true; result_=XhciResult::OwnershipVerified; return true;
    }
    bool quiesce(unsigned polls) {
        quiet_=false;
        if (owned_ && snapshot_.hasLegacy && !legacy_current()) {
            owned_=false; return fail(XhciResult::LegacyControlFailure);
        }
        if (!owned_ || !polls || !current() || !io_.close_submissions ||
            !io_.settle || !io_.fence || !io_.write_command ||
            !io_.close_submissions(io_.context)) return fail(XhciResult::StopFailed);
        if (!refresh() || (snapshot_.status&(1u<<11))) return fail(XhciResult::NotReady);
        // Clear Run/Stop and interrupt enable. Preserve other command bits.
        if (!write(op_,snapshot_.command & ~uint32_t(1u|4u|8u)))
            return fail(XhciResult::StopFailed);
        bool halted=false;
        for (unsigned i=0;i<polls;++i) {
            if (!refresh()) break;
            if (!(snapshot_.command&1) && (snapshot_.status&1) &&
                !(snapshot_.status&(1u<<11))) { halted=true; break; }
        }
        if (!halted) { inhibit_bus_master(); return fail(XhciResult::HaltTimeout); }
        // Halt alone cannot account for inherited rings or fabric transactions.
        if ((snapshot_.crcrLow&8u) || !io_.settle(io_.context)) {
            inhibit_bus_master(); return fail(XhciResult::TransferUnsettled);
        }
        if (!inhibit_bus_master()) return fail(XhciResult::BusMasterFailed);
        if (!current() || !io_.fence(io_.context)) return fail(XhciResult::FenceFailed);
        quiet_=true; result_=XhciResult::Quiescent; return true;
    }
    // Reobserve hardware before mapping admission. This never enables BME.
    bool ready() {
        return owned_ && quiet_ && refresh() && !(snapshot_.pciCommand&4) &&
            !(snapshot_.command&1) && (snapshot_.status&1) &&
            !(snapshot_.status&(1u<<11)) && !(snapshot_.crcrLow&8) &&
            (!snapshot_.hasLegacy || legacy_current());
    }
    bool ready_for(const Identity& id) {
        if (!same(id_,id) || !ready()) { quiet_=false; return false; }
        return true;
    }
    unsigned address_width(const Identity& id) {
        uint32_t hcc=0;
        return ready_for(id) && read(0x10,hcc) ? ((hcc&1) ? 64u : 32u) : 0u;
    }
    bool drain_for(const Identity& id,unsigned polls) {
        return same(id_,id) && quiesce(polls);
    }
private:
    bool legacy_current() {
        uint32_t h=0,ctl=0;
        return read(snapshot_.legacyOffset,h) && acquired(h) &&
            read(snapshot_.legacyOffset+4,ctl) && !(ctl&0x0000e011u);
    }
    bool inhibit_bus_master() {
        uint16_t cmd=0;
        return current() && io_.command && io_.write_command &&
            io_.command(io_.context,cmd) &&
            io_.write_command(io_.context,uint16_t(cmd&~4u)) &&
            io_.command(io_.context,cmd) && !(cmd&4);
    }
    bool fail(XhciResult r) { quiet_=false; result_=r; return false; }
};
} }
