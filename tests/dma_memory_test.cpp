#include "kernel/dma_memory.h"
#include <cstdio>
using namespace kernel::dma_memory;
int main() {
    unsigned n=0,fail=0;
#define CHECK(x) do { ++n; if(!(x)) { ++fail; std::printf("FAIL %d\n",__LINE__); } } while(0)
    struct Descriptor { uint32_t type,pad; uint64_t base,virt,pages,attr; };
    Descriptor d[2]={{2,0,0x100000,0,2,0},{2,0,0x102000,0,2,0}};
    MemoryMapView view{reinterpret_cast<const uint8_t*>(d),2,sizeof(d[0])};
    CHECK(valid_view(view));
    CHECK(range_has_ownership(view,0x101000,8192,false,4096)==MemoryMapCheck::Valid);
    CHECK(range_has_ownership(view,0x101001,4096,false,4096)==MemoryMapCheck::InvalidAlignment);
    CHECK(range_has_ownership(view,0x104000,4096,false)==MemoryMapCheck::RangeUncovered);
    CHECK(range_has_ownership(view,UINT64_MAX-1,4,false)==MemoryMapCheck::RangeOverflow);
    d[1].base=0x101000;
    CHECK(range_has_ownership(view,0x101000,4096,false)==MemoryMapCheck::AmbiguousOwnership);
    d[1].base=0x102000; d[1].type=7;
    CHECK(range_has_ownership(view,0x102000,4096,false)==MemoryMapCheck::OwnershipTypeMismatch);
    d[1].base=UINT64_MAX-4095;
    CHECK(range_has_ownership(view,0x100000,4096,false)==MemoryMapCheck::InvalidDescriptor);
    CHECK(ranges_overlap({0x1000,4096},{0x1fff,2}));
    CHECK(!ranges_overlap({0x1000,4096},{0x2000,4096}));
    std::printf("DMA memory ownership: %u/%u PASS\n",n-fail,n);
    return fail?1:0;
}
