#include "kernel/pci_resource_contract.h"
#include <cstdio>
using namespace kernel::pci_resource;
static unsigned checks, failures;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; std::printf("FAIL %d %s\n",__LINE__,#x); } } while (0)
int main() {
    Bars b{{0xf0000000,0x00000004,1,0x101,6,0},6};
    Type t; uint64_t base;
    CHECK(decode(b,0,t,base) && t==Type::Memory32 && base==0xf0000000);
    CHECK(decode(b,1,t,base) && t==Type::Memory64 && base==0x100000000ULL);
    CHECK(!decode(b,2,t,base));
    CHECK(decode(b,3,t,base) && t==Type::Io);
    CHECK(!decode(b,4,t,base)); CHECK(!decode(b,5,t,base));
    CHECK(!decode(b,6,t,base));
    Identity id{0,0xfa,0x8086,0x2922,7};
    Range aperture{0xe0000000,0x20000000};
    Descriptor d{1,sizeof(Descriptor),id,9,0,Type::Memory32,Origin::FirmwareBarCopy,
                 {0xf0000000,0x1000},aperture,true};
    Range conflict{0xf1000000,0x1000};
    auto valid=[&] { return validate(&d,id,b,9,aperture,&conflict,1,true); };
    CHECK(valid()); CHECK(!validate(nullptr,id,b,9,aperture,&conflict,1,true));
    CHECK(!validate(&d,id,b,9,aperture,nullptr,0,false));
    d.origin=Origin::Unknown; CHECK(!valid()); d.origin=Origin::FirmwareBarCopy;
    d.copiedBeforeExit=false; CHECK(!valid()); d.copiedBeforeExit=true;
    ++d.device.generation; CHECK(!valid()); --d.device.generation;
    ++d.resourceGeneration; CHECK(!valid()); --d.resourceGeneration;
    d.assigned.base+=0x1000; CHECK(!valid()); d.assigned.base-=0x1000;
    d.assigned.size=0; CHECK(!valid()); d.assigned.size=0x1000;
    d.assigned.size=0x1800; CHECK(!valid()); d.assigned.size=0x1000;
    d.assigned.size=0x20000000; CHECK(!valid()); d.assigned.size=0x1000;
    d.aperture.size--; CHECK(!valid()); d.aperture=aperture;
    conflict={0xf0000800,0x1000}; CHECK(!valid());
    conflict={UINT64_MAX-1,8}; CHECK(!valid());
    d.index=3; d.type=Type::Io; d.assigned.base=0x100; CHECK(!valid());
    d.index=1; d.type=Type::Memory64; d.assigned={0x100000000ULL,0x1000};
    d.aperture={0x100000000ULL,0x10000}; conflict={0x200000000ULL,0x1000};
    CHECK(validate(&d,id,b,9,d.aperture,&conflict,1,true));
    d.index=2; CHECK(!validate(&d,id,b,9,d.aperture,&conflict,1,true));
    Lease lease{9,7,3,0x1000,true};
    CHECK(lease.permits(9,7,3,0xffc,4)); CHECK(!lease.permits(9,7,3,0xffd,4));
    CHECK(!lease.permits(9,7,3,UINT64_MAX,4)); CHECK(!lease.permits(8,7,3,0,4));
    CHECK(!lease.permits(9,6,3,0,4)); CHECK(!lease.permits(9,7,2,0,4));
    CHECK(lease.retire()); CHECK(!lease.retire()); CHECK(!lease.permits(9,7,3,0,4));
    std::printf("PCI resource contract: %u checks, %u failures\n",checks,failures);
    return failures ? 1 : 0;
}
