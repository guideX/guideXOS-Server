#pragma once
#include <stdint.h>

// Little-endian wire format. The byte array has no native pointer or ABI padding.
namespace gx_pci_wire {
static const uint32_t HeaderBytes=32, RecordBytes=40, MaxRecords=64;
static const uint32_t Capacity=HeaderBytes+RecordBytes*MaxRecords;
static const uint32_t Magic=0x31525047, Version=1, Complete=1, Partial=2;
static const uint32_t FirmwarePciIo=1;
inline uint32_t u32(const uint8_t* p) {
    return uint32_t(p[0]) | uint32_t(p[1])<<8 | uint32_t(p[2])<<16 | uint32_t(p[3])<<24;
}
inline uint64_t u64(const uint8_t* p) { return u32(p) | uint64_t(u32(p+4))<<32; }
inline void put32(uint8_t* p,uint32_t v) {
    for (unsigned i=0;i<4;++i) p[i]=uint8_t(v>>(8*i));
}
inline void put64(uint8_t* p,uint64_t v) { put32(p,uint32_t(v)); put32(p+4,uint32_t(v>>32)); }
inline uint32_t checksum(const uint8_t* p,uint32_t n) {
    uint32_t sum=0;
    for (uint32_t i=0;i<n;++i) if (i<28 || i>=32) sum+=p[i];
    return sum;
}
inline void finish(uint8_t* p,uint32_t count,uint32_t flags) {
    put32(p,Magic); put32(p+4,Version); put32(p+8,HeaderBytes);
    put32(p+12,HeaderBytes+count*RecordBytes); put32(p+16,RecordBytes);
    put32(p+20,count); put32(p+24,flags);
    put32(p+28,checksum(p,HeaderBytes+count*RecordBytes));
}
inline bool valid(const uint8_t* p,uint32_t capacity) {
    if (!p || capacity<HeaderBytes || u32(p)!=Magic || u32(p+4)!=Version ||
        u32(p+8)!=HeaderBytes || u32(p+16)!=RecordBytes) return false;
    uint32_t n=u32(p+20), flags=u32(p+24);
    if (n>MaxRecords || (flags!=Complete && flags!=Partial)) return false;
    uint32_t bytes=HeaderBytes+n*RecordBytes;
    return bytes<=capacity && u32(p+12)==bytes && u32(p+28)==checksum(p,bytes);
}
// Record fields: segment [0:2], bus/device/function/index [2:6], width [6],
// type (0=memory) [7], vendor/device [8:12], class [12:15], reserved [15],
// host physical base [16:24], length [24:32], provenance [32:36], flags [36:40].
inline bool record_valid(const uint8_t* r) {
    uint64_t base=u64(r+16), len=u64(r+24);
    return r[3]<32 && r[4]<8 && r[5]<6 && (r[6]==32 || r[6]==64) && !r[7] &&
        (r[8] || r[9]) && (r[8]!=255 || r[9]!=255) && !r[15] &&
        base && len && base<=UINT64_MAX-len && !(len&(len-1)) && !(base&(len-1)) &&
        (r[6]!=32 || base+len<=0x100000000ULL) &&
        u32(r+32)==FirmwarePciIo && (u32(r+36)==1 || u32(r+36)==3);
}
// UEFI 2.11 table 14.10/14.11. Accept exactly one untranslated memory range.
// The caller must first establish that all 48 bytes lie in readable firmware memory.
inline bool parse_bar(const uint8_t* p,uint32_t bytes,uint8_t width,
                      uint64_t pciBase,uint64_t& length,bool edkAlignment=false,
                      bool* usedAlignment=nullptr) {
    length=0;
    if (usedAlignment) *usedAlignment=false;
    if (!p || bytes<48 || p[0]!=0x8a || p[1]!=0x2b || p[2]!=0 ||
        p[3]!=0 || u64(p+6)!=width || p[46]!=0x79 || u64(p+30)!=0) return false;
    uint64_t lo=u64(p+14), hi=u64(p+22), n=u64(p+38);
    if (!lo || lo!=pciBase || !n || lo>UINT64_MAX-n) return false;
    if (p[47]) {
        uint8_t sum=0; for (unsigned i=0;i<48;++i) sum=uint8_t(sum+p[i]);
        if (sum) return false;
    }
    if ((n&(n-1)) || (lo&(n-1)) || (width==32 && lo+n>0x100000000ULL)) return false;
    // EDK II PciBusDxe reports the BAR alignment mask in AddrRangeMax.
    // Accept this documented implementation shape only for EDK II firmware.
    // Length is still the explicit AddrLen, and the base must match config.
    if (hi!=lo+n-1) {
        if (!edkAlignment || hi!=n-1) return false;
        if (usedAlignment) *usedAlignment=true;
    }
    length=n; return true;
}
}
