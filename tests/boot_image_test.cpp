// CPU7D6: production boot_image.cpp, elf.cpp and boot_sha256.c over fake UEFI
// services. Run by scripts/test-boot-image.ps1.
#include "guideXOSBootLoader/boot_image.h"
#include "guideXOSBootLoader/boot_sha256.h"
#include "guideXOSBootLoader/elf.h"
#include "guideXOSBootLoader/Protocol/LoadedImage.h"
#include "guideXOSBootLoader/Protocol/SimpleFileSystem.h"
#include "guideXOSBootLoader/Guid/FileInfo.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

EFI_SYSTEM_TABLE* gST = nullptr; // Print stays silent
EFI_GUID gEfiLoadedImageProtocolGuid = EFI_LOADED_IMAGE_PROTOCOL_GUID;
EFI_GUID gEfiSimpleFileSystemProtocolGuid = EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;

// Declared here because windows.h and Uefi.h define the same type names.
extern "C" __declspec(dllimport) void* __stdcall VirtualAlloc(void*, size_t, unsigned long, unsigned long);
extern "C" __declspec(dllimport) int __stdcall VirtualFree(void*, size_t, unsigned long);

using namespace guideXOS::boot_image;
typedef std::vector<uint8_t> Bytes;

static int g_checks, g_failures;
static void check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_failures; std::printf("FAIL %s\n", what); }
}

// --- Fake firmware -------------------------------------------------------
struct Fake {
    Bytes file;                 // what the medium holds
    uint64_t reportedSize = 0;
    std::string openedPath;
    int opens = 0, reads = 0;
    uint64_t bytesRead = 0, position = 0;
    UINTN chunk = ~(UINTN)0;    // largest single read
    int failReadAt = -1, failWithDataAt = -1, emptyReadAt = -1, overreportAt = -1;
    bool failSeek = false, failInfo = false, failOpen = false, failVolume = false;
    bool failLoadedImage = false, failFileSystem = false;
    bool failAllocate = false;
    bool swapAfterFirstPass = false; // serve other bytes once the file was read
    std::map<EFI_PHYSICAL_ADDRESS, UINTN> live;
    int badFrees = 0;
} fake;

static EFI_STATUS fakeSeek(EFI_FILE_PROTOCOL*, UINT64 position) {
    if (fake.failSeek) return EFI_DEVICE_ERROR;
    fake.position = position;
    return EFI_SUCCESS;
}
static EFI_STATUS fakeRead(EFI_FILE_PROTOCOL*, UINTN* size, VOID* buffer) {
    const int index = fake.reads++;
    if (index == fake.failReadAt) { *size = 0; return EFI_DEVICE_ERROR; }
    if (index == fake.emptyReadAt) { *size = 0; return EFI_SUCCESS; }
    UINTN n = *size < fake.chunk ? *size : fake.chunk;
    const uint64_t left = fake.position < fake.file.size() ? fake.file.size() - fake.position : 0;
    if (n > left) n = (UINTN)left;
    std::memcpy(buffer, fake.file.data() + fake.position, n);
    if (fake.swapAfterFirstPass && fake.bytesRead >= fake.file.size()) std::memset(buffer, 0xEE, n);
    fake.position += n;
    fake.bytesRead += n;
    *size = index == fake.overreportAt ? *size + 1 : n;
    return index == fake.failWithDataAt ? EFI_DEVICE_ERROR : EFI_SUCCESS;
}
static EFI_STATUS fakeInfo(EFI_FILE_PROTOCOL*, EFI_GUID*, UINTN* size, VOID* buffer) {
    if (fake.failInfo) return EFI_DEVICE_ERROR;
    if (*size < 100) return EFI_BUFFER_TOO_SMALL;
    std::memset(buffer, 0, 100);
    ((EFI_FILE_INFO*)buffer)->Size = 100;
    ((EFI_FILE_INFO*)buffer)->FileSize = fake.reportedSize;
    *size = 100;
    return EFI_SUCCESS;
}
static EFI_FILE_PROTOCOL g_file, g_root;
static EFI_STATUS fakeOpen(EFI_FILE_PROTOCOL*, EFI_FILE_PROTOCOL** out, CHAR16* path, UINT64 mode, UINT64) {
    fake.openedPath.clear();
    for (; *path; ++path) fake.openedPath.push_back((char)*path);
    ++fake.opens;
    if (fake.failOpen || mode != EFI_FILE_MODE_READ) return EFI_NOT_FOUND;
    *out = &g_file;
    return EFI_SUCCESS;
}
static EFI_STATUS fakeVolume(EFI_SIMPLE_FILE_SYSTEM_PROTOCOL*, EFI_FILE_PROTOCOL** root) {
    if (fake.failVolume) return EFI_DEVICE_ERROR;
    *root = &g_root;
    return EFI_SUCCESS;
}
static EFI_LOADED_IMAGE_PROTOCOL g_loaded;
static EFI_SIMPLE_FILE_SYSTEM_PROTOCOL g_fs;
static int g_image, g_device;
static EFI_STATUS fakeHandle(EFI_HANDLE handle, EFI_GUID* guid, VOID** out) {
    if (handle == &g_image && !std::memcmp(guid, &gEfiLoadedImageProtocolGuid, 16)) {
        if (fake.failLoadedImage) return EFI_UNSUPPORTED;
        *out = &g_loaded;
        return EFI_SUCCESS;
    }
    if (handle == &g_device && !std::memcmp(guid, &gEfiSimpleFileSystemProtocolGuid, 16)) {
        if (fake.failFileSystem) return EFI_UNSUPPORTED;
        *out = &g_fs;
        return EFI_SUCCESS;
    }
    return EFI_UNSUPPORTED;
}
static EFI_STATUS fakeAllocate(EFI_ALLOCATE_TYPE, EFI_MEMORY_TYPE type, UINTN pages, EFI_PHYSICAL_ADDRESS* out) {
    if (fake.failAllocate || type != EfiLoaderData || pages == 0 || pages > 0x40000) return EFI_OUT_OF_RESOURCES;
    uint8_t* raw = (uint8_t*)std::malloc((pages + 1) * EFI_PAGE_SIZE + 64);
    uint8_t* base = (uint8_t*)(((uintptr_t)raw + 16 + EFI_PAGE_SIZE - 1) & ~(uintptr_t)(EFI_PAGE_SIZE - 1));
    ((void**)base)[-1] = raw;
    std::memset(base, 0xCC, pages * EFI_PAGE_SIZE);
    *out = (EFI_PHYSICAL_ADDRESS)(uintptr_t)base;
    fake.live[*out] = pages;
    return EFI_SUCCESS;
}
static EFI_STATUS fakeFree(EFI_PHYSICAL_ADDRESS base, UINTN pages) {
    std::map<EFI_PHYSICAL_ADDRESS, UINTN>::iterator it = fake.live.find(base);
    if (it == fake.live.end() || it->second != pages) { ++fake.badFrees; return EFI_INVALID_PARAMETER; }
    std::free(((void**)(uintptr_t)base)[-1]);
    fake.live.erase(it);
    return EFI_SUCCESS;
}
static EFI_BOOT_SERVICES g_bs;
static EFI_SYSTEM_TABLE g_table;

static void reset(const Bytes& file) {
    while (!fake.live.empty()) fakeFree(fake.live.begin()->first, fake.live.begin()->second);
    fake = Fake();
    fake.file = file;
    fake.reportedSize = file.size();
}

static FileRecord recordFor(const Bytes& file) {
    FileRecord r = {};
    r.bytes = file.size();
    gxos_boot_sha256(file.data(), file.size(), r.sha256);
    return r;
}

static Reason readVerified(const FileRecord& r, EFI_PHYSICAL_ADDRESS* base) {
    *base = 0xDEAD;
    return ReadVerified(&g_image, &g_table, (const CHAR16*)L"kernel.elf", r, base);
}

// --- SHA-256 --------------------------------------------------------------
static std::string sha(const Bytes& b) {
    uint8_t d[32];
    if (!gxos_boot_sha256(b.data(), b.size(), d)) return "error";
    std::string s;
    char t[3];
    for (int i = 0; i < 32; ++i) { std::snprintf(t, 3, "%02x", d[i]); s += t; }
    return s;
}
static Bytes text(const char* s) { return Bytes(s, s + std::strlen(s)); }

static void testSha() {
    // FIPS 180-4 examples and lengths around the padding boundary.
    check(sha(Bytes()) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "sha256 empty");
    check(sha(text("abc")) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "sha256 abc");
    check(sha(text("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")) ==
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1", "sha256 448 bits");
    check(sha(Bytes(1000000, 'a')) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", "sha256 million a");
    check(sha(Bytes(55, 'a')) == "9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318", "sha256 55");
    check(sha(Bytes(56, 'a')) == "b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a", "sha256 56");
    check(sha(Bytes(64, 'a')) == "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb", "sha256 64");
}

// --- Record ---------------------------------------------------------------
static Record goodRecord() {
    Record r = {};
    std::memcpy(r.magic, "GXOS-BOOT-IMAGE", 16);
    r.version = 1; r.sealed = 1;
    r.kernel.bytes = 100; r.ramdisk.bytes = 200;
    r.kernel.sha256[3] = 1; r.ramdisk.sha256[31] = 1;
    return r;
}
static void testRecord() {
    check(CheckRecord(g_bootImageRecord) == Reason::RecordMissing, "a bootloader built without a record has none");
    Record r = goodRecord();
    check(CheckRecord(r) == Reason::None, "good record");
    r = goodRecord(); r.kernel.bytes = kMaxKernelBytes; r.ramdisk.bytes = kMaxRamdiskBytes;
    check(CheckRecord(r) == Reason::None, "largest sizes");
#define BAD(what, change) { r = goodRecord(); change; check(CheckRecord(r) == Reason::RecordMalformed, what); }
    BAD("magic first byte", r.magic[0] ^= 1)
    BAD("magic last byte", r.magic[15] ^= 1)
    BAD("version 0", r.version = 0)
    BAD("version 2", r.version = 2)
    BAD("sealed 2", r.sealed = 2)
    BAD("kernel size 0", r.kernel.bytes = 0)
    BAD("kernel too large", r.kernel.bytes = kMaxKernelBytes + 1)
    BAD("ramdisk size 0", r.ramdisk.bytes = 0)
    BAD("ramdisk too large", r.ramdisk.bytes = kMaxRamdiskBytes + 1)
    BAD("kernel hash zero", r.kernel.sha256[3] = 0)
    BAD("ramdisk hash zero", r.ramdisk.sha256[31] = 0)
    BAD("reserved byte", r.reserved[23] = 1)
#undef BAD
    r = goodRecord(); r.sealed = 0;
    check(CheckRecord(r) == Reason::RecordMissing, "sealed 0");
}

// --- Verified read --------------------------------------------------------
static void expectRefusal(Reason want, const FileRecord& r, const char* what) {
    EFI_PHYSICAL_ADDRESS base;
    const Reason got = readVerified(r, &base);
    if (got != want) std::printf("  got reason %s\n", ReasonName(got));
    check(got == want, what);
    check(base == 0 && fake.live.empty() && fake.badFrees == 0, "a refusal returns no buffer and frees its pages");
}

static void testRead() {
    Bytes file(3 * 4096 + 77);
    for (size_t i = 0; i < file.size(); ++i) file[i] = (uint8_t)(i * 31 + (i >> 8));
    const FileRecord r = recordFor(file);
    EFI_PHYSICAL_ADDRESS base;

    reset(file);
    check(readVerified(r, &base) == Reason::None, "valid file");
    check(base && !std::memcmp((void*)(uintptr_t)base, file.data(), file.size()), "the buffer holds the file");
    check(fake.openedPath == "kernel.elf" && fake.opens == 1, "opened once, by the given name");
    check(fake.bytesRead == file.size(), "each byte is read once");
    check(fake.live.size() == 1 && fake.live.begin()->second == 4, "one allocation of the right size");
    FreeVerified(&g_table, base, r.bytes);
    check(fake.live.empty() && fake.badFrees == 0, "FreeVerified releases exactly those pages");

    reset(file); fake.chunk = 1000;
    check(readVerified(r, &base) == Reason::None && !std::memcmp((void*)(uintptr_t)base, file.data(), file.size()), "short reads are continued");
    reset(file); fake.swapAfterFirstPass = true;
    check(readVerified(r, &base) == Reason::None && !std::memcmp((void*)(uintptr_t)base, file.data(), file.size()), "the hashed bytes are the returned bytes");

    // Every region of the file counts.
    const size_t spots[] = {0, 1, 4095, 4096, 9000, file.size() - 1};
    for (size_t spot : spots) {
        Bytes changed = file; changed[spot] ^= 0x01;
        reset(changed); expectRefusal(Reason::HashMismatch, r, "one changed bit");
    }
    for (int i : {0, 15, 16, 31}) {
        FileRecord other = r; other.sha256[i] ^= 0x80;
        reset(file); expectRefusal(Reason::HashMismatch, other, "one changed bit in the recorded hash");
    }
    Bytes shorter(file.begin(), file.end() - 1);
    reset(shorter); expectRefusal(Reason::SizeMismatch, r, "truncated file");
    Bytes longer = file; longer.push_back(0);
    reset(longer); expectRefusal(Reason::SizeMismatch, r, "extended file");
    check(fake.reads == 0, "a file of the wrong size is not read");
    reset(shorter); fake.reportedSize = file.size(); expectRefusal(Reason::ReadFailed, r, "file shorter than it reports");
    reset(file); fake.failReadAt = 0; expectRefusal(Reason::ReadFailed, r, "read error");
    reset(file); fake.chunk = 5000; fake.failReadAt = 2; expectRefusal(Reason::ReadFailed, r, "read error in the last chunk");
    reset(file); fake.failWithDataAt = 0; expectRefusal(Reason::ReadFailed, r, "read error that still delivered data");
    reset(file); fake.chunk = 5000; fake.emptyReadAt = 1; expectRefusal(Reason::ReadFailed, r, "empty read");
    reset(file); fake.overreportAt = 0; expectRefusal(Reason::ReadFailed, r, "firmware reports more than was asked for");
    reset(file); fake.failSeek = true; expectRefusal(Reason::ReadFailed, r, "seek error");
    reset(file); fake.failInfo = true; expectRefusal(Reason::SizeMismatch, r, "size not available");
    reset(file); fake.failOpen = true; expectRefusal(Reason::FileMissing, r, "missing file");
    reset(file); fake.failVolume = true; expectRefusal(Reason::VolumeUnavailable, r, "volume does not open");
    reset(file); fake.failLoadedImage = true; expectRefusal(Reason::VolumeUnavailable, r, "no loaded image");
    reset(file); fake.failFileSystem = true; expectRefusal(Reason::VolumeUnavailable, r, "no file system");
    reset(file); fake.failAllocate = true; expectRefusal(Reason::OutOfMemory, r, "no memory");
}

// --- ELF ------------------------------------------------------------------
struct TestElf {
    Elf64_Ehdr eh;
    Elf64_Phdr ph[3];
    Bytes body;
    uint64_t phoff = sizeof(Elf64_Ehdr);
    TestElf() : eh(), ph() {
        const uint8_t ident[] = {0x7F, 'E', 'L', 'F', 2, 1, 1};
        std::memcpy(eh.e_ident, ident, sizeof(ident));
        eh.e_machine = 62; eh.e_phentsize = sizeof(Elf64_Phdr); eh.e_phnum = 3;
        eh.e_entry = 0x100010;
        ph[0].p_type = PT_LOAD; ph[0].p_vaddr = 0x100000; ph[0].p_offset = 0x1000; ph[0].p_filesz = 0x800; ph[0].p_memsz = 0x800;
        ph[1].p_type = 4;       ph[1].p_vaddr = ~0ull;    ph[1].p_offset = ~0ull;  ph[1].p_filesz = ~0ull; // PT_NOTE, ignored
        ph[2].p_type = PT_LOAD; ph[2].p_vaddr = 0x102000; ph[2].p_offset = 0x1800; ph[2].p_filesz = 0x123; ph[2].p_memsz = 0x1000;
        body.assign(0x1923, 0);
        for (size_t i = 0x1000; i < body.size(); ++i) body[i] = (uint8_t)(i * 7 + 1);
    }
    Bytes build() {
        eh.e_phoff = phoff;
        Bytes b = body;
        std::memcpy(b.data(), &eh, sizeof(eh));
        if (phoff < b.size() && sizeof(ph) <= b.size() - phoff) std::memcpy(b.data() + phoff, ph, sizeof(ph));
        return b;
    }
};
struct Loaded { EFI_STATUS status; UINT64 base, entry, total, min; };
static Loaded load(const Bytes& image) {
    reset(Bytes());
    // The image ends at an inaccessible page and, when it fills whole pages,
    // also starts after one: a read outside it ends the test.
    const size_t span = (image.size() + 4095) / 4096 * 4096;
    uint8_t* region = (uint8_t*)VirtualAlloc(nullptr, span + 8192, 0x2000 /*MEM_RESERVE*/, 1 /*PAGE_NOACCESS*/);
    if (span) VirtualAlloc(region + 4096, span, 0x1000 /*MEM_COMMIT*/, 4 /*PAGE_READWRITE*/);
    uint8_t* exact = region + 4096 + span - image.size();
    if (!image.empty()) std::memcpy(exact, image.data(), image.size());
    Loaded l = {};
    l.status = LoadElf(&g_table, exact, image.size(), &l.base, &l.entry, &l.total, &l.min);
    VirtualFree(region, 0, 0x8000 /*MEM_RELEASE*/);
    return l;
}
static void testElf() {
    TestElf e;
    for (uint64_t off : {(uint64_t)sizeof(Elf64_Ehdr), (uint64_t)0x103}) {
        e.phoff = off;
        const Bytes image = e.build();
        const Loaded l = load(image);
        check(l.status == EFI_SUCCESS && l.min == 0x100000 && l.total == 0x3000 && l.entry == 0x10, "valid kernel");
        if (l.status != EFI_SUCCESS) continue;
        Bytes want(0x3000, 0);
        std::memcpy(want.data(), image.data() + 0x1000, 0x800);
        std::memcpy(want.data() + 0x2000, image.data() + 0x1800, 0x123);
        check(!std::memcmp((void*)(uintptr_t)l.base, want.data(), want.size()), "segments, gaps and BSS");
        check(fake.live.size() == 1 && fake.live.count(l.base) && fake.reads == 0, "only the kernel pages stay allocated; no file access");
    }
#define BADELF(what, change) { TestElf e; change; const Loaded l = load(e.build()); check(EFI_ERROR(l.status), what); check(fake.live.empty() && fake.badFrees == 0, what " frees its pages"); }
    BADELF("bad magic", e.eh.e_ident[3] = 'G')
    BADELF("ELF32", e.eh.e_ident[4] = 1)
    BADELF("other machine", e.eh.e_machine = 183)
    BADELF("no program headers", e.eh.e_phnum = 0)
    BADELF("program header size", e.eh.e_phentsize = 32)
    BADELF("program headers past the end", e.phoff = 0x1923 - 100)
    BADELF("program header offset overflow", e.phoff = ~0ull - 8; e.body.resize(0x2000))
    BADELF("program header count past the end", e.eh.e_phnum = 0xFFFF)
    BADELF("segment data one byte past the end", e.ph[2].p_filesz = 0x124)
    BADELF("segment offset past the end", e.ph[2].p_offset = 0x1924; e.ph[2].p_filesz = 0)
    BADELF("segment offset overflow", e.ph[2].p_offset = ~0ull - 0x10)
    BADELF("file size above memory size", e.ph[2].p_memsz = 0x122)
    BADELF("segment address overflow", e.ph[2].p_vaddr = ~0ull - 0xFFF)
    BADELF("unaligned base", e.ph[0].p_vaddr = 0x100001; e.eh.e_entry = 0x100001)
    BADELF("no loadable segment", e.ph[0].p_type = 0; e.ph[2].p_type = 0)
    BADELF("entry below the kernel", e.eh.e_entry = 0xFFFFF)
    BADELF("entry in a gap", e.eh.e_entry = 0x100800)
    BADELF("entry past the end", e.eh.e_entry = 0x103000)
#undef BADELF
    check(EFI_ERROR(load(Bytes()).status), "empty image");
    const Bytes whole = TestElf().build();
    check(EFI_ERROR(load(Bytes(whole.begin(), whole.begin() + 63)).status), "image shorter than an ELF header");
}

int main() {
    g_loaded.DeviceHandle = &g_device;
    g_fs.OpenVolume = fakeVolume;
    g_root.Open = fakeOpen;
    g_file.Read = fakeRead; g_file.SetPosition = fakeSeek; g_file.GetInfo = fakeInfo;
    g_bs.HandleProtocol = fakeHandle; g_bs.AllocatePages = fakeAllocate; g_bs.FreePages = fakeFree;
    g_table.BootServices = &g_bs;
    testSha();
    testRecord();
    testRead();
    testElf();
    std::printf("boot-image: checks=%d failures=%d\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
