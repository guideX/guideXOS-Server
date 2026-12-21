#include "kernel/mmio.h"
#include <cstdio>
using namespace kernel::mmio;
int main() {
    unsigned n=0,fail=0;
#define CHECK(x) do { ++n; if (!(x)) { ++fail; std::printf("FAIL line %d\n",__LINE__); } } while(0)
    const uint32_t safe=MAP_FLAG_NON_USER|MAP_FLAG_NO_EXEC|MAP_FLAG_UNCACHED;
    auto r=describeRange(0xfed90000,4096,safe);
    CHECK(r.withinSafeDirectMap && r.cacheAttributesSupported && r.pageCount==1);
    CHECK(canMap(0xfed90000,4096,nullptr,safe));
    CHECK(!canMap(0xfed90000,4096,nullptr,MAP_FLAG_UNCACHED));
    CHECK(!canMap(0xfed90000,4096,nullptr,MAP_FLAG_NON_USER|MAP_FLAG_NO_EXEC));
    CHECK(!canMap(0xfed90000,4096,nullptr,safe|MAP_FLAG_WRITE_COMBINING));
    CHECK(!canMap(0xfed90000,0,nullptr,safe));
    CHECK(!canMap(UINT64_MAX-1,4096,nullptr,safe));
    r=describeRange(0x1234,4096,safe);
    CHECK(r.alignedBase==0x1000 && r.pageOffset==0x234 && r.pageCount==2);
    std::printf("MMIO range policy: %u/%u PASS\n",n-fail,n);
    return fail?1:0;
}
