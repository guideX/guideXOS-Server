#include "xhci_controller_session.h"

namespace kernel { namespace dma_authority {
bool XhciControllerSession::admitted(void* p) {
    auto& s=self(p);
    return s.platform_.admitted && s.platform_.admitted(s.platform_.context);
}
bool XhciControllerSession::current(void* p) {
    auto& s=self(p);
    return admitted(p) && s.claimed_ && pci_xhci_owner().current(s.id_,s.operation_) &&
        s.raw_.current && s.raw_.current(s.raw_.context,s.id_);
}
bool XhciControllerSession::current_id(void* p,const Identity& id) {
    return same(self(p).id_,id) && current(p);
}
bool XhciControllerSession::read(void* p,uint32_t o,uint32_t& v) {
    auto& s=self(p);
    return current(p) && s.raw_.read32 && s.raw_.read32(s.raw_.context,o,v);
}
bool XhciControllerSession::write(void* p,uint32_t o,uint32_t v) {
    auto& s=self(p);
    return current(p) && s.raw_.write32 && s.raw_.write32(s.raw_.context,o,v);
}
bool XhciControllerSession::command(void* p,uint16_t& v) {
    auto& s=self(p);
    return current(p) && s.raw_.command && s.raw_.command(s.raw_.context,v);
}
bool XhciControllerSession::write_command(void* p,uint16_t v) {
    auto& s=self(p);
    return current(p) && s.raw_.write_command && s.raw_.write_command(s.raw_.context,v);
}
bool XhciControllerSession::close_submissions(void* p) {
    auto& s=self(p);
    if (s.transport_.state()==XhciLiveTransport::State::Closing) return true;
    return s.transport_.state()==XhciLiveTransport::State::Empty &&
        s.raw_.close_submissions && s.raw_.close_submissions(s.raw_.context);
}
bool XhciControllerSession::settle(void* p) {
    auto& s=self(p);
    if (s.transport_.state()==XhciLiveTransport::State::Closing) return s.transport_.settled();
    return s.transport_.state()==XhciLiveTransport::State::Empty &&
        s.raw_.settle && s.raw_.settle(s.raw_.context);
}
bool XhciControllerSession::fence(void* p) {
    auto& s=self(p);
    return current(p) && s.raw_.fence && s.raw_.fence(s.raw_.context);
}
bool XhciControllerSession::abort() {
    started_=false;
    if (claimed_) pci_xhci_owner().invalidate(id_,operation_);
    // The session and all mappings remain pinned after uncertain failure.
    return false;
}
bool XhciControllerSession::initialize(const PciXhciOwner::Function& function,
        uint64_t owner,XhciPlatformBinding platform,unsigned polls) {
    if (claimed_ || !owner || !polls || !platform.admitted || !platform.bind) return false;
    platform_=platform;
    if (!admitted(this) || !pci_xhci_owner().claim(function,owner,id_,operation_)) return false;
    claimed_=true;
    VtdPlatform vtd{};
    uint64_t base=0,bytes=0;
    uint8_t hostBits=0;
    if (!platform_.bind(platform_.context,id_,raw_,vtd,base,bytes,hostBits) ||
        !current(this) || !raw_.aperture) return abort();
    XhciAccess access{this,current_id,read,write,command,write_command,
                      close_submissions,settle,fence,raw_.aperture};
    ownership_=XhciOwnership(access,id_);
    if (!ownership_.acquire(polls) || !ownership_.quiesce(polls) ||
        !pci_xhci_owner().complete(id_,operation_,ownership_)) return abort();
    vtd.controller=&ownership_; vtd.stopPolls=polls;
    if (!initialize_vtd_backend(vtd,id_,base,bytes,hostBits,polls)) return abort();
    handle_=discover_vtd_requester(id_.segment,id_.bus,id_.device,id_.function);
    uint32_t hcs=0,hcc=0,cap=0,pages=0;
    if (!handle_.generation || !read(this,0,cap) || !read(this,8,hcs) ||
        !read(this,0x10,hcc) || !read(this,(cap&255u)+8,pages)) return abort();
    const unsigned scratch=(((hcs>>21)&31)<<5)|((hcs>>27)&31);
    uint64_t page=0;
    if (scratch) for (unsigned i=0;i<5;++i) if (pages&(1u<<i)) {
        page=4096ULL<<i; break;
    }
    if (!workspace_.prepare(handle_,owner,(hcc&1)?64:32,scratch,page,(hcc&4)!=0))
        return abort();
    XhciTransportIo io{this,admitted,current,read,write,command,write_command,raw_.aperture};
    if (!transport_.bind(io,handle_,owner) || !transport_.start(scratch,page,polls)) return abort();
    started_=true; return true;
}
bool XhciControllerSession::close(unsigned polls) {
    if (!started_) return false;
    started_=false;
    if (!transport_.close_submissions(polls) || !workspace_.close() ||
        !release_pci_xhci(id_,operation_,handle_)) return abort();
    claimed_=false; handle_={}; return true;
}
} }
