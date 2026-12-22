#pragma once
#include "pci_xhci_service.h"
#include "xhci_live_transport.h"

namespace kernel { namespace dma_authority {
// Kernel platform binding. The provider must establish the virtual test
// boundary, firmware handoff provenance, BAR resource ownership and the
// complete DRHD fence. No provider is registered for physical hardware.
struct XhciPlatformBinding {
    void* context;
    bool (*admitted)(void*);
    // Called only after the exclusive PCI claim. The mapping and callback
    // contexts must remain valid for the entire session, including failures.
    bool (*bind)(void*,const Identity&,XhciAccess&,VtdPlatform&,
                 uint64_t& registerBase,uint64_t& registerBytes,uint8_t& hostBits);
};

// Kernel-owned lifetime object. The caller serializes all operations with
// PCI configuration and submissions. Keep this object alive on failure.
class XhciControllerSession {
    XhciPlatformBinding platform_{};
    XhciAccess raw_{};
    Identity id_{};
    uint64_t operation_=0;
    Handle handle_{};
    XhciOwnership ownership_{{},{}};
    XhciDmaWorkspace workspace_;
    XhciLiveTransport transport_{{},workspace_,{},0};
    bool claimed_=false, started_=false;
    static XhciControllerSession& self(void* p) {
        return *static_cast<XhciControllerSession*>(p);
    }
    static bool admitted(void* p);
    static bool current(void* p);
    static bool current_id(void* p,const Identity& id);
    static bool read(void* p,uint32_t o,uint32_t& v);
    static bool write(void* p,uint32_t o,uint32_t v);
    static bool command(void* p,uint16_t& v);
    static bool write_command(void* p,uint16_t v);
    static bool close_submissions(void* p);
    static bool settle(void* p);
    static bool fence(void* p);
    bool abort();
public:
    XhciControllerSession()=default;
    XhciControllerSession(const XhciControllerSession&)=delete;
    XhciControllerSession& operator=(const XhciControllerSession&)=delete;
    bool initialize(const PciXhciOwner::Function&,uint64_t owner,
                    XhciPlatformBinding,unsigned polls);
    XhciLiveTransport* transport() { return started_ ? &transport_ : nullptr; }
    bool close(unsigned polls);
};
} }
