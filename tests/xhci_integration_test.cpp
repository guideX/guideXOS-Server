#include "../kernel/core/xhci_dma_workspace.h"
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
} }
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
    printf("xHCI integration: %u/%u PASS, %u failures\n",checks-failures,checks,failures);
    return failures ? 1 : 0;
}
