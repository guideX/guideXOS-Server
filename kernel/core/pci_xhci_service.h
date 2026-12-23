#pragma once
#include "pci_xhci_owner.h"
namespace kernel { namespace dma_authority {
PciXhciOwner& pci_xhci_owner();
// Platform observation hook for VtdPlatform, bound to the same PCI owner.
bool observe_pci_xhci(void*,uint16_t,uint8_t,uint8_t,uint8_t,Identity&,unsigned&);
// Release PCI authority and the revoked registry handle under the service lock.
bool release_pci_xhci(const Identity&,uint64_t operation,Handle);
// Boot enumeration only. No BAR mapping or device activation occurs here.
bool publish_boot_xhci(const PciXhciOwner::Function&);
// Read-only boot snapshot. Failure leaves unit membership unavailable.
bool publish_boot_vtd_membership();
} }
