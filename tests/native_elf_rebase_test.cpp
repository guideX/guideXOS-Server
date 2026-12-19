// CPU7D4 hosted tests for the Native ELF static rebase
// (kernel/core/include/kernel/native_elf_rebase.h).
//
// 1. Synthetic images: movabs and disp32 rewrites, the overflow refusal, the
//    aligned data-word passes, and two cascades the pre-CPU7D4 loader resolved
//    differently depending on the load address (a movabs immediate that
//    contains a second movabs, and a rebased disp32 whose new bytes decode as
//    a disp32 instruction over the following CALL rel32).
// 2. Real Native ELF files (--elf): the set of rewritten fields is the same
//    for every load delta, every rewritten field holds value + delta, and no
//    other byte changes. The rewritten code fields are written to --dump for
//    scripts/test-native-elf-rebase.ps1 to compare with the build-time stack
//    gate's model (native-elf-stack-inspector.cs).
// 3. The legacy (pre-CPU7D4) algorithm, kept here verbatim, is run beside it
//    to report whether that ELF was affected by load-address-dependent
//    rewrites (informational).
//
// Usage: native_elf_rebase_test [--elf <path> [--dump <file>]]...

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <set>
#include <string>
#include <tuple>
#include <vector>
#include "kernel/core/include/kernel/native_elf_rebase.h"

namespace {

namespace rb = kernel::native_elf::rebase;

int g_checks = 0;
int g_failures = 0;
const char* g_group = "";

void check(bool ok, const char* what)
{
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::printf("FAIL [%s] %s\n", g_group, what);
    }
}

typedef std::tuple<uint64_t, uint32_t, uint32_t> Field;  // offset, width, pass

void record(void* context, uint64_t offset, uint32_t width, uint32_t pass)
{
    static_cast<std::vector<Field>*>(context)->push_back(Field(offset, width, pass));
}

struct RunResult {
    std::vector<uint8_t> image;
    std::vector<Field> fields;
    rb::Stats stats;
    uint64_t count;
};

RunResult run_new(const std::vector<uint8_t>& original, const rb::Ranges& r, uint64_t delta)
{
    RunResult out;
    out.image = original;
    std::vector<uint8_t> bitmap(static_cast<size_t>(rb::bitmap_bytes(r)), 0u);
    out.stats = rb::Stats{};
    out.count = rb::rebase_static_absolute_words(out.image.data(), r, delta, bitmap.data(), &out.stats,
                                                 &record, &out.fields);
    return out;
}

// ---- legacy (pre-CPU7D4) loader algorithm, verbatim apart from the signature.
namespace legacy {

bool rebase_absolute_disp32(uint8_t* image, uint64_t minimum, uint64_t maximum, uint64_t delta,
                            uint64_t displacementOffset)
{
    const uint64_t value = rb::read_u32(image + displacementOffset);
    if (value < minimum || value >= maximum || value + delta > 0xFFFFFFFFull) return false;
    rb::write_u32(image + displacementOffset, static_cast<uint32_t>(value + delta));
    return true;
}

uint64_t rebase(uint8_t* image, const rb::Ranges& r, uint64_t delta)
{
    const uint64_t minimum = r.minimum;
    const uint64_t maximum = r.maximum;
    uint64_t count = 0;
    const uint64_t executableStart = r.executableMinimum - minimum;
    const uint64_t executableEnd = r.executableMaximum - minimum;
    for (uint64_t offset = executableStart; offset + 10u <= executableEnd; ++offset) {
        const uint8_t rex = image[offset];
        const uint8_t opcode = image[offset + 1u];
        if ((rex & 0xF8u) != 0x48u || opcode < 0xB8u || opcode > 0xBFu) continue;
        const uint64_t value = rb::read_u64(image + offset + 2u);
        if (value < minimum || value >= maximum) continue;
        rb::write_u64(image + offset + 2u, value + delta);
        ++count;
    }
    uint64_t lastDisplacementOffset = ~0ull;
    for (uint64_t offset = executableStart; offset < executableEnd; ++offset) {
        uint64_t displacementOffset = 0;
        if (!rb::absolute_disp32_offset(image, offset, executableEnd, &displacementOffset)) continue;
        if (displacementOffset == lastDisplacementOffset) continue;
        lastDisplacementOffset = displacementOffset;
        if (rebase_absolute_disp32(image, minimum, maximum, delta, displacementOffset)) ++count;
    }
    if (r.writableMaximum > r.writableMinimum) {
        for (uint64_t offset = r.writableMinimum - minimum; offset + 8u <= r.writableMaximum - minimum; offset += 8u) {
            const uint64_t value = rb::read_u64(image + offset);
            if (value < minimum || value >= maximum) continue;
            rb::write_u64(image + offset, value + delta);
            ++count;
        }
    }
    if (r.readOnlyMaximum > r.readOnlyMinimum) {
        for (uint64_t offset = r.readOnlyMinimum - minimum; offset + 8u <= r.readOnlyMaximum - minimum; offset += 8u) {
            const uint64_t value = rb::read_u64(image + offset);
            if (value < minimum || value >= maximum) continue;
            rb::write_u64(image + offset, value + delta);
            ++count;
        }
    }
    return count;
}

} // namespace legacy

// Every byte outside the recorded fields is unchanged and every recorded field
// holds its original value plus delta.
bool exact_rewrite(const std::vector<uint8_t>& original, const RunResult& run, uint64_t delta)
{
    std::vector<bool> covered(original.size(), false);
    for (const Field& f : run.fields) {
        const uint64_t o = std::get<0>(f);
        const uint32_t w = std::get<1>(f);
        if (o + w > original.size()) return false;
        for (uint32_t i = 0; i < w; ++i) {
            if (covered[o + i]) return false;  // two rewrites of one byte
            covered[o + i] = true;
        }
        if (w == 8u) {
            if (rb::read_u64(run.image.data() + o) != rb::read_u64(original.data() + o) + delta) return false;
        } else if (w == 4u) {
            if (rb::read_u32(run.image.data() + o) !=
                static_cast<uint32_t>(rb::read_u32(original.data() + o) + delta)) return false;
        } else {
            return false;
        }
    }
    for (size_t i = 0; i < original.size(); ++i) {
        if (!covered[i] && run.image[i] != original[i]) return false;
    }
    return true;
}

rb::Ranges code_only(uint64_t minimum, uint64_t size)
{
    rb::Ranges r{};
    r.minimum = minimum;
    r.maximum = minimum + size;
    r.executableMinimum = minimum;
    r.executableMaximum = minimum + size;
    r.writableMinimum = ~0ull;
    r.writableMaximum = 0u;
    r.readOnlyMinimum = ~0ull;
    r.readOnlyMaximum = 0u;
    return r;
}

void put64(std::vector<uint8_t>& b, size_t o, uint64_t v) { rb::write_u64(b.data() + o, v); }
void put32(std::vector<uint8_t>& b, size_t o, uint32_t v) { rb::write_u32(b.data() + o, v); }

void test_synthetic()
{
    const uint64_t base = 0x200000u;
    const uint64_t size = 0x10000u;
    const rb::Ranges r = code_only(base, size);

    g_group = "movabs";
    {
        std::vector<uint8_t> img(size, 0x90u);
        img[0x10] = 0x48; img[0x11] = 0xB8; put64(img, 0x12, base + 0x1234u);   // in range
        img[0x30] = 0x49; img[0x31] = 0xBF; put64(img, 0x32, base + size);      // == maximum: not rebased
        img[0x50] = 0x48; img[0x51] = 0xB8; put64(img, 0x52, base - 1u);        // below minimum
        img[0x70] = 0x40; img[0x71] = 0xB8; put64(img, 0x72, base + 0x10u);     // no REX.W
        const RunResult a = run_new(img, r, 0x4261F8u);
        check(a.stats.movabs == 1u && a.fields.size() == 1u, "exactly one in-range movabs rewritten");
        check(a.fields.size() == 1u && std::get<0>(a.fields[0]) == 0x12u && std::get<2>(a.fields[0]) == 1u,
              "movabs field offset and pass");
        check(rb::read_u64(a.image.data() + 0x12) == base + 0x1234u + 0x4261F8u, "movabs value + delta");
        check(exact_rewrite(img, a, 0x4261F8u), "no other byte changed");
    }

    g_group = "disp32";
    {
        std::vector<uint8_t> img(size, 0x90u);
        // mov eax, [disp32] (8B 04 25), mov [rax*8+disp32], rcx (48 89 0C C5)
        img[0x20] = 0x8B; img[0x21] = 0x04; img[0x22] = 0x25; put32(img, 0x23, static_cast<uint32_t>(base + 0x40u));
        img[0x40] = 0x48; img[0x41] = 0x89; img[0x42] = 0x0C; img[0x43] = 0xC5; put32(img, 0x44, static_cast<uint32_t>(base + 0x800u));
        // two-byte opcode: movzx eax, byte [disp32] (0F B6 04 25)
        img[0x60] = 0x0F; img[0x61] = 0xB6; img[0x62] = 0x04; img[0x63] = 0x25; put32(img, 0x64, static_cast<uint32_t>(base + 0x900u));
        // out of range
        img[0x80] = 0x8B; img[0x81] = 0x04; img[0x82] = 0x25; put32(img, 0x83, 0x1000u);
        // SIB with a base register: mov eax,[rsp] / mov eax,[rax+rbx] then an
        // in-range-looking dword that is the next instruction, not a disp32.
        img[0xA0] = 0x8B; img[0xA1] = 0x04; img[0xA2] = 0x24; put32(img, 0xA3, static_cast<uint32_t>(base + 0x50u));
        img[0xC0] = 0x8B; img[0xC1] = 0x04; img[0xC2] = 0x18; put32(img, 0xC3, static_cast<uint32_t>(base + 0x60u));
        const RunResult a = run_new(img, r, 0x10000u);
        check(a.stats.disp32 == 3u && a.fields.size() == 3u, "three in-range disp32 fields rewritten");
        check(rb::read_u32(a.image.data() + 0x44) == base + 0x800u + 0x10000u, "indexed disp32 value + delta");
        check(exact_rewrite(img, a, 0x10000u), "no other byte changed");
        bool passTwo = true;
        for (const Field& f : a.fields) passTwo = passTwo && std::get<1>(f) == 4u && std::get<2>(f) == 2u;
        check(passTwo, "disp32 fields are 4-byte pass-2 records");

        const RunResult refused = run_new(img, r, 0xFFFFFFFFull - base);
        check(refused.stats.refused >= 1u, "disp32 past 4 GiB is refused, not skipped silently");
    }

    g_group = "data-words";
    {
        rb::Ranges d = code_only(base, size);
        d.executableMaximum = base + 0x1000u;
        d.writableMinimum = base + 0x2000u; d.writableMaximum = base + 0x3000u;
        d.readOnlyMinimum = base + 0x4000u; d.readOnlyMaximum = base + 0x5000u;
        std::vector<uint8_t> img(size, 0u);
        put64(img, 0x2008, base + 0x10u);     // aligned writable pointer
        put64(img, 0x2011, base + 0x20u);     // unaligned: not a word
        put64(img, 0x4010, base + 0x30u);     // aligned read-only pointer
        put64(img, 0x6000, base + 0x40u);     // outside every span
        const RunResult a = run_new(img, d, 0x100u);
        check(a.stats.writableWords == 1u && a.stats.readOnlyWords == 1u, "one writable and one read-only word");
        check(rb::read_u64(a.image.data() + 0x6000) == base + 0x40u, "bytes outside the spans untouched");
        check(rb::read_u64(a.image.data() + 0x2011 + 0) != base + 0x20u + 0x100u, "unaligned word not rebased");
    }

    // A movabs immediate that is itself "48 B8 ...": the legacy scan re-read
    // the rewritten immediate, so its result depended on the delta.
    g_group = "cascade-movabs";
    {
        std::vector<uint8_t> img(size, 0x90u);
        img[0x100] = 0x48; img[0x101] = 0xB8;
        put64(img, 0x102, 0x0020B848u);          // bytes 48 B8 20 00 ...: in range
        img[0x10A] = 0x00; img[0x10B] = 0x00;
        // With delta 0x2000E00000 the rebased immediate is 0x00200100B848: its
        // bytes 48 B8 00 01 20 00 ... read as a second movabs of 0x200100,
        // which the legacy scan also rewrote. With delta 0x10000 they do not.
        const uint64_t deltas[] = {0x10000u, 0x2000E00000ull, 0x123457u, 0x4261F8u};
        std::set<std::vector<Field>> shapes;
        std::set<uint64_t> legacyCounts;
        for (uint64_t delta : deltas) {
            const RunResult a = run_new(img, r, delta);
            shapes.insert(a.fields);
            check(exact_rewrite(img, a, delta), "exact rewrite");
            check(a.stats.movabs == 1u, "only the first movabs rewritten");
            // Deltas that keep the rebased bytes 48 B8 see the overlapping match and skip it.
            if ((delta & 0xFFFFu) == 0u) check(a.stats.skippedRewritten >= 1u, "overlapping match skipped");
            std::vector<uint8_t> l = img;
            legacyCounts.insert(legacy::rebase(l.data(), r, delta));
        }
        check(shapes.size() == 1u, "rewritten fields independent of the load delta");
        check(legacyCounts.size() > 1u, "legacy result depended on the load delta (regression witness)");
    }

    // mov eax,[disp32] then CALL rel32: for a delta that makes the rebased
    // displacement read 00 8B 04 25, the legacy scan decoded 8B 04 25 over the
    // CALL and rewrote its opcode and rel32.
    g_group = "cascade-disp32-call";
    {
        std::vector<uint8_t> img(size, 0x90u);
        const uint64_t target = base + 0x100u;
        img[0x200] = 0x8B; img[0x201] = 0x04; img[0x202] = 0x25; put32(img, 0x203, static_cast<uint32_t>(target));
        img[0x207] = 0xE8; img[0x208] = 0x05; img[0x209] = 0x20; img[0x20A] = 0x00; img[0x20B] = 0x00;
        const uint64_t evil = 0x25048B00ull - target;
        const uint64_t deltas[] = {0x1000u, evil, 0x4261F8u};
        std::set<std::vector<Field>> shapes;
        bool legacyCorrupted = false;
        for (uint64_t delta : deltas) {
            const RunResult a = run_new(img, r, delta);
            shapes.insert(a.fields);
            check(exact_rewrite(img, a, delta), "exact rewrite");
            check(std::memcmp(a.image.data() + 0x207, img.data() + 0x207, 5) == 0, "CALL rel32 never rewritten");
            std::vector<uint8_t> l = img;
            legacy::rebase(l.data(), r, delta);
            if (std::memcmp(l.data() + 0x207, img.data() + 0x207, 5) != 0) legacyCorrupted = true;
        }
        check(shapes.size() == 1u, "rewritten fields independent of the load delta");
        check(legacyCorrupted, "legacy rewrote the CALL for some delta (regression witness)");
    }
}

// ---- real ELF images

bool read_file(const char* path, std::vector<uint8_t>& out)
{
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (n <= 0) { std::fclose(f); return false; }
    out.resize(static_cast<size_t>(n));
    const size_t got = std::fread(out.data(), 1, out.size(), f);
    std::fclose(f);
    return got == out.size();
}

uint16_t rd16(const std::vector<uint8_t>& b, uint64_t o) { return static_cast<uint16_t>(b[o] | (b[o + 1] << 8)); }
uint32_t rd32(const std::vector<uint8_t>& b, uint64_t o) { return rb::read_u32(b.data() + o); }
uint64_t rd64(const std::vector<uint8_t>& b, uint64_t o) { return rb::read_u64(b.data() + o); }

// Mirrors load_image (native_elf_baremetal.cpp): page-rounded PT_LOAD spans,
// file bytes copied at vaddr - minimum, the rest zero.
bool load_like_kernel(const std::vector<uint8_t>& file, std::vector<uint8_t>& image, rb::Ranges& r)
{
    if (file.size() < 64u || file[0] != 0x7F || file[1] != 'E' || file[2] != 'L' || file[3] != 'F' ||
        file[4] != 2 || file[5] != 1 || rd16(file, 16) != 2u || rd16(file, 18) != 62u || rd16(file, 54) != 56u) return false;
    const uint64_t phoff = rd64(file, 32);
    const uint16_t phnum = rd16(file, 56);
    r = rb::Ranges{~0ull, 0u, ~0ull, 0u, ~0ull, 0u, ~0ull, 0u};
    struct Seg { uint64_t off, va, filesz; };
    std::vector<Seg> segs;
    for (uint16_t i = 0; i < phnum; ++i) {
        const uint64_t p = phoff + 56u * i;
        if (p + 56u > file.size()) return false;
        if (rd32(file, p) != 1u) continue;
        const uint32_t flags = rd32(file, p + 4);
        const uint64_t off = rd64(file, p + 8), va = rd64(file, p + 16), filesz = rd64(file, p + 32), memsz = rd64(file, p + 40);
        if (filesz > memsz || off + filesz > file.size()) return false;
        const uint64_t start = va & ~0xFFFull, end = (va + memsz + 0xFFFu) & ~0xFFFull;
        if (start < r.minimum) r.minimum = start;
        if (end > r.maximum) r.maximum = end;
        if (flags & 1u) { if (start < r.executableMinimum) r.executableMinimum = start; if (end > r.executableMaximum) r.executableMaximum = end; }
        if (flags & 2u) { if (start < r.writableMinimum) r.writableMinimum = start; if (end > r.writableMaximum) r.writableMaximum = end; }
        if ((flags & 3u) == 0u) { if (start < r.readOnlyMinimum) r.readOnlyMinimum = start; if (end > r.readOnlyMaximum) r.readOnlyMaximum = end; }
        segs.push_back(Seg{off, va, filesz});
    }
    if (segs.empty() || r.maximum <= r.minimum || r.executableMaximum <= r.executableMinimum) return false;
    image.assign(static_cast<size_t>(r.maximum - r.minimum), 0u);
    for (const Seg& s : segs) std::memcpy(image.data() + (s.va - r.minimum), file.data() + s.off, static_cast<size_t>(s.filesz));
    return true;
}

void test_elf(const char* path, const char* dump)
{
    g_group = path;
    std::vector<uint8_t> file, image;
    rb::Ranges r{};
    check(read_file(path, file), "ELF readable");
    if (file.empty()) return;
    const bool loaded = load_like_kernel(file, image, r);
    check(loaded, "ELF loads like the kernel loader");
    if (!loaded) return;

    // 0x4261F8: the delta observed in the CPU7D3 guests. The largest keeps
    // image + size below 4 GiB, as load_image requires.
    const uint64_t deltas[] = {0x4261F8u, 0x1u, 0x10000u, 0x3FFF0007u, 0xC0000000u - r.minimum};
    std::set<std::vector<Field>> shapes;
    RunResult first;
    uint32_t legacyDependent = 0;
    uint64_t legacyDiffBytes = 0;
    for (uint64_t delta : deltas) {
        const RunResult a = run_new(image, r, delta);
        check(a.stats.refused == 0u, "no disp32 refused");
        check(exact_rewrite(image, a, delta), "rewrite is exact");
        shapes.insert(a.fields);
        if (a.fields.empty()) check(false, "some field rewritten");
        if (first.fields.empty()) first = a;
        std::vector<uint8_t> l = image;
        legacy::rebase(l.data(), r, delta);
        uint64_t diff = 0;
        for (size_t i = 0; i < l.size(); ++i) diff += l[i] != a.image[i];
        if (diff != 0u) { ++legacyDependent; legacyDiffBytes += diff; }
    }
    check(shapes.size() == 1u, "rewritten fields independent of the load delta");

    uint32_t code = 0, data = 0;
    FILE* out = dump ? std::fopen(dump, "w") : nullptr;
    if (dump) check(out != nullptr, "dump file writable");
    for (const Field& f : first.fields) {
        if (std::get<2>(f) <= 2u) {
            ++code;
            if (out) std::fprintf(out, "%llx %u %u\n", static_cast<unsigned long long>(std::get<0>(f) + r.minimum),
                                  std::get<1>(f), std::get<2>(f));
        } else {
            ++data;
        }
    }
    if (out) std::fclose(out);
    std::printf("elf %s image=0x%llx..0x%llx code-fields=%u data-words=%u movabs=%llu disp32=%llu skipped-rewritten=%llu "
                "legacy-differs-for-deltas=%u/%u legacy-diff-bytes=%llu\n",
                path, static_cast<unsigned long long>(r.minimum), static_cast<unsigned long long>(r.maximum), code, data,
                static_cast<unsigned long long>(first.stats.movabs), static_cast<unsigned long long>(first.stats.disp32),
                static_cast<unsigned long long>(first.stats.skippedRewritten), legacyDependent,
                static_cast<unsigned>(sizeof(deltas) / sizeof(deltas[0])), static_cast<unsigned long long>(legacyDiffBytes));
}

} // namespace

int main(int argc, char** argv)
{
    test_synthetic();
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--elf") == 0 && i + 1 < argc) {
            const char* elf = argv[++i];
            const char* dump = nullptr;
            if (i + 2 < argc && std::strcmp(argv[i + 1], "--dump") == 0) { dump = argv[i + 2]; i += 2; }
            test_elf(elf, dump);
        } else {
            std::printf("usage: native_elf_rebase_test [--elf <path> [--dump <file>]]...\n");
            return 2;
        }
    }
    std::printf("native-elf-rebase checks=%d failures=%d\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
