#include "kernel/iommu_manager.h"
#include <cstdio>
using namespace kernel::iommu_manager;
using kernel::vtd_image::Access;
using kernel::dma_policy::Decision;
static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { std::printf("FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)
static bool owns(void*, uint64_t p, uint64_t n) { return p >= 0x100000 && p+n <= 0x400000; }
int main() {
    Manager m; Handle u{}, v{}, h{}, d{}, tmp{};
    UnitIdentity a{Provider::IntelVtd,0,0xfed90000,0x1000,48,0};
    UnitIdentity b{Provider::AmdIommu,1,0xfeda0000,0x2000,48,0};
    CHECK(m.register_unit({Provider::IntelVtd,0,1,0x1000,48,0},tmp)==Result::Invalid);
    CHECK(m.register_unit({Provider::IntelVtd,0,0xfed90000,0,48,0},tmp)==Result::Invalid);
    CHECK(m.register_unit(a,u)==Result::Ok); CHECK(m.register_unit(a,tmp)==Result::Duplicate && same(tmp,u));
    UnitIdentity conflict=a; conflict.segment=1;
    CHECK(m.register_unit(conflict,tmp)==Result::Conflict);
    conflict=a; conflict.mmio+=4096;
    CHECK(m.register_unit(conflict,tmp)==Result::Conflict);
    CHECK(m.register_unit(b,v)==Result::Ok); CHECK(m.unit_count()==2);
    CHECK(m.unit(u)->state==UnitState::Discovered && !m.unit(u)->programmingAllowed);
    RequesterIdentity x{0,0,31,2,0x8086,0x2922,0x10601};
    CHECK(m.register_requester(x,u,false,h)==Result::Invalid);
    CHECK(m.register_requester(x,v,true,h)==Result::Invalid);
    auto invalid=x; invalid.device=32;
    CHECK(m.register_requester(invalid,u,true,h)==Result::Invalid);
    CHECK(m.register_requester(x,u,true,h)==Result::Ok);
    CHECK(m.register_requester(x,u,true,tmp)==Result::Duplicate && same(tmp,h));
    invalid=x; invalid.deviceId++;
    CHECK(m.register_requester(invalid,u,true,tmp)==Result::Conflict);
    CHECK(m.authorization(h)!=Decision::Authorized);
    CHECK(m.reserve_domain(h,d)==Result::Denied);
    CHECK(m.register_driver(h,0)==Result::Invalid);
    CHECK(m.register_driver(h,42)==Result::Ok);
    CHECK(m.register_driver(h,42)==Result::Duplicate);
    CHECK(m.register_driver(h,43)==Result::Conflict);
    CHECK(m.authorization(h)!=Decision::Authorized);
    for (unsigned i=0;i<=unsigned(EvidenceKind::KernelAcquired);++i)
        CHECK(m.record_evidence(h,EvidenceKind(i),Source::Fixture,true)==Result::Ok);
    CHECK(m.evidence_count()==8 && m.evidence(0)->valid);
    CHECK(m.authorization(h)!=Decision::Authorized);
    CHECK(m.reserve_domain(h,d)==Result::Ok);
    CHECK(m.reserve_domain(h,tmp)==Result::Conflict);
    CHECK(m.release_requester(h)==Result::Busy);
    CHECK(m.map(d,0x100000,0x800000,4096,Access::ReadWrite,48,owns,nullptr)==Result::Ok);
    CHECK(m.domain(d)->state==DomainState::MappingsPrepared);
    CHECK(m.map(d,0x101000,0x800000,4096,Access::Read,48,owns,nullptr)==Result::Conflict);
    CHECK(m.map(d,0x100000,0x801000,4096,Access::Read,48,owns,nullptr)==Result::Conflict);
    CHECK(m.map(d,0,0x801000,4096,Access::Read,48,owns,nullptr)==Result::Invalid);
    CHECK(m.map(d,0x101000,0x801000,4096,Access(0),48,owns,nullptr)==Result::Invalid);
    CHECK(m.map(d,0x101000,UINT64_MAX-4095,4096,Access::Read,48,owns,nullptr)==Result::Invalid);
    CHECK(m.map(d,0x101000,0x801000,4096,Access::Read,48,nullptr,nullptr)==Result::Invalid);
    CHECK(m.authorization(h)!=Decision::Authorized);
    CHECK(m.release_domain(d)==Result::Ok); CHECK(!m.evidence(0)->valid);
    CHECK(m.release_domain(d)==Result::Stale);
    CHECK(m.map(d,0x101000,0x801000,4096,Access::Read,48,owns,nullptr)==Result::Stale);
    CHECK(m.reserve_domain(h,tmp)==Result::Ok && !same(d,tmp));
    CHECK(m.release_domain(tmp)==Result::Ok); CHECK(m.release_requester(h)==Result::Ok);
    CHECK(m.release_requester(h)==Result::Stale);
    CHECK(m.authorization(h)!=Decision::Authorized);
    CHECK(m.register_requester(x,u,true,tmp)==Result::Ok && !same(h,tmp));
    CHECK(m.register_driver(h,99)==Result::Stale);
    Manager capacity; Handle unit{};
    for (unsigned i=0;i<MaxUnits;++i) {
        UnitIdentity z{Provider::IntelVtd,uint16_t(i),0x10000000ULL+4096*i,0x1000,32+8*i,0};
        CHECK(capacity.register_unit(z,unit)==Result::Ok);
    }
    UnitIdentity extra{Provider::IntelVtd,0,0x20000000,0x3000,0,0};
    CHECK(capacity.register_unit(extra,unit)==Result::Full);
    CHECK(capacity.unit_count()==MaxUnits);
    Manager limits; Handle lu{};
    CHECK(limits.register_unit(a,lu)==Result::Ok);
    Handle handles[MaxRequesters]{};
    for (unsigned i=0;i<MaxRequesters;++i) {
        RequesterIdentity id{0,uint8_t(i),0,0,1,uint16_t(i),0};
        CHECK(limits.register_requester(id,lu,true,handles[i])==Result::Ok);
        if (i<MaxDomains) {
            CHECK(limits.register_driver(handles[i],i+1)==Result::Ok);
            CHECK(limits.reserve_domain(handles[i],tmp)==Result::Ok);
        }
    }
    RequesterIdentity overflow{0,0,1,0,1,1,0};
    CHECK(limits.register_requester(overflow,lu,true,tmp)==Result::Full);
    CHECK(limits.register_driver(handles[MaxDomains],999)==Result::Ok);
    CHECK(limits.reserve_domain(handles[MaxDomains],tmp)==Result::Full);
    for (unsigned i=0;i<MaxEvidence;++i)
        CHECK(limits.record_evidence(handles[0],EvidenceKind::DmaDrained,Source::Fixture,true)==Result::Ok);
    CHECK(limits.record_evidence(handles[0],EvidenceKind::Quiescence,Source::Fixture,true)==Result::Full);
    CHECK(limits.invalidate(handles[0])==Result::Ok);
    CHECK(!limits.evidence(0)->valid && !limits.evidence(MaxEvidence-1)->valid);
    CHECK(limits.authorization(handles[0])!=Decision::Authorized);
    std::printf("IOMMU manager: %u checks passed\n",checks);
}
