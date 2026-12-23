#pragma once
#include <stdint.h>
#include <stddef.h>

namespace kernel { namespace protected_elf {
static const uint64_t kCode = 0x00007f8000000000ull;
static const uint64_t kData = kCode + 0x1000;
static const uint64_t kGuard = kCode + 0x2000;
static const uint64_t kStack = kCode + 0x3000;
static const uint64_t kPage = 4096;
static const size_t kMaxFile = 16384;
static const char kPath[] = "/Diagnostics/APP.ELF";
#if defined(GXOS_S22R51_NOTEPAD)
static const size_t kFileBytes = 8789;
#elif defined(GXOS_S22R49_PAINT)
static const size_t kFileBytes = 8248;
#elif defined(GXOS_S22R47_CALCULATOR)
static const size_t kFileBytes = 8208;
#elif defined(GXOS_S22R40_MANIFEST_VIEWER) && defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
static const size_t kFileBytes = 8212;
#else
static const size_t kFileBytes = 8196;
#endif
#if defined(GXOS_S22R51_NOTEPAD)
static const uint8_t kDigest[32] = {0xa4,0x9a,0x32,0x8b,0x40,0x68,0x12,0xe5,0xe2,0xfb,0x7f,0x75,0xbb,0x66,0xea,0xca,0x6b,0xd6,0xcb,0x5e,0x0a,0xac,0x23,0x1e,0x76,0x9c,0x52,0x06,0x9e,0xdc,0x6a,0xfd};
#elif defined(GXOS_S22R49_PAINT)
static const uint8_t kDigest[32] = {0x1a,0xe4,0xc6,0x07,0xf5,0x17,0x6e,0xd8,0x3c,0x63,0x1c,0x9b,0xed,0xd6,0x13,0x1e,0x29,0xca,0xb9,0x49,0x02,0x1f,0xa4,0x7c,0x67,0x15,0x14,0x5d,0x65,0x8d,0x1b,0xb1};
#elif defined(GXOS_S22R47_CALCULATOR)
static const uint8_t kDigest[32] = {0x4d,0xda,0xc0,0x4a,0xc4,0xd0,0x02,0xc3,0x40,0x6a,0x89,0x18,0xaf,0x78,0x25,0xd6,0x4a,0x06,0x51,0x59,0xb5,0x2d,0x92,0xb3,0xc9,0xa0,0xc1,0xa7,0x06,0x0b,0x8a,0x5d};
#elif defined(GXOS_ENABLE_S22R43R2_SECURITY_DIAGNOSTIC)
static const uint8_t kDigest[32] = {0x01,0x4a,0x29,0x94,0xd2,0x27,0xc8,0x37,0x92,0xa4,0x2e,0xdf,0xa9,0xa3,0xc8,0x59,0xcb,0xf0,0x8a,0x1d,0x2f,0x7c,0x0f,0x6c,0x0b,0xde,0x25,0x09,0x31,0xd6,0x97,0x92};
#elif defined(GXOS_ENABLE_S22R43_TALLY_COUNTER)
static const uint8_t kDigest[32] = {0x64,0xbf,0xd6,0x8f,0xc3,0x7c,0x5d,0xb1,0x9b,0x13,0xbe,0x68,0xad,0xc0,0x5a,0x5b,0xc7,0xb1,0xbe,0xec,0x0d,0x6b,0xf3,0x50,0x4d,0x1d,0x47,0x76,0x54,0xf4,0x74,0x84};
#elif defined(GXOS_ENABLE_S22R42_PROTECTED_WINDOWS)
static const uint8_t kDigest[32] = {0x55,0x23,0xc8,0xdf,0xed,0x4d,0x31,0xb4,0x39,0xfb,0x2f,0x8a,0xa5,0x75,0xfe,0xbc,0xa1,0x3d,0x3a,0x1a,0xd3,0xa8,0x14,0x2e,0x2e,0xe9,0xef,0x04,0x21,0x72,0xe5,0xa6};
#elif defined(GXOS_S22R40_MANIFEST_VIEWER) && defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
static const uint8_t kDigest[32] = {0x54,0x2f,0xf9,0x53,0x3a,0x79,0x66,0x9c,0xbf,0xa8,0xe4,0x03,0x8b,0x69,0xfd,0x39,0x2f,0x40,0xa0,0xa6,0xdf,0x14,0xd6,0x8f,0xc2,0xed,0x5d,0xa6,0x3e,0xf0,0xaf,0xda};
#elif defined(GXOS_S22R39_SERVICE_FIXTURE) && defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
static const uint8_t kDigest[32] = {0xb7,0x6d,0xbe,0x0b,0x0c,0xc7,0x03,0x3f,0x29,0x88,0x05,0x36,0x19,0xc3,0xfb,0x4c,0xb4,0x9d,0x2f,0x9a,0xc1,0x32,0xd1,0x50,0xe1,0x1b,0xc3,0xfc,0xa1,0xe9,0xd9,0x77};
#else
static const uint8_t kDigest[32] = {0xce,0x06,0x33,0x54,0xdc,0xd4,0xf8,0x9f,0xc2,0x85,0xdd,0x95,0x6f,0x2d,0xfa,0xbd,0xf4,0x9c,0x03,0xb9,0x68,0x5a,0xf7,0x89,0x92,0x0b,0xc0,0xff,0x87,0x88,0xe8,0x40};
#endif
struct Segment { uint64_t offset, address, fileBytes, memoryBytes; };
struct LoadPlan { uint64_t entry; Segment code, data; };
enum class Error { Ok, Header, Unsupported, Bounds, Segment, Entry, Identity };

inline uint64_t little(const uint8_t* p, unsigned n) {
    uint64_t v = 0;
    for (unsigned i = 0; i < n; ++i) v |= uint64_t(p[i]) << (8*i);
    return v;
}
inline bool extent(uint64_t off, uint64_t len, uint64_t limit) {
    return off <= limit && len <= limit - off;
}
inline bool identity_matches(size_t bytes, const uint8_t* digest) {
    if (bytes != kFileBytes || !digest) return false;
    uint8_t diff = 0;
    for (unsigned i = 0; i < 32; ++i) diff |= digest[i] ^ kDigest[i];
    return diff == 0;
}
// Accept only the two fixed load pages emitted by the diagnostic linker.
// Section tables are absent in this format. No interpreter, dynamic, TLS,
// stack, relocation or other program headers are accepted.
inline Error plan(const uint8_t* p, size_t size, LoadPlan* out) {
    if (!out) return Error::Header;
    *out = LoadPlan{};
    if (!p || size < 64 || size > kMaxFile || p[0]!=0x7f || p[1]!='E' ||
        p[2]!='L' || p[3]!='F' || p[4]!=2 || p[5]!=1 || p[6]!=1 ||
        p[7]!=0 || p[8]!=0 || little(p+16,2)!=2 || little(p+18,2)!=62 ||
        little(p+20,4)!=1 || little(p+52,2)!=64)
        return Error::Header;
    if (little(p+40,8)!=0 || little(p+48,4)!=0 ||
        little(p+58,2)!=0 || little(p+60,2)!=0 || little(p+62,2)!=0 ||
        little(p+54,2)!=56 || little(p+56,2)!=2) return Error::Unsupported;
    uint64_t phoff = little(p+32,8);
    if (phoff < 64 || !extent(phoff,112,size)) return Error::Bounds;
    LoadPlan result{};
    bool haveCode = false, haveData = false;
    uint64_t fileStart[2]{}, fileEnd[2]{};
    for (unsigned i=0; i<2; ++i) {
        const uint8_t* h = p + phoff + i*56;
        if (little(h,4)!=1) return Error::Unsupported;
        uint64_t flags=little(h+4,4), off=little(h+8,8), va=little(h+16,8);
        uint64_t fs=little(h+32,8), ms=little(h+40,8), align=little(h+48,8);
        if (!extent(off,fs,size) || off < phoff+112) return Error::Bounds;
        if (!fs || fs > ms || ms > kPage || align != kPage ||
            (off & (kPage-1)) != (va & (kPage-1)) ||
            (va & (kPage-1)) != 0) return Error::Segment;
        Segment seg{off,va,fs,ms};
        if (flags==5 && va==kCode && !haveCode) {
            result.code=seg; haveCode=true;
        } else if (flags==6 && va==kData && !haveData) {
            result.data=seg; haveData=true;
        } else return Error::Segment;
        fileStart[i]=off; fileEnd[i]=off+fs;
    }
    if (!haveCode || !haveData ||
        (fileStart[0]<fileEnd[1] && fileStart[1]<fileEnd[0])) return Error::Segment;
    result.entry=little(p+24,8);
    if (result.entry < kCode || result.entry-kCode >= result.code.fileBytes)
        return Error::Entry;
    *out=result;
    return Error::Ok;
}
} }
