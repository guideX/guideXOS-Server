#pragma once
#include "xhci_dma_workspace.h"

namespace kernel { namespace dma_authority {
// The kernel PCI dispatcher supplies these operations while holding its
// controller/configuration lifetime lock. No physical admission provider is
// registered. The qualification provider must independently establish the
// virtual platform boundary, current claim and unit fencing.
struct XhciTransportIo {
    void* context;
    bool (*admitted_platform)(void*);
    bool (*current)(void*);
    bool (*read32)(void*,uint32_t,uint32_t&);
    bool (*write32)(void*,uint32_t,uint32_t);
    bool (*command)(void*,uint16_t&);
    bool (*write_command)(void*,uint16_t);
    uint32_t aperture;
};

// One synchronous command or TD at a time. All device addresses originate in
// XhciDmaWorkspace. A timeout or an unexpected completion poisons the transport
// until the owner's quiescence and revocation procedure succeeds.
class XhciLiveTransport {
public:
    enum class State { Empty, Running, Closing, Fault, Halted };
    enum class Command : uint8_t {
        EnableSlot=9, DisableSlot=10, AddressDevice=11, ConfigureEndpoint=12,
        EvaluateContext=13, StopEndpoint=15, NoOp=23
    };
private:
    using W=XhciDmaWorkspace;
    struct Trb { uint64_t parameter; uint32_t status,control; };
    struct Producer { unsigned index=0,cycle=1; };
    XhciTransportIo io_;
    W& workspace_;
    Handle handle_;
    uint64_t owner_;
    State state_=State::Empty;
    uint32_t op_=0,rt_=0,db_=0;
    unsigned eventIndex_=0,eventCycle_=1,slot_=0,endpoint_=0;
    Producer command_{},ep0_{},interrupt_{};
    bool busy_=false;
    bool addressed_=false;
    unsigned portEvents_=0;
    W::View eventView_{};

    bool current() const {
        return io_.admitted_platform && io_.admitted_platform(io_.context) &&
            io_.current && io_.current(io_.context);
    }
    bool read(uint32_t o,uint32_t& v) const {
        return current() && io_.read32 && !(o&3) && io_.aperture>=4 &&
            o<=io_.aperture-4 && io_.read32(io_.context,o,v) && v!=UINT32_MAX;
    }
    bool write(uint32_t o,uint32_t v) {
        return current() && io_.write32 && !(o&3) && io_.aperture>=4 &&
            o<=io_.aperture-4 && io_.write32(io_.context,o,v);
    }
    bool write64(uint32_t o,uint64_t v) {
        return write(o,uint32_t(v)) && write(o+4,uint32_t(v>>32));
    }
    bool poll(uint32_t o,uint32_t mask,uint32_t value,unsigned budget) const {
        uint32_t v=0;
        for (unsigned i=0;i<budget;++i)
            if (!read(o,v)) return false;
            else if ((v&mask)==value) return true;
        return false;
    }
    bool fail() { state_=State::Fault; return false; }
    bool contain() {
        // Best effort inhibition is containment only. The owner must retain
        // mappings until halt, settlement and the platform fence are proven.
        uint16_t pci=0;
        if (current() && io_.command && io_.write_command &&
            io_.command(io_.context,pci))
            io_.write_command(io_.context,uint16_t(pci&~4u));
        return fail();
    }
    bool view(W::Region r,W::View& v,Direction d) const {
        return workspace_.view(r,v) && workspace_.permits(r,0,v.bytes,d);
    }
    bool pointer_register(W::Region r,uint32_t reg,Direction d,uint64_t flags=0) {
        W::View v{};
        return view(r,v,d) && write64(reg,v.iova|flags);
    }
    // Publish the first TRB last. Link cycle and chain are updated when a TD
    // crosses the segment boundary. Only one TD is outstanding at a time.
    bool publish(W::Region region,Producer& p,unsigned entries,const Trb* trbs,
                 unsigned count,uint64_t* addresses) {
        W::View v{};
        if (!count || count>=entries || !view(region,v,Direction::DeviceRead) ||
            v.bytes<entries*sizeof(Trb) || p.index>=entries-1) return false;
        auto* ring=static_cast<Trb*>(v.cpu);
        unsigned indices[3]{},cycles[3]{};
        if (count>3) return false;
        Producer next=p;
        for (unsigned i=0;i<count;++i) {
            indices[i]=next.index; cycles[i]=next.cycle;
            addresses[i]=v.iova+next.index*sizeof(Trb);
            if (++next.index==entries-1) {
                auto& link=ring[entries-1];
                link.parameter=v.iova; link.status=0;
                __atomic_store_n(&link.control,(6u<<10)|2u|
                    ((i+1<count) ? 16u : 0u)|next.cycle,__ATOMIC_RELEASE);
                next.index=0; next.cycle^=1;
            }
        }
        for (unsigned i=0;i<count;++i) {
            auto& t=ring[indices[i]];
            t.parameter=trbs[i].parameter; t.status=trbs[i].status;
            __atomic_store_n(&t.control,(trbs[i].control&~1u)|(cycles[i]^1u),__ATOMIC_RELAXED);
        }
        for (unsigned i=count;i>0;--i)
            __atomic_store_n(&ring[indices[i-1]].control,
                (trbs[i-1].control&~1u)|cycles[i-1],__ATOMIC_RELEASE);
        p=next; return true;
    }
    bool wait_event(unsigned type,const uint64_t* addresses,unsigned count,
                    unsigned slot,unsigned ep,unsigned budget,uint32_t& result) {
        W::View v{};
        if (!view(W::Event,v,Direction::DeviceWrite) || v.bytes<64*sizeof(Trb)) return fail();
        auto* ring=static_cast<Trb*>(v.cpu);
        for (unsigned n=0;n<budget;++n) {
            if (!current()) return fail();
            const auto& t=ring[eventIndex_];
            const uint32_t control=__atomic_load_n(&t.control,__ATOMIC_ACQUIRE);
            if ((control&1)!=eventCycle_) continue;
            const uint64_t parameter=t.parameter;
            const uint32_t status=t.status;
            if (++eventIndex_==64) { eventIndex_=0; eventCycle_^=1; }
            if (!write64(rt_+0x18,(v.iova+eventIndex_*16)|8u)) return fail();
            const unsigned kind=(control>>10)&63;
            if (kind==34) { ++portEvents_; continue; }
            if (kind!=type) return fail();
            bool match=false;
            for (unsigned i=0;i<count;++i) if (parameter==addresses[i]) match=true;
            if (!match || (slot && (control>>24)!=slot) ||
                (ep && ((control>>16)&31)!=ep)) return fail();
            result=control;
            if ((status>>24)!=1) return fail();
            return true;
        }
        return fail();
    }
    bool submit_command(Command command,uint64_t parameter,unsigned slot,unsigned ep,
                        unsigned budget,uint32_t& result,bool closing=false) {
        if ((!closing && state_!=State::Running) ||
            (closing && state_!=State::Closing) || busy_ || !budget) return false;
        Trb t{parameter,0,(uint32_t(command)<<10)|(slot<<24)|(ep<<16)};
        uint64_t address[1]{};
        busy_=true;
        if (!publish(W::Command,command_,64,&t,1,address) || !write(db_,0) ||
            !wait_event(33,address,1,slot,0,budget,result)) return fail();
        busy_=false; return true;
    }
public:
    XhciLiveTransport(XhciTransportIo io,W& workspace,Handle h,uint64_t owner)
        : io_(io),workspace_(workspace),handle_(h),owner_(owner) {}
    XhciLiveTransport(const XhciLiveTransport&)=delete;
    XhciLiveTransport& operator=(const XhciLiveTransport&)=delete;
    State state() const { return state_; }
    // The controller session binds the handle once, after PCI and VT-d
    // ownership have been established.
    bool bind(XhciTransportIo io,Handle h,uint64_t owner) {
        if (state_!=State::Empty || handle_.generation || !h.generation || !owner)
            return false;
        io_=io; handle_=h; owner_=owner; return true;
    }
    unsigned port_events() const { return portEvents_; }
    // The workspace must already be mapped while the verified controller is
    // halted with BME clear. The registry rechecks readiness on admission and
    // activation. The dispatcher must serialize PCI writes with this call.
    bool start(unsigned scratchCount,uint64_t scratchPage,unsigned budget);
    bool no_op(unsigned budget);
    bool enable_slot(unsigned budget);
    // The caller constructs the input context in the registered workspace.
    bool context_command(Command command,unsigned budget,unsigned endpoint=0);
    // A bounded control transfer uses the registered control buffer. The
    // setup packet is the eight-byte USB setup stage in little-endian order.
    bool control(uint64_t setup,unsigned length,bool input,unsigned budget);
    bool interrupt(unsigned bytes,unsigned budget);
    // Close the slot while commands can still complete. The owner must then
    // halt the controller and prove the independent platform fence. A fault
    // leaves all mappings pinned for containment.
    bool close_submissions(unsigned budget);
    // Called after the owner's halt readback. Any unexpected event or pending
    // operation prevents a quiescence claim. Platform drain is still required.
    bool settled();
};
} }
