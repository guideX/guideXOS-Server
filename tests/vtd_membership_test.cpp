#include "kernel/vtd_membership.h"
#include <cstdio>
using namespace kernel;
namespace {
struct Device { unsigned b,d,f; uint32_t id,cls,header,command,buses; };
struct Fixture {
    Device devices[4]={{0,1,0,0x11111234,0x060400,1,0,0x010100},
                       {1,2,0,0x22221234,0x0c0330,0,0,0},
                       {0,3,0,0x33331234,0x020000,0,4,0},{}};
    unsigned count=3; bool fail=false;
    static bool read(void* p,uint8_t b,uint8_t d,uint8_t f,uint8_t o,uint32_t& v) {
        auto& s=*static_cast<Fixture*>(p);
        if (s.fail) return false;
        v=UINT32_MAX;
        for (unsigned i=0;i<s.count;++i) {
            auto a=s.devices[i];
            if (a.b!=b || a.d!=d || a.f!=f) continue;
            switch (o) {
            case 0:v=a.id;break;
            case 4:v=a.command;break;
            case 8:v=a.cls<<8;break;
            case 12:v=a.header<<16;break;
            case 24:v=a.buses;break;
            default:return false;
            }
            break;
        }
        return true;
    }
};
intel_dmar::Table table{};
vtd::Membership first,second;
unsigned checks=0,failures=0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; std::printf("FAIL line %d: %s\n",__LINE__,#x); } } while (0)
}
int main() {
    table.status=intel_dmar::ParseStatus::Valid;
    table.drhdCount=1; table.drhd[0].flags=1; table.drhd[0].registerBase=0xfed90000;
    table.drhd[0].registerBytes=4096;
    Fixture f;
    CHECK(first.capture(table,Fixture::read,&f,1));
    CHECK(first.count()==3);
    CHECK(!first.permits_exclusive(table,0,1,2,0,0x22221234,0xfed90000));
    f.devices[2].command=0;
    CHECK(second.capture(table,Fixture::read,&f,1));
    CHECK(!first.matches(second,1,2,0));
    CHECK(second.permits_exclusive(table,0,1,2,0,0x22221234,0xfed90000));
    CHECK(!second.permits_exclusive(table,0,1,2,0,0x11111234,0xfed90000));
    CHECK(!second.permits_exclusive(table,0,1,2,0,0x22221234,0xfed91000));
    first=second; f.devices[1].command=4;
    CHECK(second.capture(table,Fixture::read,&f,1));
    CHECK(first.matches(second,1,2,0));
    CHECK(!first.matches(second,0,3,0));
    CHECK(second.capture(table,Fixture::read,&f,2));
    CHECK(!first.matches(second,1,2,0));
    f.devices[0].buses=0x020200;
    CHECK(!second.capture(table,Fixture::read,&f,1));
    f.devices[0].buses=0x010100;
    table.drhdCount=2; table.drhd[1]=table.drhd[0];
    table.drhd[1].registerBase=0xfed91000;
    CHECK(!second.capture(table,Fixture::read,&f,1));
    table.drhd[1].segment=1;
    CHECK(!second.capture(table,Fixture::read,&f,1));
    table.drhd[1].segment=0; table.drhd[1].registerBase=0xfed90000;
    CHECK(!second.capture(table,Fixture::read,&f,1));
    table.drhdCount=1; table.drhd[0].flags=0; table.drhd[0].scopeCount=1;
    auto& scope=table.drhd[0].scopes[0];
    scope.type=intel_dmar::SCOPE_PCI_BRIDGE; scope.startBus=0; scope.pathCount=1;
    scope.path[0]={1,0};
    CHECK(second.capture(table,Fixture::read,&f,1));
    CHECK(second.permits_exclusive(table,0,1,2,0,0x22221234,0xfed90000));
    scope.path[0]={9,0};
    CHECK(!second.capture(table,Fixture::read,&f,1));
    f.fail=true;
    CHECK(!second.capture(table,Fixture::read,&f,1));
    CHECK(!second.valid());
    std::printf("VT-d membership: %u/%u PASS\n",checks-failures,checks);
    return failures?1:0;
}
