// CPU7D5 hosted tests for Native ELF runtime admission.
//
// 1. native_elf_admission.h: the record parser and decision rules, against
//    tables built here byte by byte (independently of the PowerShell writer).
// 2. The production loader: scripts/test-native-elf-admission.ps1 copies the
//    snapshot, admission and load_image functions verbatim out of
//    kernel/core/native_elf_baremetal.cpp (native_elf_admission_loader.cpp),
//    and they run here over a fake VFS whose files can change at any point.
// 3. A table written by scripts/native-elf-admission.psm1 for real packages.
//
// Usage: native_elf_admission_test <pacman.elf> <pacman app.json>
//            <developerstudio.elf> <developerstudio app.json> <table.bin>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "tests/native_elf_admission_harness.h"

extern "C" __declspec(dllimport) void* __stdcall VirtualAlloc(void*, size_t, unsigned long, unsigned long);
typedef std::vector<uint8_t> Bytes;

static int g_checks = 0;
static int g_failures = 0;
static void check(bool ok, const std::string& what) {
    ++g_checks;
    if (!ok) { ++g_failures; std::printf("FAIL %s\n", what.c_str()); }
}

// --- SHA-256 (FIPS 180-4), independent of the kernel's PSA provider.
static uint32_t ror(uint32_t v, int n) { return (v >> n) | (v << (32 - n)); }
static void sha256(const uint8_t* data, size_t length, uint8_t out[32]) {
    static const uint32_t k[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    Bytes m(data, data + length);
    m.push_back(0x80);
    while (m.size() % 64 != 56) m.push_back(0);
    for (int i = 7; i >= 0; --i) m.push_back(static_cast<uint8_t>((static_cast<uint64_t>(length) * 8) >> (i * 8)));
    for (size_t at = 0; at < m.size(); at += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) w[i] = (uint32_t(m[at+i*4])<<24)|(uint32_t(m[at+i*4+1])<<16)|(uint32_t(m[at+i*4+2])<<8)|m[at+i*4+3];
        for (int i = 16; i < 64; ++i) w[i] = w[i-16] + (ror(w[i-15],7)^ror(w[i-15],18)^(w[i-15]>>3)) + w[i-7] + (ror(w[i-2],17)^ror(w[i-2],19)^(w[i-2]>>10));
        uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],q=h[7];
        for (int i = 0; i < 64; ++i) {
            const uint32_t t1 = q + (ror(e,6)^ror(e,11)^ror(e,25)) + ((e&f)^(~e&g)) + k[i] + w[i];
            const uint32_t t2 = (ror(a,2)^ror(a,13)^ror(a,22)) + ((a&b)^(a&c)^(b&c));
            q=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=q;
    }
    for (int i = 0; i < 32; ++i) out[i] = static_cast<uint8_t>(h[i/4] >> (24 - (i%4)*8));
}

// --- Fake kernel services for the extracted loader.
static bool g_hashWorks = true;
static uint32_t g_readCap = 0xFFFFFFFFu;  // most bytes one vfs::read returns
static std::string g_log;

// The loader rejects images above 4 GiB, so array allocations come from a
// low arena.
static uint8_t* g_arena = nullptr;
static size_t g_arenaUsed = 0;
const uint8_t* g_testTable = nullptr;
uint32_t g_testTableBytes = 0;
static Bytes s_table;
static const size_t kArenaBytes = 192u << 20;
void* arena_new(size_t bytes) {
    if (g_arenaUsed + bytes + 64 > kArenaBytes) { std::printf("arena exhausted\n"); std::exit(3); }
    void* p = g_arena + g_arenaUsed;
    g_arenaUsed = (g_arenaUsed + bytes + 63) & ~static_cast<size_t>(63);
    return p;
}

struct FakeFile { Bytes data; int opens = 0; std::function<void(FakeFile&, uint64_t)> afterRead; std::function<void(FakeFile&)> onClose; };
static std::map<std::string, FakeFile> g_files;

namespace kernel {
namespace serial {
void puts(const char* s) { g_log += s; }
void putc(char c) { g_log += c; }
void put_hex32(uint32_t v) { char b[16]; std::snprintf(b, sizeof(b), "%08X", v); g_log += b; }
void put_hex64(uint64_t v) { char b[24]; std::snprintf(b, sizeof(b), "%016llX", static_cast<unsigned long long>(v)); g_log += b; }
}
namespace vfs {
static FakeFile* s_open = nullptr;
static uint64_t s_offset = 0;
uint8_t open(const char* path, int) {
    auto it = g_files.find(path);
    if (it == g_files.end()) return 0xFF;
    s_open = &it->second; s_offset = 0; ++s_open->opens;
    return 1;
}
int64_t file_size(uint8_t) { return static_cast<int64_t>(s_open->data.size()); }
int32_t read(uint8_t, void* buffer, uint32_t length) {
    if (s_offset >= s_open->data.size()) return 0;
    const uint64_t left = s_open->data.size() - s_offset;
    uint32_t amount = static_cast<uint32_t>(left < length ? left : length);
    if (amount > g_readCap) amount = g_readCap;
    std::memcpy(buffer, s_open->data.data() + s_offset, amount);
    s_offset += amount;
    if (s_open->afterRead) s_open->afterRead(*s_open, s_offset);
    return static_cast<int32_t>(amount);
}
void close(uint8_t) { if (s_open->onClose) s_open->onClose(*s_open); s_open = nullptr; }
}
} // namespace kernel

bool test_sha256(const void* bytes, uint32_t length, uint8_t output[32]) {
    // A failing provider may still have written the right digest.
    sha256(static_cast<const uint8_t*>(bytes), length, output);
    return g_hashWorks;
}

namespace ne = kernel::native_elf;

// --- Independent table builder.
static void p16(Bytes& b, size_t at, uint32_t v) { b[at] = uint8_t(v); b[at+1] = uint8_t(v >> 8); }
static void p32(Bytes& b, size_t at, uint32_t v) { p16(b, at, v & 0xFFFF); p16(b, at + 2, v >> 16); }

static Bytes make_record(const std::string& directory, const std::string& id, const std::string& executable,
                         const Bytes& elf, const Bytes& manifest) {
    Bytes r(512, 0);
    std::memcpy(&r[0], "NADR", 4);
    p16(r, 4, 1); p16(r, 6, 1); p32(r, 8, 1); p32(r, 12, 1);
    p32(r, 16, 16384); p32(r, 20, 15360); p32(r, 24, 192); p32(r, 28, 0); p32(r, 32, 10552);
    p32(r, 40, uint32_t(elf.size())); p32(r, 44, uint32_t(manifest.size()));
    sha256(elf.data(), elf.size(), &r[48]);
    sha256(manifest.data(), manifest.size(), &r[80]);
    std::memset(&r[112], 0xA1, 32); std::memset(&r[144], 0xB2, 32);
    std::memcpy(&r[176], directory.data(), directory.size());
    std::memcpy(&r[240], id.data(), id.size());
    std::memcpy(&r[320], executable.data(), executable.size());
    return r;
}
static Bytes make_table(const std::vector<Bytes>& records, uint32_t profile = 2) {
    Bytes t(64, 0);
    std::memcpy(&t[0], "GXNEADM1", 8);
    p16(t, 8, 1); p16(t, 10, 64); p16(t, 12, 512); p16(t, 14, uint32_t(records.size()));
    p32(t, 16, uint32_t(64 + 512 * records.size())); p32(t, 20, profile);
    for (const Bytes& r : records) t.insert(t.end(), r.begin(), r.end());
    return t;
}

static const char kPath[] = "/Apps/PacMan/bin/amd64/pacman.elf";
static const char kExe[] = "bin/amd64/pacman.elf";
static const char kId[] = "com.guidexos.pacman";
static Bytes g_elf, g_manifest;

static ne::Package make_package(const char* directory, const char* id, const char* executable,
                                const Bytes& manifest, size_t elfBytes) {
    ne::Package p{};
    std::strcpy(p.directory, directory); std::strcpy(p.id, id); std::strcpy(p.executable, executable);
    p.manifestBytes = uint32_t(manifest.size());
    sha256(manifest.data(), manifest.size(), p.manifestSha256);
    p.executableBytes = elfBytes;
    return p;
}
static void reset() {
    g_files.clear(); g_files[kPath].data = g_elf; g_log.clear(); g_hashWorks = true; g_readCap = 0xFFFFFFFFu;
    s_table = make_table({make_record("PacMan", kId, kExe, g_elf, g_manifest)});
    g_arenaUsed = 0;
}
static ne::Package pacman() { return make_package("PacMan", kId, kExe, g_manifest, g_files[kPath].data.size()); }

// Runs the production load_image; returns true if an image was produced.
static bool load(ne::Package package, ne::Runtime* out = nullptr) {
    ne::Runtime runtime{};
    runtime.package = &package;
    g_testTable = s_table.data(); g_testTableBytes = static_cast<uint32_t>(s_table.size());
    const bool ok = production_load_image(&runtime);
    if (!ok) check(!runtime.admitted || g_log.find("load FAIL=") != std::string::npos, "a failed load is refused or a load error");
    if (!runtime.admitted) check(runtime.image == nullptr, "no image is allocated without admission");
    if (out) { *out = runtime; out->package = nullptr; }
    return ok;
}
static void refused(const std::string& name, const char* reason, ne::Package package) {
    const bool ok = load(package);
    check(!ok, name + ": load refused");
    check(g_log.find("decision=REFUSE") != std::string::npos && g_log.find("decision=ADMIT") == std::string::npos &&
          g_log.find(std::string("reason=") + reason + " ") != std::string::npos,
          name + ": reason=" + reason + " log=" + g_log.substr(0, 300));
    check(g_log.find(std::string("package=") + package.id) != std::string::npos, name + ": the log names the package");
}

typedef std::function<void(Bytes&)> Edit;
static void table_case(const std::string& name, const char* reason, const Edit& edit) {
    reset(); edit(s_table); refused(name, reason, pacman());
    check(g_files[kPath].opens == 0, name + ": the ELF is not even opened");
}

static Bytes read_file(const char* path) {
    Bytes data;
    FILE* f = std::fopen(path, "rb");
    if (!f) return data;
    std::fseek(f, 0, SEEK_END);
    data.resize(static_cast<size_t>(std::ftell(f)));
    std::fseek(f, 0, SEEK_SET);
    if (std::fread(data.data(), 1, data.size(), f) != data.size()) data.clear();
    std::fclose(f);
    return data;
}

int main(int argc, char** argv) {
    if (argc != 6) { std::printf("usage: see source\n"); return 2; }
    g_arena = static_cast<uint8_t*>(VirtualAlloc(reinterpret_cast<void*>(0x20000000), kArenaBytes, 0x3000, 0x04));
    if (!g_arena) { std::printf("low arena unavailable\n"); return 3; }
    g_elf = read_file(argv[1]); g_manifest = read_file(argv[2]);
    const Bytes studioElf = read_file(argv[3]), studioManifest = read_file(argv[4]), psTable = read_file(argv[5]);
    if (g_elf.empty() || g_manifest.empty() || studioElf.empty() || studioManifest.empty() || psTable.empty()) { std::printf("missing input\n"); return 2; }
    uint8_t d[32]; sha256(reinterpret_cast<const uint8_t*>("abc"), 3, d);
    check(d[0] == 0xba && d[1] == 0x78 && d[31] == 0xad, "test SHA-256 known answer");

    // Valid package: loaded from one open, and the image holds the file bytes.
    reset();
    ne::Runtime good{};
    check(load(pacman(), &good), "valid package loads: " + g_log.substr(0, 300));
    check(good.admitted && g_log.find("decision=ADMIT package=com.guidexos.pacman") != std::string::npos, "valid package is admitted");
    check(g_files[kPath].opens == 1, "the ELF is opened exactly once");
    check(good.verifiedElfBytes == g_elf.size() && std::memcmp(good.verifiedElf, g_elf.data(), g_elf.size()) == 0, "the snapshot is the whole file");
    const Bytes goodImage(good.image, good.image + good.imageBytes);

    // The file changes after it was read: the image must not notice.
    for (int when = 0; when < 2; ++when) {
        reset();
        auto trash = [](FakeFile& f) { for (auto& b : f.data) b = 0xCC; };
        if (when == 0) g_files[kPath].onClose = trash;
        else g_files[kPath].afterRead = [trash](FakeFile& f, uint64_t offset) { if (offset == f.data.size()) trash(f); };
        ne::Runtime r{};
        check(load(pacman(), &r), "file replaced after the read: still loads the verified bytes");
        check(r.image && Bytes(r.image, r.image + r.imageBytes) == goodImage, "file replaced after the read: image is unchanged");
        // The next launch reads the new bytes and is refused.
        g_log.clear(); g_files[kPath].onClose = nullptr; g_files[kPath].afterRead = nullptr;
        refused("relaunch after replacement", "elf-hash-mismatch", pacman());
    }

    // Every changed byte position that is tried is refused, also in the middle of the read.
    for (size_t at = 0; at < g_elf.size(); at += g_elf.size() / 23) {
        reset(); g_files[kPath].data[at] ^= 1; refused("ELF bit flip", "elf-hash-mismatch", pacman());
    }
    reset(); g_files[kPath].data.back() ^= 0x80; refused("ELF last byte", "elf-hash-mismatch", pacman());
    reset(); g_files[kPath].data.push_back(0); refused("ELF grown", "elf-size-mismatch", pacman());
    reset(); g_files[kPath].data.pop_back(); refused("ELF truncated", "elf-size-mismatch", pacman());
    reset(); { ne::Package p = pacman(); g_files[kPath].data.push_back(0); refused("ELF grown after discovery", "elf-read-failed-or-size-changed", p); }
    reset(); { ne::Package p = pacman(); g_files.clear(); refused("ELF removed after discovery", "elf-read-failed-or-size-changed", p); }
    reset(); g_readCap = 4096;
    check(load(pacman()), "short reads are continued until the file is complete");
    reset(); g_readCap = 4096;
    { ne::Package p = pacman(); g_files[kPath].afterRead = [](FakeFile& f, uint64_t) { f.data.resize(10); };
      refused("ELF truncated while it is read", "elf-read-failed-or-size-changed", p); }
    reset(); g_readCap = 4096;
    { ne::Package p = pacman(); g_files[kPath].afterRead = [](FakeFile& f, uint64_t offset) { if (offset == 8192) f.data[40000] ^= 1; };
      refused("ELF changed while it is read", "elf-hash-mismatch", p); }
    reset(); g_hashWorks = false; refused("hash provider failure", "elf-hash-mismatch", pacman());

    // Manifest changed; and ELF and manifest changed together.
    reset(); { ne::Package p = pacman(); p.manifestSha256[5] ^= 1; refused("manifest changed", "manifest-hash-mismatch", p); }
    reset(); { ne::Package p = pacman(); ++p.manifestBytes; refused("manifest size changed", "manifest-hash-mismatch", p); }
    reset(); { ne::Package p = pacman(); p.manifestBytes = 0; refused("manifest never hashed", "manifest-hash-mismatch", p); }
    reset(); { Bytes m = g_manifest; m[m.size() / 2] ^= 1; g_files[kPath].data[4096] ^= 1;
        refused("ELF and manifest changed together", "manifest-hash-mismatch", make_package("PacMan", kId, kExe, m, g_elf.size())); }

    // Package identity.
    reset(); refused("another package id in this directory", "package-identity-mismatch", make_package("PacMan", "com.example.other", kExe, g_manifest, g_elf.size()));
    reset(); refused("this package id in another directory", "package-identity-mismatch", make_package("Other", kId, kExe, g_manifest, g_elf.size()));
    reset(); refused("another executable path", "package-identity-mismatch", make_package("PacMan", kId, "bin/amd64/other.elf", g_manifest, g_elf.size()));
    reset(); refused("unknown package", "inspection-record-missing", make_package("Other", "com.example.other", kExe, g_manifest, g_elf.size()));
    reset(); refused("id prefix", "package-identity-mismatch", make_package("PacMan", "com.guidexos.pacma", kExe, g_manifest, g_elf.size()));

    // Table and record encoding.
    table_case("no records", "inspection-record-missing", [](Bytes& t) { t = make_table({}, 0); });
    table_case("table magic", "admission-table-malformed", [](Bytes& t) { t[0] ^= 1; });
    table_case("format version", "admission-table-malformed", [](Bytes& t) { t[8] = 2; });
    table_case("header size", "admission-table-malformed", [](Bytes& t) { t[10] = 63; });
    table_case("record size", "admission-table-malformed", [](Bytes& t) { t[12] = 1; });
    table_case("record count too high", "admission-table-malformed", [](Bytes& t) { t[14] = 2; });
    table_case("record count over the limit", "admission-table-malformed", [](Bytes& t) {
        std::vector<Bytes> r; for (int i = 0; i < 17; ++i) r.push_back(make_record("D" + std::to_string(i), "id" + std::to_string(i), kExe, g_elf, g_manifest));
        r[0] = make_record("PacMan", kId, kExe, g_elf, g_manifest); t = make_table(r); });
    table_case("total size field", "admission-table-malformed", [](Bytes& t) { t[16] ^= 1; });
    table_case("header reserved bytes", "admission-table-malformed", [](Bytes& t) { t[40] = 1; });
    table_case("unknown profile", "admission-table-malformed", [](Bytes& t) { t[20] = 4; });
    table_case("truncated header", "admission-table-malformed", [](Bytes& t) { t.resize(40); });
    table_case("truncated record", "admission-table-malformed", [](Bytes& t) { t.resize(t.size() - 1); });
    table_case("truncated record with a matching size field", "admission-table-malformed", [](Bytes& t) { t.resize(t.size() - 1); p32(t, 16, uint32_t(t.size())); });
    table_case("missing record with a matching size field", "admission-table-malformed", [](Bytes& t) { t.resize(64); p32(t, 16, 64); });
    table_case("empty table bytes", "admission-table-malformed", [](Bytes& t) { t.resize(0); });
    table_case("trailing bytes", "admission-table-malformed", [](Bytes& t) { t.push_back(0); });
    table_case("record magic", "admission-table-malformed", [](Bytes& t) { t[64] ^= 1; });
    table_case("record reserved bytes", "admission-table-malformed", [](Bytes& t) { t[64 + 500] = 1; });
    table_case("bytes after the id terminator", "admission-table-malformed", [](Bytes& t) { t[64 + 240 + 40] = 'x'; });
    table_case("unterminated directory", "admission-table-malformed", [](Bytes& t) { for (int i = 0; i < 64; ++i) t[64 + 176 + i] = 'a'; });
    table_case("empty id", "admission-table-malformed", [](Bytes& t) { for (int i = 0; i < 80; ++i) t[64 + 240 + i] = 0; });
    table_case("control character in the path", "admission-table-malformed", [](Bytes& t) { t[64 + 320] = 7; });
    table_case("zero ELF hash", "admission-table-malformed", [](Bytes& t) { std::memset(&t[64 + 48], 0, 32); });
    table_case("zero manifest hash", "admission-table-malformed", [](Bytes& t) { std::memset(&t[64 + 80], 0, 32); });
    table_case("ELF over the size limit", "admission-table-malformed", [](Bytes& t) { p32(t, 64 + 40, 16u * 1024u * 1024u + 1u); });
    table_case("compatible with findings", "admission-table-malformed", [](Bytes& t) { t[64 + 28] = 1; });
    table_case("compatible with a gap at the limit", "admission-table-malformed", [](Bytes& t) { p32(t, 64 + 32, 15360); });
    table_case("compatible with a gap above 32 bits", "admission-table-malformed", [](Bytes& t) { t[64 + 36] = 1; });
    table_case("incompatible without findings", "admission-table-malformed", [](Bytes& t) { t[64 + 12] = 2; });
    table_case("unknown result", "admission-table-malformed", [](Bytes& t) { t[64 + 12] = 3; });
    table_case("duplicate package", "admission-table-malformed", [](Bytes& t) { const Bytes r = make_record("PacMan", kId, kExe, g_elf, g_manifest); t = make_table({r, r}); });
    table_case("duplicate id, other directory", "admission-table-malformed", [](Bytes& t) { t = make_table({make_record("PacMan", kId, kExe, g_elf, g_manifest), make_record("Two", kId, kExe, g_elf, g_manifest)}); });
    table_case("duplicate directory, other id", "admission-table-malformed", [](Bytes& t) { t = make_table({make_record("PacMan", kId, kExe, g_elf, g_manifest), make_record("PacMan", "two", kExe, g_elf, g_manifest)}); });
    table_case("another record is malformed", "admission-table-malformed", [](Bytes& t) { Bytes bad = make_record("Two", "two", kExe, g_elf, g_manifest); bad[0] = 'X'; t = make_table({make_record("PacMan", kId, kExe, g_elf, g_manifest), bad}); });
    table_case("preview table in a non-preview kernel", "admission-table-profile-mismatch", [](Bytes& t) { t[20] = 3; });
    table_case("records without a profile", "admission-table-profile-mismatch", [](Bytes& t) { t[20] = 0; });
    table_case("record version", "record-version-unsupported", [](Bytes& t) { t[64 + 4] = 2; });
    table_case("unknown inspector version", "inspector-version-unsupported", [](Bytes& t) { t[64 + 8] = 2; });
    table_case("inspector version zero", "inspector-version-unsupported", [](Bytes& t) { t[64 + 8] = 0; });
    table_case("policy version", "stack-policy-mismatch", [](Bytes& t) { t[64 + 6] = 2; });
    table_case("guard size", "stack-policy-mismatch", [](Bytes& t) { p32(t, 64 + 16, 32768); });
    table_case("runtime limit stricter than the record", "stack-policy-mismatch", [](Bytes& t) { p32(t, 64 + 20, 15361); });
    table_case("exception frame allowance", "stack-policy-mismatch", [](Bytes& t) { p32(t, 64 + 24, 191); });
    table_case("changed ELF hash in the record is caught later", "stack-guard-incompatible", [](Bytes& t) { t[64 + 12] = 2; t[64 + 28] = 23; p32(t, 64 + 32, 86912); });
    reset(); s_table[64 + 48] ^= 1; refused("record ELF hash changed", "elf-hash-mismatch", pacman());
    reset(); s_table[64 + 80] ^= 1; refused("record manifest hash changed", "manifest-hash-mismatch", pacman());

    // Preview kernels take only preview tables.
    reset();
    g_testTable = s_table.data(); g_testTableBytes = static_cast<uint32_t>(s_table.size());
    check(std::string(production_select(true, "PacMan", kId, kExe, uint32_t(g_manifest.size()), nullptr)) == "admission-table-profile-mismatch", "non-preview table in a preview kernel");
    s_table[20] = 3;
    check(std::string(production_select(true, "PacMan", kId, kExe, uint32_t(g_manifest.size()), nullptr)) == "manifest-hash-mismatch", "a missing manifest digest never matches");

    // copy_from_snapshot bounds.
    {
        uint8_t b[8] = {}; const uint8_t s[4] = {1, 2, 3, 4};
        check(production_copy(s, 4, 0, b, 4) && b[3] == 4, "copy: whole buffer");
        check(!production_copy(s, 4, 1, b, 4) && !production_copy(s, 4, 5, b, 1) &&
              !production_copy(s, 4, ~0ull, b, 2) && !production_copy(s, 4, 0, b, 0) &&
              !production_copy(nullptr, 4, 0, b, 1), "copy: out of range is refused");
    }

    // The table the build writes, for the real packages.
    reset(); s_table = psTable;
    check(load(pacman()), "build table admits PacMan: " + g_log.substr(0, 300));
    static const char studioExe[] = "bin/amd64/developerstudio.elf";
    g_files["/Apps/DeveloperStudio/bin/amd64/developerstudio.elf"].data = studioElf;
    g_log.clear();
    refused("DeveloperStudio", "stack-guard-incompatible", make_package("DeveloperStudio", "com.guidexos.developerstudio", studioExe, studioManifest, studioElf.size()));
    check(g_log.find("observed-gap=0x0000000000015380") != std::string::npos, "DeveloperStudio refusal reports the 86,912-byte gap");
    check(g_files["/Apps/DeveloperStudio/bin/amd64/developerstudio.elf"].opens == 0, "DeveloperStudio is refused before its ELF is read");

    std::printf("native-elf-admission: checks=%d failures=%d\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
