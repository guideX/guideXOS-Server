#pragma once
#include <stdint.h>

// Internal transcript requirements for a future qualified AHCI owner.
// Assessment only checks completeness. It cannot authenticate a transcript,
// publish evidence, change ownership or authorize DMA.
namespace kernel { namespace iommu_ahci_contract {
struct PortSample {
    uint32_t command, commandIssue, sataActive;
    uint32_t ledgerOutstanding;
    uint64_t commandListAllocation, fisAllocation;
};
struct Transcript {
    uint32_t requesterSlot, deviceGeneration, ownerRegistration;
    uint32_t capabilities2, biosOsHandoff, implementedPorts;
    uint64_t ownershipSequence, submissionsClosedSequence, drainSequence, sampleSequence;
    PortSample ports[32];
};
struct Assessment { bool ownershipCandidate, quiescenceCandidate; };
inline Assessment assess(const Transcript& t, uint32_t slot, uint32_t generation) {
    if (!generation || t.requesterSlot != slot || t.deviceGeneration != generation ||
        !t.ownerRegistration || !t.implementedPorts) return {};
    // This contract covers the AHCI BIOS/OS handoff capability only.
    // A platform without it needs a separately qualified transfer procedure.
    bool ownership=(t.capabilities2 & 1u) && (t.biosOsHandoff & 2u) &&
        !(t.biosOsHandoff & (1u | 16u)) && t.ownershipSequence;
    if (!t.submissionsClosedSequence ||
        t.drainSequence < t.submissionsClosedSequence || t.sampleSequence < t.drainSequence)
        return {ownership,false};
    for (unsigned i=0;i<32;++i) {
        if (!(t.implementedPorts & (uint32_t(1)<<i))) continue;
        const auto& p=t.ports[i];
        // ST, FRE, FR and CR must all be clear after the owner's drain.
        if ((p.command & ((1u<<0)|(1u<<4)|(1u<<14)|(1u<<15))) ||
            p.commandIssue || p.sataActive || p.ledgerOutstanding ||
            !p.commandListAllocation || !p.fisAllocation)
            return {ownership,false};
    }
    return {ownership,true};
}
} }
