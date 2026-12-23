#include "kernel/application_recovery_view.h"
#include "kernel/authentication.h"
#include <iostream>
#include <cstring>

using namespace kernel;
namespace {
int checks, failures;
void check(bool ok, const char* description) {
    ++checks;
    if (!ok) { ++failures; std::cerr << "FAIL: " << description << '\n'; }
}
bool randomBytes(void*, uint8_t* out, size_t count) {
    static uint32_t x = 1;
    for (size_t i = 0; i < count; ++i) {
        x = x * 1664525u + 1013904223u; out[i] = static_cast<uint8_t>(x >> 24);
    }
    return true;
}
bool derive(void*, authentication::Algorithm, uint32_t, const uint8_t* password,
            size_t length, const uint8_t* salt, size_t saltLength, uint8_t* out, size_t size) {
    uint32_t x = 42;
    for (size_t i = 0; i < length; ++i) x = x * 31 + password[i];
    for (size_t i = 0; i < saltLength; ++i) x = x * 31 + salt[i];
    for (size_t i = 0; i < size; ++i) { x = x * 1664525u + 1013904223u; out[i] = x >> 24; }
    return true;
}
uint64_t ticks(void*) { return 1; }
}
int main() {
    namespace p = application_recovery_policy;
    namespace h = native_app_health;
    namespace r = native_app_recovery;
    namespace v = application_recovery_view;
    using E = p::Eligibility;
    using M = managed_execution::Result;
    const char password[] = "test-password-12345";
    identity::Runtime identities;
    check(identities.initialize(nullptr) == identity::Result::Ok, "identity initialized");
    authentication::CryptoProvider crypto{};
    crypto.randomBytes = randomBytes; crypto.deriveVerifier = derive; crypto.clockTicks = ticks;
    authentication::Runtime auth;
    check(auth.initialize(&identities, nullptr, &crypto, false) == authentication::Result::Ok, "auth initialized");
    authentication::SessionReference session{};
    check(auth.bootstrapAdministrator("admin", "Administrator", password, sizeof(password)-1, &session)
        == authentication::Result::OkVolatile, "administrator");
    identity::UserId user{};
    check(auth.createAccount("standard", "Standard", &user) == authentication::Result::OkVolatile &&
        auth.enrollCredential(user, password, sizeof(password)-1) == authentication::Result::OkVolatile,
        "standard account");
    managed_execution::Runtime executions(&auth);
    managed_execution::Handle execution{};
    check(executions.beginNativeElf("com.guidexos.test", &execution) == M::Ok &&
          executions.markRunning(execution) == M::Ok, "running");
    h::Identity id{execution, {42, 1, 1}};
    h::Runtime health{}; health.initialize();
    r::Runtime recovery{}; recovery.initialize();
    p::Runtime policy{}; policy.initialize();
    auto decision = [&](uint64_t t, bool available = true) {
        return policy.evaluate(id, {t, available}, health, recovery, executions);
    };
    auto observe = [&](uint64_t t) {
        health.evaluate(id, {t, true});
        h::SnapshotV1 s{}; if (health.inspect(id, &s) == h::Result::Ok) policy.observe(s, {t, true});
        recovery.evaluate(id, {t, true});
    };
    check(decision(10).eligibility == E::MonitoringUnavailable, "unmonitored");
    check(health.bind(id, {1,1,10,3,2}, {10,true}) == h::Result::Ok, "monitor bound");
    check(decision(10).eligibility == E::RecoveryUnsupported, "not opted in");
    check(recovery.bind(id) == r::Result::Ok, "recovery bound");
    check(health.progress(id, 1, {10,true}) == h::Result::Ok, "initial progress");
    observe(10);
    check(decision(10).eligibility == E::NoPersistentStall, "healthy");
    observe(20); check(decision(20).eligibility == E::NoPersistentStall, "suspected");
    observe(40); check(decision(40).eligibility == E::Available, "persistent");
    check(decision(40, false).eligibility == E::ClockUnavailable, "clock unavailable");
    check(decision(39).eligibility == E::ClockUnavailable, "clock reversal");
    auto stale = id; ++stale.scheduler.generation;
    check(policy.evaluate(stale, {40,true}, health, recovery, executions).eligibility ==
        E::TargetIdentityChanged, "scheduler generation stale");
    r::Handle first{}, second{};
    check(policy.request(id, {40,true}, health, recovery, executions, &first) == r::Result::Ok, "request");
    check(policy.request(id, {40,true}, health, recovery, executions, &second) == r::Result::Duplicate,
        "duplicate");
    check(decision(40).eligibility == E::RequestAlreadyPending, "pending");
    check(recovery.acknowledge(id, first, r::Ack::Accepted, 1, {41,true}) == r::Result::Ok, "ack");
    check(decision(41).eligibility == E::RequestAlreadyPending, "ack is pending");
    r::SnapshotV1 rs{};
    check(recovery.query(first, executions, &rs) == r::Result::Ok &&
        std::strcmp(v::recoveryLabel(rs.state), "Acknowledged; waiting for progress") == 0, "ack label");
    observe(1040);
    check(recovery.query(first, executions, &rs) == r::Result::Ok && rs.state == r::State::TimedOut,
        "progress deadline exclusive");
    check(decision(1040).eligibility == E::CooldownActive && decision(1040).cooldownRemaining == 500,
        "cooldown begins");
    check(decision(1539).eligibility == E::CooldownActive, "cooldown before boundary");
    check(decision(1540).eligibility == E::Available, "cooldown exact boundary");
    check(policy.request(id, {1540,true}, health, recovery, executions, &second) == r::Result::Ok &&
        second.id != first.id, "new request identity");
    check(policy.lastOutcome(id, executions, &rs) && rs.state == r::State::TimedOut,
        "previous outcome survives request record reuse");
    check(recovery.acknowledge(id, second, r::Ack::Declined, 1, {1541,true}) == r::Result::Ok, "decline");
    check(recovery.queryLastTerminal(id, executions, &rs) == r::Result::Ok &&
        rs.state == r::State::Declined, "last terminal outcome");
    check(decision(1541).eligibility == E::RetryLimitReached, "retry exhausted");
    for (int i = 0; i < 5; ++i) check(decision(1542).attempts == 2, "same episode retains attempts");
    check(health.progress(id, 2, {1543,true}) == h::Result::Ok, "genuine progress");
    observe(1543);
    check(decision(1543).eligibility == E::RecoveryAlreadyObserved, "progress observed");
    observe(1573);
    check(decision(1573).eligibility == E::Available && decision(1573).attempts == 0, "new stall episode");
    check(auth.signOutCurrent() == authentication::Result::Ok, "logout");
    check(decision(1573).eligibility == E::Unauthorized &&
        policy.request(id, {1573,true}, health, recovery, executions, &first) == r::Result::Unauthorized,
        "backend rechecks invalid session");
    check(auth.authenticate("standard", password, sizeof(password)-1, &session) == authentication::Result::Ok,
        "unrelated user");
    check(decision(1573).eligibility == E::Unauthorized, "unrelated user denied");
    check(auth.signOutCurrent() == authentication::Result::Ok &&
        auth.authenticate("admin", password, sizeof(password)-1, &session) == authentication::Result::Ok,
        "administrator restored");
    check(policy.request(id, {1573,true}, health, recovery, executions, &first) == r::Result::Ok, "new episode request");
    check(recovery.acknowledge(id, first, r::Ack::Accepted, 2, {1574,true}) == r::Result::Ok &&
        recovery.progress(id, 3, {1575,true}) == r::Result::Ok, "confirmed progress");
    check(recovery.query(first, executions, &rs) == r::Result::Ok && rs.state == r::State::Recovered, "confirmed");
    check(health.progress(id, 3, {1575,true}) == h::Result::Ok, "health progress");
    observe(1575); observe(1605);
    check(policy.request(id, {1605,true}, health, recovery, executions, &first) == r::Result::Ok, "pending at exit");
    recovery.finish(id); recovery.finish(id); health.finish(id, true); policy.finish(id); policy.finish(id);
    check(recovery.query(first, executions, &rs) == r::Result::Ok && rs.state == r::State::TargetEnded,
        "fault ends request once");
    check(recovery.acknowledge(id, first, r::Ack::Accepted, 3, {1606,true}) == r::Result::WrongOwner,
        "late acknowledgement rejected");
    check(executions.complete(execution, true, false, 0, 6, 0, true) == M::Ok, "fault cleanup");
    check(decision(1606).eligibility == E::TargetNotActive, "completed target");
    managed_execution::Handle next{};
    check(executions.beginNativeElf("com.guidexos.next", &next) == M::Ok &&
          executions.markRunning(next) == M::Ok, "next execution");
    check(auth.signOutCurrent() == authentication::Result::Ok &&
        auth.authenticate("standard", password, sizeof(password)-1, &session) == authentication::Result::Ok,
        "standard signs in");
    check(executions.complete(next, false, true, 0, 0, 0, true) == M::Ok, "administrator-owned cleanup");
    managed_execution::Handle own{};
    check(executions.beginNativeElf("com.guidexos.own", &own) == M::Ok &&
        executions.markRunning(own) == M::Ok, "standard-owned execution");
    check(executions.authorizeRecovery(own) == M::Ok, "standard owner authorized");
    check(auth.signOutCurrent() == authentication::Result::Ok &&
        auth.authenticate("admin", password, sizeof(password)-1, &session) == authentication::Result::Ok,
        "administrator switch");
    auth.invalidateUser(user);
    check(executions.authorizeRecovery(own) == M::Ok, "administrator remains authorized");
    managed_execution::SnapshotV1 x{};
    check(executions.query(own, &x) == M::Ok, "authorized snapshot");
    std::memset(x.appId, 'X', sizeof(x.appId)); x.appId[0] = '\n';
    auto row = v::makeRow(x, nullptr, false, nullptr, nullptr, {E::MonitoringUnavailable,0,0});
    check(row.name[0] == '?' && row.name[sizeof(row.name)-1] == 0, "bounded sanitized name");
    check(!row.monitored && !row.cooperative && !row.hasRecovery &&
        std::strcmp(v::healthLabel(row.health), "Monitoring unavailable") == 0, "unmonitored label");
    check(std::strcmp(v::healthLabel(h::State::Indeterminate), "Responsiveness unknown") == 0, "unknown label");
    check(std::strcmp(v::lifecycleLabel(managed_execution::State::Exited), "Application closed") == 0,
        "completed label");
    h::Identity ownId{own, {99, 2, 1}};
    h::Runtime ownHealth{}; ownHealth.initialize();
    r::Runtime ownRecovery{}; ownRecovery.initialize();
    check(ownHealth.bind(ownId, {1,1,10,3,2}, {2000,true}) == h::Result::Ok &&
        ownRecovery.bind(ownId) == r::Result::Ok, "new binding");
    check(ownHealth.progress(ownId, 1, {2000,true}) == h::Result::Ok &&
        ownHealth.evaluate(ownId, {2030,true}) == h::Result::Ok, "new stall");
    check(!v::sameTarget(id, ownId) && v::sameTarget(ownId, ownId), "selection invalidated on reuse");
    p::Runtime full{}; full.initialize();
    for (unsigned n = 0; n < p::Runtime::kCapacity; ++n) {
        h::SnapshotV1 fake{};
        fake.identity = {{100 + n, 1, static_cast<uint8_t>(n), {}}, {100 + n, 1, 1}};
        fake.active = true; fake.state = h::State::PersistentStall;
        full.observe(fake, {2030,true});
    }
    check(full.evaluate(ownId, {2030,true}, ownHealth, ownRecovery, executions).eligibility ==
        E::CapacityExhausted, "bounded policy capacity");
    p::Runtime ownPolicy{}; ownPolicy.initialize();
    check(auth.signOutCurrent() == authentication::Result::Ok &&
        auth.authenticate("standard", password, sizeof(password)-1, &session) == authentication::Result::Ok,
        "standard owner session");
    check(ownPolicy.evaluate(ownId, {2030,true}, ownHealth, ownRecovery, executions).eligibility == E::Available,
        "standard owner may request");
    check(ownPolicy.request(ownId, {2030,true}, ownHealth, ownRecovery, executions, &first) == r::Result::Ok,
        "standard owner request");
    auth.invalidateUser(user);
    check(ownPolicy.request(ownId, {2031,true}, ownHealth, ownRecovery, executions, &second) ==
        r::Result::Unauthorized, "invalidated standard session rejected at backend");
    h::Runtime saturation{}; saturation.initialize();
    check(saturation.bind(ownId, {1,1,1,3,2}, {0,true}) == h::Result::Ok &&
        saturation.evaluate(ownId, {UINT64_MAX-1,true}) == h::Result::Ok, "large elapsed time");
    h::SnapshotV1 saturated{};
    check(saturation.inspect(ownId, &saturated) == h::Result::Ok &&
        saturated.missedDeadlines == UINT8_MAX, "miss counter saturates");
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
