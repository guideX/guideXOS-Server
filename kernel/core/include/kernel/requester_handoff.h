#pragma once
#include <stdint.h>

// Evidence model only. No MMIO, DMA authorization, or firmware ownership transfer.
namespace kernel { namespace requester_handoff {
enum class Capability { Unknown, NoDmaVerified, Dma };
enum class Disposition { Unresolved, NotDmaVerified, QuiescedVerified, ActiveManaged };
enum class Decision { Unexamined, Blocked, Verified };
struct Storage {
    bool kernelResident, ramdiskResident, noDeferredReads, noFutureRequests;
    bool firmwareReleased, ownerVerified, commandsComplete, completionsDrained;
    bool stopRequested, commandStopped, fisStopped, readbackValid, timedOut;
    bool unexpectedAccess;
};
inline bool storage_independent(const Storage& s) {
    return s.kernelResident && s.ramdiskResident && s.noDeferredReads &&
        s.noFutureRequests && s.firmwareReleased && !s.unexpectedAccess;
}
// CI/SACT clear alone cannot establish completion or ownership.
inline bool ahci_quiesced(const Storage& s) {
    return storage_independent(s) && s.ownerVerified && s.commandsComplete &&
        s.completionsDrained && s.stopRequested && s.commandStopped &&
        s.fisStopped && s.readbackValid && !s.timedOut;
}
struct Requester {
    uint16_t rid;
    Capability capability;
    Disposition disposition;
    bool routed, aliasResolved, ownerVerified, drainVerified, managedContextPreserved;
    bool busMaster; // Recorded permission only.
};
struct Scope {
    bool inventoryComplete, scopeVerified, firmwareHandoff, aliasesComplete;
    const uint16_t* expected;
    unsigned expectedCount;
};
inline Decision decide(const Scope& scope, const Requester* devices, unsigned count) {
    if (!scope.inventoryComplete || !scope.scopeVerified || !scope.firmwareHandoff ||
        !scope.aliasesComplete || !scope.expected || !devices || !count ||
        count > 256 || count != scope.expectedCount) return Decision::Blocked;
    for (unsigned i = 0; i < count; ++i) {
        const Requester& d = devices[i];
        if (!d.routed || !d.aliasResolved) return Decision::Blocked;
        unsigned matches = 0;
        for (unsigned j = 0; j < count; ++j) {
            if (scope.expected[j] == d.rid) ++matches;
            if (j != i && devices[j].rid == d.rid) return Decision::Blocked;
        }
        if (matches != 1) return Decision::Blocked;
        if (d.capability == Capability::NoDmaVerified &&
            d.disposition == Disposition::NotDmaVerified) continue;
        if (d.capability != Capability::Dma || !d.ownerVerified) return Decision::Blocked;
        if (d.disposition == Disposition::QuiescedVerified && d.drainVerified) continue;
        // Managed devices require a separate preservation protocol. Exclusive
        // root replacement cannot use this decision while they are active.
        return Decision::Blocked;
    }
    return Decision::Verified;
}
}}
