#include "kernel/iommu_service.h"
#include "kernel/iommu_manager.h"
#include "kernel/iommu_route_validation.h"
#include "../kernel/core/iommu_service_internal.h"
#include <atomic>
#include <cstdio>
#include <thread>
#include <vector>

static unsigned checks;
#if !defined(GXOS_IOMMU_HOSTED_TEST)
#error Hosted fixture must be explicitly enabled
#endif
namespace kernel { namespace iommu_service {
struct HostedDiscoveryFixture {
    static bool probe(const iommu_manager::RequesterIdentity& id, PciProof& out) {
        if (id.segment || id.bus != 1 || id.device != 2 || id.function) return false;
        out = {};
        out.identity={0,1,2,0,0x1234,0x5678,0x010600};
        out.unit={iommu_manager::Provider::IntelVtd,0,0x1000,0x2000,48,0};
        out.path.valid=true; out.path.count=1; out.path.entries[0]={1,2,0};
        out.effectiveId=0x110; out.type=RouteType::IntelScope;
        return true;
    }
    static void publish() {
        DiscoveryPublisher::set_test_probe(probe);
        iommu_manager::UnitIdentity unit{iommu_manager::Provider::IntelVtd, 0,
            0x1000, 0x2000, 48, 0};
        iommu_manager::RequesterIdentity requester{0, 1, 2, 0, 0x1234, 0x5678, 0x010600};
        DiscoveryPublisher::publish(unit, requester, 0x110, RouteType::IntelScope, false);
    }
};
} }
#define CHECK(x) do { ++checks; if (!(x)) { std::fprintf(stderr, "failure line %d\n", __LINE__); return 1; } } while (0)
int main()
{
    using namespace kernel::iommu_service;
    Snapshot s{};
    CHECK(snapshot(s));
    CHECK(s.state == State::Uninitialized);
    CHECK(initialize() == Status::Ok);
    CHECK(snapshot(s));
    CHECK(s.state == State::Ready);
    CHECK(initialize() == Status::Ok);
    CHECK(snapshot(s));
    CHECK(s.state == State::Ready && s.units == 0 && s.requesters == 0);
    Observation forged{};
    forged.kind = ObservationKind::EngineQuiesced;
    forged.observationSequence = 1;
    CHECK(!report_observation(forged));
    RouteRecord record{};
    CHECK(!route_snapshot(0, record));
    using namespace kernel::amd_ivrs;
    Table table{};
    table.status = ParseStatus::Valid;
    table.acpiRevision = 1;
    table.unitCount = 1;
    table.units[0].ivhdType = 0x10;
    table.units[0].ruleCount = 2;
    auto& rules = table.units[0].rules;
    rules[0].kind = RuleKind::AliasSelect;
    rules[0].firstId = rules[0].lastId = 0x100;
    rules[0].aliasFirstId = rules[0].aliasLastId = 0x200;
    rules[1].kind = RuleKind::Select;
    rules[1].firstId = rules[1].lastId = 0x200;
    auto route = kernel::iommu_route_validation::amd_route(table, 0, 0x100);
    CHECK(route.status == RouteStatus::Resolved && route.effectiveRequesterId == 0x200);
    rules[1].kind = RuleKind::AliasSelect;
    rules[1].aliasFirstId = rules[1].aliasLastId = 0x100;
    CHECK(kernel::iommu_route_validation::amd_route(table, 0, 0x100).status == RouteStatus::Unsupported);
    rules[1].aliasLastId = 0x101;
    CHECK(kernel::iommu_route_validation::amd_route(table, 0, 0x100).status == RouteStatus::Unsupported);
    table.status = ParseStatus::ValidWithUnsupported;
    CHECK(kernel::iommu_route_validation::amd_route(table, 0, 0x100).status == RouteStatus::Unsupported);
    std::atomic<unsigned> errors{0}, completed{0};
    std::vector<std::thread> threads;
    for (unsigned i = 0; i < 4; ++i) threads.emplace_back([&] {
        for (unsigned j = 0; j < 20000; ++j) {
            Snapshot local{};
            if (!snapshot(local)) continue;
            if (local.state != State::Ready || local.units || local.requesters ||
                local.domains || local.mappings || local.verifiedHandoffs ||
                local.verifiedQuiescence) ++errors;
            ++completed;
        }
    });
    for (auto& t : threads) t.join();
    CHECK(errors == 0);
    CHECK(completed > 0);
    kernel::iommu_service::HostedDiscoveryFixture::publish();
    CHECK(route_snapshot(0, record) && record.requesterId == 0x110);
    Handle requester{0, record.deviceGeneration};
    CHECK(authorization(requester) != kernel::dma_policy::Decision::Authorized);
    forged.requesterSlot = 0;
    forged.deviceGeneration = record.deviceGeneration;
    CHECK(report_observation(forged));
    CHECK(snapshot(s) && s.verifiedQuiescence == 0 && s.verifiedHandoffs == 0);
    CHECK(authorization(requester) != kernel::dma_policy::Decision::Authorized);
    std::atomic<unsigned> winners{0};
    Handle domains[4]{};
    threads.clear();
    for (unsigned i = 0; i < 4; ++i) threads.emplace_back([&, i] {
        Status result;
        do { result = reserve_domain(requester, domains[i]); } while (result == Status::Busy);
        if (result == Status::Ok) ++winners;
    });
    for (auto& t : threads) t.join();
    CHECK(winners == 1);
    Handle winner{};
    for (auto d : domains) if (d.generation) winner = d;
    CHECK(release_domain(winner) == Status::Ok);
    CHECK(release_domain(winner) == Status::Stale);
    CHECK(retire_requester(requester) == Status::Ok);
    CHECK(!route_snapshot(0, record));
    CHECK(reserve_domain(requester, winner) == Status::Stale);
    std::printf("IOMMU service: %u checks passed; manager=%zu bytes alignment=%zu; snapshots=%u\n",
        checks, sizeof(kernel::iommu_manager::Manager),
        alignof(kernel::iommu_manager::Manager), completed.load());
}
