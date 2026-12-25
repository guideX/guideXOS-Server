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

// Software requester admission is separate from the hardware isolation
// decision above. It chooses which driver operations may be entered; it does
// not prove quiescence, firmware release, or DMA isolation.
namespace requester_admission {
static const uint32_t kMagic = 0x4E494341u;
static const uint16_t kVersion = 1u;
static const uint16_t kIntelVendor = 0x8086u;
static const uint16_t kE1000DeviceMask = 0x0007u;
static const uint8_t kAllOperations = 0x3Fu;

enum class Mode : uint8_t { Missing = 0, Restricted = 1, LegacySupportedE1000 = 2 };
enum class Operation : uint8_t {
    ControllerReset = 0, BusMasterEnable = 1, DescriptorProgramming = 2,
    RxTxActivation = 3, InterruptActivation = 4, NetworkTransmit = 5
};
enum class AdmissionDecision : uint8_t {
    Authorized, MissingPolicy, InvalidPolicy, MissingRequester,
    UnsupportedRequester, Restricted
};
enum class InheritedState : uint8_t { Unknown, BusMasterDisabled, BusMasterEnabled };

struct Policy {
    uint32_t magic;
    uint16_t version;
    Mode mode;
    uint16_t vendorId;
    uint16_t deviceMask;
    uint8_t deniedOperations;
};
struct Requester {
    bool present;
    uint8_t bus;
    uint8_t slot;
    uint8_t function;
    uint16_t vendorId;
    uint16_t deviceId;
};

constexpr inline Policy build_policy()
{
#if defined(GXOS_INPUT3D_R17R11_NIC_RESTRICTED) && defined(GXOS_NIC_POLICY_LEGACY_NETWORKING)
#error Select exactly one NIC requester policy.
#elif defined(GXOS_INPUT3D_R17R11_NIC_RESTRICTED)
    return Policy{kMagic, kVersion, Mode::Restricted, kIntelVendor,
                  kE1000DeviceMask, kAllOperations};
#elif defined(GXOS_NIC_POLICY_LEGACY_NETWORKING)
    return Policy{kMagic, kVersion, Mode::LegacySupportedE1000, kIntelVendor,
                  kE1000DeviceMask, 0u};
#else
    return Policy{0u, 0u, Mode::Missing, 0u, 0u, 0u};
#endif
}
inline bool supported_device(uint16_t vendorId, uint16_t deviceId)
{
    return vendorId == kIntelVendor &&
        (deviceId == 0x100Eu || deviceId == 0x10D3u || deviceId == 0x153Au);
}
inline uint8_t operation_bit(Operation operation)
{
    return static_cast<uint8_t>(1u << static_cast<uint8_t>(operation));
}
inline bool valid_policy(const Policy& policy)
{
    if (policy.magic != kMagic || policy.version != kVersion ||
        policy.vendorId != kIntelVendor || policy.deviceMask != kE1000DeviceMask)
        return false;
    if (policy.mode == Mode::Restricted) return policy.deniedOperations == kAllOperations;
    if (policy.mode == Mode::LegacySupportedE1000) return policy.deniedOperations == 0u;
    return false;
}
inline AdmissionDecision admit(const Policy& policy, const Requester& requester,
                               Operation operation)
{
    if (static_cast<uint8_t>(operation) >= 6u) return AdmissionDecision::InvalidPolicy;
    if (policy.mode == Mode::Missing && policy.magic == 0u)
        return AdmissionDecision::MissingPolicy;
    if (!valid_policy(policy)) return AdmissionDecision::InvalidPolicy;
    if (!requester.present || requester.slot >= 32u || requester.function >= 8u)
        return AdmissionDecision::MissingRequester;
    if (!supported_device(requester.vendorId, requester.deviceId))
        return AdmissionDecision::UnsupportedRequester;
    if (policy.mode == Mode::Restricted &&
        (policy.deniedOperations & operation_bit(operation)) != 0u)
        return AdmissionDecision::Restricted;
    if (policy.mode != Mode::LegacySupportedE1000) return AdmissionDecision::InvalidPolicy;
    return AdmissionDecision::Authorized;
}
inline const char* operation_name(Operation operation)
{
    switch (operation) {
        case Operation::ControllerReset: return "controller-reset";
        case Operation::BusMasterEnable: return "bus-master-enable";
        case Operation::DescriptorProgramming: return "descriptor-programming";
        case Operation::RxTxActivation: return "rx-tx-activation";
        case Operation::InterruptActivation: return "interrupt-activation";
        case Operation::NetworkTransmit: return "network-transmit";
    }
    return "invalid-operation";
}
inline const char* admission_name(AdmissionDecision decision)
{
    switch (decision) {
        case AdmissionDecision::Authorized: return "AUTHORIZED";
        case AdmissionDecision::MissingPolicy: return "MISSING_POLICY";
        case AdmissionDecision::InvalidPolicy: return "INVALID_POLICY";
        case AdmissionDecision::MissingRequester: return "MISSING_REQUESTER_IDENTITY";
        case AdmissionDecision::UnsupportedRequester: return "UNSUPPORTED_REQUESTER";
        case AdmissionDecision::Restricted: return "RESTRICTED_POLICY";
    }
    return "INVALID_DECISION";
}
inline const char* inherited_state_name(InheritedState state)
{
    switch (state) {
        case InheritedState::BusMasterDisabled: return "BME_DISABLED";
        case InheritedState::BusMasterEnabled: return "BME_ENABLED";
        default: return "UNKNOWN";
    }
}
}
}
}
