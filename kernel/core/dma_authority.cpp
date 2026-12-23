#include "dma_authority_internal.h"
#include "pci_xhci_service.h"
#include "kernel/msi.h"
#include "dma_quiescence.h"
#include "dma_pool_internal.h"
#include "xhci_dma_workspace.h"
#include "dma_owned_backend.h"
#include "vtd_backend.h"
#include "vtd_dmar_internal.h"
#include "kernel/vtd_membership.h"
#if defined(GXOS_BARE_METAL) && defined(__x86_64__)
#include "kernel/mmio.h"
#define GXOS_DMA_IMAGE_POOL 1
extern "C" char __bss_start[], __bss_end[];
#endif

namespace kernel { namespace dma_authority {
bool drain_controller(void* context, const Identity& id) {
    const auto* binding=static_cast<const StopBinding*>(context);
    StopOps ops{};
    return binding && binding->bind &&
        binding->bind(binding->context,id,ops) &&
        stop_controller(ops,binding->pollBudget)==StopResult::Complete;
}
namespace {
ServiceLock serviceLock;
PciXhciOwner pciOwner;
OwnedPages pages;
VtdBackend vtdBackend;
OwnedBackend ownedBackend(pages,vtdBackend.backend);
Registry authority(&ownedBackend.backend);
intel_dmar::Table dmarTable{};
bool dmarValid=false;
vtd::Membership bootMembership, currentMembership;
bool read_membership_pci(void*,uint8_t b,uint8_t d,uint8_t f,uint8_t o,uint32_t& value) {
#if defined(GXOS_BARE_METAL) && defined(__x86_64__)
    value=msi::pci_config_read32(b,d,f,o); return true;
#else
    (void)b; (void)d; (void)f; (void)o; (void)value; return false;
#endif
}
// Called only with serviceLock held. The same lock covers all registry and
// VT-d mapping, invalidation and revocation operations.
#if defined(GXOS_BARE_METAL) && defined(__x86_64__)
bool validate_membership(const Identity& id,uint64_t base) {
    Identity observed{}; unsigned width=0;
    return dmarValid && bootMembership.valid() &&
        pciOwner.observe(id.segment,id.bus,id.device,id.function,observed,width) &&
        same(observed,id) &&
        currentMembership.capture(dmarTable,read_membership_pci,nullptr,bootMembership.generation()) &&
        bootMembership.matches(currentMembership,id.bus,id.device,id.function) &&
        currentMembership.permits_exclusive(dmarTable,id.segment,id.bus,id.device,id.function,
            (uint32_t(id.deviceId)<<16)|id.vendor,base);
}
#endif
#if defined(GXOS_DMA_IMAGE_POOL)
alignas(4096) uint8_t poolStorage[16 * 4096];
alignas(4096) uint64_t vtdTables[vtd_image::TablePages][512];
uint64_t poolPhysical=0;
uint64_t vtdPhysical=0;
bool vtdAttempted=false;
uint64_t vtdVirtual=0;
uint32_t read_vtd32(void*,unsigned o) {
    return *reinterpret_cast<volatile uint32_t*>(vtdVirtual+o);
}
uint64_t read_vtd64(void*,unsigned o) {
    return *reinterpret_cast<volatile uint64_t*>(vtdVirtual+o);
}
void write_vtd32(void*,unsigned o,uint32_t v) {
    *reinterpret_cast<volatile uint32_t*>(vtdVirtual+o)=v;
}
void write_vtd64(void*,unsigned o,uint64_t v) {
    *reinterpret_cast<volatile uint64_t*>(vtdVirtual+o)=v;
}
#endif
}
bool publish_boot_vtd_membership() {
    ServiceLock::Guard guard(serviceLock);
    if (bootMembership.valid() || !dmarValid) return false;
    return bootMembership.capture(dmarTable,read_membership_pci,nullptr,1);
}
bool initialize_vtd_dmar(uint64_t copy,uint32_t length,uint64_t memoryMap,
                         uint64_t count,uint64_t stride) {
    if (dmarValid || !copy || (copy&4095) || length<48 || length>4096 ||
        !memoryMap || count>4096 || stride>256) return false;
    const dma_memory::MemoryMapView map{
        reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(memoryMap)),count,stride};
    if (dma_memory::range_has_ownership(map,copy,4096,false,4096)!=
        dma_memory::MemoryMapCheck::Valid) return false;
    const auto status=intel_dmar::parse(
        reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(copy)),length,&dmarTable);
    dmarValid=status==intel_dmar::ParseStatus::Valid && dmarTable.length==length;
    return dmarValid;
}
PciXhciOwner& pci_xhci_owner() { return pciOwner; }
bool observe_pci_xhci(void*,uint16_t s,uint8_t b,uint8_t d,uint8_t f,Identity& id,unsigned& w) {
    return pciOwner.observe(s,b,d,f,id,w);
}
bool release_pci_xhci(const Identity& id,uint64_t operation,Handle h) {
    ServiceLock::Guard guard(serviceLock);
    if (!pciOwner.release(id,operation,authority,h)) return false;
    return authority.release(h);
}
bool publish_boot_xhci(const PciXhciOwner::Function& f) {
    return pciOwner.publish(f,[](void*,uint16_t segment,uint8_t b,uint8_t d,
                                 uint8_t fn,uint8_t offset,uint32_t& value) {
        if (segment || d>=32 || fn>=8 || (offset&3)) return false;
#if defined(GXOS_BARE_METAL) && defined(__x86_64__)
        value=msi::pci_config_read32(b,d,fn,offset); return true;
#else
        (void)b; (void)fn; (void)value; return false;
#endif
    },nullptr);
}
const intel_dmar::Table* vtd_dmar() { return dmarValid ? &dmarTable : nullptr; }
bool initialize_dma_pool(uint64_t kernelPhysicalBase) {
#if defined(GXOS_DMA_IMAGE_POOL)
    // The UEFI loader places PT_LOAD segments at offsets from the minimum
    // linked address. Require the dedicated BSS span to lie in that image.
    const uintptr_t start=0x100000;
    const uintptr_t lo=reinterpret_cast<uintptr_t>(__bss_start);
    const uintptr_t hi=reinterpret_cast<uintptr_t>(__bss_end);
    const uintptr_t address=reinterpret_cast<uintptr_t>(poolStorage);
    if (!kernelPhysicalBase || (kernelPhysicalBase & 4095) ||
        lo<start || address<lo || address>hi || sizeof(poolStorage)>hi-address ||
        (address & 4095) || address-start>UINT64_MAX-kernelPhysicalBase) return false;
    const uint64_t physical=kernelPhysicalBase+(address-start);
    const uintptr_t tables=reinterpret_cast<uintptr_t>(vtdTables);
    if (tables<lo || tables>hi || sizeof(vtdTables)>hi-tables ||
        (tables&4095) || tables-start>UINT64_MAX-kernelPhysicalBase) return false;
    if (!pages.initialize(physical)) return false;
    poolPhysical=physical;
    vtdPhysical=kernelPhysicalBase+(tables-start);
    return true;
#else
    (void)kernelPhysicalBase;
    return false;
#endif
}
// Kernel-only entry point. No boot or driver path invokes this until a PCI
// owner can prove the platform contract, including all affected requesters.
bool initialize_vtd_backend(const VtdPlatform& platform,const Identity& id,
                            uint64_t registerBase,uint64_t registerBytes,
                            uint8_t hostBits,unsigned polls) {
#if defined(GXOS_DMA_IMAGE_POOL)
    ServiceLock::Guard guard(serviceLock);
    if (vtdAttempted || !vtdPhysical || !registerBase || (registerBase&4095) ||
        registerBytes<4096 || (registerBytes&(registerBytes-1)) ||
        !platform.controller || !platform.stopPolls || !platform.controller->ready_for(id) ||
        !validate_membership(id,registerBase) ||
        registerBase>UINT64_MAX-registerBytes || !platform.authorize ||
        !platform.dmar || platform.dmar!=vtd_dmar() ||
        platform.dmar->status!=intel_dmar::ParseStatus::Valid ||
        !platform.authorize(platform.context,id,registerBase,vtdPhysical,sizeof(vtdTables)))
        return false;
    bool resource=false;
    if (platform.dmar->drhdCount>intel_dmar::MAX_DRHD_UNITS) return false;
    for (unsigned i=0;i<platform.dmar->drhdCount;++i) {
        const auto& d=platform.dmar->drhd[i];
        if (d.segment==id.segment && d.registerBase==registerBase && d.registerBytes==registerBytes)
            resource=true;
    }
    if (!resource) return false;
    mmio::MappingReport report{};
    if (!mmio::mapForDevice(registerBase,4096,&vtdVirtual,&report,
            mmio::MAP_FLAG_NON_USER|mmio::MAP_FLAG_NO_EXEC|mmio::MAP_FLAG_UNCACHED))
        return false;
    vtdAttempted=true;
    const vtd::Registers io{&vtdVirtual,read_vtd32,read_vtd64,write_vtd32,write_vtd64,4096};
    VtdPlatform checked=platform;
    checked.membership=validate_membership;
    return vtdBackend.initialize(checked,id,registerBase,io,vtdTables,vtdPhysical,hostBits,polls);
#else
    (void)platform; (void)id; (void)registerBase; (void)registerBytes;
    (void)hostBits; (void)polls; return false;
#endif
}
bool allocate_dma_pages(uint64_t owner,uint64_t endpoint,uint64_t bytes,Direction direction,
                        OwnedPages::Token& token,uint64_t& physical,void*& cpu) {
    ServiceLock::Guard guard(serviceLock);
    cpu=nullptr;
#if defined(GXOS_DMA_IMAGE_POOL)
    if (!poolPhysical || !pages.allocate(owner,endpoint,bytes,direction,token,physical)) return false;
    auto* p=poolStorage+(physical-poolPhysical);
    for (uint64_t i=0;i<bytes;++i) p[i]=0;
    cpu=p; return true;
#else
    (void)owner; (void)endpoint; (void)bytes; (void)direction; (void)token; (void)physical;
    return false;
#endif
}
bool release_dma_pages(OwnedPages::Token token) {
    ServiceLock::Guard guard(serviceLock);
    return pages.release(token);
}
bool activation_allowed(Handle requester, uint64_t claimant) {
    ServiceLock::Guard guard(serviceLock);
    return authority.may_enable(requester,claimant);
}
// Serialized kernel-owner entry points. No controller dispatcher currently
// calls these. The owner must hold the PCI configuration lock through the
// activation commit and BME write and revoke on a failed write.
Handle discover_vtd_requester(uint16_t s,uint8_t b,uint8_t d,uint8_t f) {
    ServiceLock::Guard guard(serviceLock);
    return authority.discover(s,b,d,f);
}
uint64_t next_vtd_iova() { ServiceLock::Guard guard(serviceLock); return vtdBackend.next_iova(); }
bool map_vtd_buffer(Handle h,uint64_t owner,const Buffer& b) { ServiceLock::Guard guard(serviceLock); return authority.map(h,owner,b); }
bool admit_vtd_requester(Handle h,uint64_t owner) { ServiceLock::Guard guard(serviceLock); return authority.admit(h,owner); }
bool commit_vtd_activation(Handle h,uint64_t owner) { ServiceLock::Guard guard(serviceLock); return authority.active(h,owner); }
bool permits_vtd_buffer(Handle h,uint64_t owner,uint64_t endpoint,uint64_t iova,
                        uint64_t bytes,Direction direction) {
    ServiceLock::Guard guard(serviceLock);
    return authority.permits(h,owner,endpoint,iova,bytes,direction);
}
bool revoke_vtd_requester(Handle h) { ServiceLock::Guard guard(serviceLock); return authority.revoke(h); }
} }
