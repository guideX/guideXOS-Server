#include "kernel/native_app_health.h"
#include "kernel/managed_execution.h"
#include "kernel/authentication.h"

#include <iostream>
#include <string.h>

using namespace kernel;

namespace {

struct TestCrypto {
    uint32_t randomCounter{1u};
    uint64_t now{0u};
};

int checks = 0;
int failures = 0;

void check(bool condition, const char* description)
{
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << description << "\n";
    }
}

bool randomBytes(void* context, uint8_t* output, size_t byteCount)
{
    TestCrypto& crypto = *static_cast<TestCrypto*>(context);
    if (!output && byteCount != 0u) return false;
    for (size_t i = 0u; i < byteCount; ++i) {
        crypto.randomCounter = crypto.randomCounter * 1664525u + 1013904223u;
        output[i] = static_cast<uint8_t>(crypto.randomCounter >> 24u);
    }
    return true;
}

bool testOnlyDerive(void*, authentication::Algorithm algorithm,
                    uint32_t iterations, const uint8_t* password,
                    size_t passwordBytes, const uint8_t* salt, size_t saltBytes,
                    uint8_t* verifier, size_t verifierBytes)
{
    if (algorithm != authentication::Algorithm::Pbkdf2HmacSha256 ||
        iterations < authentication::kPbkdf2HmacSha256Iterations ||
        !password || !salt || !verifier || verifierBytes != 32u) return false;
    uint32_t state = 2166136261u ^ iterations;
    for (size_t i = 0u; i < passwordBytes; ++i)
        state = (state ^ password[i]) * 16777619u;
    for (size_t i = 0u; i < saltBytes; ++i)
        state = (state ^ salt[i]) * 16777619u;
    for (size_t i = 0u; i < verifierBytes; ++i) {
        state ^= state << 13u;
        state ^= state >> 17u;
        state ^= state << 5u;
        verifier[i] = static_cast<uint8_t>(state >> ((i & 3u) * 8u));
    }
    return true;
}

uint64_t clockTicks(void* context)
{
    return static_cast<TestCrypto*>(context)->now;
}

size_t textLength(const char* text)
{
    size_t length = 0u;
    while (text[length] != '\0') ++length;
    return length;
}

} // namespace

int main() {
    const char password[] = "correct-horse-battery-staple";
    TestCrypto testCrypto;
    authentication::CryptoProvider crypto{};
    crypto.context = &testCrypto;
    crypto.randomBytes = randomBytes;
    crypto.deriveVerifier = testOnlyDerive;
    crypto.clockTicks = clockTicks;
    identity::Runtime identities;
    check(identities.initialize(nullptr) == identity::Result::Ok, "identity init");
    authentication::Runtime auth;
    check(auth.initialize(&identities, nullptr, &crypto, false) == authentication::Result::Ok, "auth init");
    authentication::SessionReference session{};
    check(auth.bootstrapAdministrator("admin", "Administrator", password,
        textLength(password), &session) == authentication::Result::OkVolatile, "admin session");
    managed_execution::Runtime executions(&auth);
    managed_execution::Handle execution{};
    check(executions.beginNativeElf("com.guidexos.health-fixture", &execution) == managed_execution::Result::Ok, "execution");    namespace h = kernel::native_app_health;
    h::Runtime monitor{};
    h::Identity id{execution, {42, 1, 1}};
    h::Policy policy{1, 2, 10, 3, 2};
    h::SnapshotV1 snapshot{};
    auto inspect = [&]() { check(monitor.query(id, executions, &snapshot) == h::Result::Ok, "authorized query"); };
    check(monitor.bind(id, policy, {0,true}) == h::Result::NotInitialized, "initialization required");
    monitor.initialize();
    h::Identity invalid{};
    check(monitor.bind(invalid, policy, {0,true}) == h::Result::InvalidArgument, "invalid identity");
    check(monitor.bind(id, policy, {0,true}) == h::Result::Ok, "bind");
    check(monitor.bind(id, policy, {0,true}) == h::Result::Duplicate, "duplicate");
    inspect(); check(snapshot.state == h::State::Initializing, "initial");
    check(monitor.progress(id, 1, {2,true}) == h::Result::Ok, "progress");
    inspect(); check(snapshot.state == h::State::Responsive, "responsive");
    check(monitor.progress(id, 1, {3,true}) == h::Result::InvalidProgress, "duplicate progress");
    monitor.evaluate(id, {11,true}); inspect();
    check(snapshot.state == h::State::Responsive, "dispatch time alone before deadline");
    monitor.evaluate(id, {13,true}); inspect();
    check(snapshot.state == h::State::SuspectedStall && snapshot.missedDeadlines == 1, "deadline");
    auto transitions = snapshot.transitions;
    monitor.evaluate(id, {13,true}); inspect();
    check(snapshot.transitions == transitions, "repeated evaluation idempotent");
    monitor.evaluate(id, {32,true}); inspect();
    check(snapshot.state == h::State::PersistentStall && snapshot.missedDeadlines == 3, "persistent");
    monitor.progress(id, 2, {33,true}); inspect();
    check(snapshot.state == h::State::Recovered, "recovered");
    monitor.progress(id, 3, {34,true}); inspect();
    check(snapshot.state == h::State::Responsive, "recovery confirmed");
    monitor.evaluate(id, {UINT64_MAX-1,true}); inspect();
    check(snapshot.missedDeadlines == UINT8_MAX, "miss saturation");
    monitor.evaluate(id, {0,false}); inspect();
    check(snapshot.state == h::State::Indeterminate, "clock unavailable");
    monitor.evaluate(id, {1,true}); inspect();
    check(snapshot.state == h::State::Initializing, "clock rebase");
    monitor.evaluate(id, {0,true}); inspect();
    check(snapshot.state == h::State::Indeterminate, "clock reversal");
    check(monitor.finish(id, false) == h::Result::Ok, "finish");
    check(monitor.progress(id, 4, {40,true}) == h::Result::Terminal, "terminal immutable");
    check(monitor.evaluate(id, {50,true}) == h::Result::Terminal, "terminal evaluation");
    inspect(); check(snapshot.state == h::State::Completed && !snapshot.active, "completed");
    check(executions.requestTermination(execution) == managed_execution::Result::NotRunning, "no termination");
    check(executions.markRunning(execution) == managed_execution::Result::Ok, "start lifecycle");
    check(executions.requestTermination(execution) == managed_execution::Result::TerminationUnsupported, "termination unsupported");
    check(executions.complete(execution, false, true, 0, 0, 0, true) == managed_execution::Result::Ok, "complete lifecycle");
    managed_execution::Handle nextExecution{};
    check(executions.beginNativeElf("com.guidexos.health-fixture", &nextExecution) ==
        managed_execution::Result::Ok, "next lifecycle");
    h::Identity next = id;
    next.execution = nextExecution;
    ++next.scheduler.runtimeId; ++next.scheduler.generation;
    check(monitor.bind(next, policy, {60,true}) == h::Result::Ok, "slot reuse");
    check(monitor.progress(id, 5, {61,true}) == h::Result::Stale, "stale rejected");
    check(monitor.evaluate(next, {61,true}) == h::Result::Ok, "new instance unaffected");
    check(monitor.query(next, executions, &snapshot) == h::Result::Ok &&
        snapshot.state == h::State::Initializing, "authorized new instance");
    h::Runtime full{};
    full.initialize();
    for (unsigned n = 1; n <= h::Runtime::kCapacity; ++n) {
        h::Identity item{{n, 1, static_cast<uint8_t>(n), {}}, {n, n, 1}};
        check(full.bind(item, policy, {0,true}) == h::Result::Ok, "fill capacity");
    }
    h::Identity extra{{9, 1, 9, {}}, {5, 5, 1}};
    check(full.bind(extra, policy, {0,true}) == h::Result::CapacityExhausted, "capacity exhausted");
    check(auth.signOutCurrent() == authentication::Result::Ok, "sign out");
    check(monitor.query(next, executions, &snapshot) == h::Result::Unauthorized, "unauthorized query");
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
