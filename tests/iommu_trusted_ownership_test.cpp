#include "kernel/iommu_service.h"
#include "kernel/iommu_buffer_pool.h"
#include "../kernel/core/iommu_service_internal.h"
#include "../kernel/core/iommu_ahci_contract.h"
#include <atomic>
#include <cstdio>
#include <initializer_list>
#include <thread>

#if !defined(GXOS_IOMMU_HOSTED_TEST)
#error This fixture is for hosted tests only
#endif
static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { std::fprintf(stderr,"failure line %d\n",__LINE__); return 1; } } while (0)

namespace kernel { namespace iommu_service {
struct HostedDiscoveryFixture {
    static std::atomic<unsigned> mode;
    static std::atomic<bool> entered, resume;
    static bool probe(const iommu_manager::RequesterIdentity& id, PciProof& p) {
        if (mode == 4) {
            entered=true;
            while (!resume.load()) std::this_thread::yield();
        }
        if (mode == 1) return false;
        p={};
        p.identity={0,1,2,0,0x1234,0x5678,0x010600};
        if (id.segment || id.bus != 1 || id.device != 2 || id.function) return false;
        if (mode == 2) ++p.identity.deviceId;
        p.unit={iommu_manager::Provider::IntelVtd,0,0x1000,0x2000,48,0};
        p.path.valid=true; p.path.count=1; p.path.entries[0]={1,2,0};
        if (mode == 3) { p.path.count=2; p.path.entries[0]={0,3,0}; p.path.entries[1]={1,2,0}; }
        if (mode == 5) ++p.command;
        if (mode == 6) ++p.unit.tableOffset;
        if (mode == 7) { p.aliasPath.valid=true; p.aliasPath.count=1; p.aliasPath.entries[0]={2,3,0}; }
        p.effectiveId=0x110; p.type=RouteType::IntelScope;
        return true;
    }
    static void setup() { DiscoveryPublisher::set_test_probe(probe); DiscoveryPublisher::initialize_test_pool(); }
    static void publish() {
        DiscoveryPublisher::publish({iommu_manager::Provider::IntelVtd,0,0x1000,0x2000,48,0},
            {0,1,2,0,0x1234,0x5678,0x010600},0x110,RouteType::IntelScope,false);
    }
};
std::atomic<unsigned> HostedDiscoveryFixture::mode{0};
std::atomic<bool> HostedDiscoveryFixture::entered{false}, HostedDiscoveryFixture::resume{false};
} }

int main() {
    using namespace kernel::iommu_service;
    using F=HostedDiscoveryFixture;
    using A=kernel::vtd_image::Access;
    AhciSnapshot ahci{};
    observe_ahci_boot();
    CHECK(!ahci_snapshot(ahci));
    {
        using namespace kernel;
        uint8_t descriptors[80]{};
        auto put=[&](unsigned offset, uint64_t value, unsigned n) {
            for (unsigned i=0;i<n;++i) descriptors[offset+i]=uint8_t(value>>(8*i));
        };
        put(0,2,4); put(8,0x100000,8); put(24,16,8);
        dma_memory::MemoryMapView map{descriptors,1,40};
        CHECK(iommu_buffers::verified_loader_span(map,0x100000,65536));
        CHECK(!iommu_buffers::verified_loader_span(map,0x101000,65536));
        CHECK(!iommu_buffers::verified_loader_span(map,UINT64_MAX-4095,4096));
        put(0,0,4);
        CHECK(!iommu_buffers::verified_loader_span(map,0x100000,4096));
        put(0,2,4); put(32,uint64_t(1)<<63,8);
        CHECK(!iommu_buffers::verified_loader_span(map,0x100000,4096));
        put(32,0,8); put(40,0,4); put(48,0x101000,8); put(64,1,8); map.entryCount=2;
        CHECK(!iommu_buffers::verified_loader_span(map,0x100000,65536));
    }
    {
        using namespace kernel::iommu_ahci_contract;
        Transcript t{};
        t.requesterSlot=0; t.deviceGeneration=1; t.ownerRegistration=7;
        t.capabilities2=1; t.biosOsHandoff=2; t.implementedPorts=1;
        t.ownershipSequence=1; t.submissionsClosedSequence=2; t.drainSequence=3; t.sampleSequence=4;
        t.ports[0]={0,0,0,0,11,12};
        CHECK(assess(t,0,1).ownershipCandidate && assess(t,0,1).quiescenceCandidate);
        CHECK(!assess(t,0,2).ownershipCandidate && !assess(t,0,2).quiescenceCandidate);
        t.ports[0].commandIssue=1;
        CHECK(assess(t,0,1).ownershipCandidate && !assess(t,0,1).quiescenceCandidate);
        t.ports[0].commandIssue=0; t.biosOsHandoff=1;
        CHECK(!assess(t,0,1).ownershipCandidate && assess(t,0,1).quiescenceCandidate);
        t.ports[0].fisAllocation=0;
        CHECK(!assess(t,0,1).quiescenceCandidate);
    }
    CHECK(initialize()==Status::Ok);
    F::setup();
    F::mode=1; F::publish();
    RouteRecord route{};
    CHECK(!route_snapshot(0,route));
    F::mode=2; F::publish();
    CHECK(!route_snapshot(0,route));
    F::mode=0; F::publish();
    CHECK(route_snapshot(0,route));
    Handle r{0,route.deviceGeneration}, d{};
    CHECK(revalidate(r)==Status::Ok);
    CHECK(reserve_domain(r,d)==Status::Ok);
    BufferHandle b{}, b2{};
    CHECK(allocate_buffer(d,0,4096,A::Read,b)==Status::Denied);
    CHECK(allocate_buffer(d,4096,3,A::Read,b)==Status::Denied);
    CHECK(allocate_buffer(d,4096,4096,A(0),b)==Status::Denied);
    CHECK(allocate_buffer(d,65536,65536,A::Read,b)==Status::Ok);
    CHECK(allocate_buffer(d,4096,4096,A::Write,b2)==Status::Denied);
    CHECK(release_domain(d)==Status::Denied);
    CHECK(prepare_buffer(b,UINT64_MAX-4095)==Status::Denied);
    CHECK(prepare_buffer(b,0x100000)==Status::Ok);
    CHECK(prepare_buffer(b,0x200000)==Status::Conflict);
    CHECK(release_buffer(b)==Status::Denied);
    CHECK(unprepare_buffer(b)==Status::Ok);
    CHECK(unprepare_buffer(b)==Status::Denied);
    CHECK(release_buffer(b)==Status::Ok);
    CHECK(release_buffer(b)==Status::Stale);
    CHECK(allocate_buffer(d,4096,4096,A::Write,b2)==Status::Ok);
    CHECK(b2.slot==b.slot && b2.generation!=b.generation);
    CHECK(prepare_buffer(b,0x100000)==Status::Stale);
    CHECK(release_buffer(b2)==Status::Ok);
    CHECK(release_domain(d)==Status::Ok);
    CHECK(release_domain(d)==Status::Stale);
    Observation fake{}; fake.requesterSlot=r.slot; fake.deviceGeneration=r.generation;
    fake.kind=ObservationKind::EngineQuiesced; fake.observationSequence=1;
    CHECK(report_observation(fake));
    Snapshot s{};
    CHECK(snapshot(s) && !s.verifiedHandoffs && !s.verifiedQuiescence && s.bufferPoolReady);
    CHECK(authorization(r)!=kernel::dma_policy::Decision::Authorized);
    F::mode=3;
    CHECK(revalidate(r)==Status::Stale);
    CHECK(!route_snapshot(0,route));
    CHECK(reserve_domain(r,d)==Status::Stale);
    F::mode=0; F::publish();
    CHECK(route_snapshot(1,route));
    Handle next{1,route.deviceGeneration};
    CHECK(reserve_domain(next,d)==Status::Ok);
    CHECK(allocate_buffer(d,4096,4096,A::ReadWrite,b)==Status::Ok);
    CHECK(prepare_buffer(b,0x100000)==Status::Ok);
    notify_change(ChangeReason::Reset);
    CHECK(revalidate(next)==Status::Stale);
    CHECK(prepare_buffer(b,0x200000)==Status::Stale);
    CHECK(release_buffer(b)==Status::Stale);
    CHECK(release_domain(d)==Status::Denied);
    CHECK(snapshot(s) && s.ownedBuffers==1 && s.mappings==1 && s.identityInvalidations>=2);
    F::publish();
    CHECK(route_snapshot(2,route));
    Handle last{2,route.deviceGeneration};
    F::mode=4;
    Status result=Status::Ok;
    std::thread reader([&]{ result=revalidate(last); });
    while (!F::entered.load()) std::this_thread::yield();
    Status retired;
    do { retired=retire_requester(last); } while (retired==Status::Busy);
    F::resume=true; reader.join();
    CHECK(retired==Status::Ok && result==Status::Stale);
    CHECK(authorization(last)!=kernel::dma_policy::Decision::Authorized);
    unsigned slot=3;
    for (unsigned mode : {1u,2u,5u,6u,7u}) {
        F::mode=0; F::publish();
        CHECK(route_snapshot(slot,route));
        Handle current{slot++,route.deviceGeneration};
        F::mode=mode;
        CHECK(revalidate(current)==Status::Stale);
        CHECK(!route_snapshot(current.slot,route));
    }
    std::printf("Trusted ownership: %u checks passed\n",checks);
}
