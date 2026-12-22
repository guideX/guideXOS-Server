#include "../kernel/core/xhci_dma_workspace.h"
#include "../kernel/core/xhci_live_transport.h"
#include "../kernel/core/pci_xhci_owner.h"
#include "../kernel/core/dma_owned_backend.h"
#include <thread>
#include <atomic>
#include <stdio.h>
using namespace kernel::dma_authority;
static unsigned checks=0, failures=0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; printf("FAIL %d: %s\n",__LINE__,#x); } } while (0)
static bool pciRead(void* p,uint16_t s,uint8_t b,uint8_t d,uint8_t f,uint8_t o,uint32_t& v) {
    if (s || b || d!=3 || f) return false;
    v=o==0 ? *static_cast<uint32_t*>(p) : 0x0c033000; return true;
}
struct ControllerFixture {
    PciXhciOwner& owner; Identity id; uint64_t op;
    uint32_t regs[32]{};
    static ControllerFixture& self(void* p) { return *static_cast<ControllerFixture*>(p); }
    static bool current(void* p,const Identity& id) {
        auto& x=self(p); return x.owner.current(id,x.op);
    }
    static bool read(void* p,uint32_t o,uint32_t& v) {
        if (o>=sizeof(self(p).regs) || (o&3)) return false;
        v=self(p).regs[o/4]; return true;
    }
    static bool write(void* p,uint32_t o,uint32_t v) {
        if (o!=0x40) return false;
        self(p).regs[o/4]=v; self(p).regs[0x44/4]=1; return true;
    }
    static bool command(void*,uint16_t& v) { v=0; return true; }
    static bool writeCommand(void*,uint16_t v) { return !(v&4); }
    static bool yes(void*) { return true; }
    bool prepare() {
        regs[0]=0x40; regs[0x10/4]=1; regs[0x44/4]=1;
        XhciOwnership controller({this,current,read,write,command,writeCommand,yes,yes,yes,
                                  sizeof(regs)},id);
        return controller.acquire(3) && controller.quiesce(3) && owner.complete(id,op,controller);
    }
};
struct OwnerRegistry {
    PciXhciOwner& owner;
    static bool observe(void* p,uint16_t s,uint8_t b,uint8_t d,uint8_t f,Identity& id,unsigned& w) {
        return static_cast<OwnerRegistry*>(p)->owner.observe(s,b,d,f,id,w);
    }
    Backend backend{this,observe,nullptr,nullptr,nullptr,nullptr,nullptr};
    Registry registry{&backend};
};
namespace kernel { namespace dma_authority {
struct Fixture {
    Identity id{0,0,3,0,0x1234,0x5678,0x0c0330,1,7};
    bool drain=true, remove=true, partial=false;
    unsigned next=0, installs=0;
    OwnedPages pages;
    static Fixture& self(void* p) { return *static_cast<Fixture*>(p); }
    static bool observe(void* p,uint16_t s,uint8_t b,uint8_t d,uint8_t f,Identity& id,unsigned& w) {
        auto& a=self(p); id=a.id; w=64;
        return s==id.segment && b==id.bus && d==id.device && f==id.function;
    }
    static bool yes(void*,const Identity&) { return true; }
    static Install install(void* p,const Identity&,const Buffer&) {
        auto& a=self(p); ++a.installs;
        if (a.partial) return Install::Partial;
        ++a.next; return Install::Complete;
    }
    static bool stopped(void* p,const Identity&) { return self(p).drain; }
    static bool removed(void* p,const Identity&,const Buffer&) { return self(p).remove; }
    Backend hw{this,observe,yes,yes,install,stopped,removed};
    OwnedBackend owned{pages,hw};
    Registry registry{&owned.backend};
    alignas(4096) uint8_t storage[65536]{};
    Fixture() { pages.initialize(0x100000); }
};
static Fixture* fixture=nullptr;
bool allocate_dma_pages(uint64_t o,uint64_t e,uint64_t n,Direction d,OwnedPages::Token& t,uint64_t& p,void*& cpu) {
    if (!fixture->pages.allocate(o,e,n,d,t,p)) return false;
    cpu=fixture->storage+(p-0x100000); return true;
}
bool release_dma_pages(OwnedPages::Token t) { return fixture->pages.release(t); }
uint64_t next_vtd_iova() { return vtd_image::IovaBase+fixture->next*vtd_image::SlotBytes; }
bool map_vtd_buffer(Handle h,uint64_t o,const Buffer& b) { return fixture->registry.map(h,o,b); }
bool permits_vtd_buffer(Handle h,uint64_t o,uint64_t e,uint64_t i,uint64_t n,Direction d) {
    return fixture->registry.permits(h,o,e,i,n,d);
}
bool revoke_vtd_requester(Handle h) { return fixture->registry.revoke(h); }
bool admit_vtd_requester(Handle h,uint64_t owner) { return fixture->registry.admit(h,owner); }
bool commit_vtd_activation(Handle h,uint64_t owner) { return fixture->registry.active(h,owner); }
} }
// Register fixture consumes the same workspace TRBs that the transport
// publishes. It models completions only, and supplies no hardware evidence.
struct TransportFixture {
    using W=XhciDmaWorkspace;
    W& workspace;
    uint32_t regs[0x2000/4]{};
    uint16_t pci=2;
    bool admitted=true, valid=true, complete=true, wrong=false;
    unsigned writes=0,commandIndex=0,controlIndex=0,interruptIndex=0,eventIndex=0,eventCycle=1;
    unsigned commandCycle=1,controlCycle=1,interruptCycle=1;
    explicit TransportFixture(W& w) : workspace(w) {
        regs[0]=0x40; regs[1]=1|(1u<<8); regs[4]=5;
        regs[0x14/4]=0x1000; regs[0x18/4]=0x800;
        regs[0x44/4]=1;
    }
    static TransportFixture& self(void* p) { return *static_cast<TransportFixture*>(p); }
    static bool platform(void* p) { return self(p).admitted; }
    static bool current(void* p) { return self(p).valid; }
    static bool read(void* p,uint32_t o,uint32_t& v) {
        auto& f=self(p);
        if ((o&3) || o>=sizeof(f.regs)) return false;
        v=f.regs[o/4]; return true;
    }
    static bool command(void* p,uint16_t& v) { v=self(p).pci; return true; }
    static bool write_command(void* p,uint16_t v) { self(p).pci=v; return true; }
    void event(unsigned type,uint64_t pointer,unsigned slot,unsigned ep) {
        W::View v{};
        if (!workspace.view(W::Event,v)) return;
        auto* words=static_cast<uint32_t*>(v.cpu)+eventIndex*4;
        if (wrong) pointer+=16;
        words[0]=uint32_t(pointer); words[1]=uint32_t(pointer>>32); words[2]=1u<<24;
        words[3]=(type<<10)|(slot<<24)|(ep<<16)|eventCycle;
        if (++eventIndex==64) { eventIndex=0; eventCycle^=1; }
    }
    void consume(unsigned& index,unsigned& cycle,unsigned size) {
        if (++index==size-1) { index=0; cycle^=1; }
    }
    void doorbell(uint32_t o,uint32_t value) {
        if (!complete) return;
        W::View v{};
        if (o==0x1000 && workspace.view(W::Command,v)) {
            auto* t=static_cast<uint32_t*>(v.cpu)+commandIndex*4;
            const unsigned type=(t[3]>>10)&63;
            CHECK((t[3]&1)==commandCycle);
            const unsigned slot=type==9 ? 1 : (t[3]>>24);
            event(33,v.iova+commandIndex*16,slot,0);
            consume(commandIndex,commandCycle,64);
        } else if (o==0x1004 && workspace.view(value==1 ? W::Ep0Ring : W::HidRing,v)) {
            unsigned& index=value==1 ? controlIndex : interruptIndex;
            unsigned& cycle=value==1 ? controlCycle : interruptCycle;
            for (unsigned n=0;n<3;++n) {
                auto* t=static_cast<uint32_t*>(v.cpu)+index*4;
                const unsigned type=(t[3]>>10)&63;
                CHECK((t[3]&1)==cycle);
                const uint64_t ptr=v.iova+index*16;
                consume(index,cycle,8);
                if (type==4 || type==1) { event(32,ptr,1,value); return; }
            }
        }
    }
    static bool write(void* p,uint32_t o,uint32_t v) {
        auto& f=self(p);
        if ((o&3) || o>=sizeof(f.regs)) return false;
        ++f.writes; f.regs[o/4]=v;
        if (o==0x40) {
            if (v&2) { f.regs[o/4]=0; f.regs[0x44/4]=1; }
            else f.regs[0x44/4]=(v&1) ? 0 : 1;
        }
        if (o==0x1000 || o==0x1004) f.doorbell(o,v);
        return true;
    }
    XhciTransportIo io() {
        return {this,platform,current,read,write,command,write_command,sizeof(regs)};
    }
};
static void transport_tests() {
    using W=XhciDmaWorkspace;
    using T=XhciLiveTransport;
    {
        Fixture f; fixture=&f; const auto h=f.registry.discover(0,0,3,0);
        W w; CHECK(w.prepare(h,7,64,0,0,true));
        TransportFixture hw(w); T t(hw.io(),w,h,7);
        hw.admitted=false; CHECK(!t.start(0,0,8)); CHECK(hw.writes==0);
        hw.admitted=true; CHECK(t.start(0,0,8)); CHECK(hw.pci&4);
        W::View cmd{},event{},dcbaa{},input{},ep0{},hid{},erst{};
        CHECK(w.view(W::Command,cmd)); CHECK(w.view(W::Event,event));
        CHECK(w.view(W::Dcbaa,dcbaa)); CHECK(w.view(W::InputContext,input));
        CHECK(w.view(W::Ep0Ring,ep0)); CHECK(w.view(W::HidRing,hid));
        CHECK(w.view(W::Erst,erst));
        CHECK(hw.regs[(0x40+0x30)/4]==uint32_t(dcbaa.iova));
        CHECK(hw.regs[(0x40+0x18)/4]==(uint32_t(cmd.iova)|1));
        CHECK(hw.regs[(0x820+0x10)/4]==uint32_t(erst.iova));
        CHECK(hw.regs[(0x820+0x18)/4]==uint32_t(event.iova));
        for (unsigned i=0;i<70;++i) CHECK(t.no_op(8));
        CHECK(hw.commandIndex==7 && hw.commandCycle==0);
        CHECK(hw.eventIndex==6 && hw.eventCycle==0);
        CHECK(t.enable_slot(8)); CHECK(!t.enable_slot(8));
        CHECK(!t.control(0,0,false,8));
        auto* words=static_cast<uint32_t*>(input.cpu);
        words[1]=3; auto* ep=words+32;
        ep[1]=(64u<<16)|(4u<<3); ep[2]=uint32_t(ep0.iova)|1; ep[3]=uint32_t(ep0.iova>>32);
        CHECK(t.context_command(T::Command::AddressDevice,8));
        CHECK(!t.context_command(T::Command::AddressDevice,8));
        const uint64_t getDescriptor=(8ULL<<48)|(1ULL<<32)|(1ULL<<16)|(6ULL<<8)|0x80;
        for (unsigned i=0;i<8;++i) CHECK(t.control(getDescriptor,8,true,8));
        CHECK(!t.control(getDescriptor,9,true,8));
        CHECK(!t.control(getDescriptor,8,false,8));
        CHECK(!t.control((8ULL<<48)|(9ULL<<8)|0x80,8,true,8));
        for (unsigned i=0;i<33*64/4;++i) words[i]=0;
        words[1]=1u|(1u<<3); ep=words+4*64/4;
        ep[1]=(8u<<16)|(7u<<3); ep[2]=uint32_t(hid.iova)|1; ep[3]=uint32_t(hid.iova>>32);
        CHECK(t.context_command(T::Command::ConfigureEndpoint,8,3));
        CHECK(!t.context_command(T::Command::ConfigureEndpoint,8,5));
        for (unsigned i=0;i<10;++i) CHECK(t.interrupt(8,8));
        CHECK(!t.interrupt(65,8)); CHECK(t.close_submissions(8));
        CHECK(!t.no_op(8)); CHECK(!t.settled());
        CHECK(TransportFixture::write(&hw,0x40,0)); CHECK(t.settled());
        CHECK(w.close());
    }
    {
        Fixture f; fixture=&f; const auto h=f.registry.discover(0,0,3,0);
        W w; CHECK(w.prepare(h,7,64,0,0,true));
        TransportFixture hw(w); T t(hw.io(),w,h,7);
        CHECK(t.start(0,0,8)); hw.complete=false;
        CHECK(!t.no_op(3)); CHECK(t.state()==T::State::Fault);
        CHECK(!t.no_op(3)); CHECK(!t.close_submissions(3));
        f.drain=false; CHECK(!w.close()); CHECK(f.registry.state(h)==State::Quarantined);
    }
    {
        Fixture f; fixture=&f; const auto h=f.registry.discover(0,0,3,0);
        W w; CHECK(w.prepare(h,7,64,0,0,true));
        TransportFixture hw(w); T t(hw.io(),w,h,7);
        CHECK(t.start(0,0,8)); hw.wrong=true;
        CHECK(!t.no_op(8)); CHECK(t.state()==T::State::Fault);
        hw.valid=false; CHECK(!t.no_op(8));
    }
}
int main() {
    {
        PciXhciOwner owner; uint32_t id=0x56781234;
        PciXhciOwner::Function f{0,0,3,0,0x1234,0x5678,0x0c0330,1};
        CHECK(owner.publish(f,pciRead,&id));
        std::atomic<unsigned> winners{0}; Identity ids[16]{}; uint64_t ops[16]{};
        std::thread threads[16];
        for (unsigned i=0;i<16;++i) threads[i]=std::thread([&,i] {
            if (owner.claim(f,i+1,ids[i],ops[i])) ++winners;
        });
        for (auto& t:threads) t.join();
        CHECK(winners==1);
        unsigned winner=0; while (winner<16 && !ops[winner]) ++winner;
        if (winner<16) {
            auto a=ids[winner]; auto op=ops[winner]; auto wrong=a; ++wrong.owner;
            CHECK(!owner.current(wrong,op));
            ControllerFixture hw{owner,a,op};
            CHECK(hw.prepare());
            Identity observed{}; unsigned width=0;
            CHECK(owner.observe(0,0,3,0,observed,width) && same(observed,a) && width==64); OwnerRegistry r{owner}; auto h=r.registry.discover(0,0,3,0);
            CHECK(!owner.release(a,op,r.registry,h));
            CHECK(owner.invalidate(a,op)); CHECK(!owner.current(a,op));
            CHECK(!owner.release(a,op,r.registry,h)); CHECK(!owner.claim(f,99,wrong,op));
        }
    }
    {
        PciXhciOwner owner; uint32_t id=0x56781234;
        PciXhciOwner::Function f{0,0,3,0,0x1234,0x5678,0x0c0330,1};
        Identity a{}; uint64_t op=0; CHECK(owner.publish(f,pciRead,&id));
        auto stale=f; ++stale.enumeration; CHECK(!owner.claim(stale,7,a,op));
        auto wrong=f; ++wrong.device; CHECK(!owner.claim(wrong,7,a,op));
        CHECK(owner.claim(f,7,a,op));
        XhciOwnership invalid({},a);
        CHECK(!owner.complete(a,op,invalid));
        CHECK(owner.state()==PciXhciOwner::State::Quarantined);
    }
    {
        PciXhciOwner owner; uint32_t id=0x56781234;
        PciXhciOwner::Function f{0,0,3,0,0x1234,0x5678,0x0c0330,1};
        Identity a{}; uint64_t op=0; CHECK(owner.publish(f,pciRead,&id));
        CHECK(owner.claim(f,7,a,op)); ControllerFixture hw{owner,a,op}; CHECK(hw.prepare());
        OwnerRegistry r{owner}; auto h=r.registry.discover(0,0,3,0);
        CHECK(r.registry.revoke(h));
        id=0x11111234; CHECK(!owner.current(a,op)); CHECK(!owner.release(a,op,r.registry,h));
        id=0x56781234; CHECK(!owner.current(a,op));
        CHECK(!owner.release(a,op,r.registry,h)); CHECK(r.registry.release(h));
    }
    {
        PciXhciOwner owner; uint32_t id=0x56781234;
        PciXhciOwner::Function f{0,0,3,0,0x1234,0x5678,0x0c0330,1};
        Identity a{}; uint64_t op=0; CHECK(owner.publish(f,pciRead,&id));
        CHECK(owner.claim(f,7,a,op)); ControllerFixture hw{owner,a,op}; CHECK(hw.prepare());
        OwnerRegistry r{owner}; auto h=r.registry.discover(0,0,3,0);
        CHECK(r.registry.revoke(h)); CHECK(owner.release(a,op,r.registry,h));
        CHECK(!owner.release(a,op,r.registry,h)); CHECK(r.registry.release(h));
    }
    {
        Fixture f; fixture=&f; auto h=f.registry.discover(0,0,3,0);
        XhciDmaWorkspace w; XhciDmaWorkspace::View v{};
        CHECK(!w.prepare(h,7,48,0,0,true));
        CHECK(w.prepare(h,7,64,2,4096,true)); CHECK(f.installs==12);
        CHECK(w.view(XhciDmaWorkspace::Command,v)); CHECK(v.bytes==1024);
        CHECK(static_cast<uint64_t*>(v.cpu)[126]==v.iova);
        CHECK(reinterpret_cast<uint32_t*>(v.cpu)[255]==((6u<<10)|3u));
        XhciDmaWorkspace::View event{},erst{},output{},dcbaa{};
        CHECK(w.view(XhciDmaWorkspace::Event,event));
        CHECK(w.view(XhciDmaWorkspace::Erst,erst));
        CHECK(w.view(XhciDmaWorkspace::OutputContext,output));
        CHECK(w.view(XhciDmaWorkspace::Dcbaa,dcbaa));
        CHECK(static_cast<uint64_t*>(erst.cpu)[0]==event.iova);
        CHECK(static_cast<uint32_t*>(erst.cpu)[2]==64);
        CHECK(!w.bind_slot(1));
        CHECK((v.iova&63)==0 && v.cpu); CHECK(!w.permits(XhciDmaWorkspace::Command,0,16,Direction::DeviceRead));
        CHECK(f.registry.admit(h,7)); CHECK(f.registry.active(h,7));
        CHECK(!w.bind_slot(0)); CHECK(!w.bind_slot(256));
        CHECK(w.bind_slot(3)); CHECK(!w.bind_slot(4));
        CHECK(static_cast<uint64_t*>(dcbaa.cpu)[3]==output.iova);
        CHECK(w.permits(XhciDmaWorkspace::Command,0,16,Direction::DeviceRead));
        CHECK(!w.permits(XhciDmaWorkspace::Command,0,16,Direction::DeviceWrite));
        CHECK(!w.permits(XhciDmaWorkspace::Command,1020,16,Direction::DeviceRead));
        CHECK(w.view(XhciDmaWorkspace::ScratchArray,v));
        CHECK(static_cast<uint64_t*>(v.cpu)[1]-static_cast<uint64_t*>(v.cpu)[0]==4096);
        CHECK(w.close()); CHECK(!w.close());
    }
    {
        Fixture f; fixture=&f; auto h=f.registry.discover(0,0,3,0);
        XhciDmaWorkspace w; CHECK(!w.prepare(h,7,64,512,65536,true));
        CHECK(w.close()); // allocation failure before publication can be revoked
    }
    {
        Fixture f; fixture=&f; f.partial=true;
        auto h=f.registry.discover(0,0,3,0); XhciDmaWorkspace w;
        CHECK(!w.prepare(h,7,64,0,0,true)); CHECK(!w.close());
        CHECK(f.registry.state(h)==State::Quarantined);
    }
    {
        Fixture f; fixture=&f; auto h=f.registry.discover(0,0,3,0);
        XhciDmaWorkspace w; CHECK(w.prepare(h,7,64,0,0,true));
        f.drain=false; CHECK(!w.close()); CHECK(f.registry.state(h)==State::Quarantined);
    }
    transport_tests();
    printf("xHCI integration: %u/%u PASS, %u failures\n",checks-failures,checks,failures);
    return failures ? 1 : 0;
}
