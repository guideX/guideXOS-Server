#pragma once
#include <stdint.h>

namespace kernel { namespace vtd {
// Legacy, register-based second-stage translation only. The caller must own the
// entire remapping unit and keep all affected requesters fenced during takeover.
struct Registers {
    void* context;
    uint32_t (*read32)(void*, unsigned);
    uint64_t (*read64)(void*, unsigned);
    void (*write32)(void*, unsigned, uint32_t);
    void (*write64)(void*, unsigned, uint64_t);
    unsigned bytes;
};
enum class State { Empty, Starting, Enabled, Uncertain };
class Unit {
    Registers io_{};
    State state_=State::Empty;
    uint64_t root_=0;
    unsigned iotlb_=0;
    unsigned polls_=0;
    bool writeBuffer_=false;
    bool drainRead_=false, drainWrite_=false;
    uint8_t hostBits_=0;
    uint32_t r32(unsigned o) const { return io_.read32(io_.context,o); }
    uint64_t r64(unsigned o) const { return io_.read64(io_.context,o); }
    void w32(unsigned o,uint32_t v) { io_.write32(io_.context,o,v); }
    void w64(unsigned o,uint64_t v) { io_.write64(io_.context,o,v); }
    bool wait32(unsigned o,uint32_t mask,uint32_t value) const {
        for (unsigned i=0;i<polls_;++i) {
            uint32_t v=r32(o);
            if (v!=UINT32_MAX && (v&mask)==value) return true;
        }
        return false;
    }
    bool wait64clear(unsigned o,uint64_t mask,uint64_t& result) const {
        for (unsigned i=0;i<polls_;++i) {
            result=r64(o);
            if (result!=UINT64_MAX && !(result&mask)) return true;
        }
        return false;
    }
    bool flush_writes() {
        if (!writeBuffer_) return true;
        w32(0x18, (state_==State::Enabled ? 1u<<31 : 0u) | (1u<<27));
        return wait32(0x1c,1u<<27,0);
    }
    bool invalidate() {
        uint64_t v=0;
        if (!flush_writes() || !wait64clear(0x28,1ULL<<63,v)) return false;
        w64(0x28,(1ULL<<63)|(1ULL<<61)); // global context invalidation
        if (!wait64clear(0x28,1ULL<<63,v) || ((v>>59)&3)!=1 ||
            !wait64clear(iotlb_,1ULL<<63,v)) return false;
        w64(iotlb_,(1ULL<<63)|(1ULL<<60)|
            (drainRead_ ? 1ULL<<49 : 0)|(drainWrite_ ? 1ULL<<48 : 0));
        return wait64clear(iotlb_,1ULL<<63,v) && ((v>>57)&3)==1;
    }
public:
    State state() const { return state_; }
    uint8_t host_bits() const { return hostBits_; }
    // exclusive must come from a kernel platform ownership decision. Never
    // replace an existing translation or queued-invalidation configuration.
    bool start(Registers io,uint64_t root,uint8_t dmarHostBits,bool exclusive,unsigned polls) {
        if (state_!=State::Empty || !exclusive || !polls || !io.context ||
            !io.read32 || !io.read64 || !io.write32 || !io.write64 || io.bytes<4096 ||
            !root || (root&4095) || dmarHostBits<12 || dmarHostBits>52 ||
            root >= (1ULL<<dmarHostBits)) return false;
        io_=io; polls_=polls;
        uint32_t version=r32(0), status=r32(0x1c);
        uint64_t cap=r64(8), ecap=r64(0x10);
        // Coherent table walks, four-level AGAW, register invalidation, and
        // legacy translation. Refuse active firmware state and unknown reads.
        unsigned iro=unsigned((ecap>>8)&0x3ff)*16;
        unsigned mgaw=unsigned((cap>>16)&63)+1;
        if (version==UINT32_MAX || (version>>4)!=1 || status!=0 ||
            cap==UINT64_MAX || ecap==UINT64_MAX || !(ecap&1) ||
            !(cap&(1ULL<<10)) || mgaw<48 || !iro || iro>io.bytes-16 ||
            (mgaw<64 && (root>>mgaw)) || (cap&7)>6) return false;
        iotlb_=iro+8; hostBits_=dmarHostBits; root_=root;
        writeBuffer_=(cap&(1ULL<<4))!=0;
        drainRead_=(cap&(1ULL<<55))!=0;
        drainWrite_=(cap&(1ULL<<54))!=0;
        state_=State::Starting; // tables must remain pinned after this point
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        w64(0x20,root);
        w32(0x18,1u<<30);
        if (!wait32(0x1c,1u<<30,1u<<30) || r64(0x20)!=root ||
            !invalidate()) { state_=State::Uncertain; return false; }
        w32(0x18,1u<<31);
        if (!wait32(0x1c,1u<<31,1u<<31) || (r32(0x1c)&(1u<<26))) {
            state_=State::Uncertain; return false;
        }
        state_=State::Enabled;
        if (!healthy()) { state_=State::Uncertain; return false; }
        return true;
    }
    bool healthy() const {
        if (state_!=State::Enabled) return false;
        uint32_t status=r32(0x1c), fault=r32(0x34);
        return status!=UINT32_MAX && (status&(1u<<31)) && (status&(1u<<30)) &&
            !(status&(1u<<26)) && fault!=UINT32_MAX && !(fault&0x7f) &&
            r64(0x20)==root_;
    }
    bool synchronize() {
        if (state_!=State::Enabled) return false;
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        if (!healthy() || !invalidate() || !healthy()) {
            state_=State::Uncertain; return false;
        }
        return true;
    }
    // Register invalidation here is global. The caller must revalidate
    // exclusive ownership of the entire unit immediately before this call.
    // Both drain capabilities are required for independent DMA drain evidence.
    bool drain_exclusive(bool allRequestersFenced) {
        if (!allRequestersFenced || !drainRead_ || !drainWrite_) return false;
        return synchronize();
    }
    uint32_t fault_status() const { return state_==State::Empty ? UINT32_MAX : r32(0x34); }
    // Only an independently fenced unit may be disabled. On timeout the
    // caller must retain all tables and backing.
    bool disable(bool allRequestersFenced) {
        if (!allRequestersFenced || state_!=State::Enabled) return false;
        w32(0x18,0);
        if (!wait32(0x1c,1u<<31,0)) { state_=State::Uncertain; return false; }
        state_=State::Uncertain; // root still installed; no implicit reuse
        return true;
    }
};
} }
