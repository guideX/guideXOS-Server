#pragma once

#include <stdint.h>

namespace kernel {
namespace dma_policy {

enum class Check : uint8_t { Unknown, Verified, Invalid };
enum class Isolation : uint8_t { Unknown, Unavailable, Bounded, Verified, Conflict };
enum class Decision : uint8_t {
    NoProtectionContract, Addressability, Ownership, IsolationUnknown,
    RoutingAmbiguous, BusMaster, Authorized
};
enum class Policy : uint8_t { RequireHardwareIsolation };

// Evidence is per requester and allocation generation. Only a mapping
// implementation that verifies effective hardware permissions may produce
// Isolation::Verified. Address translation and PMR observations cannot do so.
struct Evidence {
    Check addressability;
    Check ownership;
    Isolation isolation;
    uint32_t requester;
    uint32_t isolationRequester;
    uint32_t generation;
    uint32_t isolationGeneration;
    bool routingAmbiguous;
    bool busMasterDisabled;
};

inline Decision evaluate(const Evidence& e)
{
    if (e.addressability != Check::Verified) return Decision::Addressability;
    if (e.ownership != Check::Verified) return Decision::Ownership;
    if (e.routingAmbiguous) return Decision::RoutingAmbiguous;
    if (!e.busMasterDisabled) return Decision::BusMaster;
    if (e.isolation == Isolation::Unavailable) return Decision::NoProtectionContract;
    if (e.isolation != Isolation::Verified || e.generation == 0u ||
        e.generation != e.isolationGeneration || e.requester != e.isolationRequester)
        return Decision::IsolationUnknown;
    return Decision::Authorized;
}

inline const char* name(Isolation state)
{
    switch (state) {
        case Isolation::Unavailable: return "UNAVAILABLE";
        case Isolation::Bounded: return "BOUNDED";
        case Isolation::Verified: return "VERIFIED";
        case Isolation::Conflict: return "CONFLICT";
        default: return "UNKNOWN";
    }
}
inline const char* name(Check state)
{
    switch (state) {
        case Check::Verified: return "VERIFIED";
        case Check::Invalid: return "INVALID";
        default: return "UNKNOWN";
    }
}
inline const char* name(Decision decision)
{
    switch (decision) {
        case Decision::Addressability: return "DMA_BLOCKED_WORKSPACE_INVALID";
        case Decision::Ownership: return "DMA_BLOCKED_OWNERSHIP_UNVERIFIED";
        case Decision::RoutingAmbiguous: return "DMA_BLOCKED_ROUTING_AMBIGUOUS";
        case Decision::BusMaster: return "DMA_BLOCKED_BUS_MASTER_STATE";
        case Decision::IsolationUnknown: return "DMA_BLOCKED_IOMMU_UNKNOWN";
        case Decision::Authorized: return "DMA_ACTIVATION_AUTHORIZED";
        default: return "DMA_BLOCKED_NO_PROTECTION_CONTRACT";
    }
}
}
}
