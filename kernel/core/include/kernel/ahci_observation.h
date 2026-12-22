#pragma once
#include <stdint.h>

// Pure register interpretation. The production service owns the access adapter.
// Register samples never establish ownership or transaction settlement.
namespace kernel { namespace ahci_observation {
enum class Identity : uint8_t { Unknown, Verified, Invalidated };
enum class Capability : uint8_t { Unknown, Supported, Unsupported };
enum class Firmware : uint8_t { Unknown, BiosOwned, Pending, ReleaseObserved };
enum class Activity : uint8_t { Unknown, Outstanding, NoneObserved };
enum class Engine : uint8_t { Unknown, Running, Stopped };
enum class Quiescence : uint8_t { Unknown, NotQuiesced, CandidateIdle };
struct Access {
    uint32_t pciClass, barLow, generation, currentGeneration;
    uint64_t resourceBase, resourceBytes, mappedBase, mappedBytes;
    bool present, memoryEnabled, mappingVerified;
};
inline bool valid_access(const Access& a) {
    // AHCI ABAR is BAR5, a non-prefetchable 32-bit memory BAR.
    uint64_t base = a.barLow & ~uint32_t(15);
    return a.present && (a.pciClass >> 8) == 0x0106 && (a.pciClass & 255) == 1 &&
        a.generation && a.generation == a.currentGeneration && a.memoryEnabled &&
        !(a.barLow & 15) && base && !(base & 0x3ff) && a.resourceBase == base &&
        a.resourceBytes >= 0x2c && base <= UINT64_MAX - a.resourceBytes &&
        a.mappingVerified && a.mappedBase && a.mappedBytes >= 0x2c &&
        a.mappedBytes <= a.resourceBytes && a.mappedBase <= UINT64_MAX - a.mappedBytes;
}
struct Port {
    uint32_t cmd, ci, sact, tfd, ssts, sctl, is, ie, clb, clbu, fb, fbu;
};
struct Sample {
    Identity identity;
    Capability handoff;
    Firmware firmware;
    Activity activity;
    Engine commandEngine, fisEngine;
    Quiescence quiescence;
    uint32_t cap, ghc, pi, version, cap2, bohc, portsRead;
    bool valid;
};
// Reader supplies aligned, read-only dwords. Bounds are checked before every call.
template<class Reader> bool observe(const Access& a, Reader& reader, Sample& out) {
    out = {};
    if (!valid_access(a)) return false;
    out.identity = Identity::Verified;
    auto read = [&](uint32_t offset, uint32_t& value) {
        return !(offset & 3) && offset <= a.resourceBytes - 4 &&
            offset <= a.mappedBytes - 4 && reader.read32(offset, value);
    };
    if (!read(0, out.cap) || !read(4, out.ghc) || !read(0xc, out.pi) ||
        !read(0x10, out.version)) return false;
    // Recognized AHCI revisions through 1.3.1.
    if (out.version != 0x10000 && out.version != 0x10100 &&
        out.version != 0x10200 && out.version != 0x10300 && out.version != 0x10301) return false;
    if (out.cap == UINT32_MAX || out.ghc == UINT32_MAX || (out.ghc & 1) || !out.pi) return false;
    unsigned ports = (out.cap & 31) + 1, implemented=0;
    for (unsigned i=0;i<32;++i) if (out.pi & (uint32_t(1)<<i)) ++implemented;
    // PI may be sparse. CAP.NP limits the count, not the highest index.
    if (implemented > ports) return false;
    if (out.version >= 0x10200) {
        if (!read(0x24, out.cap2) || out.cap2 == UINT32_MAX) return false;
        out.handoff = (out.cap2 & 1) ? Capability::Supported : Capability::Unsupported;
        if (out.handoff == Capability::Supported) {
            if (!read(0x28, out.bohc) || out.bohc == UINT32_MAX) return false;
            bool bos = out.bohc & 1, oos = out.bohc & 2, busy = out.bohc & 16;
            out.firmware = busy || (bos && oos) ? Firmware::Pending :
                bos ? Firmware::BiosOwned : oos ? Firmware::ReleaseObserved : Firmware::Unknown;
        }
    } else out.handoff = Capability::Unsupported;
    bool active = false, cmd = false, fis = false;
    for (unsigned i=0; i<32; ++i) {
        if (!(out.pi & (uint32_t(1)<<i))) continue;
        uint32_t b=0x100+i*0x80;
        Port p{};
        if (!read(b+0x18,p.cmd) || !read(b+0x38,p.ci) || !read(b+0x34,p.sact) ||
            !read(b+0x20,p.tfd) || !read(b+0x28,p.ssts) || !read(b+0x2c,p.sctl) ||
            !read(b+0x10,p.is) || !read(b+0x14,p.ie) || !read(b,p.clb) ||
            !read(b+8,p.fb)) return false;
        if ((out.cap & (uint32_t(1)<<31)) && (!read(b+4,p.clbu) || !read(b+12,p.fbu))) return false;
        if (p.cmd == UINT32_MAX || p.ci == UINT32_MAX || p.sact == UINT32_MAX ||
            p.tfd == UINT32_MAX || p.ssts == UINT32_MAX || p.sctl == UINT32_MAX) return false;
        uint32_t cmdAgain, ciAgain, activeAgain;
        if (!read(b+0x18,cmdAgain) || !read(b+0x38,ciAgain) || !read(b+0x34,activeAgain) ||
            cmdAgain != p.cmd || ciAgain != p.ci || activeAgain != p.sact) return false;
        active |= (p.ci | p.sact) != 0;
        cmd |= (p.cmd & ((1u<<0)|(1u<<15))) != 0;
        fis |= (p.cmd & ((1u<<4)|(1u<<14))) != 0;
        ++out.portsRead;
    }
    uint32_t cap, ghc, pi, version;
    if (!read(0,cap) || !read(4,ghc) || !read(0xc,pi) || !read(0x10,version) ||
        cap != out.cap || ghc != out.ghc || pi != out.pi || version != out.version) return false;
    if (out.handoff == Capability::Supported) {
        uint32_t bohc;
        if (!read(0x28,bohc) || bohc != out.bohc) return false;
    }
    out.activity=active ? Activity::Outstanding : Activity::NoneObserved;
    out.commandEngine=cmd ? Engine::Running : Engine::Stopped;
    out.fisEngine=fis ? Engine::Running : Engine::Stopped;
    out.quiescence=active || cmd || fis ? Quiescence::NotQuiesced : Quiescence::CandidateIdle;
    out.valid=true;
    return true;
}
} }
