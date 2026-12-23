#pragma once
#include <stdint.h>

namespace kernel { namespace mmio_lifetime {
// Bounded, nonblocking leases. The mapping owner alone performs unmap after
// begin_retire and drained. Tokens never contain a mapped pointer.
struct Token { uint32_t slot, serial, generation; };
enum class State : uint8_t { Empty, Live, Retiring, Quarantined };
struct Slot { uint32_t serial; bool active; };
struct Lifetime {
    unsigned lock;
    State state;
    uint32_t generation, deviceGeneration, resourceGeneration, references;
    Slot slots[8];
    bool take() { return !__atomic_exchange_n(&lock,1u,__ATOMIC_ACQUIRE); }
    void drop() { __atomic_store_n(&lock,0u,__ATOMIC_RELEASE); }
    bool begin(uint32_t map,uint32_t device,uint32_t resource) {
        if (!take()) return false;
        bool ok=state==State::Empty && map>generation && device && resource && !references;
        if (ok) { generation=map; deviceGeneration=device; resourceGeneration=resource; state=State::Live; }
        drop(); return ok;
    }
    bool acquire(uint32_t map,uint32_t device,uint32_t resource,Token& token) {
        token={};
        if (!take()) return false;
        bool ok=false;
        if (state==State::Live && generation==map && deviceGeneration==device &&
            resourceGeneration==resource && references<8) {
            for (unsigned i=0;i<8;++i) if (!slots[i].active && slots[i].serial!=UINT32_MAX) {
                slots[i].active=true; ++slots[i].serial; ++references;
                token={i,slots[i].serial,map}; ok=true; break;
            }
        }
        drop(); return ok;
    }
    bool release(Token token) {
        if (!take()) return false;
        bool ok=token.slot<8 && token.generation==generation && token.serial &&
            slots[token.slot].active && slots[token.slot].serial==token.serial && references;
        if (ok) { slots[token.slot].active=false; --references; }
        drop(); return ok;
    }
    bool begin_retire(uint32_t map) {
        if (!take()) return false;
        bool ok=state==State::Live && generation==map;
        if (ok) state=State::Retiring;
        drop(); return ok;
    }
    bool drained(uint32_t map) {
        if (!take()) return false;
        bool ok=state==State::Retiring && generation==map && !references;
        drop(); return ok;
    }
    bool finish(uint32_t map,bool unmapped) {
        if (!take()) return false;
        bool ok=state==State::Retiring && generation==map && !references;
        if (ok) state=unmapped?State::Empty:State::Quarantined;
        drop(); return ok;
    }
};
} }
