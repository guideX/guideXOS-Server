#pragma once
#include "kernel/vtd_route.h"

namespace kernel { namespace vtd {
// Segment-zero configuration mechanism 1 census. The caller must serialize
// configuration access and device lifecycle changes throughout capture/use.
// Capacity, topology, or read failures invalidate the entire snapshot.
class Membership {
public:
    static constexpr unsigned Capacity=512;
    struct Function {
        uint8_t bus,device,function,header;
        uint32_t id,classCode,buses;
        uint16_t command;
        int16_t unit;
    };
private:
    Function functions_[Capacity]{};
    int16_t parent_[256]{};
    unsigned count_=0;
    uint64_t generation_=0;
    bool valid_=false;

    bool path(unsigned index,int& depth,int* chain) const {
        depth=0;
        while (true) {
            if (index>=count_ || depth==int(intel_dmar::MAX_SCOPE_PATH)) return false;
            chain[depth++]=int(index);
            const auto& f=functions_[index];
            if (!f.bus) return true;
            if (parent_[f.bus]<0) return false;
            index=unsigned(parent_[f.bus]);
        }
    }
public:
    bool capture(const intel_dmar::Table& table,PciRead read,void* context,uint64_t generation) {
        valid_=false; count_=0; generation_=0;
        if (!read || !generation || table.status!=intel_dmar::ParseStatus::Valid ||
            table.drhdCount>intel_dmar::MAX_DRHD_UNITS) return false;
        // Configuration mechanism 1 cannot inventory other segments. Reject
        // overlapping register windows even if firmware assigns different segments.
        for (unsigned i=0;i<table.drhdCount;++i) {
            const auto& a=table.drhd[i];
            if (a.segment || !a.registerBase || !a.registerBytes ||
                a.registerBase>UINT64_MAX-a.registerBytes) return false;
            for (unsigned j=0;j<i;++j) {
                const auto& b=table.drhd[j];
                if (a.registerBase<b.registerBase+b.registerBytes &&
                    b.registerBase<a.registerBase+a.registerBytes) return false;
            }
        }
        for (auto& p:parent_) p=-1;
        for (unsigned b=0;b<256;++b) for (unsigned d=0;d<32;++d) {
            unsigned limit=1;
            for (unsigned f=0;f<limit;++f) {
                uint32_t id=0,h=0,c=0,cmd=0,buses=0;
                if (!read(context,b,d,f,0,id)) return false;
                if (!(id&0xffff) || (id&0xffff)==0xffff) continue;
                if (!read(context,b,d,f,12,h) || !read(context,b,d,f,8,c) ||
                    !read(context,b,d,f,4,cmd) || count_==Capacity) return false;
                uint8_t header=uint8_t(h>>16);
                if (!f && (header&0x80)) limit=8;
                if ((header&0x7f)>1) return false;
                unsigned index=count_++;
                if ((header&0x7f)==1) {
                    if ((c>>16)!=0x0604 || !read(context,b,d,f,0x18,buses)) return false;
                    unsigned primary=buses&255, secondary=(buses>>8)&255, sub=(buses>>16)&255;
                    // An unconfigured bridge has no downstream bus.
                    if (secondary || sub) {
                        if (primary!=b || !secondary || secondary<=b || secondary>sub ||
                            parent_[secondary]!=-1) return false;
                        parent_[secondary]=int16_t(index);
                    }
                    buses &= 0x00ffffffu;
                }
                functions_[index]={uint8_t(b),uint8_t(d),uint8_t(f),header,id,c>>8,
                                   buses,uint16_t(cmd),-1};
            }
        }
        for (unsigned i=0;i<count_;++i) {
            int chain[intel_dmar::MAX_SCOPE_PATH],depth=0;
            if (!path(i,depth,chain)) return false;
            intel_dmar::PciPath p{}; p.valid=true; p.count=uint8_t(depth);
            for (int j=0;j<depth;++j) {
                const auto& f=functions_[chain[depth-1-j]];
                p.entries[j]={f.bus,f.device,f.function};
                if (j && p.entries[j].bus>uint8_t(functions_[chain[depth-j]].buses>>16))
                    return false;
            }
            auto route=intel_dmar::route_device(table,p);
            // Uncovered functions can exist, but cannot be assigned to any
            // unit. Ambiguous or unsupported coverage invalidates the census.
            if (route.status!=intel_dmar::RouteStatus::Resolved &&
                route.status!=intel_dmar::RouteStatus::NotCovered) return false;
            functions_[i].unit=int16_t(route.unitIndex);
        }
        // A declared PCI scope must resolve to an observed function of the
        // expected kind. Missing bridges or endpoints leave coverage unknown.
        for (unsigned u=0;u<table.drhdCount;++u) {
            const auto& unit=table.drhd[u];
            if (unit.scopeCount>intel_dmar::MAX_SCOPES_PER_STRUCTURE) return false;
            for (unsigned s=0;s<unit.scopeCount;++s) {
                auto scope=unit.scopes[s];
                if (scope.type!=intel_dmar::SCOPE_ENDPOINT &&
                    scope.type!=intel_dmar::SCOPE_PCI_BRIDGE) continue;
                bool bridge=scope.type==intel_dmar::SCOPE_PCI_BRIDGE;
                scope.type=intel_dmar::SCOPE_ENDPOINT;
                unsigned matches=0;
                for (unsigned i=0;i<count_;++i) {
                    int chain[intel_dmar::MAX_SCOPE_PATH],depth=0;
                    if (!path(i,depth,chain)) return false;
                    intel_dmar::PciPath p{}; p.valid=true; p.segment=unit.segment;
                    p.count=uint8_t(depth);
                    for (int j=0;j<depth;++j) {
                        const auto& f=functions_[chain[depth-1-j]];
                        p.entries[j]={f.bus,f.device,f.function};
                    }
                    if (intel_dmar::scope_matches_path(scope,p)) {
                        if (((functions_[i].header&0x7f)==1)!=bridge) return false;
                        ++matches;
                    }
                }
                if (unit.segment!=0 || matches!=1) return false;
            }
        }
        generation_=generation; valid_=true; return true;
    }
    bool valid() const { return valid_; }
    uint64_t generation() const { return generation_; }
    unsigned count() const { return valid_ ? count_ : 0; }
    const Function* at(unsigned i) const { return valid_ && i<count_ ? &functions_[i] : nullptr; }
    // A fresh capture must match identity, topology, routing and command state.
    // A single explicitly owned function may change BME during its lifecycle.
    bool matches(const Membership& other,uint8_t bus,uint8_t dev,uint8_t fn) const {
        if (!valid_ || !other.valid_ || generation_!=other.generation_ || count_!=other.count_)
            return false;
        for (unsigned i=0;i<count_;++i) {
            const auto& a=functions_[i]; const auto& b=other.functions_[i];
            uint16_t mask=(a.bus==bus && a.device==dev && a.function==fn) ? uint16_t(~4u) : 0xffff;
            if (a.bus!=b.bus || a.device!=b.device || a.function!=b.function ||
                a.header!=b.header || a.id!=b.id || a.classCode!=b.classCode ||
                a.buses!=b.buses || a.unit!=b.unit || (a.command&mask)!=(b.command&mask)) return false;
        }
        return true;
    }
    // The current image owns one xHCI domain. Other active requesters on the
    // unit cannot be included in a global operation. Inactive functions still
    // require the platform's independent fabric fence before takeover.
    bool permits_exclusive(const intel_dmar::Table& table,uint16_t segment,
                           uint8_t bus,uint8_t dev,uint8_t fn,uint32_t id,
                           uint64_t registerBase) const {
        if (!valid_ || segment || table.drhdCount>intel_dmar::MAX_DRHD_UNITS) return false;
        bool found=false;
        for (unsigned i=0;i<count_;++i) {
            const auto& f=functions_[i];
            bool target=f.bus==bus && f.device==dev && f.function==fn;
            if (target) {
                if (f.id!=id || f.classCode!=0x0c0330 || f.unit<0 ||
                    unsigned(f.unit)>=table.drhdCount ||
                    table.drhd[f.unit].registerBase!=registerBase) return false;
                found=true;
            }
        }
        if (!found) return false;
        int unit=-1;
        for (unsigned i=0;i<table.drhdCount;++i)
            if (table.drhd[i].segment==segment && table.drhd[i].registerBase==registerBase) {
                if (unit!=-1) return false;
                unit=int(i);
            }
        if (unit<0) return false;
        for (unsigned i=0;i<count_;++i) {
            const auto& f=functions_[i];
            if (f.unit==unit && (f.command&4) &&
                !(f.bus==bus && f.device==dev && f.function==fn)) return false;
        }
        return true;
    }
};
} }
