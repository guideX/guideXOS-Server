#pragma once

#include <stdint.h>

// PCI configuration observations only. This code has no controller access or
// initialization interface. Legacy configuration mechanism 1 covers segment 0.
namespace kernel { namespace usb_pci_diagnostics {

static constexpr unsigned MaxRecords = 16u;

enum class Controller : uint8_t { Uhci, Ohci, Ehci, Xhci, Other };

struct Record {
    uint8_t bus, device, function;
    uint16_t vendor, deviceId, command;
    uint8_t programmingInterface;
    Controller type;
};

struct Summary {
    unsigned controllers, xhci, reported;
};

inline Controller classify(uint8_t interfaceCode)
{
    switch (interfaceCode) {
        case 0x00: return Controller::Uhci;
        case 0x10: return Controller::Ohci;
        case 0x20: return Controller::Ehci;
        case 0x30: return Controller::Xhci;
        default: return Controller::Other;
    }
}

inline const char* name(Controller type)
{
    switch (type) {
        case Controller::Uhci: return "UHCI";
        case Controller::Ohci: return "OHCI";
        case Controller::Ehci: return "EHCI";
        case Controller::Xhci: return "xHCI";
        default: return "other";
    }
}

// Read must only read configuration dwords. Emit is capped even on machines
// with many controllers. Function zero determines the multifunction bit.
template <typename Read, typename Emit>
Summary scan(Read read, Emit emit)
{
    Summary result{};
    for (unsigned bus = 0; bus < 256u; ++bus) {
        for (unsigned device = 0; device < 32u; ++device) {
            unsigned functions = 1u;
            for (unsigned function = 0; function < functions; ++function) {
                const uint8_t b = static_cast<uint8_t>(bus);
                const uint8_t d = static_cast<uint8_t>(device);
                const uint8_t f = static_cast<uint8_t>(function);
                const uint32_t id = read(b, d, f, 0x00u);
                const uint16_t vendor = static_cast<uint16_t>(id);
                if (vendor == 0xffffu || vendor == 0u) continue;
                if (function == 0u && (read(b, d, f, 0x0cu) & 0x00800000u))
                    functions = 8u;
                const uint32_t classReg = read(b, d, f, 0x08u);
                if ((classReg >> 16u) != 0x0c03u) continue;
                const uint8_t interfaceCode = static_cast<uint8_t>(classReg >> 8u);
                const Controller type = classify(interfaceCode);
                ++result.controllers;
                if (type == Controller::Xhci) ++result.xhci;
                if (result.reported >= MaxRecords) continue;
                const uint16_t command = static_cast<uint16_t>(read(b, d, f, 0x04u));
                emit(Record{b, d, f, vendor, static_cast<uint16_t>(id >> 16u),
                            command, interfaceCode, type});
                ++result.reported;
            }
        }
    }
    return result;
}

} } // namespace kernel::usb_pci_diagnostics

namespace kernel { namespace usb { namespace hci {
// AMD64 implementation. Call once before interrupts and driver startup.
void print_pci_boot_census();
} } }
