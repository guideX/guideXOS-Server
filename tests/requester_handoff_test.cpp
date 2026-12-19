#include "kernel/requester_handoff.h"
#include <cstdio>
using namespace kernel::requester_handoff;
static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { std::printf("FAIL %d %s\n", __LINE__, #x); return 1; } } while (0)
int main() {
    Storage good{true,true,true,true,true,true,true,true,true,true,true,true,false,false};
    CHECK(storage_independent(good));
    CHECK(ahci_quiesced(good));
    bool Storage::* requirements[] = {&Storage::kernelResident, &Storage::ramdiskResident,
        &Storage::noDeferredReads, &Storage::noFutureRequests, &Storage::firmwareReleased,
        &Storage::ownerVerified, &Storage::commandsComplete, &Storage::completionsDrained,
        &Storage::stopRequested, &Storage::commandStopped, &Storage::fisStopped, &Storage::readbackValid};
    for (auto field : requirements) { Storage s = good; s.*field = false; CHECK(!ahci_quiesced(s)); }
    Storage s = good; s.timedOut = true; CHECK(!ahci_quiesced(s));
    s = good; s.unexpectedAccess = true; CHECK(!storage_independent(s)); CHECK(!ahci_quiesced(s));
    CHECK(ahci_quiesced(good)); // Repeated evaluation has no side effects.
    uint16_t ids[] = {0, 8};
    Scope scope{true,true,true,true,ids,2};
    Requester d[] = {{0,Capability::NoDmaVerified,Disposition::NotDmaVerified,true,true,false,false,false,true},
        {8,Capability::Dma,Disposition::QuiescedVerified,true,true,true,true,false,false}};
    CHECK(decide(scope,d,2) == Decision::Verified);
    bool Scope::* gates[] = {&Scope::inventoryComplete,&Scope::scopeVerified,&Scope::firmwareHandoff,&Scope::aliasesComplete};
    for (auto field : gates) { Scope t = scope; t.*field = false; CHECK(decide(t,d,2) == Decision::Blocked); }
    CHECK(decide(scope,d,1) == Decision::Blocked);
    Requester saved = d[1];
    d[1].capability = Capability::Unknown; CHECK(decide(scope,d,2) == Decision::Blocked);
    d[1] = saved; d[1].disposition = Disposition::ActiveManaged; CHECK(decide(scope,d,2) == Decision::Blocked);
    d[1] = saved; d[1].drainVerified = false; CHECK(decide(scope,d,2) == Decision::Blocked);
    d[1] = saved; d[1].ownerVerified = false; CHECK(decide(scope,d,2) == Decision::Blocked);
    d[1] = saved; d[1].aliasResolved = false; CHECK(decide(scope,d,2) == Decision::Blocked);
    d[1] = saved; d[1].rid = 0; CHECK(decide(scope,d,2) == Decision::Blocked);
    d[1] = saved; d[0].capability = Capability::Dma; CHECK(decide(scope,d,2) == Decision::Blocked);
    std::printf("Requester handoff: %u checks passed\n", checks);
}
