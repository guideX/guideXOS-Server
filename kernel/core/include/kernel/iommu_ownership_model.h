#pragma once
#include <stdint.h>

// Hosted evidence contract. No hardware access or live DMA authorization.
namespace kernel { namespace iommu_ownership {
enum class Owner { Unknown, Firmware, Kernel };
enum class Activity { Unknown, Active, Quiesced };
enum class State { Discovered, Routed, Owned, Domain, Mapped, Authorized,
                   Active, Quiescing, Quiesced, Revoked, Released, Faulted };
struct Unit { uint16_t segment; uint64_t base; };
inline bool same(Unit a, Unit b) { return a.segment == b.segment && a.base == b.base; }
struct Handoff {
    bool scopeComplete, aliasesResolved, firmwareReleased, mappingsPreservedOrDrained;
    bool translationStateKnown, synchronizationReady;
};
struct Mapping {
    bool ownedMemory, addressable, permissionsVerified, isolated, invalidationComplete;
};
struct Entry {
    Unit unit;
    uint16_t rid;
    uint64_t generation;
    Owner owner;
    Activity activity;
    State state;
    bool routeVerified, aliasVerified;
};
struct Snapshot {
    unsigned discovered, accounted, active, activityUnknown, firmware, kernel, ownerUnknown;
    bool globalRecorded, unitFaulted;
};
class Registry {
    Entry entries_[256]{};
    unsigned count_ = 0;
    Unit units_[16]{};
    bool controlled_[16]{};
    bool faulted_[16]{};
    unsigned unitCount_ = 0;
    uint64_t next_ = 1;
    int unit_index(Unit u) const {
        for (unsigned i=0;i<unitCount_;++i) if (same(units_[i],u)) return int(i);
        return -1;
    }
    Entry* find(Unit u, uint16_t rid, uint64_t generation) {
        for (unsigned i=0;i<count_;++i)
            if (same(entries_[i].unit,u) && entries_[i].rid==rid &&
                entries_[i].generation==generation && entries_[i].state!=State::Released)
                return &entries_[i];
        return nullptr;
    }
public:
    // Read-only diagnostic projection of model evidence for one unit.
    Snapshot snapshot(Unit u) const {
        Snapshot s{};
        int index=unit_index(u);
        if (index<0) return s;
        s.globalRecorded=controlled_[index];
        s.unitFaulted=faulted_[index];
        for (unsigned i=0;i<count_;++i) {
            const Entry& e=entries_[i];
            if (!same(e.unit,u) || e.state==State::Released) continue;
            ++s.discovered;
            if (e.routeVerified && e.aliasVerified) ++s.accounted;
            if (e.activity==Activity::Active) ++s.active;
            if (e.activity==Activity::Unknown) ++s.activityUnknown;
            if (e.owner==Owner::Firmware) ++s.firmware;
            else if (e.owner==Owner::Kernel) ++s.kernel;
            else ++s.ownerUnknown;
        }
        return s;
    }
    bool add_unit(Unit u) {
        if (!u.base || (u.base & 4095) || unit_index(u)>=0 || unitCount_==16) return false;
        units_[unitCount_++]=u; return true;
    }
    uint64_t discover(Unit u, uint16_t rid, bool route, bool alias) {
        int index=unit_index(u);
        if (index<0 || !route || !alias || !next_) return 0;
        // A changed inventory invalidates prior global ownership evidence.
        if (controlled_[index] || faulted_[index]) return 0;
        for (unsigned i=0;i<count_;++i)
            if (entries_[i].unit.segment==u.segment && entries_[i].rid==rid &&
                entries_[i].state!=State::Released) return 0;
        if (count_==256) return 0;
        uint64_t g=next_++;
        entries_[count_++]={u,rid,g,Owner::Unknown,Activity::Unknown,State::Routed,route,alias};
        return g;
    }
    bool observe(Unit u,uint16_t rid,uint64_t g,Owner owner,Activity activity) {
        Entry* e=find(u,rid,g);
        if (!e || e->state!=State::Routed || e->owner!=Owner::Unknown) return false;
        e->owner=owner; e->activity=activity;
        if (owner==Owner::Kernel) e->state=State::Owned;
        return true;
    }
    bool transfer(Unit u,uint16_t rid,uint64_t g,bool firmwareReleased,bool drained) {
        Entry* e=find(u,rid,g);
        if (!e || e->state!=State::Routed || e->owner!=Owner::Firmware ||
            !firmwareReleased || !drained) return false;
        e->owner=Owner::Kernel; e->activity=Activity::Quiesced; e->state=State::Owned;
        return true;
    }
    // Evidence must come from a future trusted inventory and handoff producer.
    // This records a model decision only and never programs a root.
    bool record_global(Unit u,const Handoff& h,unsigned expected) {
        int index=unit_index(u);
        if (index<0 || controlled_[index] || faulted_[index] || !expected || !h.scopeComplete ||
            !h.aliasesResolved || !h.firmwareReleased || !h.mappingsPreservedOrDrained ||
            !h.translationStateKnown || !h.synchronizationReady) return false;
        unsigned n=0;
        for (unsigned i=0;i<count_;++i) {
            const Entry& e=entries_[i];
            if (!same(e.unit,u) || e.state==State::Released) continue;
            ++n;
            if (e.owner!=Owner::Kernel || e.activity==Activity::Unknown ||
                e.state!=State::Owned) return false;
            // Active devices need a separately verified preservation protocol.
            if (e.activity==Activity::Active && !h.mappingsPreservedOrDrained) return false;
        }
        if (n!=expected) return false;
        controlled_[index]=true; return true;
    }
    bool associate(Unit u,uint16_t rid,uint64_t g) {
        Entry* e=find(u,rid,g); int index=unit_index(u);
        if (!e || index<0 || !controlled_[index] || e->state!=State::Owned) return false;
        e->state=State::Domain; return true;
    }
    bool map(Unit u,uint16_t rid,uint64_t g,const Mapping& m) {
        Entry* e=find(u,rid,g);
        if (!e || e->state!=State::Domain || !m.ownedMemory || !m.addressable ||
            !m.permissionsVerified || !m.isolated || !m.invalidationComplete) return false;
        e->state=State::Mapped; return true;
    }
    bool authorize(Unit u,uint16_t rid,uint64_t g) {
        Entry* e=find(u,rid,g); int index=unit_index(u);
        if (!e || index<0 || !controlled_[index] || e->owner!=Owner::Kernel ||
            e->state!=State::Mapped || e->activity!=Activity::Quiesced) return false;
        e->state=State::Authorized; return true;
    }
    bool start(Unit u,uint16_t rid,uint64_t g) {
        Entry* e=find(u,rid,g); int index=unit_index(u);
        if (!e || index<0 || !controlled_[index] || e->state!=State::Authorized) return false;
        e->state=State::Active; e->activity=Activity::Active; return true;
    }
    bool quiescing(Unit u,uint16_t rid,uint64_t g) {
        Entry* e=find(u,rid,g);
        if (!e || (e->state!=State::Active && e->state!=State::Authorized)) return false;
        e->state=State::Quiescing; return true;
    }
    bool drained(Unit u,uint16_t rid,uint64_t g,bool verified) {
        Entry* e=find(u,rid,g);
        if (!e || e->state!=State::Quiescing) return false;
        if (!verified) { fault_unit(u); e->state=State::Faulted; return false; }
        e->activity=Activity::Quiesced; e->state=State::Quiesced; return true;
    }
    bool revoke(Unit u,uint16_t rid,uint64_t g,bool invalidated) {
        Entry* e=find(u,rid,g);
        if (!e || e->state!=State::Quiesced) return false;
        if (!invalidated) { fault_unit(u); e->state=State::Faulted; return false; }
        e->state=State::Revoked; return true;
    }
    bool release(Unit u,uint16_t rid,uint64_t g) {
        Entry* e=find(u,rid,g);
        if (!e || e->state!=State::Revoked) return false;
        e->state=State::Released; return true;
    }
private:
    void fault_unit(Unit u) {
        int index=unit_index(u);
        if (index>=0) { controlled_[index]=false; faulted_[index]=true; }
    }
};
} }
