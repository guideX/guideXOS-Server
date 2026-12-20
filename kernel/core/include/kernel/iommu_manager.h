#pragma once

#include <stdint.h>
#include "kernel/dma_policy.h"
#include "kernel/vtd_image.h"

// Software-only foundation. External serialization is mandatory for every
// access, including reads. No IRQ, concurrent, reentrant or hardware use.
// A record is an observation, never authority to program hardware or start DMA.
namespace kernel { namespace iommu_manager {
static const unsigned MaxUnits = 16, MaxRequesters = 256, MaxDomains = 64;
static const unsigned MaxMappings = 256, MaxEvidence = 512;
enum class Provider : uint8_t { IntelVtd = 1, AmdIommu = 2 };
enum class UnitState : uint8_t { Discovered, RoutingValidated, FirmwareExamined,
    HandoffPending, OwnershipVerified, ReadyForSetup };
enum class DeviceState : uint8_t { Discovered, RouteRecorded, OwnerIdentified,
    HandoffPending, HandoffVerified, DomainRegistered, MappingsVerified, Authorized };
enum class DomainState : uint8_t { Reserved, Associated, MappingsPrepared, Revoked };
enum class EvidenceKind : uint8_t { FirmwareServicesEnded, DeviceHandoff, DriverInitialized,
    DmaDrained, EngineStopped, Quiescence, FirmwareReleased, KernelAcquired };
enum class Source : uint8_t { Loader, Kernel, Pci, DeviceRegisters, Driver, Guest, Fixture };
enum class Result : uint8_t { Ok, Invalid, Duplicate, Conflict, Full, Stale, Busy, Denied };
struct Handle { uint32_t slot, generation; };
inline bool same(Handle a, Handle b) { return a.slot == b.slot && a.generation == b.generation; }
struct UnitIdentity {
    Provider provider; uint16_t segment; uint64_t mmio; uint64_t table;
    uint32_t tableOffset; uint8_t translationMode;
};
struct Unit {
    UnitIdentity identity; UnitState state; bool programmingAllowed;
};
struct RequesterIdentity {
    uint16_t segment; uint8_t bus, device, function;
    uint16_t vendor, deviceId; uint32_t pciClass;
};
struct Requester {
    RequesterIdentity identity; Handle unit; uint32_t generation, driver;
    DeviceState state; bool present; Result lastFailure;
};
struct Evidence {
    Handle requester; EvidenceKind kind; Source source; uint64_t sequence;
    uint32_t epoch; bool observed, valid;
};
struct Domain {
    Handle requester; uint32_t generation; DomainState state; bool present;
};
struct Mapping {
    Handle domain; uint64_t physical, iova, bytes; vtd_image::Access access; bool present;
};
using Owns = vtd_image::Owns;

class Manager {
    Unit units_[MaxUnits]{}; Requester requesters_[MaxRequesters]{};
    Domain domains_[MaxDomains]{}; Mapping mappings_[MaxMappings]{};
    Evidence evidence_[MaxEvidence]{}; uint32_t epochs_[MaxRequesters]{};
    unsigned unitCount_ = 0, requesterCount_ = 0, domainCount_ = 0;
    unsigned mappingCount_ = 0, evidenceCount_ = 0;
    uint64_t sequence_ = 0;
    bool valid_unit(Handle h) const { return h.generation == 1 && h.slot < unitCount_; }
    bool valid_requester(Handle h) const {
        return h.slot < requesterCount_ && requesters_[h.slot].present &&
               requesters_[h.slot].generation == h.generation;
    }
    bool valid_domain(Handle h) const {
        return h.slot < domainCount_ && domains_[h.slot].present &&
               domains_[h.slot].generation == h.generation;
    }
    static bool overlap(uint64_t a, uint64_t b, uint64_t n, uint64_t m) {
        return a < b + m && b < a + n;
    }
public:
    Manager() = default;
    Manager(const Manager&) = delete;
    Manager& operator=(const Manager&) = delete;
    unsigned unit_count() const { return unitCount_; }
    unsigned requester_count() const { return requesterCount_; }
    unsigned domain_count() const { return domainCount_; }
    unsigned evidence_count() const { return evidenceCount_; }
    unsigned active_requesters() const {
        unsigned n=0; for (unsigned i=0;i<requesterCount_;++i) if (requesters_[i].present) ++n;
        return n;
    }
    unsigned active_domains() const {
        unsigned n=0; for (unsigned i=0;i<domainCount_;++i) if (domains_[i].present) ++n;
        return n;
    }
    unsigned active_mappings() const {
        unsigned n=0; for (unsigned i=0;i<mappingCount_;++i) if (mappings_[i].present) ++n;
        return n;
    }
    const Unit* unit(Handle h) const { return valid_unit(h) ? &units_[h.slot] : nullptr; }
    const Requester* requester(Handle h) const { return valid_requester(h) ? &requesters_[h.slot] : nullptr; }
    const Domain* domain(Handle h) const { return valid_domain(h) ? &domains_[h.slot] : nullptr; }
    const Evidence* evidence(unsigned i) const { return i < evidenceCount_ ? &evidence_[i] : nullptr; }

    Result register_unit(const UnitIdentity& id, Handle& out) {
        if ((id.provider != Provider::IntelVtd && id.provider != Provider::AmdIommu) ||
            !id.mmio || (id.mmio & 4095) || !id.table || (id.table & 3)) return Result::Invalid;
        for (unsigned i=0; i<unitCount_; ++i) {
            const UnitIdentity& x=units_[i].identity;
            if (x.mmio == id.mmio) {
                if (x.provider == id.provider && x.segment == id.segment && x.table == id.table &&
                    x.tableOffset == id.tableOffset && x.translationMode == id.translationMode) {
                    out={i,1}; return Result::Duplicate;
                }
                return Result::Conflict;
            }
            if (x.table == id.table && x.tableOffset == id.tableOffset) return Result::Conflict;
        }
        if (unitCount_ == MaxUnits) return Result::Full;
        units_[unitCount_]={id,UnitState::Discovered,false}; out={unitCount_++,1}; return Result::Ok;
    }
    // routeVerified is a fixture observation, not a trusted route verifier.
    Result register_requester(const RequesterIdentity& id, Handle unitHandle,
                              bool routeVerified, Handle& out) {
        if (!valid_unit(unitHandle) || !routeVerified || id.segment != units_[unitHandle.slot].identity.segment ||
            id.device > 31 || id.function > 7 || id.vendor == 0xffff) return Result::Invalid;
        for (unsigned i=0;i<requesterCount_;++i) {
            const Requester& x=requesters_[i];
            if (x.present && x.identity.segment==id.segment && x.identity.bus==id.bus &&
                x.identity.device==id.device && x.identity.function==id.function) {
                if (same(x.unit,unitHandle) && x.identity.vendor==id.vendor &&
                    x.identity.deviceId==id.deviceId && x.identity.pciClass==id.pciClass) {
                    out={i,x.generation}; return Result::Duplicate;
                }
                return Result::Conflict;
            }
        }
        if (requesterCount_==MaxRequesters) return Result::Full;
        unsigned i=requesterCount_++; requesters_[i]={id,unitHandle,1,0,DeviceState::RouteRecorded,true,Result::Ok};
        epochs_[i]=1; out={i,1}; return Result::Ok;
    }
    Result register_driver(Handle h, uint32_t driver) {
        if (!valid_requester(h)) return Result::Stale;
        Requester& r=requesters_[h.slot];
        if (!driver) return r.lastFailure=Result::Invalid;
        if (r.driver) return r.lastFailure=(r.driver==driver ? Result::Duplicate : Result::Conflict);
        r.driver=driver; return r.lastFailure=Result::Ok;
    }
    Result record_evidence(Handle h, EvidenceKind kind, Source source, bool observed) {
        if (!valid_requester(h)) return Result::Stale;
        if (unsigned(kind)>unsigned(EvidenceKind::KernelAcquired) || unsigned(source)>unsigned(Source::Fixture)) return Result::Invalid;
        if (evidenceCount_==MaxEvidence || sequence_==UINT64_MAX) return Result::Full;
        evidence_[evidenceCount_++]={h,kind,source,++sequence_,epochs_[h.slot],observed,true};
        return Result::Ok;
    }
    // Reset, changed hardware, ownership changes or failed drain invalidate all
    // prior observations. This never releases pinned buffers or domains.
    Result invalidate(Handle h) {
        if (!valid_requester(h)) return Result::Stale;
        const bool exhausted = epochs_[h.slot]==UINT32_MAX;
        if (!exhausted) ++epochs_[h.slot];
        for (unsigned i=0;i<evidenceCount_;++i)
            if (same(evidence_[i].requester,h)) evidence_[i].valid=false;
        return exhausted ? Result::Full : Result::Ok;
    }
    Result reserve_domain(Handle h, Handle& out) {
        if (!valid_requester(h)) return Result::Stale;
        if (!requesters_[h.slot].driver) return Result::Denied;
        Result result = reserve_prepared_domain(h, out);
        if (result == Result::Ok) domains_[out.slot].state = DomainState::Associated;
        return result;
    }
    // Reservation alone establishes no driver ownership or hardware mapping.
    Result reserve_prepared_domain(Handle h, Handle& out) {
        if (!valid_requester(h)) return Result::Stale;
        for (unsigned i=0;i<domainCount_;++i)
            if (domains_[i].present && same(domains_[i].requester,h)) return Result::Conflict;
        if (domainCount_==MaxDomains) return Result::Full;
        unsigned i=domainCount_++; domains_[i]={h,1,DomainState::Reserved,true}; out={i,1}; return Result::Ok;
    }
    Result map(Handle h, uint64_t physical, uint64_t iova, uint64_t bytes,
               vtd_image::Access access, uint8_t hostBits, Owns owns, void* context) {
        if (!valid_domain(h) || !valid_requester(domains_[h.slot].requester)) return Result::Stale;
        unsigned flags=unsigned(access);
        if (!bytes || (bytes & 4095) || !vtd_image::physical_span(physical,bytes,hostBits) ||
            (iova & 4095) || iova > UINT64_MAX-bytes || flags<1 || flags>3 ||
            !owns || !owns(context,physical,bytes)) return Result::Invalid;
        for (unsigned i=0;i<mappingCount_;++i) {
            const Mapping& m=mappings_[i];
            if (m.present && (overlap(physical,m.physical,bytes,m.bytes) ||
                (same(h,m.domain) && overlap(iova,m.iova,bytes,m.bytes)))) return Result::Conflict;
        }
        if (mappingCount_==MaxMappings) return Result::Full;
        mappings_[mappingCount_++]={h,physical,iova,bytes,access,true};
        domains_[h.slot].state=DomainState::MappingsPrepared; return Result::Ok;
    }
    // Only removes a software preparation. A retired requester remains quarantined.
    Result unmap_prepared(Handle h, uint64_t physical, uint64_t iova) {
        if (!valid_domain(h) || !valid_requester(domains_[h.slot].requester)) return Result::Stale;
        for (unsigned i=0;i<mappingCount_;++i) {
            Mapping& m=mappings_[i];
            if (m.present && same(m.domain,h) && m.physical==physical && m.iova==iova) {
                m.present=false;
                bool any=false;
                for (unsigned j=0;j<mappingCount_;++j)
                    if (mappings_[j].present && same(mappings_[j].domain,h)) any=true;
                if (!any) domains_[h.slot].state=DomainState::Reserved;
                return Result::Ok;
            }
        }
        return Result::Stale;
    }
    // Only software records exist; no invalidation or hardware teardown occurs.
    Result release_domain(Handle h) {
        if (!valid_domain(h)) return Result::Stale;
        Result r=invalidate(domains_[h.slot].requester); if (r!=Result::Ok) return r;
        for (unsigned i=0;i<mappingCount_;++i) if (mappings_[i].present && same(mappings_[i].domain,h)) mappings_[i].present=false;
        domains_[h.slot].state=DomainState::Revoked; domains_[h.slot].present=false; return Result::Ok;
    }
    Result release_requester(Handle h) {
        if (!valid_requester(h)) return Result::Stale;
        for (unsigned i=0;i<domainCount_;++i) if (domains_[i].present && same(domains_[i].requester,h)) return Result::Busy;
        Result r=invalidate(h); if (r!=Result::Ok) return r;
        requesters_[h.slot].present=false; return Result::Ok;
    }
    // A changed or removed device retires its handle permanently. Associated
    // domains remain quarantined until a qualified cleanup procedure exists.
    Result retire_requester(Handle h) {
        if (!valid_requester(h)) return Result::Stale;
        invalidate(h); // Exhaustion still retires the handle permanently.
        for (unsigned i=0;i<domainCount_;++i)
            if (domains_[i].present && same(domains_[i].requester,h)) domains_[i].state=DomainState::Revoked;
        requesters_[h.slot].present=false;
        return Result::Ok;
    }
    // R14 remains the only policy evaluator. No hardware evidence producer is
    // bound here; even forged records cannot establish verified isolation.
    dma_policy::Decision authorization(Handle h) const {
        dma_policy::Evidence e{};
        e.isolation=dma_policy::Isolation::Unknown;
        if (valid_requester(h)) {
            e.requester=(uint32_t(requesters_[h.slot].identity.bus)<<8) |
                (uint32_t(requesters_[h.slot].identity.device)<<3) | requesters_[h.slot].identity.function;
            e.generation=h.generation;
        }
        return dma_policy::evaluate(e);
    }
};
} }
