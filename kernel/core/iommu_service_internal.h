#pragma once
#include "include/kernel/iommu_service.h"
#include "include/kernel/iommu_manager.h"
#include "include/kernel/intel_dmar.h"
namespace kernel { namespace amd_iommu { void collect_service_routes(); } }

namespace kernel { namespace iommu_service {
// Private observations returned by the PCI and ACPI discovery implementations.
struct PciProof {
    iommu_manager::RequesterIdentity identity;
    iommu_manager::UnitIdentity unit;
    intel_dmar::PciPath path;
    intel_dmar::PciPath aliasPath;
    uint32_t bridgeIdentity[intel_dmar::MAX_SCOPE_PATH], bridgeBuses[intel_dmar::MAX_SCOPE_PATH];
    uint32_t aliasBridgeIdentity[intel_dmar::MAX_SCOPE_PATH], aliasBridgeBuses[intel_dmar::MAX_SCOPE_PATH];
    uint32_t aliasIdentity;
    uint16_t effectiveId, command;
    uint8_t header;
    RouteType type;
    bool reservedMemory;
};
} }
namespace kernel { namespace intel_vtd {
bool read_service_pci(uint16_t segment, uint8_t bus, uint8_t device, uint8_t function,
                      iommu_service::PciProof& out);
bool observe_service_route(const iommu_manager::RequesterIdentity&, iommu_service::PciProof&);
} namespace amd_iommu {
bool observe_service_route(const iommu_manager::RequesterIdentity&, iommu_service::PciProof&);
} }

namespace kernel { namespace iommu_service {
// Only the PCI/DMAR discovery implementation may publish a route.
class DiscoveryPublisher {
#if defined(GXOS_IOMMU_HOSTED_TEST)
    friend struct HostedDiscoveryFixture;
    static void set_test_probe(bool (*)(const iommu_manager::RequesterIdentity&, PciProof&));
    static void initialize_test_pool();
#endif
    friend void kernel::intel_vtd::collect_service_routes();
    friend void kernel::amd_iommu::collect_service_routes();
    static void publish(const iommu_manager::UnitIdentity& unit,
                        const iommu_manager::RequesterIdentity& requester,
                        uint16_t effectiveId, RouteType type, bool reservedMemory);
    static void unresolved();
};
// BootInfo handoff only. The backing span is fixed inside the kernel service.
void initialize_buffer_pool(uint64_t physicalBase, const dma_memory::MemoryMapView& map);
// Called once at boot after PCI discovery, with the validated inline BootInfo section.
void load_pci_resources(const uint8_t* section,uint32_t capacity,const dma_memory::MemoryMapView& map);
} }
