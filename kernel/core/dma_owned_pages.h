#pragma once
#include "dma_authority_internal.h"

namespace kernel { namespace dma_authority {
// Serialized kernel allocator ledger. The kernel supplies a permanently owned,
// contiguous image span. This ledger never establishes hardware permissions.
class OwnedPages {
    static constexpr unsigned Pages=16, Records=16;
    struct Record {
        uint64_t owner, endpoint;
        unsigned first, count;
        uint32_t generation;
        Direction direction;
        bool live, pinned, quarantined;
    };
    Record records_[Records]{};
    uint64_t base_=0;
    uint32_t used_=0;
public:
    struct Token { unsigned slot; uint32_t generation; };
    bool initialize(uint64_t base) {
        if (base_ || !base || (base & 4095) || base>UINT64_MAX-Pages*4096ULL) return false;
        base_=base; return true;
    }
    bool allocate(uint64_t owner, uint64_t endpoint, uint64_t bytes, Direction direction,
                  Token& token, uint64_t& physical) {
        const unsigned flags=unsigned(direction);
        if (!base_ || !owner || !endpoint || !bytes || (bytes & 4095) ||
            bytes>Pages*4096ULL || flags<1 || flags>3) return false;
        unsigned slot=0;
        while (slot<Records && (records_[slot].live || records_[slot].generation==UINT32_MAX)) ++slot;
        if (slot==Records) return false;
        const unsigned count=unsigned(bytes/4096);
        for (unsigned first=0; first+count<=Pages; ++first) {
            const uint32_t mask=((uint32_t(1)<<count)-1u)<<first;
            if (used_ & mask) continue;
            const uint32_t generation=records_[slot].generation+1;
            records_[slot]={owner,endpoint,first,count,generation,direction,true,false,false};
            used_|=mask; token={slot,generation}; physical=base_+first*4096ULL; return true;
        }
        return false;
    }
private:
    Record* get(Token t) {
        if (t.slot>=Records || !t.generation) return nullptr;
        Record& r=records_[t.slot];
        return r.live && r.generation==t.generation ? &r : nullptr;
    }
public:
    // A mapping must cover exactly its allocation. One pin per allocation
    // prevents aliases and keeps release independent of caller-supplied pointers.
    bool pin(Token t, const Buffer& b) {
        Record* r=get(t);
        if (!r || r->pinned || r->quarantined || b.owner!=r->owner ||
            b.endpoint!=r->endpoint || b.direction!=r->direction ||
            b.physical!=base_+r->first*4096ULL || b.bytes!=r->count*4096ULL) return false;
        r->pinned=true; return true;
    }
    bool pin(const Buffer& b, Token& token) {
        for (unsigned i=0;i<Records;++i) {
            Token candidate{i,records_[i].generation};
            if (pin(candidate,b)) { token=candidate; return true; }
        }
        return false;
    }
    bool pinned(const Buffer& b, Token& token) const {
        for (unsigned i=0;i<Records;++i) {
            const Record& r=records_[i];
            if (r.live && r.pinned && b.owner==r.owner && b.endpoint==r.endpoint &&
                b.direction==r.direction && b.physical==base_+r.first*4096ULL &&
                b.bytes==r.count*4096ULL) {
                token={i,r.generation}; return true;
            }
        }
        return false;
    }
    // Called only after the backend confirms removal and invalidation.
    bool unpin_after_invalidation(Token t) {
        Record* r=get(t);
        if (!r || !r->pinned || r->quarantined) return false;
        r->pinned=false; return true;
    }
    bool quarantine(Token t) {
        Record* r=get(t);
        if (!r) return false;
        r->quarantined=true; return true;
    }
    bool release(Token t) {
        Record* r=get(t);
        if (!r || r->pinned || r->quarantined) return false;
        used_ &= ~(((uint32_t(1)<<r->count)-1u)<<r->first);
        r->live=false; return true;
    }
};
} }
