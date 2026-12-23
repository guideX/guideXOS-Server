#include "../guideXOSBootLoader/pci_resource_discovery.h"
#include "../guideXOSBootLoader/pci_exit_lifecycle.h"
#include "../kernel/core/include/kernel/pci_firmware_resources.h"
#include "../kernel/core/include/kernel/mmio_lifetime.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <atomic>
#include <thread>

static unsigned checks=0;
#define CHECK(x) do { ++checks; if (!(x)) { std::fprintf(stderr,"failure line %d: %s\n",__LINE__,#x); std::exit(1); } } while(0)
using namespace gx_pci_wire;
using namespace gx_pci_discovery;
using namespace kernel;
alignas(4096) static uint8_t pool[4096],scratch[256*1024],section[Capacity];
static EFI_BOOT_SERVICES bs;
static EFI_SYSTEM_TABLE st;
static Io io;
static EFI_HANDLE handles[1]={(EFI_HANDLE)1};
static unsigned freed, maps, exits, calls;
static bool missing, allocationFailure, badLocation, retry;
static EFI_STATUS EFIAPI allocate(EFI_MEMORY_TYPE,UINTN,VOID** out) {
    if (allocationFailure) return EFI_OUT_OF_RESOURCES;
    *out=scratch; return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI free_pool(VOID*) { ++freed; return EFI_SUCCESS; }
static EFI_STATUS EFIAPI locate(UINT32,EFI_GUID*,VOID*,UINTN* n,EFI_HANDLE** out) {
    ++calls; if (missing) return EFI_NOT_FOUND;
    *n=1; *out=handles; return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI handle(EFI_HANDLE,EFI_GUID*,VOID** out) { ++calls; *out=&io; return EFI_SUCCESS; }
static EFI_STATUS EFIAPI location(Io*,UINTN* s,UINTN* b,UINTN* d,UINTN* f) {
    *s=0; *b=0; *d=31; *f=badLocation?8:2; return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI config(Io*,UINT32 w,UINT32 off,UINTN n,VOID* out) {
    CHECK(w==2);
    auto* p=(uint32_t*)out;
    if (off==0) *p=0x29228086;
    else if (off==8) *p=0x01060100;
    else if (off==12) *p=0;
    else if (off==16 && n==6) { for (unsigned i=0;i<6;++i) p[i]=0; p[5]=0xfebf0000; }
    else return EFI_UNSUPPORTED;
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI bar(Io*,UINT8 index,UINT64*,VOID** out) {
    CHECK(index==5); *out=pool; return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI get_map(UINTN* size,EFI_MEMORY_DESCRIPTOR* out,UINTN* key,
                                  UINTN* stride,UINT32* version) {
    ++maps; *stride=sizeof(EFI_MEMORY_DESCRIPTOR); *version=1; *key=maps;
    if (*size<*stride) { *size=*stride; return EFI_BUFFER_TOO_SMALL; }
    *size=*stride; std::memset(out,0,*stride);
    out->Type=EfiBootServicesData; out->PhysicalStart=(UINTN)pool; out->NumberOfPages=1;
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI exit_bs(EFI_HANDLE,UINTN key) {
    ++exits; CHECK(key==maps);
    return retry && exits==1 ? EFI_INVALID_PARAMETER : EFI_SUCCESS;
}
static void descriptor() {
    std::memset(pool,0,sizeof(pool)); pool[0]=0x8a; pool[1]=0x2b;
    put64(pool+6,32); put64(pool+14,0xfebf0000); put64(pool+22,0xfebf0fff);
    put64(pool+38,4096); pool[46]=0x79;
}
int main() {
    bs.AllocatePool=allocate; bs.FreePool=free_pool; bs.GetMemoryMap=get_map;
    bs.ExitBootServices=exit_bs; bs.HandleProtocol=handle; bs.LocateHandleBuffer=(VOID*)locate;
    st.BootServices=&bs; io.location=location; io.pci.read=config; io.getBar=bar;
    descriptor(); uint64_t size=0;
    CHECK(parse_bar(pool,48,32,0xfebf0000,size) && size==4096);
    CHECK(!parse_bar(pool,47,32,0xfebf0000,size));
    CHECK(!parse_bar(pool,48,64,0xfebf0000,size));
    CHECK(!parse_bar(pool,48,32,0xfebf1000,size));
    pool[46]=0; CHECK(!parse_bar(pool,48,32,0xfebf0000,size));
    descriptor(); pool[3]=1; CHECK(!parse_bar(pool,48,32,0xfebf0000,size));
    descriptor(); put64(pool+38,0); CHECK(!parse_bar(pool,48,32,0xfebf0000,size));
    descriptor(); put64(pool+30,1); CHECK(!parse_bar(pool,48,32,0xfebf0000,size));
    descriptor(); put64(pool+22,4095); bool alignment=false;
    CHECK(!parse_bar(pool,48,32,0xfebf0000,size));
    CHECK(parse_bar(pool,48,32,0xfebf0000,size,true,&alignment) && alignment && size==4096);
    put64(pool+22,4094); CHECK(!parse_bar(pool,48,32,0xfebf0000,size,true,&alignment));
    descriptor(); put64(pool+6,64); put64(pool+14,0x100000000ULL);
    put64(pool+22,0x100000fffULL);
    CHECK(parse_bar(pool,48,64,0x100000000ULL,size) && size==4096);
    CHECK(!parse_bar(pool,48,32,0x100000000ULL,size));
    descriptor(); pool[3]=1; CHECK(!parse_bar(pool,48,32,0xfebf0000,size));
    descriptor(); pool[0]=0x87; CHECK(!parse_bar(pool,48,32,0xfebf0000,size));
    descriptor(); pool[1]=0x2a; CHECK(!parse_bar(pool,48,32,0xfebf0000,size));
    descriptor(); pool[2]=1; CHECK(!parse_bar(pool,48,32,0xfebf0000,size));
    descriptor(); put64(pool+38,3); CHECK(!parse_bar(pool,48,32,0xfebf0000,size,true));
    descriptor(); put64(pool+14,0xfebf0001); put64(pool+22,0xfebf1000);
    CHECK(!parse_bar(pool,48,32,0xfebf0001,size));
    descriptor(); put64(pool+14,UINT64_MAX-3); put64(pool+22,UINT64_MAX);
    CHECK(!parse_bar(pool,48,64,UINT64_MAX-3,size));
    descriptor(); pool[47]=1; CHECK(!parse_bar(pool,48,32,0xfebf0000,size));
    CHECK(!parse_bar(nullptr,48,32,0xfebf0000,size));
    descriptor(); collect(&st,section);
    CHECK(valid(section,Capacity)); CHECK(u32(section+20)==1); CHECK(u32(section+24)==Complete);
    CHECK(freed==3); CHECK(kernel::pci_firmware::section_valid(section,Capacity));
    uint8_t copy[Capacity]; std::memcpy(copy,section,Capacity);
    copy[4]=9; CHECK(!valid(copy,Capacity));
    std::memcpy(copy,section,Capacity); copy[HeaderBytes+16]^=1; CHECK(!valid(copy,Capacity));
    std::memcpy(copy,section,Capacity); put32(copy+20,UINT32_MAX); CHECK(!valid(copy,Capacity));
    std::memcpy(copy,section,Capacity); put32(copy+12,1); CHECK(!valid(copy,Capacity));
    std::memcpy(copy,section,Capacity); std::memcpy(copy+HeaderBytes+RecordBytes,copy+HeaderBytes,RecordBytes);
    finish(copy,2,Complete); CHECK(!kernel::pci_firmware::section_valid(copy,Capacity));
    kernel::pci_resource::Bars bars{}; bars.count=6; bars.value[5]=0xfebf0000;
    auto* r=section+HeaderBytes;
    CHECK(kernel::pci_firmware::match(r,0,0xfa,0x8086,0x2922,0x010601,bars)==kernel::pci_firmware::Admission::Validated);
    CHECK(kernel::pci_firmware::match(r,1,0xfa,0x8086,0x2922,0x010601,bars)==kernel::pci_firmware::Admission::IdentityMismatch);
    CHECK(kernel::pci_firmware::match(r,0,0xfb,0x8086,0x2922,0x010601,bars)==kernel::pci_firmware::Admission::IdentityMismatch);
    CHECK(kernel::pci_firmware::match(r,0,0xfa,0x8086,0x2923,0x010601,bars)==kernel::pci_firmware::Admission::IdentityMismatch);
    CHECK(kernel::pci_firmware::match(r,0,0xfa,0x8086,0x2922,0x010600,bars)==kernel::pci_firmware::Admission::IdentityMismatch);
    bars.value[5]=0xfebf1000;
    CHECK(kernel::pci_firmware::match(r,0,0xfa,0x8086,0x2922,0x010601,bars)==kernel::pci_firmware::Admission::BarMismatch);
    std::memcpy(copy,section,Capacity); copy[HeaderBytes+3]=32;
    finish(copy,1,Complete); CHECK(!kernel::pci_firmware::section_valid(copy,Capacity));
    std::memcpy(copy,section,Capacity); copy[HeaderBytes+4]=8;
    finish(copy,1,Complete); CHECK(!kernel::pci_firmware::section_valid(copy,Capacity));
    std::memcpy(copy,section,Capacity); put32(copy+HeaderBytes+32,0);
    finish(copy,1,Complete); CHECK(!kernel::pci_firmware::section_valid(copy,Capacity));
    std::memcpy(copy,section,Capacity); put32(copy+HeaderBytes+36,2);
    finish(copy,1,Complete); CHECK(!kernel::pci_firmware::section_valid(copy,Capacity));
    std::memcpy(copy,section,Capacity); put32(copy+8,31);
    CHECK(!valid(copy,Capacity)); CHECK(!valid(section,HeaderBytes-1));
    std::memcpy(copy,section,Capacity); put32(copy+12,HeaderBytes);
    CHECK(!valid(copy,Capacity));
    std::memcpy(copy,section,Capacity); put32(copy+24,0x80000000);
    CHECK(!valid(copy,Capacity));
    std::memcpy(copy,section,Capacity);
    std::memcpy(copy+HeaderBytes+RecordBytes,copy+HeaderBytes,RecordBytes);
    copy[HeaderBytes+RecordBytes+2]=1;
    finish(copy,2,Complete); CHECK(!kernel::pci_firmware::section_valid(copy,Capacity));
    finish(copy,0,Complete); CHECK(kernel::pci_firmware::section_valid(copy,Capacity));
    missing=true; collect(&st,section); CHECK(valid(section,Capacity) && !u32(section+20));
    missing=false; allocationFailure=true; collect(&st,section); CHECK(u32(section+24)==Partial);
    allocationFailure=false; badLocation=true; collect(&st,section); CHECK(u32(section+24)==Partial);
    badLocation=false; descriptor(); pool[46]=0; unsigned before=freed; collect(&st,section);
    CHECK(u32(section+24)==Partial && freed==before+3);
    EFI_MEMORY_DESCRIPTOR map[4]; UINTN count=0,stride=0;
    retry=true; maps=exits=0;
    CHECK(exit_with_map(&bs,(EFI_HANDLE)1,map,sizeof(map),&count,&stride)==EFI_SUCCESS);
    CHECK(maps==2 && exits==2 && count==1);
    kernel::mmio_lifetime::Lifetime life{};
    kernel::mmio_lifetime::Token a{},b{};
    CHECK(life.begin(1,2,3)); CHECK(life.acquire(1,2,3,a)); CHECK(life.acquire(1,2,3,b));
    CHECK(!life.acquire(1,2,4,b)); CHECK(life.begin_retire(1)); CHECK(!life.drained(1));
    CHECK(!life.acquire(1,2,3,b)); CHECK(life.release(a)); CHECK(!life.release(a));
    // b was reset by the failed acquire; retain its original token separately below.
    CHECK(!life.drained(1));
    kernel::mmio_lifetime::Token remaining{1,life.slots[1].serial,1};
    CHECK(life.release(remaining)); CHECK(life.drained(1)); CHECK(life.finish(1,true));
    CHECK(!life.begin(1,2,3)); CHECK(life.begin(2,2,3)); CHECK(life.begin_retire(2));
    CHECK(life.finish(2,false)); CHECK(!life.begin(3,2,3));
    kernel::mmio_lifetime::Lifetime bounded{};
    kernel::mmio_lifetime::Token tokens[8]{}, extra{};
    CHECK(bounded.begin(1,2,3));
    for (auto& t:tokens) CHECK(bounded.acquire(1,2,3,t));
    CHECK(!bounded.acquire(1,2,3,extra)); CHECK(!bounded.acquire(1,3,3,extra));
    CHECK(!bounded.acquire(1,2,4,extra)); CHECK(!bounded.finish(1,true));
    CHECK(bounded.begin_retire(1)); CHECK(!bounded.finish(1,true));
    for (auto t:tokens) CHECK(bounded.release(t));
    CHECK(bounded.finish(1,true)); CHECK(bounded.begin(2,3,4));
    CHECK(!bounded.release(tokens[0])); CHECK(!bounded.acquire(1,2,3,extra));
    kernel::mmio_lifetime::Lifetime concurrent{};
    CHECK(concurrent.begin(1,2,3));
    std::atomic<unsigned> ready{0}, released{0};
    std::atomic<bool> go{false};
    auto worker=[&] {
        kernel::mmio_lifetime::Token t{};
        for (unsigned i=0;i<100000 && !t.serial;++i) concurrent.acquire(1,2,3,t);
        ++ready;
        while (!go.load()) std::this_thread::yield();
        if (t.serial) for (unsigned i=0;i<100000;++i) if (concurrent.release(t)) { ++released; break; }
    };
    std::thread first(worker),second(worker);
    while (ready.load()!=2) std::this_thread::yield();
    CHECK(concurrent.begin_retire(1)); CHECK(!concurrent.drained(1));
    go=true; first.join(); second.join();
    CHECK(released==2); CHECK(concurrent.drained(1)); CHECK(concurrent.finish(1,true));
    std::printf("PCI firmware and lifetime: %u checks passed\n",checks);
}
