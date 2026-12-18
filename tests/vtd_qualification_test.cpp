#define GXOS_VTD_HOSTED_MODEL 1
#include "kernel/vtd_qualification.h"
#include <cstdio>
using namespace kernel::vtd_qualification;
static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { std::printf("FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)

// Deterministic register model. It does not issue DMA or access MMIO.
struct Model : Registers {
    uint32_t status = 0, faults = 0, version = 0x10;
    uint64_t root = 0, context = 0, iotlb = 0;
    unsigned writes = 0, publications = 0;
    bool timeout = false, mismatch = false, fault = false;
    uint32_t order[16]{};
    uint32_t read32(uint32_t o) override {
        if (o == 0) return version;
        if (o == 0x1c) return status;
        if (o == 0x34) return faults;
        return UINT32_MAX;
    }
    uint64_t read64(uint32_t o) override {
        if (o == 0x20) return root;
        if (o == 0x28) return context;
        if (o == 0x108) return iotlb;
        return UINT64_MAX;
    }
    void record(uint32_t o) { if (writes < 16) order[writes] = o; ++writes; }
    void write32(uint32_t o, uint32_t v) override {
        record(o);
        if (o != 0x18 || timeout) return;
        if (v & (1u << 30)) status |= 1u << 30;
        if (v & (1u << 31)) status |= 1u << 31;
    }
    void write64(uint32_t o, uint64_t v) override {
        record(o);
        if (o == 0x20) root = v;
        if (o == 0x28) context = timeout ? v : (mismatch ? 0 : 1ULL << 59);
        if (o == 0x108) { iotlb = timeout ? v : 1ULL << 57; if (fault) faults = 1; }
    }
    void publish() override { ++publications; }
};
int main()
{
    Requester devices[] = {{0x18, true, true, false, true}, {0x20, true, true, false, true}};
    Inventory inv{true, true, true, true, true, 0, 0, devices, 2, 48};
    const uint64_t cap = (47ULL << 16) | (1ULL << 10) | (3ULL << 54);
    const uint64_t ecap = 0x1000ULL; // IRO = 0x100, IOTLB at 0x108
    // R16 QAC census: segment 0, bus 0, seven BME-enabled functions.
    // Quiescence is deliberately not inferred from a PCI configuration read.
    Requester r16[] = {{0x00, true, true, true, false}, {0x08, true, true, true, false},
                       {0x10, true, true, true, false}, {0x18, true, true, true, false},
                       {0xf8, true, true, true, false}, {0xfa, true, true, true, false},
                       {0xfb, true, true, true, false}};
    Inventory observed{true, true, true, true, true, 0, 0, r16, 7, 48};
    Model refused;
    CHECK(ownership(observed) == Ownership::Conflict);
    CHECK(install(refused, observed, cap, ecap, 0x100000, 8) == Result::OwnershipDenied);
    CHECK(refused.writes == 0 && refused.publications == 0);
    CHECK(ownership(inv) == Ownership::ExclusiveVerified);
    inv.virtualTestAuthorized = false; CHECK(ownership(inv) == Ownership::Unsupported);
    inv.virtualTestAuthorized = true; inv.rtaddr = 0x1000;
    CHECK(ownership(inv) == Ownership::FirmwareActive); inv.rtaddr = 0;
    inv.gsts = 1u << 31; CHECK(ownership(inv) == Ownership::FirmwareActive); inv.gsts = 0;
    inv.scopeValid = false; CHECK(ownership(inv) == Ownership::Conflict); inv.scopeValid = true;
    inv.complete = false; CHECK(ownership(inv) == Ownership::Conflict); inv.complete = true;
    inv.reservationsResolved = false; CHECK(ownership(inv) == Ownership::Conflict); inv.reservationsResolved = true;
    inv.faultsClear = false; CHECK(ownership(inv) == Ownership::Conflict); inv.faultsClear = true;
    devices[1].identified = false; CHECK(ownership(inv) == Ownership::Conflict); devices[1].identified = true;
    devices[1].busMaster = true; CHECK(ownership(inv) == Ownership::Conflict); devices[1].busMaster = false;
    devices[1].quiesced = false; CHECK(ownership(inv) == Ownership::Conflict); devices[1].quiesced = true;
    devices[1].id = devices[0].id; CHECK(ownership(inv) == Ownership::Conflict); devices[1].id = 0x20;
    Model good;
    CHECK(install(good, inv, cap, ecap, 0x100000, 8) == Result::Ready);
    CHECK(good.publications == 1 && good.writes == 5);
    CHECK(good.order[0] == 0x20 && good.order[1] == 0x18 && good.order[2] == 0x28 &&
          good.order[3] == 0x108 && good.order[4] == 0x18);
    CHECK((good.status & (1u << 31)) != 0);
    CHECK(install(good, inv, cap, ecap, 0x100000, 8) == Result::OwnershipDenied);
    Model bad;
    CHECK(install(bad, inv, 0, ecap, 0x100000, 8) == Result::Unsupported);
    inv.physicalAddressBits = 0;
    CHECK(install(bad, inv, cap, ecap, 0x100000, 8) == Result::Unsupported);
    inv.physicalAddressBits = 48;
    CHECK(install(bad, inv, cap, ecap, 0x100001, 8) == Result::InvalidRoot);
    CHECK(install(bad, inv, cap, ecap, 0x100000, 0) == Result::Unsupported);
    bad.version = 0x60; CHECK(install(bad, inv, cap, ecap, 0x100000, 8) == Result::Unsupported);
    CHECK(bad.writes == 0);
    Model timeout; timeout.timeout = true;
    CHECK(install(timeout, inv, cap, ecap, 0x100000, 3) == Result::Timeout);
    Model mismatch; mismatch.mismatch = true;
    CHECK(install(mismatch, inv, cap, ecap, 0x100000, 3) == Result::StatusMismatch);
    CHECK(!(mismatch.status & (1u << 31)));
    Model fault; fault.fault = true;
    CHECK(install(fault, inv, cap, ecap, 0x100000, 3) == Result::Fault);
    CHECK(!(fault.status & (1u << 31)));
    Lifecycle life;
    CHECK(!life.eligible(0x18, 1));
    CHECK(life.begin(0x18, 1));
    CHECK(!life.begin(0x20, 2));
    life.installed(Result::Ready);
    CHECK(!life.eligible(0x18, 1));
    CHECK(!life.record_isolation(0x20, 1, true, true, true));
    CHECK(!life.record_isolation(0x18, 2, true, true, true));
    CHECK(!life.record_isolation(0x18, 1, true, false, true));
    CHECK(!life.record_isolation(0x18, 1, true, true, false));
    CHECK(life.record_isolation(0x18, 1, true, true, true));
    CHECK(life.eligible(0x18, 1));
    CHECK(!life.quiesce(false));
    CHECK(!life.revoke(Result::Ready));
    CHECK(life.quiesce(true) && !life.eligible(0x18, 1));
    CHECK(!life.revoke(Result::Timeout) && !life.releasable());
    CHECK(!life.revoke(Result::Ready));
    Lifecycle clean;
    CHECK(clean.begin(0x18, 2));
    clean.installed(Result::Ready);
    CHECK(clean.quiesce(true) && clean.revoke(Result::Ready) && clean.releasable());
    std::printf("HOSTED_MODEL VT-d qualification: %u checks PASS\n", checks);
}
