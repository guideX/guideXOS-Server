#include "iommu_service_internal.h"
#include "include/kernel/iommu_buffer_pool.h"
#include "include/kernel/msi.h"
#include "include/kernel/pci_resource_contract.h"
#include "include/kernel/pci_firmware_resources.h"
#include "include/kernel/mmio.h"
#include "include/kernel/mmio_lifetime.h"
#if defined(GXOS_INPUT3D_DIAGNOSTICS) && !defined(GXOS_IOMMU_HOSTED_TEST)
#include "include/kernel/serial_debug.h"
#endif

#if defined(__x86_64__) && !defined(GXOS_IOMMU_HOSTED_TEST)
extern "C" char __kernel_start[], __kernel_end[];
#endif

namespace kernel { namespace iommu_service {
namespace {
alignas(64) iommu_manager::Manager manager;
alignas(4096) uint8_t backing[iommu_buffers::Pages * iommu_buffers::PageBytes];
iommu_buffers::Pool buffers;
State state = State::Uninitialized;
unsigned lockWord = 0, rejected = 0, revalidations = 0, invalidations = 0, stale = 0;
uint32_t changeEpoch = 1, appliedEpoch = 1;
unsigned changeReason = unsigned(ChangeReason::Reinitialized);
bool poolReady = false;
bool poolAttempted = false;
uint64_t poolPhysical = 0;
RouteRecord routes[iommu_manager::MaxRequesters]{};
PciProof proofs[iommu_manager::MaxRequesters]{};
Observation observations[iommu_manager::MaxEvidence]{};
AhciSnapshot ahciObservation{};
uint32_t ahciEpoch=0;
uint8_t pciResources[gx_pci_wire::Capacity]{};
bool pciResourcesLoaded=false, pciResourcesValid=false;
bool pciDeviceMemory[gx_pci_wire::MaxRecords]{};
uint32_t pciResourceEpoch=0;
#if !defined(GXOS_IOMMU_HOSTED_TEST)
uint32_t mappingSequence=0;
unsigned observerLock=0;
mmio_lifetime::Lifetime ahciMapping{};
uint64_t quarantinedAddress=0, quarantinedLength=0;
#endif
#if defined(GXOS_IOMMU_HOSTED_TEST)
bool (*testProbe)(const iommu_manager::RequesterIdentity&, PciProof&) = nullptr;
#endif
void increment(unsigned& n) { if (n != UINT32_MAX) ++n; }

// No waiting, callbacks, device access or allocation while held.
struct Guard {
    bool held;
    Guard() : held(__atomic_exchange_n(&lockWord, 1u, __ATOMIC_ACQUIRE) == 0u) {
        if (held) {
            uint32_t epoch = __atomic_load_n(&changeEpoch, __ATOMIC_ACQUIRE);
            if (epoch != appliedEpoch || epoch == UINT32_MAX) {
                ahciObservation={}; ahciEpoch=0;
                for (unsigned i=0;i<manager.requester_count();++i) {
                    if (!routes[i].bootObservation) continue;
                    manager.retire_requester({i, routes[i].deviceGeneration});
                    routes[i].bootObservation = false;
                    increment(invalidations);
                }
                appliedEpoch = epoch;
            }
        }
    }
    ~Guard() { if (held) __atomic_store_n(&lockWord, 0u, __ATOMIC_RELEASE); }
};
bool same_path(const intel_dmar::PciPath& a, const intel_dmar::PciPath& b) {
    if (a.valid != b.valid || a.segment != b.segment || a.count != b.count ||
        a.count > intel_dmar::MAX_SCOPE_PATH) return false;
    for (unsigned i=0;i<a.count;++i)
        if (a.entries[i].bus != b.entries[i].bus || a.entries[i].device != b.entries[i].device ||
            a.entries[i].function != b.entries[i].function) return false;
    return true;
}
bool same_identity(const iommu_manager::RequesterIdentity& a, const iommu_manager::RequesterIdentity& b) {
    return a.segment == b.segment && a.bus == b.bus && a.device == b.device &&
        a.function == b.function && a.vendor == b.vendor && a.deviceId == b.deviceId && a.pciClass == b.pciClass;
}
bool same_unit(const iommu_manager::UnitIdentity& a, const iommu_manager::UnitIdentity& b) {
    return a.provider == b.provider && a.segment == b.segment && a.mmio == b.mmio &&
        a.table == b.table && a.tableOffset == b.tableOffset && a.translationMode == b.translationMode;
}
bool same_proof(const PciProof& a, const PciProof& b) {
    for (unsigned i=0;i<intel_dmar::MAX_SCOPE_PATH;++i)
        if (a.bridgeIdentity[i]!=b.bridgeIdentity[i] || a.bridgeBuses[i]!=b.bridgeBuses[i] ||
            a.aliasBridgeIdentity[i]!=b.aliasBridgeIdentity[i] || a.aliasBridgeBuses[i]!=b.aliasBridgeBuses[i]) return false;
    return same_identity(a.identity,b.identity) && same_unit(a.unit,b.unit) &&
        same_path(a.path,b.path) && same_path(a.aliasPath,b.aliasPath) &&
        a.aliasIdentity == b.aliasIdentity && a.effectiveId == b.effectiveId &&
        a.command == b.command && a.header == b.header && a.type == b.type &&
        a.reservedMemory == b.reservedMemory;
}
bool probe(const PciProof& expected, PciProof& out) {
#if defined(GXOS_IOMMU_HOSTED_TEST)
    return testProbe && testProbe(expected.identity, out);
#else
    if (expected.unit.provider == iommu_manager::Provider::IntelVtd)
        return intel_vtd::observe_service_route(expected.identity, out);
    if (expected.unit.provider == iommu_manager::Provider::AmdIommu)
        return amd_iommu::observe_service_route(expected.identity, out);
    return false;
#endif
}
Status translate(iommu_manager::Result r) {
    using R = iommu_manager::Result;
    switch (r) {
        case R::Ok: return Status::Ok;
        case R::Stale: increment(stale); return Status::Stale;
        case R::Conflict: case R::Duplicate: return Status::Conflict;
        case R::Full: return Status::Full;
        case R::Busy: return Status::Busy;
        default: return Status::Denied;
    }
}
bool owns_buffer(void* context, uint64_t physical, uint64_t bytes) {
    const auto* r = static_cast<const iommu_buffers::Record*>(context);
    return r && r->live && r->physical == physical && r->bytes == bytes;
}
}

void notify_change(ChangeReason reason) {
    __atomic_store_n(&changeReason, unsigned(reason), __ATOMIC_RELAXED);
    uint32_t old = __atomic_load_n(&changeEpoch, __ATOMIC_RELAXED);
    for (unsigned attempts=0;old != UINT32_MAX;++attempts) {
        if (attempts == 8) { __atomic_store_n(&changeEpoch, UINT32_MAX, __ATOMIC_RELEASE); break; }
        if (__atomic_compare_exchange_n(&changeEpoch, &old, old+1, false, __ATOMIC_RELEASE, __ATOMIC_RELAXED)) break;
    }
}
Status initialize() {
    Guard guard;
    if (!guard.held) return Status::Busy;
    if (state == State::Ready) return Status::Ok;
    if (state != State::Uninitialized) return Status::Denied;
    state = State::Ready; return Status::Ok;
}

// Boot-only. The allocation is a static image span, never an arbitrary caller address.
// UEFI allocated the complete image as LoaderData. Require one unambiguous descriptor.
void initialize_buffer_pool(uint64_t physicalBase, const dma_memory::MemoryMapView& map) {
    {
        Guard guard;
        if (!guard.held || poolAttempted || state != State::Ready) return;
        poolAttempted=true;
    }
#if defined(__x86_64__) && !defined(GXOS_IOMMU_HOSTED_TEST)
    uint64_t start=reinterpret_cast<uintptr_t>(__kernel_start);
    uint64_t end=reinterpret_cast<uintptr_t>(__kernel_end);
    uint64_t address=reinterpret_cast<uintptr_t>(backing);
    uint64_t bytes=sizeof(backing);
    if (!physicalBase || start < 0x100000 || end <= start || address < start || address >= end ||
        bytes > end-address || address-start > UINT64_MAX-physicalBase || !dma_memory::valid_view(map)) return;
    uint64_t base=physicalBase+(address-start);
    if ((base & 4095) || base > UINT64_MAX-bytes) return;
    if (!iommu_buffers::verified_loader_span(map,base,bytes)) return;
    Guard guard;
    if (guard.held && !poolReady && buffers.initialize(base)) { poolPhysical=base; poolReady=true; }
#else
    (void)physicalBase; (void)map;
#endif
}

void DiscoveryPublisher::unresolved() {
    Guard guard;
    if (guard.held && state == State::Ready) increment(rejected);
}
void DiscoveryPublisher::publish(const iommu_manager::UnitIdentity& unit,
        const iommu_manager::RequesterIdentity& requester, uint16_t effectiveId, RouteType type, bool reserved) {
    PciProof expected{}; expected.identity=requester; expected.unit=unit;
    PciProof proof{};
    uint32_t epoch=__atomic_load_n(&changeEpoch, __ATOMIC_ACQUIRE);
    if (!probe(expected, proof) || !same_identity(requester, proof.identity) || !same_unit(unit, proof.unit) ||
        proof.effectiveId != effectiveId || proof.type != type || proof.reservedMemory != reserved) {
        unresolved(); return;
    }
    Guard guard;
    if (!guard.held || state != State::Ready || epoch == UINT32_MAX ||
        epoch != __atomic_load_n(&changeEpoch, __ATOMIC_ACQUIRE)) return;
    iommu_manager::Handle u{}, r{};
    auto result=manager.register_unit(unit,u);
    if (result == iommu_manager::Result::Ok || result == iommu_manager::Result::Duplicate) {
        result=manager.register_requester(requester,u,true,r);
        if (result == iommu_manager::Result::Ok) {
            proofs[r.slot]=proof;
            routes[r.slot]={requester.segment, uint16_t((unsigned(requester.bus)<<8) |
                (unsigned(requester.device)<<3) | requester.function), effectiveId, requester.vendor,
                requester.deviceId, requester.pciClass, r.generation, unit.tableOffset, unit.mmio,
                type, reserved, true, epoch, proof.command, proof.header};
            return;
        }
        if (result == iommu_manager::Result::Duplicate && same_proof(proofs[r.slot],proof)) return;
        if (result == iommu_manager::Result::Duplicate || result == iommu_manager::Result::Conflict)
            notify_change(ChangeReason::IdentityChanged);
    }
    increment(rejected);
}
#if defined(GXOS_IOMMU_HOSTED_TEST)
void DiscoveryPublisher::set_test_probe(bool (*fn)(const iommu_manager::RequesterIdentity&, PciProof&)) {
    testProbe=fn;
}
void DiscoveryPublisher::initialize_test_pool() {
    Guard guard;
    if (guard.held && !poolReady && buffers.initialize(0x1000000)) {
        poolPhysical=0x1000000; poolReady=true;
    }
}
#endif

Status revalidate(Handle h) {
#if defined(__x86_64__) && !defined(GXOS_IOMMU_HOSTED_TEST)
    // PCI path reconstruction is a foreground operation. Interrupt handlers
    // normally enter with IF clear and may only use nonblocking snapshots.
    uint64_t flags;
    asm volatile("pushfq; popq %0" : "=r"(flags) :: "memory");
    if (!(flags & (1u<<9))) return Status::Denied;
#endif
    PciProof expected{};
    uint32_t epoch;
    {
        Guard guard;
        if (!guard.held) return Status::Busy;
        if (state != State::Ready) return Status::Uninitialized;
        if (!manager.requester({h.slot,h.generation}) || !routes[h.slot].bootObservation) {
            increment(stale); return Status::Stale;
        }
        expected=proofs[h.slot]; epoch=appliedEpoch;
    }
    PciProof observed{};
    bool valid=probe(expected,observed) && same_proof(expected,observed);
    // A failed probe must invalidate even when the registry is contended.
    if (!valid) notify_change(ChangeReason::IdentityChanged);
    Guard guard;
    if (!guard.held) return Status::Busy;
    increment(revalidations);
    if (!valid || epoch != appliedEpoch || epoch != __atomic_load_n(&changeEpoch, __ATOMIC_ACQUIRE) ||
        !manager.requester({h.slot,h.generation})) { increment(stale); return Status::Stale; }
    return Status::Ok;
}
bool route_snapshot(unsigned index, RouteRecord& out) {
    Guard guard;
    if (!guard.held || state != State::Ready || index >= manager.requester_count() ||
        !routes[index].bootObservation) return false;
    out=routes[index]; return true;
}
void load_pci_resources(const uint8_t* section,uint32_t capacity,const dma_memory::MemoryMapView& map) {
    Guard guard;
    if (!guard.held || pciResourcesLoaded || state!=State::Ready) return;
    pciResourcesLoaded=true;
    if (!pci_firmware::section_valid(section,capacity) ||
        gx_pci_wire::u32(section+24)!=gx_pci_wire::Complete) {
#if defined(GXOS_INPUT3D_DIAGNOSTICS) && !defined(GXOS_IOMMU_HOSTED_TEST)
        serial::puts("[PCI-RESOURCE] handoff rejected or incomplete\n");
#endif
        return;
    }
    uint32_t count=gx_pci_wire::u32(section+20);
    for (uint32_t i=0;i<count;++i) {
        const uint8_t* r=section+gx_pci_wire::HeaderBytes+i*gx_pci_wire::RecordBytes;
        pciDeviceMemory[i]=pci_firmware::device_memory(map,gx_pci_wire::u64(r+16),gx_pci_wire::u64(r+24));
    }
    for (unsigned i=0;i<gx_pci_wire::Capacity;++i) pciResources[i]=section[i];
    pciResourceEpoch=appliedEpoch;
    pciResourcesValid=true;
#if defined(GXOS_INPUT3D_DIAGNOSTICS) && !defined(GXOS_IOMMU_HOSTED_TEST)
    serial::puts("[PCI-RESOURCE] handoff accepted records="); serial::put_hex32(count); serial::puts("\n");
#endif
}
#if !defined(GXOS_IOMMU_HOSTED_TEST)
// A scoped lease: no pointer escapes this adapter and only its owner can
// unmap. Epoch changes stop subsequent reads; retirement follows the last read.
struct ScopedAhciReader {
    uint64_t address, length;
    uint32_t epoch;
    uint32_t identity, pciClass, bar;
    uint8_t bus, device, function;
    bool live;
    bool read32(uint32_t offset,uint32_t& value) {
        if (!live || !address || length<4 || (offset&3) || offset>length-4 ||
            epoch!=__atomic_load_n(&changeEpoch,__ATOMIC_ACQUIRE)) return false;
        if (msi::pci_config_read32(bus,device,function,0)!=identity ||
            (msi::pci_config_read32(bus,device,function,8)>>8)!=pciClass ||
            msi::pci_config_read32(bus,device,function,0x24)!=bar ||
            !(msi::pci_config_read32(bus,device,function,4)&2)) {
            notify_change(ChangeReason::IdentityChanged);
            return false;
        }
        value=*reinterpret_cast<volatile const uint32_t*>(static_cast<uintptr_t>(address+offset));
        return true;
    }
};
#endif
// Boot-only observation. No mapping pointer is published to the service.
void observe_ahci_boot() {
#if defined(GXOS_IOMMU_HOSTED_TEST)
    // Hosted discovery has no PCI configuration adapter.
    return;
#else
    if (__atomic_exchange_n(&observerLock,1u,__ATOMIC_ACQUIRE)) return;
    struct Unlock { ~Unlock() { __atomic_store_n(&observerLock,0u,__ATOMIC_RELEASE); } } unlock;
    if (quarantinedAddress) return;
    AhciSnapshot result{};
    uint32_t epoch=__atomic_load_n(&changeEpoch,__ATOMIC_ACQUIRE);
    for (unsigned i=0;i<iommu_manager::MaxRequesters;++i) {
        RouteRecord r{};
        if (!route_snapshot(i,r) || (r.pciClass >> 8) != 0x0106 || (r.pciClass & 255) != 1) continue;
        ++result.controllers;
        Handle h{i,r.deviceGeneration};
        if (revalidate(h) != Status::Ok || r.segment) continue;
        uint8_t bus=uint8_t(r.requesterId>>8), dev=uint8_t((r.requesterId>>3)&31);
        uint8_t fn=uint8_t(r.requesterId&7);
        uint32_t header=msi::pci_config_read32(bus,dev,fn,0x0c);
        if (((header >> 16) & 0x7f) != 0) continue;
        pci_resource::Bars bars{};
        bars.count=6;
        for (unsigned j=0;j<6;++j)
            bars.value[j]=msi::pci_config_read32(bus,dev,fn,uint8_t(0x10+4*j));
        pci_resource::Type type;
        uint64_t base;
        if (!pci_resource::decode(bars,5,type,base) || type!=pci_resource::Type::Memory32 ||
            (bars.value[5] & 15) || (base & 0x3ff)) continue;
        uint32_t bar=bars.value[5];
        if (bar != msi::pci_config_read32(bus,dev,fn,0x24) || revalidate(h) != Status::Ok) continue;
        if (!result.pciVerified) {
            result.route=r; result.requesterSlot=i; result.bar=bar; result.pciVerified=true;
            result.sample.identity=ahci_observation::Identity::Verified;
        }
        const uint8_t* candidate=nullptr;
        if (pciResourcesValid && pciResourceEpoch==epoch) {
            uint32_t count=gx_pci_wire::u32(pciResources+20);
            for (uint32_t j=0;j<count;++j) {
                const uint8_t* record=pciResources+gx_pci_wire::HeaderBytes+j*gx_pci_wire::RecordBytes;
                if (pciDeviceMemory[j] && record[5]==5 &&
                    pci_firmware::match(record,r.segment,r.requesterId,r.vendor,r.deviceId,
                        r.pciClass,bars)==pci_firmware::Admission::Validated) {
                    candidate=record; break;
                }
            }
        }
        if (!candidate) continue;
        uint64_t bytes=gx_pci_wire::u64(candidate+24);
        // Only whole verified pages are mapped. Limit the observation window
        // to 8 KiB, sufficient for the AHCI register file.
        uint64_t span=bytes<8192?bytes:8192;
        if ((base&4095) || span<4096 || (span&4095) ||
            !(msi::pci_config_read32(bus,dev,fn,4)&2) || revalidate(h)!=Status::Ok ||
            msi::pci_config_read32(bus,dev,fn,0x24)!=bar) continue;
        uint64_t address=0;
        mmio::MappingReport report{};
        if (!mmio::mapForDevice(base,span,&address,&report,mmio::MAP_FLAG_NON_USER |
            mmio::MAP_FLAG_NO_EXEC | mmio::MAP_FLAG_UNCACHED | mmio::MAP_FLAG_READ_ONLY)) continue;
        uint32_t generation=0;
        {
            Guard guard;
            if (guard.held && epoch==appliedEpoch && epoch==__atomic_load_n(&changeEpoch,__ATOMIC_ACQUIRE) &&
                mappingSequence!=UINT32_MAX) generation=++mappingSequence;
        }
        mmio_lifetime::Token token{};
        bool leased=generation && ahciMapping.begin(generation,r.deviceGeneration,epoch) &&
            ahciMapping.acquire(generation,r.deviceGeneration,epoch,token);
        ScopedAhciReader reader{address,span,epoch,uint32_t(r.vendor)|(uint32_t(r.deviceId)<<16),
            r.pciClass,bar,bus,dev,fn,leased};
        ahci_observation::Access access{r.pciClass,bar,r.deviceGeneration,r.deviceGeneration,
            base,bytes,address,span,true,true,leased};
        ahci_observation::Sample sample{};
        bool observed=leased && ahci_observation::observe(access,reader,sample);
        reader.live=false;
        bool canUnmap=!generation;
        if (generation && leased) {
            canUnmap=ahciMapping.release(token) && ahciMapping.begin_retire(generation) &&
                ahciMapping.drained(generation);
        }
        bool unmapped=canUnmap && mmio::unmap(address,span,nullptr);
        if (generation && canUnmap) ahciMapping.finish(generation,unmapped);
        if (!unmapped) { quarantinedAddress=address; quarantinedLength=span; break; }
        if (observed && unmapped && revalidate(h)==Status::Ok &&
            msi::pci_config_read32(bus,dev,fn,0x24)==bar &&
            epoch==__atomic_load_n(&changeEpoch,__ATOMIC_ACQUIRE)) {
            result.route=r; result.requesterSlot=i; result.bar=bar; result.pciVerified=true;
            result.resourceBase=base; result.resourceBytes=bytes; result.resourceExtentKnown=true;
            result.mappingGeneration=generation; result.mappingOwned=true; result.mappingRetired=true;
            result.sample=sample; result.observationValid=true;
            break;
        }
    }
    Guard guard;
    if (guard.held && state == State::Ready && epoch != UINT32_MAX &&
        (!result.pciVerified || manager.requester({result.requesterSlot,result.route.deviceGeneration})) &&
        epoch == __atomic_load_n(&changeEpoch,__ATOMIC_ACQUIRE)) {
        ahciObservation=result; ahciEpoch=epoch;
    }
#endif
}
bool ahci_snapshot(AhciSnapshot& out) {
    Guard guard;
    if (!guard.held || !ahciEpoch || ahciEpoch != appliedEpoch) return false;
    if (ahciObservation.pciVerified && !manager.requester(
        {ahciObservation.requesterSlot,ahciObservation.route.deviceGeneration})) return false;
    out=ahciObservation; return true;
}
bool report_observation(const Observation& observation) {
    using namespace iommu_manager;
    Guard guard;
    if (!guard.held || state != State::Ready ||
        unsigned(observation.kind) > unsigned(ObservationKind::EngineQuiesced) ||
        !observation.observationSequence) return false;
    iommu_manager::Handle h{observation.requesterSlot,observation.deviceGeneration};
    static const EvidenceKind kinds[]={EvidenceKind::FirmwareServicesEnded, EvidenceKind::FirmwareReleased,
        EvidenceKind::DeviceHandoff, EvidenceKind::DeviceHandoff, EvidenceKind::KernelAcquired,
        EvidenceKind::DmaDrained, EvidenceKind::Quiescence};
    unsigned index=manager.evidence_count();
    if (manager.record_evidence(h,kinds[unsigned(observation.kind)],Source::Driver,false) != Result::Ok) return false;
    observations[index]=observation; return true;
}
Status reserve_domain(Handle requester, Handle& domain) {
    Status check=revalidate(requester); if (check != Status::Ok) return check;
    Guard guard; if (!guard.held) return Status::Busy;
    iommu_manager::Handle d{};
    auto result=manager.reserve_prepared_domain({requester.slot,requester.generation},d);
    if (result == iommu_manager::Result::Ok) domain={d.slot,d.generation};
    return translate(result);
}
Status release_domain(Handle domain) {
    Guard guard; if (!guard.held) return Status::Busy;
    iommu_manager::Handle d{domain.slot,domain.generation};
    if (buffers.references(d)) return Status::Denied;
    return translate(manager.release_domain(d));
}
Status retire_requester(Handle requester) {
    Guard guard; if (!guard.held) return Status::Busy;
    auto result=manager.retire_requester({requester.slot,requester.generation});
    if (result == iommu_manager::Result::Ok) {
        routes[requester.slot].bootObservation=false; increment(invalidations);
        notify_change(ChangeReason::DriverReleased);
    }
    return translate(result);
}
Status allocate_buffer(Handle domain, uint64_t bytes, uint64_t alignment,
                       vtd_image::Access access, BufferHandle& out) {
    Handle requester{};
    {
        Guard guard; if (!guard.held) return Status::Busy;
        const auto* d=manager.domain({domain.slot,domain.generation});
        if (!d) { increment(stale); return Status::Stale; }
        requester={d->requester.slot,d->requester.generation};
    }
    Status check=revalidate(requester); if (check != Status::Ok) return check;
    Guard guard; if (!guard.held) return Status::Busy;
    const auto* d=manager.domain({domain.slot,domain.generation});
    if (!d || !iommu_manager::same(d->requester,{requester.slot,requester.generation}) ||
        !manager.requester(d->requester)) { increment(stale); return Status::Stale; }
    if (!poolReady) return Status::Denied;
    iommu_buffers::Handle b{};
    if (!buffers.allocate(d->requester,{domain.slot,domain.generation},bytes,alignment,access,b)) return Status::Denied;
    const auto* record=buffers.get(b);
    for (uint64_t i=0;i<record->bytes;++i) backing[record->physical-poolPhysical+i]=0;
    out={b.slot,b.generation}; return Status::Ok;
}
Status prepare_buffer(BufferHandle buffer, uint64_t iova) {
    Handle requester{};
    {
        Guard guard; if (!guard.held) return Status::Busy;
        const auto* r=buffers.get({buffer.slot,buffer.generation});
        if (!r) { increment(stale); return Status::Stale; }
        requester={r->requester.slot,r->requester.generation};
    }
    Status check=revalidate(requester); if (check != Status::Ok) return check;
    Guard guard; if (!guard.held) return Status::Busy;
    iommu_buffers::Handle b{buffer.slot,buffer.generation};
    const auto* r=buffers.get(b);
    if (!r || !manager.requester(r->requester)) { increment(stale); return Status::Stale; }
    if (r->mapped) return Status::Conflict;
    auto result=manager.map(r->domain,r->physical,iova,r->bytes,r->access,52,owns_buffer,const_cast<iommu_buffers::Record*>(r));
    if (result == iommu_manager::Result::Ok) buffers.mapped(b,iova);
    return translate(result);
}
Status unprepare_buffer(BufferHandle buffer) {
    Guard guard; if (!guard.held) return Status::Busy;
    iommu_buffers::Handle b{buffer.slot,buffer.generation};
    const auto* r=buffers.get(b);
    if (!r || !manager.requester(r->requester)) { increment(stale); return Status::Stale; }
    if (!r->mapped) return Status::Denied;
    auto result=manager.unmap_prepared(r->domain,r->physical,r->iova);
    if (result == iommu_manager::Result::Ok) buffers.unmapped(b);
    return translate(result);
}
Status release_buffer(BufferHandle buffer) {
    Guard guard; if (!guard.held) return Status::Busy;
    iommu_buffers::Handle b{buffer.slot,buffer.generation};
    const auto* r=buffers.get(b);
    if (!r || !manager.requester(r->requester)) { increment(stale); return Status::Stale; }
    if (r->mapped) return Status::Denied;
    return buffers.release(b) ? Status::Ok : Status::Denied;
}
dma_policy::Decision authorization(Handle requester) {
    Status check=revalidate(requester);
    Guard guard;
    if (check == Status::Ok && guard.held && state == State::Ready)
        return manager.authorization({requester.slot,requester.generation});
    dma_policy::Evidence unknown{}; unknown.isolation=dma_policy::Isolation::Unknown;
    return dma_policy::evaluate(unknown);
}
bool snapshot(Snapshot& out) {
    Guard guard; if (!guard.held) return false;
    out={}; out.state=state; out.units=manager.unit_count(); out.requesters=manager.active_requesters();
    out.trustedRoutes=out.requesters; out.rejectedRoutes=rejected; out.domains=manager.active_domains();
    out.mappings=manager.active_mappings(); out.ownedBuffers=buffers.count(); out.bufferPoolReady=poolReady;
    out.identityRevalidations=revalidations; out.identityInvalidations=invalidations; out.staleRejections=stale;
    out.changeGeneration=appliedEpoch;
    out.lastChange=ChangeReason(__atomic_load_n(&changeReason,__ATOMIC_RELAXED));
    // No hardware or AHCI ownership producer exists in this phase.
    out.firstBlocker=state != State::Ready ? Blocker::ServiceUnavailable :
        !out.trustedRoutes ? Blocker::NoValidatedRoute :
        !out.verifiedHandoffs || !out.verifiedQuiescence ? Blocker::OwnershipAndDrainUnknown :
        Blocker::HardwareIsolationUnverified;
    return true;
}
} }
