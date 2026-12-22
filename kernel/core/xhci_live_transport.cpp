#include "xhci_live_transport.h"

namespace kernel { namespace dma_authority {

bool XhciLiveTransport::start(unsigned scratchCount,uint64_t scratchPage,unsigned budget) {
        if (state_!=State::Empty || !owner_ || !budget || !current() ||
            !io_.command || !io_.write_command) return false;
        uint32_t cap=0,hcs=0,hcs2=0,hcc=0,db=0,rt=0,pages=0,cmd=0,status=0;
        uint16_t pci=0;
        if (!read(0,cap) || !read(4,hcs) || !read(8,hcs2) ||
            !read(0x10,hcc) || !read(0x14,db) || !read(0x18,rt)) return fail();
        op_=cap&255; db_=db&~3u; rt_=(rt&~31u)+0x20;
        const unsigned actualScratch=(((hcs2>>21)&31)<<5)|((hcs2>>27)&31);
        if (op_<0x20 || (op_&3) || op_>io_.aperture ||
            io_.aperture-op_<0x3c || !db_ || db_>io_.aperture ||
            io_.aperture-db_<8 || rt_<0x20 || rt_>io_.aperture ||
            io_.aperture-rt_<0x20 || !(hcs&255) || !((hcs>>8)&0x7ff) ||
            actualScratch!=scratchCount ||
            !workspace_.layout_matches((hcc&1)?64:32,scratchCount,scratchPage,(hcc&4)!=0) ||
            !read(op_,cmd) || !read(op_+4,status) || !io_.command(io_.context,pci) ||
            (cmd&1) || !(status&1) || (status&(1u<<11)) || (pci&4) || !(pci&2)) return fail();
        if (scratchCount && (!read(op_+8,pages) || scratchPage<4096 ||
            scratchPage>65536 || (scratchPage&(scratchPage-1)) ||
            !(pages & (1u<<(__builtin_ctzll(scratchPage)-12))))) return fail();
        // Reset only the claimed, halted controller with bus mastering off.
        if (!write(op_,(cmd&~(1u|4u|8u))|2u) ||
            !poll(op_,2,0,budget) || !poll(op_+4,1u|(1u<<11),1,budget)) return fail();
        if (!admit_vtd_requester(handle_,owner_) ||
            !commit_vtd_activation(handle_,owner_)) return fail();
        // Active registry authority is required for every pointer publication.
        if (!view(W::Event,eventView_,Direction::DeviceWrite) ||
            !pointer_register(W::Dcbaa,op_+0x30,Direction::DeviceRead) ||
            !pointer_register(W::Command,op_+0x18,Direction::DeviceRead,1) ||
            !write(rt_+8,1) ||
            !pointer_register(W::Erst,rt_+0x10,Direction::DeviceRead) ||
            !pointer_register(W::Event,rt_+0x18,Direction::DeviceWrite) ||
            !write(rt_,0) || !write(op_+0x38,1) ||
            !io_.command(io_.context,pci) || (pci&4) ||
            !io_.write_command(io_.context,uint16_t(pci|4)) ||
            !io_.command(io_.context,pci) || !(pci&4) ||
            !write(op_,1) || !poll(op_+4,1,0,budget)) return contain();
        state_=State::Running; return true;
    }

bool XhciLiveTransport::no_op(unsigned budget) {
        uint32_t result=0;
        return submit_command(Command::NoOp,0,0,0,budget,result);
    }

bool XhciLiveTransport::enable_slot(unsigned budget) {
        uint32_t result=0;
        if (slot_ || !submit_command(Command::EnableSlot,0,0,0,budget,result)) return false;
        const unsigned slot=result>>24;
        if (slot!=1 || !workspace_.bind_slot(slot)) return fail();
        slot_=slot; return true;
    }

bool XhciLiveTransport::context_command(Command command,unsigned budget,unsigned endpoint) {
        if (!slot_ || (command!=Command::AddressDevice && command!=Command::ConfigureEndpoint &&
            command!=Command::StopEndpoint) ||
            (command==Command::AddressDevice && addressed_) ||
            (command!=Command::AddressDevice && !addressed_) ||
            (command==Command::ConfigureEndpoint && endpoint_) ||
            (command==Command::StopEndpoint && endpoint_!=endpoint) ||
            ((command==Command::StopEndpoint || command==Command::ConfigureEndpoint) &&
             (endpoint<3 || endpoint>31 || !(endpoint&1))) ||
            (command==Command::AddressDevice && endpoint)) return false;
        W::View v{};
        if (command!=Command::StopEndpoint && !view(W::InputContext,v,Direction::DeviceRead))
            return false;
        if (command!=Command::StopEndpoint) {
            const unsigned stride=workspace_.context_bytes();
            const auto* bytes=static_cast<const uint8_t*>(v.cpu);
            const auto* flags=reinterpret_cast<const uint32_t*>(bytes);
            const unsigned dci=command==Command::AddressDevice ? 1u : endpoint;
            const uint32_t expected=1u|(1u<<dci);
            if (flags[0] || flags[1]!=expected || (dci+2)*stride>v.bytes) return false;
            const auto* ep=reinterpret_cast<const uint32_t*>(bytes+(dci+1)*stride);
            W::View ring{};
            if (!view(dci==1 ? W::Ep0Ring : W::HidRing,ring,Direction::DeviceRead) ||
                ((ep[1]>>3)&7)!=(dci==1 ? 4u : 7u) || ((ep[0]>>10)&31) ||
                !(ep[1]>>16) || (dci!=1 && (ep[1]>>16)>64) ||
                (uint64_t(ep[2])|(uint64_t(ep[3])<<32))!=(ring.iova|1u)) return false;
        }
        uint32_t result=0;
        const bool ok=submit_command(command,v.iova,slot_,
            command==Command::StopEndpoint ? endpoint : 0,budget,result);
        if (ok && command==Command::AddressDevice) addressed_=true;
        if (ok && command==Command::ConfigureEndpoint) endpoint_=endpoint;
        if (ok && command==Command::StopEndpoint) endpoint_=0;
        return ok;
    }

bool XhciLiveTransport::control(uint64_t setup,unsigned length,bool input,unsigned budget) {
        const unsigned requestType=unsigned(setup&255), request=unsigned((setup>>8)&255);
        if (state_!=State::Running || !addressed_ || !slot_ || busy_ || length>256 || !budget ||
            ((setup>>48)&65535)!=length || (length && bool(requestType&128)!=input) ||
            (requestType!=0x80 || (request!=0 && request!=6 && request!=8))) return false;
        W::View buffer{};
        if (length && (!view(W::ControlBuffer,buffer,Direction::Both) || length>buffer.bytes))
            return false;
        Trb trbs[3]{{setup,8,(2u<<10)|64u|((length ? (input?3u:2u) : 0u)<<16)},
            {buffer.iova,length,(3u<<10)|16u|(input?1u<<16:0u)},
            {0,0,(4u<<10)|32u|((!input || !length)?1u<<16:0u)}};
        if (!length) trbs[1]=trbs[2];
        const unsigned count=length?3:2;
        uint64_t addresses[3]{}; uint32_t result=0;
        busy_=true;
        if (!publish(W::Ep0Ring,ep0_,8,trbs,count,addresses) || !write(db_+4*slot_,1) ||
            !wait_event(32,addresses,count,slot_,1,budget,result)) return fail();
        busy_=false; return true;
    }

bool XhciLiveTransport::interrupt(unsigned bytes,unsigned budget) {
        W::View v{};
        if (state_!=State::Running || !slot_ || !endpoint_ || busy_ || !bytes ||
            !budget || !view(W::HidReport,v,Direction::DeviceWrite) || bytes>v.bytes) return false;
        Trb t{v.iova,bytes,(1u<<10)|32u};
        uint64_t address[1]{}; uint32_t result=0;
        busy_=true;
        if (!publish(W::HidRing,interrupt_,8,&t,1,address) ||
            !write(db_+4*slot_,endpoint_) ||
            !wait_event(32,address,1,slot_,endpoint_,budget,result)) return fail();
        busy_=false; return true;
    }

bool XhciLiveTransport::close_submissions(unsigned budget) {
        if (state_!=State::Running || busy_ || !budget) return false;
        state_=State::Closing;
        if (slot_) {
            uint32_t result=0;
            if (!submit_command(Command::DisableSlot,0,slot_,0,budget,result,true)) return false;
            slot_=endpoint_=0; addressed_=false;
        }
        return true;
    }

bool XhciLiveTransport::settled() {
        uint32_t cmd=0,status=0;
        if (state_!=State::Closing || busy_ || slot_ || !read(op_,cmd) ||
            !read(op_+4,status) || (cmd&1) || !(status&1) || (status&(1u<<11))) return false;
        // Revocation has already closed registry permits. The view was
        // captured while active and remains pinned until the fence completes.
        if (!eventView_.cpu) return false;
        const auto* ring=static_cast<const Trb*>(eventView_.cpu);
        if ((__atomic_load_n(&ring[eventIndex_].control,__ATOMIC_ACQUIRE)&1)==eventCycle_)
            return false;
        state_=State::Halted; return true;
    }

} }
