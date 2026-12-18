#include "kernel/vtd_image.h"
#include <cstdio>
#include <cstdlib>
using namespace kernel::vtd_image;
static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
alignas(4096) static uint64_t tables[TablePages][512];
static bool owns(void*, uint64_t base, uint64_t size)
{
    return (base == 0x100000 && size == TablePages * Page) ||
           (base >= 0x400000 && base < 0x800000 && size <= 0x800000 - base);
}
int main()
{
    Caps caps{48, 48, true, 256, true};
    Entry e{};
    CHECK(root_entry(0x101000, 48, e) && e.low == 0x101001 && e.high == 0);
    CHECK(!root_entry(0x101001, 48, e));
    CHECK(!root_entry(1ULL << 48, 48, e));
    CHECK(context_entry(0x102000, 7, caps, e) && e.low == 0x102001 && e.high == 0x702);
    CHECK(!context_entry(0x102000, 0, caps, e));
    CHECK(!context_entry(0x102000, 256, caps, e));
    Caps bad = caps; bad.legacy = false;
    CHECK(!context_entry(0x102000, 1, bad, e));
    bad = caps; bad.fourLevels = false;
    CHECK(!context_entry(0x102000, 1, bad, e));
    bad = caps; bad.guestBits = 39;
    CHECK(!context_entry(0x102000, 1, bad, e));
    uint64_t p = 0;
    CHECK(page_entry(0x400000, Access::Read, 48, p) && p == 0x400001);
    CHECK(page_entry(0x400000, Access::Write, 48, p) && p == 0x400002);
    CHECK(!page_entry(0x400000, static_cast<Access>(0), 48, p));
    CHECK(!physical_span(UINT64_MAX & ~4095ULL, Page, 52));
    Builder b;
    CHECK(!b.initialize(tables, 0x100000, caps, 2, 0x19, 1, nullptr, nullptr));
    CHECK(b.initialize(tables, 0x100000, caps, 2, 0x19, 1, owns, nullptr));
    CHECK(tables[0][4] == 0x101001 && tables[0][6] == 0);
    CHECK(tables[1][0x19 * 2] == 0x102001 && tables[1][0x19 * 2 + 1] == 0x102);
    Mapping a{}, c{};
    CHECK(!b.map(0x400001, Page, Access::Read, a));
    CHECK(!b.map(0x400000, 1, Access::Read, a));
    CHECK(!b.map(0x400000, 0, Access::Read, a));
    CHECK(!b.map(UINT64_MAX - 4095, Page, Access::Read, a));
    CHECK(!b.map(0x900000, Page, Access::Read, a));
    CHECK(b.map(0x400000, Page * 2, Access::Read, a));
    CHECK(a.iova == IovaBase && a.iova != a.physical);
    CHECK(!b.map(0x401000, Page, Access::ReadWrite, c));
    CHECK(!b.map(0x100000, Page, Access::Read, c));
    CHECK(b.map(0x500000, Page, Access::ReadWrite, c));
    CHECK(b.inspect(a.iova + 4100, Access::Read, p) && p == 0x401004);
    CHECK(!b.inspect(a.iova, Access::Write, p));
    CHECK(!b.inspect(a.iova + 2 * Page, Access::Read, p));
    CHECK(b.inspect(c.iova, Access::Write, p) && p == 0x500000);
    CHECK(b.revoke(a.iova));
    CHECK(!b.inspect(a.iova, Access::Read, p));
    CHECK(!b.revoke(a.iova));
    Mapping m{};
    CHECK(b.map(0x400000, Page, Access::Read, m) && m.iova != a.iova);
    for (unsigned i = 3; i < Slots; ++i)
        CHECK(b.map(0x600000 + i * Page, Page, Access::Read, m));
    CHECK(!b.map(0x700000, Page, Access::Read, m));
    b.discard();
    CHECK(!b.inspect(m.iova, Access::Read, p));
    CHECK(tables[0][4] == 0);
    CHECK(b.initialize(tables, 0x100000, caps, 2, 0x19, 1, owns, nullptr));
    b.discard();
    std::printf("VT-d offline image: %u checks passed\n", checks);
}

