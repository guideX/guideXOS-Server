#include "../kernel/core/vtd_backend.h"
#include "../kernel/core/dma_owned_backend.h"
#include "kernel/vtd_route.h"
#include <cstdio>
using namespace kernel::dma_authority;
using namespace kernel;
static unsigned checks, failures;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; std::printf("FAIL %d %s\n",__LINE__,#x); } } while(0)
struct Hardware {
    uint32_t status=0;
    uint64_t root=0,cc=0,tlb=0;
    unsigned writes=0;
    bool timeout=false, enableFail=false, drainCaps=true;
    static uint32_t r32(void* p,unsigned o) {
        auto& h=*static_cast<Hardware*>(p);
        if(o==0) return 0x10;
        if(o==0x1c) return h.status;
        if(o==0x34) return 0;
        return UINT32_MAX;
    }
    static uint64_t r64(void* p,unsigned o) {
        auto& h=*static_cast<Hardware*>(p);
        if(o==8) return (47ULL<<16)|(1ULL<<10)|(h.drainCaps ? (1ULL<<55)|(1ULL<<54) : 0);
        if(o==0x10) return 1|(0x10ULL<<8);
        if(o==0x20) return h.root;
        if(o==0x28) return h.cc;
        if(o==0x108) return h.tlb;
        return UINT64_MAX;
    }
    static void w32(void* p,unsigned o,uint32_t v) {
        auto& h=*static_cast<Hardware*>(p); ++h.writes;
        if(o==0x18) {
            if(v&(1u<<30)) h.status|=1u<<30;
            if(v&(1u<<31)) { if(!h.enableFail) h.status|=1u<<31; }
            else h.status&=~(1u<<31);
        }
    }
    static void w64(void* p,unsigned o,uint64_t v) {
        auto& h=*static_cast<Hardware*>(p); ++h.writes;
        if(o==0x20) h.root=v;
        if(o==0x28) h.cc=h.timeout?v:(1ULL<<59);
        if(o==0x108) h.tlb=h.timeout?v:(1ULL<<57);
    }
    vtd::Registers io() { return {this,r32,r64,w32,w64,4096}; }
};
static bool pci(void*,uint8_t,uint8_t,uint8_t,uint8_t,uint32_t&);
static intel_dmar::Table routeTable{};
struct Platform {
    Identity id{0,0,3,0,0x1234,0x5678,0x0c0330,1,42};
    bool authorized=true, drained=true;
    uint32_t regs[32]{};
    uint16_t command=0;
    static bool current(void* p,const Identity& id) { return same(static_cast<Platform*>(p)->id,id); }
    static bool read(void* p,uint32_t off,uint32_t& v) {
        auto& x=*static_cast<Platform*>(p);
        if (off>=sizeof(x.regs) || (off&3)) return false;
        v=x.regs[off/4]; return true;
    }
    static bool write(void* p,uint32_t off,uint32_t v) {
        auto& x=*static_cast<Platform*>(p);
        if (off!=0x40) return false;
        x.regs[off/4]=v; x.regs[0x44/4]=1; return true;
    }
    static bool readCommand(void* p,uint16_t& v) { v=static_cast<Platform*>(p)->command; return true; }
    static bool writeCommand(void* p,uint16_t v) { static_cast<Platform*>(p)->command=v; return true; }
    static bool settle(void*) { return true; }
    XhciOwnership controller;
    Platform() : controller({this,current,read,write,readCommand,writeCommand,settle,settle,settle,
                             sizeof(regs)},id) {
        regs[0]=0x40; regs[0x44/4]=1;
        controller.acquire(3); controller.quiesce(3);
    }
    static bool observe(void* p,uint16_t s,uint8_t b,uint8_t d,uint8_t f,Identity& id,unsigned& w) {
        auto& x=*static_cast<Platform*>(p); id=x.id; w=64;
        return s==id.segment && b==id.bus && d==id.device && f==id.function;
    }
    static bool authorize(void* p,const Identity&,uint64_t reg,uint64_t base,uint64_t bytes) {
        return static_cast<Platform*>(p)->authorized && reg==0xfed90000 &&
            base==0x100000 && bytes==vtd_image::TablePages*4096;
    }
    static bool owns(void*,const Identity&,uint64_t p,uint64_t n) {
        return p>=0x400000 && p<0x500000 && n<=0x500000-p;
    }
    static bool ready(void*,const Identity&) { return true; }
    static bool drain(void* p,const Identity&) { return static_cast<Platform*>(p)->drained; }
    VtdPlatform hooks() {
        routeTable.status=intel_dmar::ParseStatus::Valid; routeTable.hostAddressWidth=47;
        routeTable.drhdCount=1; routeTable.drhd[0].registerBase=0xfed90000;
        routeTable.drhd[0].scopeCount=1;
        auto& s=routeTable.drhd[0].scopes[0];
        s.type=1; s.startBus=0; s.pathCount=1; s.path[0]={3,0};
        intel_dmar::PciPath path{}; path.valid=true; path.count=1;
        path.entries[0]={0,3,0};
        return {this,observe,authorize,owns,ready,drain,&routeTable,path,pci,&controller,3,
                [](const Identity&,uint64_t base) { return base==0xfed90000; }};
    }
};
alignas(4096) static uint64_t tables[vtd_image::TablePages][512];
static bool pci(void*,uint8_t b,uint8_t d,uint8_t f,uint8_t o,uint32_t& v) {
    if(b || d!=3 || f) return false;
    if(o==0) v=0x56781234;
    else if(o==8) v=0x0c033000;
    else if(o==12) v=0;
    else return false;
    return true;
}
int main(int argc,char** argv) {
    {
        Hardware hw; Platform p; VtdBackend v;
        auto hooks=p.hooks(); hooks.membership=nullptr;
        CHECK(!v.initialize(hooks,p.id,0xfed90000,hw.io(),tables,0x100000,48,10));
        CHECK(hw.writes==0);
        hooks.membership=[](const Identity&,uint64_t) { return false; };
        CHECK(!v.initialize(hooks,p.id,0xfed90000,hw.io(),tables,0x100000,48,10));
        CHECK(hw.writes==0);
    }
    {
        Hardware hw; vtd::Unit u;
        CHECK(!u.start(hw.io(),0x100000,48,false,10));
        CHECK(!hw.writes);
        CHECK(!u.start(hw.io(),0x100001,48,true,10));
        CHECK(u.start(hw.io(),0x100000,48,true,10));
        CHECK(u.state()==vtd::State::Enabled);
        CHECK(u.synchronize());
        CHECK(!u.drain_exclusive(false));
        CHECK(u.drain_exclusive(true));
        CHECK(!u.disable(false));
        CHECK(u.disable(true));
        CHECK(!u.synchronize());
    }
    {
        Hardware hw; hw.drainCaps=false; vtd::Unit u;
        CHECK(u.start(hw.io(),0x100000,48,true,10));
        CHECK(!u.drain_exclusive(true));
    }
    {
        Hardware hw; hw.timeout=true; vtd::Unit u;
        CHECK(!u.start(hw.io(),0x100000,48,true,3));
        CHECK(u.state()==vtd::State::Uncertain);
        CHECK(!u.disable(true));
    }
    {
        Hardware hw; hw.enableFail=true; vtd::Unit u;
        CHECK(!u.start(hw.io(),0x100000,48,true,3));
        CHECK(u.state()==vtd::State::Uncertain);
    }
    {
        Hardware hw; Platform p; VtdBackend v; OwnedPages pages;
        CHECK(pages.initialize(0x400000));
        OwnedBackend owned(pages,v.backend); Registry registry(&owned.backend);
        CHECK(v.initialize(p.hooks(),p.id,0xfed90000,hw.io(),tables,0x100000,48,10));
        Handle h=registry.discover(0,0,3,0);
        CHECK(h.generation!=0);
        OwnedPages::Token token{}; uint64_t physical=0;
        CHECK(pages.allocate(42,1,4096,Direction::Both,token,physical));
        Buffer b{physical,v.next_iova(),4096,42,1,Direction::Both};
        CHECK(!registry.map(h,43,b));
        CHECK(registry.map(h,42,b));
        CHECK(!pages.release(token));
        CHECK(registry.admit(h,42));
        CHECK(registry.active(h,42));
        CHECK(registry.permits(h,42,1,b.iova,4096,Direction::DeviceWrite));
        CHECK(!registry.permits(h,42,2,b.iova,4096,Direction::DeviceWrite));
        CHECK(!registry.permits(h,42,1,b.iova+4096,1,Direction::DeviceRead));
        CHECK(registry.revoke(h));
        CHECK(!registry.permits(h,42,1,b.iova,4096,Direction::DeviceWrite));
        CHECK(pages.release(token));
        CHECK(!pages.release(token));
        CHECK(registry.release(h));
    }
    {
        Hardware hw; Platform p; VtdBackend v; OwnedPages pages;
        CHECK(pages.initialize(0x400000));
        OwnedBackend owned(pages,v.backend); Registry registry(&owned.backend);
        CHECK(v.initialize(p.hooks(),p.id,0xfed90000,hw.io(),tables,0x100000,48,10));
        Handle h=registry.discover(0,0,3,0);
        OwnedPages::Token token{}; uint64_t physical=0;
        CHECK(pages.allocate(42,1,4096,Direction::DeviceRead,token,physical));
        Buffer b{physical,v.next_iova(),4096,42,1,Direction::DeviceRead};
        hw.timeout=true;
        CHECK(!registry.map(h,42,b));
        CHECK(registry.state(h)==State::Quarantined);
        CHECK(!pages.release(token));
    }
    {
        Hardware hw; Platform p; VtdBackend v; OwnedPages pages;
        CHECK(pages.initialize(0x400000));
        OwnedBackend owned(pages,v.backend); Registry registry(&owned.backend);
        CHECK(v.initialize(p.hooks(),p.id,0xfed90000,hw.io(),tables,0x100000,48,10));
        Handle h=registry.discover(0,0,3,0);
        OwnedPages::Token token{}; uint64_t physical=0;
        CHECK(pages.allocate(42,1,4096,Direction::DeviceRead,token,physical));
        Buffer b{physical,v.next_iova(),4096,42,1,Direction::DeviceRead};
        CHECK(registry.map(h,42,b) && registry.admit(h,42) && registry.active(h,42));
        p.drained=false;
        CHECK(!registry.revoke(h));
        CHECK(registry.state(h)==State::Quarantined);
        CHECK(!pages.release(token));
    }
    {
        Hardware hw; Platform p; VtdBackend v; OwnedPages pages;
        CHECK(pages.initialize(0x400000));
        OwnedBackend owned(pages,v.backend); Registry registry(&owned.backend);
        CHECK(v.initialize(p.hooks(),p.id,0xfed90000,hw.io(),tables,0x100000,48,10));
        auto h=registry.discover(0,0,3,0);
        OwnedPages::Token token{}; uint64_t physical=0;
        CHECK(pages.allocate(42,1,4096,Direction::DeviceRead,token,physical));
        Buffer b{physical,v.next_iova(),4096,42,1,Direction::DeviceRead};
        CHECK(registry.map(h,42,b) && registry.admit(h,42) && registry.active(h,42));
        p.authorized=false;
        CHECK(!registry.revoke(h));
        CHECK(registry.state(h)==State::Quarantined && !pages.release(token));
    }
    {
        static intel_dmar::Table t{};
        t.status=intel_dmar::ParseStatus::Valid; t.drhdCount=1;
        t.drhd[0].segment=0; t.drhd[0].registerBase=0xfed90000;
        t.drhd[0].scopeCount=1;
        auto& s=t.drhd[0].scopes[0];
        s.type=1; s.startBus=0; s.pathCount=1; s.path[0]={3,0};
        intel_dmar::PciPath path{}; path.valid=true; path.count=1;
        path.entries[0]={0,3,0}; vtd::RouteEvidence route{};
        CHECK(vtd::resolve(t,path,1,pci,nullptr,route));
        CHECK(route.route.registerBase==0xfed90000);
        CHECK(!vtd::resolve(t,path,0,pci,nullptr,route));
        path.entries[0].device=4;
        CHECK(!vtd::resolve(t,path,1,pci,nullptr,route));
        path.entries[0].device=3;
        t.drhdCount=2; t.drhd[1]=t.drhd[0]; t.drhd[1].registerBase=0xfeda0000;
        CHECK(!vtd::resolve(t,path,1,pci,nullptr,route));
        CHECK(route.route.status==intel_dmar::RouteStatus::Ambiguous);
        t.rmrrCount=1; t.rmrr[0].base=0x400000; t.rmrr[0].length=4096;
        CHECK(!vtd::excludes_reserved(t,0x400000,4096));
        CHECK(vtd::excludes_reserved(t,0x500000,4096));
    }
    if (argc==2) {
        static uint8_t bytes[65536];
        static intel_dmar::Table parsed{};
        FILE* f=std::fopen(argv[1],"rb");
        CHECK(f!=nullptr);
        if (f) {
            unsigned n=unsigned(std::fread(bytes,1,sizeof(bytes),f));
            std::fclose(f);
            CHECK(intel_dmar::parse(bytes,n,&parsed)==intel_dmar::ParseStatus::Valid);
            CHECK(parsed.drhdCount>0);
            std::printf("Captured DMAR: %u bytes, %u DRHD, %u RMRR, host width %u\n",
                n,parsed.drhdCount,parsed.rmrrCount,unsigned(parsed.hostAddressWidth)+1);
        }
    }
    std::printf("VT-d production engine: %u/%u PASS (%u failures)\n",checks-failures,checks,failures);
    return failures?1:0;
}
