#include <cstdint>
#include <cstdio>
#include <cstring>
using UINTN=uintptr_t;
enum { EfiACPIReclaimMemory=9, EfiACPIMemoryNVS=10 };
struct EFI_MEMORY_DESCRIPTOR {
    uint32_t Type, pad;
    uint64_t PhysicalStart, VirtualStart, NumberOfPages, Attribute;
};
#include "../guideXOSBootLoader/acpi_dmar_handoff.h"
using namespace guideXOS::acpi_handoff;
alignas(4096) static uint8_t mem[4096];
static void put32(uint8_t* p,uint32_t x) { for(unsigned i=0;i<4;++i) p[i]=uint8_t(x>>(8*i)); }
static void checksum(uint8_t* p,unsigned n,unsigned off) {
    p[off]=0; uint8_t s=0; for(unsigned i=0;i<n;++i) s+=p[i]; p[off]=uint8_t(0-s);
}
int main() {
    unsigned n=0,fail=0;
#define CHECK(x) do { ++n; if(!(x)) { ++fail; std::printf("FAIL %d\n",__LINE__); } } while(0)
    auto base=uint64_t(reinterpret_cast<uintptr_t>(mem));
    EFI_MEMORY_DESCRIPTOR desc{9,0,base,0,1,0};
    auto* r=mem; auto* root=mem+128; auto* d=mem+256;
    std::memcpy(r,"RSD PTR ",8); put32(r+16,uint32_t(base+128));
    // Use a revision-2 root for 64-bit host addresses.
    r[15]=2; put32(r+20,36); put32(r+24,uint32_t(base+128)); put32(r+28,uint32_t((base+128)>>32));
    checksum(r,20,8); checksum(r,36,32);
    std::memcpy(root,"XSDT",4); put32(root+4,44);
    put32(root+36,uint32_t(base+256)); put32(root+40,uint32_t((base+256)>>32));
    checksum(root,44,9);
    std::memcpy(d,"DMAR",4); put32(d+4,48); checksum(d,48,9);
    uint32_t len=0;
    CHECK(find_dmar(&desc,1,sizeof(desc),base,len)==d && len==48);
    desc.Type=2; CHECK(!find_dmar(&desc,1,sizeof(desc),base,len)); desc.Type=9;
    d[10]^=1; CHECK(!find_dmar(&desc,1,sizeof(desc),base,len)); d[10]^=1;
    root[10]^=1; CHECK(!find_dmar(&desc,1,sizeof(desc),base,len)); root[10]^=1;
    CHECK(!covered(&desc,1,sizeof(desc),base+4090,20));
    CHECK(!covered(&desc,1,sizeof(desc),UINT64_MAX-3,8));
    std::printf("ACPI handoff: %u/%u PASS\n",n-fail,n);
    return fail?1:0;
}
