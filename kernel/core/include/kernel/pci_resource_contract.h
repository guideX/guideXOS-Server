#pragma once
#include <stdint.h>

// Validation only. No caller-supplied record confers firmware authority.
// A future boot handoff must authenticate and copy descriptors before use.
namespace kernel { namespace pci_resource {
enum class Type : uint8_t { Invalid, Memory32, Memory64, Io };
enum class Origin : uint8_t { Unknown, FirmwareBarCopy };
struct Range { uint64_t base, size; };
struct Identity {
    uint16_t segment, requester, vendor, device;
    uint32_t generation;
};
struct Descriptor {
    uint32_t version, bytes;
    Identity device;
    uint32_t resourceGeneration;
    uint8_t index;
    Type type;
    Origin origin;
    Range assigned, aperture;
    bool copiedBeforeExit;
};
struct Bars { uint32_t value[6]; uint8_t count; };
inline bool valid_range(Range r) { return r.base && r.size && r.base <= UINT64_MAX-r.size; }
inline bool contains(Range outer, Range inner) {
    return valid_range(outer) && valid_range(inner) && inner.base >= outer.base &&
        inner.base+inner.size <= outer.base+outer.size;
}
inline bool overlaps(Range a, Range b) {
    return valid_range(a) && valid_range(b) && a.base < b.base+b.size && b.base < a.base+a.size;
}
inline bool same_device(Identity a, Identity b) {
    return a.segment==b.segment && a.requester==b.requester && a.vendor==b.vendor &&
        a.device==b.device && a.generation && a.generation==b.generation;
}
// Walk from BAR0 to distinguish the high half of a 64-bit BAR.
inline bool decode(const Bars& bars, unsigned index, Type& type, uint64_t& base) {
    type=Type::Invalid; base=0;
    if ((bars.count!=2 && bars.count!=6) || index>=bars.count) return false;
    for (unsigned i=0;i<bars.count;++i) {
        uint32_t lo=bars.value[i];
        if (lo & 1) {
            if (i==index) { type=Type::Io; base=lo & ~uint32_t(3); return base!=0; }
            continue;
        }
        unsigned encoding=(lo>>1)&3;
        if (encoding==3 || encoding==1) { if (i==index) return false; continue; }
        bool wide=encoding==2;
        if (wide && i+1>=bars.count) return false;
        uint64_t address=lo & ~uint32_t(15);
        if (wide) address |= uint64_t(bars.value[i+1])<<32;
        if (i==index) {
            type=wide ? Type::Memory64 : Type::Memory32; base=address;
            return base!=0;
        }
        if (wide) { if (i+1==index) return false; ++i; }
    }
    return false;
}
// The caller supplies a trusted, kernel-owned inventory of other allocations
// and protected regions. Missing inventory is a failure, including on empty sets.
inline bool validate(const Descriptor* d, Identity current, const Bars& bars,
                     uint32_t generation, Range aperture, const Range* conflicts,
                     unsigned count, bool inventoryComplete) {
    if (!d || d->version!=1 || d->bytes!=sizeof(Descriptor) ||
        d->origin!=Origin::FirmwareBarCopy || !d->copiedBeforeExit ||
        !same_device(d->device,current) || !generation || d->resourceGeneration!=generation ||
        !inventoryComplete || count>4096 || (count && !conflicts)) return false;
    Type type; uint64_t base;
    if (!decode(bars,d->index,type,base) || type!=d->type ||
        (type!=Type::Memory32 && type!=Type::Memory64) || base!=d->assigned.base ||
        !valid_range(d->assigned) || (d->assigned.size & (d->assigned.size-1)) ||
        (base & (d->assigned.size-1)) || d->aperture.base!=aperture.base ||
        d->aperture.size!=aperture.size || !contains(aperture,d->assigned)) return false;
    if (type==Type::Memory32 && d->assigned.base+d->assigned.size > (uint64_t(1)<<32)) return false;
    for (unsigned i=0;i<count;++i)
        if (!valid_range(conflicts[i]) || overlaps(d->assigned,conflicts[i])) return false;
    return true;
}
// Software lease state for a future mapping owner. Actual page-table mapping,
// synchronization and unmapping require a separate platform contract.
struct Lease {
    uint32_t resourceGeneration, deviceGeneration, mappingGeneration;
    uint64_t length;
    bool live;
    bool permits(uint32_t resource, uint32_t device, uint32_t mapping,
                 uint64_t offset, uint64_t bytes) const {
        return live && resource && device && mapping && resource==resourceGeneration &&
            device==deviceGeneration && mapping==mappingGeneration && bytes &&
            offset<=length && bytes<=length-offset;
    }
    bool retire() { if (!live) return false; live=false; return true; }
};
} }
