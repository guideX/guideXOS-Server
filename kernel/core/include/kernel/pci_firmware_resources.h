#pragma once
#include "pci_resource_contract.h"
#include "dma_memory.h"
#include "../../../../guideXOSBootLoader/pci_resource_wire.h"

namespace kernel { namespace pci_firmware {
enum class Admission : uint8_t { Missing, Malformed, IdentityMismatch, BarMismatch,
    ExtentUnverified, Conflict, Validated, Retired };
inline bool same_location(const uint8_t* a,const uint8_t* b) {
    return a[0]==b[0] && a[1]==b[1] && a[2]==b[2] && a[3]==b[3] && a[4]==b[4];
}
inline bool section_valid(const uint8_t* p,uint32_t size) {
    using namespace gx_pci_wire;
    if (!valid(p,size)) return false;
    uint32_t count=u32(p+20);
    for (uint32_t i=0;i<count;++i) {
        const uint8_t* a=p+HeaderBytes+i*RecordBytes;
        if (!record_valid(a)) return false;
        for (uint32_t j=0;j<i;++j) {
            const uint8_t* b=p+HeaderBytes+j*RecordBytes;
            if (same_location(a,b) && a[5]==b[5]) return false;
            pci_resource::Range x{u64(a+16),u64(a+24)}, y{u64(b+16),u64(b+24)};
            if (pci_resource::overlaps(x,y)) return false;
        }
    }
    return true;
}
// Reject any overlap with RAM or other firmware-owned memory. An unlisted
// PCI aperture is permitted only with a complete, nonconflicting BAR inventory.
inline bool device_memory(const dma_memory::MemoryMapView& map,uint64_t base,uint64_t bytes) {
    if (!dma_memory::valid_view(map) || !bytes || base>UINT64_MAX-bytes) return false;
    for (uint64_t i=0;i<map.entryCount;++i) {
        uint32_t type; uint64_t lo,hi;
        if (!dma_memory::descriptor_range(dma_memory::descriptor(map,i),&type,&lo,&hi)) return false;
        if (lo<base+bytes && base<hi && type!=0 && type!=11) return false;
    }
    return true;
}
inline Admission match(const uint8_t* r,uint16_t segment,uint16_t rid,uint16_t vendor,
                       uint16_t device,uint32_t pciClass,const pci_resource::Bars& bars) {
    using namespace gx_pci_wire;
    if (!r || !record_valid(r)) return Admission::ExtentUnverified;
    if ((r[0]|r[1]<<8)!=segment || (unsigned(r[2])<<8 | unsigned(r[3])<<3 | r[4])!=rid ||
        (r[8]|r[9]<<8)!=vendor || (r[10]|r[11]<<8)!=device ||
        (uint32_t(r[12]) | uint32_t(r[13])<<8 | uint32_t(r[14])<<16)!=pciClass)
        return Admission::IdentityMismatch;
    pci_resource::Type type; uint64_t base;
    if (!pci_resource::decode(bars,r[5],type,base) ||
        type!=(r[6]==32?pci_resource::Type::Memory32:pci_resource::Type::Memory64) ||
        base!=u64(r+16)) return Admission::BarMismatch;
    return Admission::Validated;
}
} }
