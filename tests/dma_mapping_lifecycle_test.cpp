#include "../kernel/core/dma_owned_backend.h"
#include "../kernel/core/dma_quiescence.h"
#include <stdio.h>
using namespace kernel::dma_authority;
static unsigned checks=0, failures=0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; printf("FAIL %d: %s\n",__LINE__,#x); } } while (0)
struct Fixture {
    Identity id{0,2,3,0,0x1234,0x5678,0x0c0330,1,7};
    Install result=Install::Complete;
    unsigned step=0, fail=0, polls=0, haltAfter=2, installs=0, removes=0;
    bool operation(unsigned expected) {
        CHECK(step+1==expected); ++step; return fail!=expected;
    }
    static bool close(void* p) { return static_cast<Fixture*>(p)->operation(1); }
    static bool interrupts(void* p) { return static_cast<Fixture*>(p)->operation(2); }
    static bool halt(void* p) { return static_cast<Fixture*>(p)->operation(3); }
    static bool halted(void* p) { auto& f=*static_cast<Fixture*>(p); return ++f.polls>=f.haltAfter; }
    static bool settle(void* p) { return static_cast<Fixture*>(p)->operation(4); }
    static bool bme(void* p) {
        auto& f=*static_cast<Fixture*>(p);
        if (f.step<4) return false; // containment after a failed stop
        return f.operation(5);
    }
    static bool fence(void* p) { return static_cast<Fixture*>(p)->operation(6); }
    StopOps ops() { return {this,close,interrupts,halt,halted,settle,bme,fence}; }
    static bool observe(void* p,uint16_t s,uint8_t b,uint8_t d,uint8_t fn,Identity& out,unsigned& w) {
        auto& f=*static_cast<Fixture*>(p);
        if (s!=f.id.segment || b!=f.id.bus || d!=f.id.device || fn!=f.id.function) return false;
        out=f.id; w=64; return true;
    }
    static bool yes(void*,const Identity&) { return true; }
    static Install install(void* p,const Identity&,const Buffer&) {
        auto& f=*static_cast<Fixture*>(p); ++f.installs; return f.result;
    }
    static bool bind(void* p,const Identity& id,StopOps& out) {
        auto& f=*static_cast<Fixture*>(p);
        if (!same(f.id,id)) return false;
        out=f.ops(); return true;
    }
    static bool remove(void* p,const Identity&,const Buffer&) {
        ++static_cast<Fixture*>(p)->removes; return true;
    }
};
int main() {
    for (unsigned failure=0;failure<=6;++failure) {
        Fixture f; f.fail=failure;
        StopResult result=stop_controller(f.ops(),3);
        CHECK((result==StopResult::Complete)==(failure==0));
    }
    { Fixture f; f.haltAfter=9; CHECK(stop_controller(f.ops(),3)==StopResult::HaltTimeout);
      CHECK(f.polls==3); CHECK(f.step==3); }
    { Fixture f; CHECK(stop_controller(f.ops(),0)==StopResult::MissingOperation); CHECK(f.step==0); }
    for (unsigned scenario=0;scenario<5;++scenario) {
        Fixture f; OwnedPages pages;
        CHECK(!pages.initialize(1)); CHECK(pages.initialize(0x100000)); CHECK(!pages.initialize(0x200000));
        OwnedPages::Token t{}; uint64_t physical=0;
        CHECK(pages.allocate(7,11,4096,Direction::DeviceWrite,t,physical));
        Buffer b{physical,0x200000,4096,7,11,Direction::DeviceWrite};
        StopBinding stop{&f,Fixture::bind,3};
        // Bind the same controller for drain while keeping one hardware context.
        struct Context {
            Fixture* f; StopBinding* stop;
            static bool observe(void* p,uint16_t s,uint8_t b,uint8_t d,uint8_t n,Identity& id,unsigned& w) {
                return Fixture::observe(static_cast<Context*>(p)->f,s,b,d,n,id,w);
            }
            static Install install(void* p,const Identity& id,const Buffer& b) {
                return Fixture::install(static_cast<Context*>(p)->f,id,b);
            }
            static bool drain(void* p,const Identity& id) {
                return drain_controller(static_cast<Context*>(p)->stop,id);
            }
            static bool remove(void* p,const Identity& id,const Buffer& b) {
                return Fixture::remove(static_cast<Context*>(p)->f,id,b);
            }
        } context{&f,&stop};
        Backend hw{&context,Context::observe,Fixture::yes,Fixture::yes,Context::install,Context::drain,Context::remove};
        OwnedBackend owned(pages,hw); Registry registry(&owned.backend);
        Handle h=registry.discover(0,2,3,0);
        CHECK(h.generation);
        Buffer wrong=b; wrong.owner=8; CHECK(!registry.map(h,8,wrong)); CHECK(f.installs==0);
        wrong=b; wrong.physical+=4096; CHECK(!registry.map(h,7,wrong)); CHECK(f.installs==0);
        if (scenario==1) f.result=Install::FailedClean;
        if (scenario==2) f.result=Install::Partial;
        bool mapped=registry.map(h,7,b);
        printf("fixture scenario=%u requester=0000:02:03.0 generation=%llu owner=7 endpoint=11 "
               "physical=%llx iova=%llx bytes=4096 direction=write install=%u mapped=%u\n",
               scenario,(unsigned long long)h.generation,(unsigned long long)physical,
               (unsigned long long)b.iova,unsigned(f.result),unsigned(mapped));
        CHECK(mapped==(scenario!=1 && scenario!=2));
        if (scenario==1) { CHECK(pages.release(t)); continue; }
        if (scenario==2) { CHECK(!pages.release(t)); CHECK(!registry.release(h)); continue; }
        CHECK(!pages.release(t)); CHECK(registry.admit(h,7)); CHECK(registry.active(h,7));
        if (scenario==3) f.haltAfter=9;
        if (scenario==4) f.fail=6;
        bool revoked=registry.revoke(h);
        CHECK(revoked==(scenario==0));
        CHECK(!registry.permits(h,7,11,b.iova,1,Direction::DeviceWrite));
        CHECK(!registry.revoke(h));
        bool released=pages.release(t);
        printf("fixture scenario=%u revoked=%u allocation_released=%u\n",
               scenario,unsigned(revoked),unsigned(released));
        CHECK(released==revoked);
        CHECK(registry.release(h)==revoked);
        CHECK(f.removes==(revoked ? 1u : 0u));
    }
    printf("DMA mapping lifecycle: %u checks, %u failures\n",checks,failures);
    return failures ? 1 : 0;
}
