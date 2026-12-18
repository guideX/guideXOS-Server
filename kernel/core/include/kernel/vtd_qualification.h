#pragma once
#include <stdint.h>
#include "kernel/vtd_image.h"

namespace kernel { namespace vtd_qualification {
// Conservative legacy-only qualification. The transport must provide ordered,
// uncached register accesses. No physical MMIO transport is supplied here.
enum class Ownership { Unexamined, FirmwareActive, Conflict, Unsupported, ExclusiveVerified };
struct Requester { uint16_t id; bool identified, routed, busMaster, quiesced; };
struct Inventory {
    bool scopeValid, complete, reservationsResolved, faultsClear, virtualTestAuthorized;
    uint32_t gsts;
    uint64_t rtaddr;
    const Requester* devices;
    unsigned count;
    uint8_t physicalAddressBits; // validated DMAR host address width
};
inline Ownership ownership(const Inventory& v)
{
    if (!v.virtualTestAuthorized) return Ownership::Unsupported;
    if ((v.gsts & (1u << 31)) || v.rtaddr) return Ownership::FirmwareActive;
    // Refuse any preexisting enabled facility, including queued invalidation.
    if (!v.scopeValid || !v.complete || !v.reservationsResolved || !v.faultsClear ||
        v.gsts || !v.devices || !v.count || v.count > 256) return Ownership::Conflict;
    for (unsigned i = 0; i < v.count; ++i) {
        const Requester& d = v.devices[i];
        if (!d.identified || !d.routed || d.busMaster || !d.quiesced) return Ownership::Conflict;
        for (unsigned j = 0; j < i; ++j)
            if (v.devices[j].id == d.id) return Ownership::Conflict;
    }
    return Ownership::ExclusiveVerified;
}

struct Registers {
    virtual uint32_t read32(uint32_t offset) = 0;
    virtual uint64_t read64(uint32_t offset) = 0;
    virtual void write32(uint32_t offset, uint32_t value) = 0;
    virtual void write64(uint32_t offset, uint64_t value) = 0;
    virtual void publish() = 0;
protected:
    ~Registers() = default;
};
enum class Result { Ready, Unsupported, OwnershipDenied, InvalidRoot, Busy, Timeout, StatusMismatch, Fault };
// Qualification bookkeeping only. Isolation evidence must come from a
// separate controlled DMA test for this exact requester and generation.
class Lifecycle {
    uint16_t requester_ = 0;
    uint64_t generation_ = 0;
    bool installed_ = false, invalidated_ = false, isolated_ = false;
    bool quarantined_ = false, quiesced_ = false;
public:
    bool begin(uint16_t requester, uint64_t generation) {
        if (!generation || generation_ || quarantined_) return false;
        requester_ = requester; generation_ = generation; return true;
    }
    void installed(Result result) {
        if (!generation_ || quarantined_) return;
        if (result != Result::Ready) { quarantined_ = true; return; }
        installed_ = invalidated_ = true;
    }
    bool record_isolation(uint16_t requester, uint64_t generation,
                          bool mapped, bool denied, bool faultEvidence) {
        if (!installed_ || !invalidated_ || quarantined_ || requester != requester_ ||
            generation != generation_ || !mapped || !denied || !faultEvidence) return false;
        isolated_ = true; return true;
    }
    bool eligible(uint16_t requester, uint64_t generation) const {
        return installed_ && invalidated_ && isolated_ && !quarantined_ && !quiesced_ &&
            requester == requester_ && generation == generation_;
    }
    bool quiesce(bool deviceStopped) {
        if (!generation_ || !deviceStopped || quarantined_) return false;
        quiesced_ = true; isolated_ = false; return true;
    }
    bool revoke(Result invalidation) {
        if (!quiesced_ || quarantined_) return false;
        if (invalidation != Result::Ready) { quarantined_ = true; return false; }
        installed_ = invalidated_ = false; return true;
    }
    bool releasable() const {
        return generation_ && quiesced_ && !installed_ && !invalidated_ && !quarantined_;
    }
};
// Exclusive-unit, global register invalidation only. The caller must establish
// ownership from a complete live inventory and keep requesters quiesced.
// A successful result is never an isolation proof.
#if defined(GXOS_VTD_HOSTED_MODEL) || (defined(GXOS_INPUT3D_VTD_VIRTUAL_TEST) && GXOS_INPUT3D_VTD_VIRTUAL_TEST == 1)
inline Result install(Registers& r, const Inventory& inventory, uint64_t cap,
                      uint64_t ecap, uint64_t root, unsigned pollLimit)
{
    if (ownership(inventory) != Ownership::ExclusiveVerified) return Result::OwnershipDenied;
    const unsigned iro = unsigned((ecap >> 8) & 0x3ff) * 16;
    const unsigned hostBits = inventory.physicalAddressBits;
    const unsigned maxGuestBits = unsigned((cap >> 16) & 0x3f) + 1;
    if (!pollLimit || !(cap & (1ULL << 10)) || !iro || iro > 0xff0 ||
        maxGuestBits < 48 || hostBits < 12 || hostBits > 52) return Result::Unsupported;
    const unsigned major = (r.read32(0x00) >> 4) & 0xf;
    if (!major || major > 5) return Result::Unsupported;
    if (!root || !vtd_image::physical_span(root, 4096, uint8_t(hostBits))) return Result::InvalidRoot;
    // Recheck live state before the first write. QIES, TES and all other
    // enabled facilities must be clear. CCMD and IOTLB must be idle.
    if (r.read32(0x1c) || r.read64(0x20) || r.read32(0x34)) return Result::OwnershipDenied;
    if ((r.read64(0x28) >> 63) || (r.read64(iro + 8) >> 63)) return Result::Busy;
    auto wait32 = [&](uint32_t offset, uint32_t mask) {
        for (unsigned i = 0; i < pollLimit; ++i)
            if ((r.read32(offset) & mask) == mask) return true;
        return false;
    };
    auto complete = [&](uint32_t offset, unsigned shift, unsigned expected) {
        for (unsigned i = 0; i < pollLimit; ++i) {
            const uint64_t value = r.read64(offset);
            if (!(value >> 63)) return unsigned((value >> shift) & 3) == expected
                ? Result::Ready : Result::StatusMismatch;
        }
        return Result::Timeout;
    };
    r.publish();
    if (cap & (1ULL << 4)) {
        r.write32(0x18, 1u << 27);
        bool flushed = false;
        for (unsigned i = 0; i < pollLimit; ++i)
            if (!(r.read32(0x1c) & (1u << 27))) { flushed = true; break; }
        if (!flushed) return Result::Timeout;
    }
    r.write64(0x20, root); // legacy TTM = 0
    r.write32(0x18, 1u << 30);
    if (!wait32(0x1c, 1u << 30)) return Result::Timeout;
    if (r.read64(0x20) != root) return Result::StatusMismatch;
    r.write64(0x28, (1ULL << 63) | (1ULL << 61));
    Result result = complete(0x28, 59, 1);
    if (result != Result::Ready) return result;
    // Request supported read/write drains. Global invalidation is permitted
    // only because every requester on this unit was accounted for.
    const uint64_t drains = cap & (3ULL << 54);
    r.write64(iro + 8, (1ULL << 63) | (1ULL << 60) | (drains << 1));
    result = complete(iro + 8, 57, 1);
    if (result != Result::Ready) return result;
    if (r.read32(0x34)) return Result::Fault;
    r.write32(0x18, 1u << 31);
    if (!wait32(0x1c, 1u << 31)) return Result::Timeout;
    if (r.read32(0x34)) return Result::Fault;
    return Result::Ready; // enabled, still unverified for DMA authorization
}
#endif
} }
