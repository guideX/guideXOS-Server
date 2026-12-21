#pragma once
// Firmware-only bounded ACPI discovery. The caller supplies a current UEFI
// memory map. Only ACPI reclaim/NVS ranges are read.
namespace guideXOS { namespace acpi_handoff {
inline uint32_t u32(const uint8_t* p) {
    return uint32_t(p[0]) | uint32_t(p[1])<<8 | uint32_t(p[2])<<16 | uint32_t(p[3])<<24;
}
inline uint64_t u64(const uint8_t* p) { return u32(p) | (uint64_t(u32(p+4))<<32); }
inline bool sum_ok(const uint8_t* p,uint32_t n) {
    uint8_t s=0; for(uint32_t i=0;i<n;++i) s=uint8_t(s+p[i]); return !s;
}
inline bool covered(const void* map,UINTN count,UINTN stride,uint64_t base,uint64_t size) {
    if (!map || !count || count>4096 || stride<sizeof(EFI_MEMORY_DESCRIPTOR) ||
        !base || !size || base>UINT64_MAX-size) return false;
    unsigned matches=0;
    for(UINTN i=0;i<count;++i) {
        auto* d=reinterpret_cast<const EFI_MEMORY_DESCRIPTOR*>(
            static_cast<const uint8_t*>(map)+i*stride);
        if (!d->NumberOfPages || d->NumberOfPages>UINT64_MAX/4096) continue;
        uint64_t n=d->NumberOfPages*4096, b=d->PhysicalStart;
        if (b>UINT64_MAX-n || base>=b+n || b>=base+size) continue;
        if ((d->Type!=EfiACPIReclaimMemory && d->Type!=EfiACPIMemoryNVS) ||
            base<b || size>b+n-base) return false;
        ++matches;
    }
    return matches==1;
}
inline const uint8_t* find_dmar(const void* map,UINTN count,UINTN stride,
                                 uint64_t rsdp,uint32_t& length) {
    length=0;
    if (!covered(map,count,stride,rsdp,20)) return nullptr;
    auto* r=reinterpret_cast<const uint8_t*>(UINTN(rsdp));
    if (u32(r)!=0x20445352 || u32(r+4)!=0x20525450 || !sum_ok(r,20)) return nullptr;
    uint64_t root=u32(r+16); unsigned width=4;
    if(r[15]>=2) {
        if(!covered(map,count,stride,rsdp,36)) return nullptr;
        uint32_t n=u32(r+20);
        if(n<36 || n>4096 || !covered(map,count,stride,rsdp,n) || !sum_ok(r,n)) return nullptr;
        root=u64(r+24); width=8;
    }
    if(!covered(map,count,stride,root,36)) return nullptr;
    auto* t=reinterpret_cast<const uint8_t*>(UINTN(root));
    uint32_t n=u32(t+4);
    if(u32(t)!=(width==8 ? 0x54445358u : 0x54445352u) || n<36 || n>65536 ||
        (n-36)%width || !covered(map,count,stride,root,n) || !sum_ok(t,n)) return nullptr;
    const uint8_t* found=nullptr;
    for(uint32_t o=36;o<n;o+=width) {
        uint64_t addr=width==8 ? u64(t+o) : u32(t+o);
        if(!covered(map,count,stride,addr,36)) return nullptr;
        auto* h=reinterpret_cast<const uint8_t*>(UINTN(addr));
        if(u32(h)!=0x52414d44u) continue;
        uint32_t len=u32(h+4);
        if(found || len<48 || len>4096 || !covered(map,count,stride,addr,len) ||
            !sum_ok(h,len)) return nullptr;
        found=h; length=len;
    }
    return found;
}
} }
