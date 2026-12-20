#pragma once
#include "include/kernel/iommu_service.h"
#include "include/kernel/iommu_manager.h"
namespace kernel { namespace amd_iommu { void collect_service_routes(); } }

namespace kernel { namespace iommu_service {
// Only the PCI/DMAR discovery implementation may publish a route.
class DiscoveryPublisher {
#if defined(GXOS_IOMMU_HOSTED_TEST)
    friend struct HostedDiscoveryFixture;
#endif
    friend void kernel::intel_vtd::collect_service_routes();
    friend void kernel::amd_iommu::collect_service_routes();
    static void publish(const iommu_manager::UnitIdentity& unit,
                        const iommu_manager::RequesterIdentity& requester,
                        uint16_t effectiveId, RouteType type, bool reservedMemory);
    static void unresolved();
};
} }
