#include "iommu_service_internal.h"

namespace kernel { namespace iommu_service {
namespace {
// Constant-initialized, kernel-lifetime storage. Never place Manager on a stack.
alignas(64) iommu_manager::Manager manager;
unsigned lockWord = 0;
State state = State::Uninitialized;
unsigned rejected = 0;
RouteRecord routes[iommu_manager::MaxRequesters]{};
Observation observations[iommu_manager::MaxEvidence]{};

// One attempt only. IRQ and interrupted callers cannot deadlock on this lock.
// No callbacks, allocation, polling or hardware access occur under the lock.
struct Guard {
    bool held;
    Guard() : held(__atomic_exchange_n(&lockWord, 1u, __ATOMIC_ACQUIRE) == 0u) {}
    ~Guard() { if (held) __atomic_store_n(&lockWord, 0u, __ATOMIC_RELEASE); }
};
}

Status initialize()
{
    Guard guard;
    if (!guard.held) return Status::Busy;
    if (state == State::Ready) return Status::Ok;
    if (state != State::Uninitialized) return Status::Denied;
    state = State::Ready;
    return Status::Ok;
}

void DiscoveryPublisher::unresolved()
{
    Guard guard;
    if (guard.held && state == State::Ready && rejected != UINT32_MAX) ++rejected;
}

void DiscoveryPublisher::publish(const iommu_manager::UnitIdentity& unit,
                                 const iommu_manager::RequesterIdentity& requester,
                                 uint16_t effectiveId, RouteType type, bool reservedMemory)
{
    Guard guard;
    if (!guard.held || state != State::Ready) return;
    iommu_manager::Handle u{}, r{};
    auto result = manager.register_unit(unit, u);
    if (result == iommu_manager::Result::Ok || result == iommu_manager::Result::Duplicate) {
        // The publisher has independently resolved the live PCI path against DMAR.
        result = manager.register_requester(requester, u, true, r);
        if (result == iommu_manager::Result::Ok) {
            routes[r.slot] = {requester.segment,
                uint16_t((unsigned(requester.bus) << 8) | (unsigned(requester.device) << 3) | requester.function),
                effectiveId, requester.vendor, requester.deviceId, requester.pciClass,
                r.generation, unit.tableOffset, unit.mmio, type, reservedMemory, true};
            return;
        }
        if (result == iommu_manager::Result::Duplicate) return;
    }
    if (rejected != UINT32_MAX) ++rejected;
}

bool route_snapshot(unsigned index, RouteRecord& out)
{
    Guard guard;
    if (!guard.held || state != State::Ready || index >= manager.requester_count() ||
        !routes[index].bootObservation) return false;
    out = routes[index];
    return true;
}

bool report_observation(const Observation& observation)
{
    using namespace iommu_manager;
    Guard guard;
    if (!guard.held || state != State::Ready ||
        unsigned(observation.kind) > unsigned(ObservationKind::EngineQuiesced) ||
        !observation.observationSequence) return false;
    iommu_manager::Handle h{observation.requesterSlot, observation.deviceGeneration};
    if (!manager.requester(h)) return false;
    static const EvidenceKind kinds[] = {
        EvidenceKind::FirmwareServicesEnded, EvidenceKind::FirmwareReleased,
        EvidenceKind::DeviceHandoff, EvidenceKind::DeviceHandoff,
        EvidenceKind::KernelAcquired, EvidenceKind::DmaDrained, EvidenceKind::Quiescence
    };
    unsigned index = manager.evidence_count();
    // Source and method are claims only. No observation advances ownership.
    if (manager.record_evidence(h, kinds[unsigned(observation.kind)], Source::Driver,
                                false) != Result::Ok) return false;
    observations[index] = observation;
    return true;
}

static Status translate(iommu_manager::Result r)
{
    using R = iommu_manager::Result;
    switch (r) {
        case R::Ok: return Status::Ok;
        case R::Stale: return Status::Stale;
        case R::Conflict: case R::Duplicate: return Status::Conflict;
        case R::Full: return Status::Full;
        default: return Status::Denied;
    }
}

Status reserve_domain(Handle requester, Handle& domain)
{
    Guard guard;
    if (!guard.held) return Status::Busy;
    if (state != State::Ready) return Status::Uninitialized;
    iommu_manager::Handle d{};
    auto result = manager.reserve_prepared_domain({requester.slot, requester.generation}, d);
    if (result == iommu_manager::Result::Ok) domain = {d.slot, d.generation};
    return translate(result);
}

Status release_domain(Handle domain)
{
    Guard guard;
    if (!guard.held) return Status::Busy;
    if (state != State::Ready) return Status::Uninitialized;
    return translate(manager.release_domain({domain.slot, domain.generation}));
}

Status retire_requester(Handle requester)
{
    Guard guard;
    if (!guard.held) return Status::Busy;
    if (state != State::Ready) return Status::Uninitialized;
    auto result = manager.retire_requester({requester.slot, requester.generation});
    if (result == iommu_manager::Result::Ok) routes[requester.slot].bootObservation = false;
    return translate(result);
}

dma_policy::Decision authorization(Handle requester)
{
    Guard guard;
    if (guard.held && state == State::Ready)
        return manager.authorization({requester.slot, requester.generation});
    dma_policy::Evidence unknown{};
    unknown.isolation = dma_policy::Isolation::Unknown;
    return dma_policy::evaluate(unknown);
}

bool snapshot(Snapshot& out)
{
    Guard guard;
    if (!guard.held) return false;
    out = {};
    out.state = state;
    out.units = manager.unit_count();
    out.requesters = manager.active_requesters();
    out.trustedRoutes = out.requesters;
    out.rejectedRoutes = rejected;
    out.domains = manager.active_domains();
    out.mappings = manager.active_mappings();
    return true;
}
} }
