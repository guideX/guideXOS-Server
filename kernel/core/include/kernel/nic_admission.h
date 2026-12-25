#pragma once

#include "kernel/dma_policy.h"

// NIC driver names for the shared DMA policy requester-admission contract.
namespace kernel { namespace nic_admission {
using Mode = dma_policy::requester_admission::Mode;
using Operation = dma_policy::requester_admission::Operation;
using Decision = dma_policy::requester_admission::AdmissionDecision;
using InheritedState = dma_policy::requester_admission::InheritedState;
using Policy = dma_policy::requester_admission::Policy;
using Requester = dma_policy::requester_admission::Requester;

static const uint32_t kMagic = dma_policy::requester_admission::kMagic;
static const uint16_t kVersion = dma_policy::requester_admission::kVersion;
static const uint16_t kIntelVendor = dma_policy::requester_admission::kIntelVendor;
static const uint16_t kE1000DeviceMask = dma_policy::requester_admission::kE1000DeviceMask;
static const uint8_t kAllOperations = dma_policy::requester_admission::kAllOperations;

constexpr inline Policy build_policy() { return dma_policy::requester_admission::build_policy(); }
inline Decision evaluate(const Policy& policy, const Requester& requester, Operation operation)
{ return dma_policy::requester_admission::admit(policy, requester, operation); }
inline const char* operation_name(Operation operation)
{ return dma_policy::requester_admission::operation_name(operation); }
inline const char* decision_name(Decision decision)
{ return dma_policy::requester_admission::admission_name(decision); }
inline const char* inherited_state_name(InheritedState state)
{ return dma_policy::requester_admission::inherited_state_name(state); }
}} // namespace kernel::nic_admission
