#include "kernel/usb_pci_diagnostics.h"
#include <cstdio>
#include <cstdlib>

using namespace kernel::usb_pci_diagnostics;

static unsigned checks = 0;
static void check(bool condition, const char* description)
{
    ++checks;
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", description);
        std::exit(1);
    }
}

int main()
{
    check(classify(0x00) == Controller::Uhci, "UHCI");
    check(classify(0x10) == Controller::Ohci, "OHCI");
    check(classify(0x20) == Controller::Ehci, "EHCI");
    check(classify(0x30) == Controller::Xhci, "xHCI");
    check(classify(0xff) == Controller::Other, "unknown interface");

    Record records[MaxRecords]{};
    unsigned emitted = 0, invalidOffsets = 0, reads = 0;
    auto read = [&](uint8_t b, uint8_t d, uint8_t f, uint8_t offset) -> uint32_t {
        ++reads;
        if (offset != 0 && offset != 4 && offset != 8 && offset != 12) ++invalidOffsets;
        if (b == 0 && d == 1 && f == 0) {
            if (offset == 0) return 0x06ed8086u;
            if (offset == 4) return 0x00000006u;
            if (offset == 8) return 0x0c033001u;
            if (offset == 12) return 0x00800000u;
        }
        if (b == 0 && d == 1 && f == 2) {
            if (offset == 0) return 0x12348086u;
            if (offset == 8) return 0x01060100u; // Storage is never reported as USB.
        }
        if (b == 255 && d == 31 && f == 0) {
            if (offset == 0) return 0x56781234u;
            if (offset == 8) return 0x0c032000u;
            if (offset == 12) return 0;
        }
        return 0xffffffffu;
    };
    auto emit = [&](Record r) { if (emitted < MaxRecords) records[emitted++] = r; };
    Summary s = scan(read, emit);
    check(s.controllers == 2 && s.xhci == 1 && s.reported == 2, "controller totals");
    check(emitted == 2 && records[0].vendor == 0x8086 && records[0].deviceId == 0x06ed,
          "PCI identity");
    check(records[0].command == 6 && records[0].type == Controller::Xhci, "command observation");
    check(records[1].bus == 255 && records[1].type == Controller::Ehci, "last bus");
    check(invalidOffsets == 0 && reads <= 65536u * 4u, "bounded configuration reads");

    emitted = 0;
    auto many = [](uint8_t b, uint8_t d, uint8_t f, uint8_t offset) -> uint32_t {
        if (b != 0 || f != 0 || d >= 20) return 0xffffffffu;
        if (offset == 0) return 0x12348086u;
        if (offset == 8) return 0x0c033000u;
        return 0;
    };
    s = scan(many, emit);
    check(s.controllers == 20 && s.xhci == 20, "all controllers counted");
    check(s.reported == MaxRecords && emitted == MaxRecords, "output capped");
    std::printf("USB PCI diagnostics: %u checks passed\n", checks);
}
