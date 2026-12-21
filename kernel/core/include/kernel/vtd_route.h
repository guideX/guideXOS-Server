#pragma once
#include "kernel/intel_dmar.h"

namespace kernel { namespace vtd {
// PCI reads must be supplied by the kernel PCI owner under its configuration
// lock. The path is rechecked against bridge bus registers before routing.
using PciRead = bool (*)(void*,uint8_t,uint8_t,uint8_t,uint8_t,uint32_t&);
struct RouteEvidence {
    intel_dmar::Route route;
    uint64_t enumeration;
    uint32_t pciId;
    uint32_t classCode;
};
inline bool resolve(const intel_dmar::Table& table,const intel_dmar::PciPath& path,
                    uint64_t generation,PciRead read,void* context,RouteEvidence& out) {
    out={};
    if (!generation || !read || path.segment || !intel_dmar::path_valid(path) ||
        path.entries[0].bus!=0 || table.status!=intel_dmar::ParseStatus::Valid)
        return false;
    uint8_t seen[256]{};
    for (unsigned i=0;i<path.count;++i) {
        const auto& e=path.entries[i];
        if (seen[e.bus]++) return false;
        uint32_t id=0, cls=0, header=0;
        if (!read(context,e.bus,e.device,e.function,0,id) ||
            !read(context,e.bus,e.device,e.function,8,cls) ||
            !read(context,e.bus,e.device,e.function,12,header) ||
            !(id&0xffff) || (id&0xffff)==0xffff) return false;
        if (i+1<path.count) {
            uint32_t buses=0;
            if ((cls>>16)!=0x0604 || ((header>>16)&0x7f)!=1 ||
                !read(context,e.bus,e.device,e.function,0x18,buses)) return false;
            uint8_t primary=uint8_t(buses), secondary=uint8_t(buses>>8),
                    subordinate=uint8_t(buses>>16);
            if (primary!=e.bus || !secondary || secondary!=path.entries[i+1].bus ||
                secondary>subordinate || path.entries[path.count-1].bus>subordinate)
                return false;
        } else {
            if ((cls>>8)!=0x0c0330 || ((header>>16)&0x7f)!=0) return false;
            out.pciId=id; out.classCode=cls>>8;
        }
    }
    out.route=intel_dmar::route_device(table,path);
    if (out.route.status!=intel_dmar::RouteStatus::Resolved || out.route.rmrrRequired)
        return false;
    out.enumeration=generation; return true;
}
// Reject all overlaps, including reservations for other requesters.
inline bool excludes_reserved(const intel_dmar::Table& table,uint64_t base,uint64_t bytes) {
    if (table.status!=intel_dmar::ParseStatus::Valid || !bytes ||
        base>UINT64_MAX-bytes || table.rmrrCount>intel_dmar::MAX_RMRR_REGIONS) return false;
    for (unsigned i=0;i<table.rmrrCount;++i) {
        const auto& r=table.rmrr[i];
        if (!r.length || r.base>UINT64_MAX-r.length ||
            (base<r.base+r.length && r.base<base+bytes)) return false;
    }
    return true;
}
} }
