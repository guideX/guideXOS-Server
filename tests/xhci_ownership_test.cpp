#include "../kernel/core/xhci_ownership.h"
#include <stdio.h>
using namespace kernel::dma_authority;
static unsigned checks=0, failures=0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; printf("FAIL %d: %s\n",__LINE__,#x); } } while (0)
struct Fixture {
    Identity id{0,0,3,0,0x1234,0x5678,0x0c0330,1,7};
    uint32_t reg[1024]{};
    uint16_t pci=7;
    bool claim=true, readable=true, handoff=true, halt=true, settled=true, fenced=true;
    bool bmeWrite=true, close=true, smiWrite=true;
    unsigned writes=0, polls=0, fenceCalls=0, settleCalls=0;
    Fixture() {
        reg[0]=0x40; reg[4]=0x00400000; // xECP at 0x100
        reg[0x100/4]=0x00010001; reg[0x104/4]=0xe011;
        reg[0x40/4]=5; reg[0x44/4]=0;
    }
    static Fixture& f(void* p) { return *static_cast<Fixture*>(p); }
    static bool current(void* p,const Identity& id) { return f(p).claim && same(id,f(p).id); }
    static bool read(void* p,uint32_t off,uint32_t& v) {
        auto& a=f(p); if (!a.readable || off>=sizeof(a.reg)) return false;
        v=a.reg[off/4]; return true;
    }
    static bool write(void* p,uint32_t off,uint32_t v) {
        auto& a=f(p); ++a.writes;
        if (off==0x100) {
            a.reg[off/4]=v;
            if (a.handoff) a.reg[off/4]&=~0x10000u;
        } else if (off==0x104) {
            if (!a.smiWrite) return false;
            a.reg[off/4]=v;
        } else if (off==0x40) {
            a.reg[off/4]=v;
            if (a.halt) a.reg[0x44/4]=1;
        } else return false;
        return true;
    }
    static bool command(void* p,uint16_t& v) { v=f(p).pci; return true; }
    static bool writeCommand(void* p,uint16_t v) {
        if (!f(p).bmeWrite) return false;
        f(p).pci=v; return true;
    }
    static bool closeSub(void* p) { return f(p).close; }
    static bool settle(void* p) { ++f(p).settleCalls; return f(p).settled; }
    static bool fence(void* p) { ++f(p).fenceCalls; return f(p).fenced; }
    XhciAccess io() { return {this,current,read,write,command,writeCommand,closeSub,settle,fence,sizeof(reg)}; }
};
// Exercise the same ownership protocol through the production DMA registry.
struct RegistryFixture {
    Fixture hw;
    XhciOwnership controller;
    Backend backend;
    Registry registry;
    RegistryFixture() : controller(hw.io(),hw.id),
        backend{this,observe,isolated,ready,install,drain,remove}, registry(&backend) {}
    static RegistryFixture& self(void* p) { return *static_cast<RegistryFixture*>(p); }
    static bool observe(void* p,uint16_t s,uint8_t b,uint8_t d,uint8_t f,Identity& id,unsigned& w) {
        auto& a=self(p); id=a.hw.id; w=64;
        return s==id.segment && b==id.bus && d==id.device && f==id.function && a.hw.claim;
    }
    static bool isolated(void*,const Identity&) { return true; } // hosted backend only
    static bool ready(void* p,const Identity& id) { return self(p).controller.ready_for(id); }
    static Install install(void* p,const Identity& id,const Buffer&) {
        return ready(p,id) ? Install::Complete : Install::FailedClean;
    }
    static bool drain(void* p,const Identity& id) { return self(p).controller.drain_for(id,3); }
    static bool remove(void*,const Identity&,const Buffer&) { return true; }
};
int main() {
    { Fixture f; XhciMmioAccess mmio(f.reg,f.io()); auto io=mmio.access(); uint32_t value=0;
      CHECK(io.read32(io.context,0,value) && value==0x40);
      CHECK(!io.read32(io.context,1,value)); CHECK(!io.read32(io.context,sizeof(f.reg),value));
      CHECK(io.write32(io.context,0x80,123)); CHECK(f.reg[0x80/4]==123);
      CHECK(!io.write32(io.context,sizeof(f.reg),0)); }
    { Fixture f; XhciOwnership x(f.io(),f.id);
      CHECK(x.acquire(3)); CHECK(x.result()==XhciResult::OwnershipVerified);
      CHECK(!x.ready()); CHECK(x.quiesce(3)); CHECK(x.ready()); CHECK(!(f.pci&4));
      CHECK(f.settleCalls==1 && f.fenceCalls==1); CHECK(x.snapshot().hasLegacy);
      f.pci|=4; CHECK(!x.ready()); f.pci&=~4; ++f.id.enumeration; CHECK(!x.ready()); }
    { Fixture f; f.handoff=false; XhciOwnership x(f.io(),f.id);
      CHECK(!x.acquire(3)); CHECK(x.result()==XhciResult::HandoffTimeout); CHECK(!x.quiesce(3)); }
    { Fixture f; f.reg[0x100/4]=0x01000001; XhciOwnership x(f.io(),f.id);
      CHECK(x.acquire(2)); CHECK(f.writes==1); }
    { Fixture f; f.claim=false; XhciOwnership x(f.io(),f.id);
      CHECK(!x.acquire(2)); CHECK(f.writes==0); }
    { Fixture f; ++f.id.enumeration; Identity stale=f.id; --stale.enumeration;
      XhciOwnership x(f.io(),stale); CHECK(!x.acquire(2)); CHECK(f.writes==0); }
    { Fixture f; f.reg[0x100/4]=0x0000ff02; f.reg[4]=0x03ff0000;
      XhciOwnership x(f.io(),f.id); CHECK(!x.acquire(2)); CHECK(x.result()==XhciResult::InvalidCapabilities); }
    { Fixture f; f.reg[4]=0; XhciOwnership x(f.io(),f.id);
      CHECK(x.acquire(2)); CHECK(!x.snapshot().hasLegacy); CHECK(x.quiesce(2)); CHECK(x.ready()); }
    { Fixture f; f.readable=false; XhciOwnership x(f.io(),f.id);
      CHECK(!x.acquire(2)); CHECK(x.result()==XhciResult::InvalidRegisters); }
    { Fixture f; f.reg[0x44/4]=0x800; XhciOwnership x(f.io(),f.id);
      CHECK(!x.acquire(2)); CHECK(x.result()==XhciResult::NotReady); }
    { Fixture f; f.smiWrite=false; XhciOwnership x(f.io(),f.id);
      CHECK(!x.acquire(2)); CHECK(x.result()==XhciResult::LegacyControlFailure); }
    for (unsigned n=0;n<6;++n) {
      Fixture f; XhciOwnership x(f.io(),f.id); CHECK(x.acquire(3));
      if(n==0) f.halt=false;
      if(n==1) f.settled=false;
      if(n==2) f.reg[0x58/4]=8;
      if(n==3) f.bmeWrite=false;
      if(n==4) f.fenced=false;
      if(n==5) f.close=false;
      CHECK(!x.quiesce(3)); CHECK(!x.ready());
      const XhciResult expected[]={XhciResult::HaltTimeout,XhciResult::TransferUnsettled,
        XhciResult::TransferUnsettled,XhciResult::BusMasterFailed,XhciResult::FenceFailed,
        XhciResult::StopFailed};
      CHECK(x.result()==expected[n]); }
    { Fixture f; f.reg[0x100/4]=0x00000101; // legacy next points into its control register
      XhciOwnership x(f.io(),f.id); CHECK(!x.acquire(2)); CHECK(f.writes==0); }
    { Fixture f; XhciOwnership x(f.io(),f.id);
      CHECK(x.acquire(3) && x.quiesce(3)); f.reg[0x104/4]=1;
      CHECK(!x.ready_for(f.id)); }
    { Fixture f; XhciOwnership x(f.io(),f.id);
      CHECK(x.acquire(3)); f.reg[0x100/4]|=0x10000;
      unsigned writes=f.writes;
      CHECK(!x.quiesce(3)); CHECK(f.writes==writes); }
    for (unsigned n=0;n<3;++n) {
      RegistryFixture f;
      CHECK(f.controller.acquire(3));
      if (n==0) f.hw.fenced=false;
      bool quiet=f.controller.quiesce(3);
      CHECK(quiet==(n!=0));
      auto h=f.registry.discover(0,0,3,0);
      Buffer b{0x100000,0x200000,4096,7,11,Direction::Both};
      CHECK(f.registry.map(h,7,b)==(n!=0));
      if (n==0) continue;
      CHECK(!f.registry.admit(h,8)); CHECK(f.registry.admit(h,7));
      CHECK(f.registry.active(h,7));
      if (n==2) f.hw.fenced=false;
      CHECK(f.registry.revoke(h)==(n==1));
      CHECK(!f.registry.permits(h,7,11,0x200000,4096,Direction::Both));
      CHECK(f.registry.state(h)==(n==1 ? State::Revoked : State::Quarantined));
      CHECK(f.registry.release(h)==(n==1));
    }
    printf("xHCI ownership: %u/%u PASS (%u failures)\n",checks-failures,checks,failures);
    return failures?1:0;
}
