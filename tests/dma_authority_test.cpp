#include "../kernel/core/dma_authority_internal.h"
#include <stdio.h>
using namespace kernel::dma_authority;
namespace {
unsigned checks=0, failures=0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; printf("FAIL line %d: %s\n",__LINE__,#x); } } while (0)
// Test hardware only. This backend is never linked into the kernel.
struct Fixture {
    Identity id{0,2,3,0,0x1234,0x5678,0x0c0330,1,7};
    unsigned width=64, installs=0, removes=0, drains=0;
    bool present=true, isolated=true, ready=true, drained=true, removed=true;
    Install result=Install::Complete;
    static bool observe(void* p,uint16_t s,uint8_t b,uint8_t d,uint8_t f,Identity& out,unsigned& w) {
        auto& t=*static_cast<Fixture*>(p);
        if (!t.present || s!=t.id.segment || b!=t.id.bus || d!=t.id.device || f!=t.id.function) return false;
        out=t.id; w=t.width; return true;
    }
    static bool isolation(void* p,const Identity&) { return static_cast<Fixture*>(p)->isolated; }
    static bool ready_enable(void* p,const Identity&) { return static_cast<Fixture*>(p)->ready; }
    static Install install(void* p,const Identity&,const Buffer& b) {
        auto& t=*static_cast<Fixture*>(p); ++t.installs;
        if (b.physical<0x100000 || b.physical>0x10f000) return Install::FailedClean;
        return t.result;
    }
    static bool drain(void* p,const Identity&) { auto& t=*static_cast<Fixture*>(p); ++t.drains; return t.drained; }
    static bool remove(void* p,const Identity&,const Buffer&) { auto& t=*static_cast<Fixture*>(p); ++t.removes; return t.removed; }
    Backend backend{this,observe,isolation,ready_enable,install,drain,remove};
};
Buffer buffer() { return {0x100000,0x200000,4096,7,11,Direction::DeviceWrite}; }
Handle discover(Registry& r) { return r.discover(0,2,3,0); }
void normal() {
    Fixture f; Registry r(&f.backend);
    CHECK(!activation_allowed({0,1},7));
    Registry unavailable; CHECK(!discover(unavailable).generation);
    CHECK(!r.discover(0,2,32,0).generation);
    CHECK(!r.discover(0,2,3,1).generation);
    Handle h=discover(r); CHECK(h.generation); CHECK(!discover(r).generation);
    CHECK(!r.admit(h,7)); CHECK(!r.may_enable(h,7));
    Buffer b=buffer(), bad=b;
    CHECK(!r.map(h,8,b)); bad.owner=8; CHECK(!r.map(h,7,bad));
    bad=b; bad.physical++; CHECK(!r.map(h,7,bad));
    bad=b; bad.iova=UINT64_MAX-4095; CHECK(!r.map(h,7,bad));
    bad=b; bad.direction=static_cast<Direction>(0); CHECK(!r.map(h,7,bad));
    bad=b; bad.physical=0x900000; CHECK(!r.map(h,7,bad));
    f.isolated=false; CHECK(!r.map(h,7,b)); f.isolated=true;
    CHECK(r.map(h,7,b)); CHECK(!r.map(h,7,b));
    Buffer second{0x101000,0x201000,4096,7,12,Direction::DeviceRead};
    CHECK(r.map(h,7,second));
    f.ready=false; CHECK(!r.admit(h,7)); f.ready=true;
    CHECK(!r.admit(h,8)); CHECK(r.admit(h,7)); CHECK(r.may_enable(h,7));
    CHECK(r.active(h,7)); CHECK(!r.may_enable(h,7));
    CHECK(r.permits(h,7,11,0x200000,4096,Direction::DeviceWrite));
    CHECK(!r.permits(h,7,11,0x200000,4096,Direction::DeviceRead));
    CHECK(!r.permits(h,7,12,0x200000,1,Direction::DeviceWrite));
    CHECK(!r.permits(h,8,11,0x200000,1,Direction::DeviceWrite));
    CHECK(!r.permits(h,7,11,0x200fff,2,Direction::DeviceWrite));
    CHECK(r.revoke(h)); CHECK(f.drains==1 && f.removes==2);
    CHECK(!r.permits(h,7,11,0x200000,1,Direction::DeviceWrite));
    CHECK(!r.revoke(h)); CHECK(r.release(h)); CHECK(!r.release(h));
    Handle next=discover(r); CHECK(next.generation!=h.generation); CHECK(!r.admit(h,7));
}
void faults() {
    const uint32_t denied[]={0x010601u,0x010802u,0x010100u,0x0c0320u};
    for (uint32_t code: denied) {
      Fixture f; f.id.classCode=code; Registry r(&f.backend); CHECK(!discover(r).generation); }
    { Fixture f; f.width=32; Registry r(&f.backend); Handle h=discover(r);
      Buffer b=buffer(); b.iova=0x100000000ull; CHECK(!r.map(h,7,b)); }
    { Fixture f; f.result=Install::FailedClean; Registry r(&f.backend); Handle h=discover(r);
      CHECK(!r.map(h,7,buffer())); CHECK(r.state(h)==State::Prepared); }
    { Fixture f; f.result=Install::Partial; Registry r(&f.backend); Handle h=discover(r);
      CHECK(!r.map(h,7,buffer())); CHECK(r.state(h)==State::Quarantined);
      CHECK(!r.admit(h,7)); CHECK(!r.release(h)); }
    for (unsigned change=0;change<4;++change) {
      Fixture f; Registry r(&f.backend); Handle h=discover(r);
      CHECK(r.map(h,7,buffer())); CHECK(r.admit(h,7)); CHECK(r.active(h,7));
      if (change==0) ++f.id.enumeration;
      if (change==1) ++f.id.vendor;
      if (change==2) ++f.id.deviceId;
      if (change==3) f.present=false;
      CHECK(!r.permits(h,7,11,0x200000,1,Direction::DeviceWrite));
      CHECK(r.state(h)==State::Quarantined); CHECK(!r.release(h)); CHECK(!r.revoke(h)); }
    { Fixture f; Registry r(&f.backend); Handle h=discover(r); CHECK(r.map(h,7,buffer()));
      CHECK(r.revoke(h)); CHECK(f.drains==1); CHECK(r.release(h)); }
    { Fixture f; Registry r(&f.backend); Handle h=discover(r); CHECK(r.map(h,7,buffer()));
      CHECK(r.admit(h,7)); f.drained=false; CHECK(!r.revoke(h));
      CHECK(r.state(h)==State::Quarantined); CHECK(f.removes==0); CHECK(!r.release(h)); }
    { Fixture f; Registry r(&f.backend); Handle h=discover(r); CHECK(r.map(h,7,buffer()));
      CHECK(r.admit(h,7)); CHECK(r.active(h,7)); f.removed=false;
      CHECK(!r.revoke(h)); CHECK(r.state(h)==State::Quarantined); CHECK(!r.release(h)); }
    { Fixture f; Registry r(&f.backend); Handle h=discover(r); CHECK(r.map(h,7,buffer()));
      CHECK(r.admit(h,7)); f.ready=false; CHECK(!r.may_enable(h,7)); }
    { Fixture f; Registry r(&f.backend); Handle h=discover(r); CHECK(r.map(h,7,buffer()));
      CHECK(r.admit(h,7)); CHECK(r.active(h,7)); CHECK(r.invalidate(h));
      CHECK(!r.permits(h,7,11,0x200000,1,Direction::DeviceWrite)); CHECK(!r.release(h)); }
}
}
int main() {
    normal(); faults();
    printf("DMA authority: %u checks, %u failures\n",checks,failures);
    return failures ? 1 : 0;
}
