#include "kernel/iommu_ownership_model.h"
#include <cstdio>
using namespace kernel::iommu_ownership;
static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { std::printf("FAIL %d %s\n",__LINE__,#x); return 1; } } while (0)
int main() {
    Registry r;
    Unit a{0,0xfed90000}, b{1,0xfeda0000};
    CHECK(!r.add_unit({0,1}));
    CHECK(r.add_unit(a)); CHECK(!r.add_unit(a)); CHECK(r.add_unit(b));
    CHECK(!r.discover(a,0,false,true)); CHECK(!r.discover(a,0,true,false));
    CHECK(!r.discover({0,0x1000},0,true,true));
    auto x=r.discover(a,0,true,true), y=r.discover(a,0xfa,true,true);
    auto z=r.discover(b,0,true,true);
    CHECK(x && y && z && x!=y);
    auto snap=r.snapshot(a);
    CHECK(snap.discovered==2 && snap.accounted==2 && snap.ownerUnknown==2 && snap.activityUnknown==2);
    CHECK(!r.discover(a,0,true,true));
    CHECK(!r.authorize(a,0,x)); CHECK(!r.associate(a,0,x));
    Handoff h{true,true,true,true,true,true};
    CHECK(!r.record_global(a,h,2));
    CHECK(r.observe(a,0,x,Owner::Kernel,Activity::Quiesced));
    CHECK(r.observe(a,0xfa,y,Owner::Firmware,Activity::Unknown));
    snap=r.snapshot(a); CHECK(snap.firmware==1 && snap.kernel==1 && !snap.globalRecorded);
    CHECK(!r.record_global(a,h,2));
    CHECK(!r.observe(a,0xfa,y,Owner::Kernel,Activity::Quiesced));
    CHECK(!r.transfer(a,0xfa,y,false,true)); CHECK(!r.transfer(a,0xfa,y,true,false));
    CHECK(r.observe(b,0,z,Owner::Kernel,Activity::Quiesced));
    CHECK(!r.record_global(b,{},1)); CHECK(r.record_global(b,h,1));
    CHECK(!r.record_global(a,h,1));
    CHECK(r.transfer(a,0xfa,y,true,true)); CHECK(r.record_global(a,h,2));
    Registry s;
    CHECK(s.add_unit(a));
    auto p=s.discover(a,8,true,true), q=s.discover(a,0xfa,true,true);
    CHECK(s.observe(a,8,p,Owner::Kernel,Activity::Quiesced));
    CHECK(s.observe(a,0xfa,q,Owner::Kernel,Activity::Quiesced));
    bool Handoff::* gates[]={&Handoff::scopeComplete,&Handoff::aliasesResolved,
        &Handoff::firmwareReleased,&Handoff::mappingsPreservedOrDrained,
        &Handoff::translationStateKnown,&Handoff::synchronizationReady};
    for (auto field:gates) { Handoff bad=h; bad.*field=false; CHECK(!s.record_global(a,bad,2)); }
    CHECK(!s.record_global(a,h,3)); CHECK(s.record_global(a,h,2));
    CHECK(!s.record_global(a,h,2)); CHECK(!s.discover(a,9,true,true));
    CHECK(s.associate(a,8,p)); CHECK(!s.associate(a,8,p));
    Mapping m{true,true,true,true,true};
    bool Mapping::* mg[]={&Mapping::ownedMemory,&Mapping::addressable,
        &Mapping::permissionsVerified,&Mapping::isolated,&Mapping::invalidationComplete};
    for(auto field:mg) { Mapping bad=m; bad.*field=false; CHECK(!s.map(a,8,p,bad)); }
    CHECK(!s.map(a,8,p+1,m)); CHECK(s.map(a,8,p,m)); CHECK(s.authorize(a,8,p));
    CHECK(s.start(a,8,p)); CHECK(!s.revoke(a,8,p,true));
    CHECK(s.quiescing(a,8,p)); CHECK(!s.start(a,8,p));
    CHECK(s.drained(a,8,p,true)); CHECK(s.revoke(a,8,p,true)); CHECK(s.release(a,8,p));
    CHECK(!s.authorize(a,8,p)); CHECK(!s.release(a,8,p));
    CHECK(s.associate(a,0xfa,q)); CHECK(s.map(a,0xfa,q,m)); CHECK(s.authorize(a,0xfa,q));
    CHECK(s.quiescing(a,0xfa,q)); CHECK(!s.drained(a,0xfa,q,false));
    CHECK(!s.revoke(a,0xfa,q,true)); CHECK(!s.release(a,0xfa,q));
    Registry t; CHECK(t.add_unit(a));
    auto v=t.discover(a,8,true,true), w=t.discover(a,16,true,true);
    CHECK(t.observe(a,8,v,Owner::Kernel,Activity::Quiesced));
    CHECK(t.observe(a,16,w,Owner::Kernel,Activity::Unknown));
    CHECK(!t.record_global(a,h,2));
    Registry u; CHECK(u.add_unit(a));
    auto k=u.discover(a,8,true,true);
    CHECK(u.observe(a,8,k,Owner::Kernel,Activity::Quiesced));
    CHECK(u.record_global(a,h,1)); CHECK(u.associate(a,8,k)); CHECK(u.map(a,8,k,m));
    CHECK(u.authorize(a,8,k)); CHECK(u.quiescing(a,8,k)); CHECK(u.drained(a,8,k,true));
    CHECK(!u.revoke(a,8,k,false)); CHECK(!u.release(a,8,k));
    CHECK(u.snapshot(a).unitFaulted && !u.snapshot(a).globalRecorded);
    CHECK(!u.record_global(a,h,1));
    std::printf("IOMMU ownership model: %u checks passed\n",checks);
}
