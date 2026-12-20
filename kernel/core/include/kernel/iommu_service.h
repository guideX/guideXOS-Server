#pragma once
#include <stdint.h>
#include "kernel/dma_policy.h"

namespace kernel {
namespace intel_vtd { void collect_service_routes(); }
namespace iommu_service {
enum class State : uint8_t { Uninitialized, Ready, Failed };
struct Snapshot {
    State state;
    unsigned units, requesters, trustedRoutes, rejectedRoutes;
    unsigned domains, mappings, verifiedHandoffs, verifiedQuiescence;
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
};
bool route_snapshot(unsigned index, RouteRecord& out);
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
enum class Status : uint8_t { Ok, Busy, Uninitialized, Stale, Conflict, Full, Denied };
// Software reservations only. No buffer ownership or DMA permission is granted.
Status reserve_domain(Handle requester, Handle& domain);
Status release_domain(Handle domain);
// Revoke on reset, removal or identity change. Existing domains stay quarantined.
Status retire_requester(Handle requester);
// The policy receives unknown hardware isolation until a qualified producer exists.
dma_policy::Decision authorization(Handle requester);
// Nonblocking. A false return means the snapshot was unavailable.
bool snapshot(Snapshot& out);
Status initialize();
} }
