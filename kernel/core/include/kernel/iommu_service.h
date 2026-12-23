#pragma once
#include <stdint.h>
#include "kernel/dma_policy.h"
#include "kernel/dma_memory.h"
#include "kernel/vtd_image.h"
#include "kernel/ahci_observation.h"

namespace kernel {
namespace intel_vtd { void collect_service_routes(); }
namespace iommu_service {
enum class State : uint8_t { Uninitialized, Ready, Failed };
enum class ChangeReason : uint8_t { PciRescan, Removal, Reset, IdentityChanged,
    TopologyChanged, AcpiChanged, DriverReleased, OwnershipTransfer, DomainReassigned, Reinitialized };
enum class EvidenceState : uint8_t { Unknown, Verified };
enum class Blocker : uint8_t { ServiceUnavailable, NoValidatedRoute, OwnershipAndDrainUnknown,
    HardwareIsolationUnverified };
struct Snapshot {
    State state;
    unsigned units, requesters, trustedRoutes, rejectedRoutes;
    unsigned domains, mappings, verifiedHandoffs, verifiedQuiescence;
    unsigned ownedBuffers, identityRevalidations, identityInvalidations, staleRejections;
    bool bufferPoolReady;
    EvidenceState firmwareHandoff, sataOwner, sataQuiescence, hardwareMapping, translation, isolation;
    Blocker firstBlocker;
    uint32_t changeGeneration;
    ChangeReason lastChange;
};
enum class RouteType : uint8_t { IntelScope, IntelIncludeAll, AmdIvhd };
struct RouteRecord {
    uint16_t segment, requesterId, effectiveRequesterId, vendor, deviceId;
    uint32_t pciClass, deviceGeneration, tableOffset;
    uint64_t remappingRegisterBase;
    RouteType type;
    bool reservedMemoryRequired;
    // Discovery-time observation only. No hardware authorization is implied.
    bool bootObservation;
    uint32_t routeGeneration;
    uint16_t command;
    uint8_t header;
};
bool route_snapshot(unsigned index, RouteRecord& out);
// Informational only. Register evidence remains unknown until a verified PCI
// resource extent is available without BAR sizing writes.
struct AhciSnapshot {
    unsigned controllers;
    unsigned requesterSlot;
    RouteRecord route;
    uint32_t bar;
    ahci_observation::Sample sample;
    uint64_t resourceBase, resourceBytes;
    uint32_t mappingGeneration;
    bool pciVerified, resourceExtentKnown, mappingOwned, mappingRetired, observationValid;
};
void observe_ahci_boot();
bool ahci_snapshot(AhciSnapshot& out);
enum class ObservationKind : uint8_t {
    FirmwareServicesTerminated, FirmwareDeviceState, HandoffRequested,
    HandoffAcknowledged, DriverOwnership, DmaDrained, EngineQuiesced
};
struct Observation {
    unsigned requesterSlot;
    uint32_t deviceGeneration;
    ObservationKind kind;
    uint32_t producerClaim, hardwareState, verificationMethod;
    uint64_t observationSequence;
    // All externally submitted observations are informational.
};
bool report_observation(const Observation& observation);
struct Handle { uint32_t slot, generation; };
struct BufferHandle { uint32_t slot, generation; };
enum class Status : uint8_t { Ok, Busy, Uninitialized, Stale, Conflict, Full, Denied };
// Conservative global invalidation. Call before a lifecycle change. Never grants authority.
void notify_change(ChangeReason reason);
Status revalidate(Handle requester);
// Software reservations only. No buffer ownership or DMA permission is granted.
Status reserve_domain(Handle requester, Handle& domain);
Status release_domain(Handle domain);
// Dedicated kernel-owned backing. These operations prepare software records only.
Status allocate_buffer(Handle domain, uint64_t bytes, uint64_t alignment,
                       vtd_image::Access access, BufferHandle& out);
Status prepare_buffer(BufferHandle buffer, uint64_t iova);
Status unprepare_buffer(BufferHandle buffer);
Status release_buffer(BufferHandle buffer);
// Revoke on reset, removal or identity change. Existing domains stay quarantined.
Status retire_requester(Handle requester);
// The policy receives unknown hardware isolation until a qualified producer exists.
dma_policy::Decision authorization(Handle requester);
// Nonblocking. A false return means the snapshot was unavailable.
bool snapshot(Snapshot& out);
Status initialize();
} }
