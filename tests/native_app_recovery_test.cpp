#include "kernel/native_app_recovery.h"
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
    TestCrypto tc;
    authentication::CryptoProvider crypto{};
    crypto.context = &tc; crypto.randomBytes = randomBytes;
    crypto.deriveVerifier = testOnlyDerive; crypto.clockTicks = clockTicks;
    identity::Runtime identities;
    check(identities.initialize(nullptr) == identity::Result::Ok, "identity init");
    authentication::Runtime auth;
    check(auth.initialize(&identities, nullptr, &crypto, false) == authentication::Result::Ok, "auth init");
    authentication::SessionReference session{};
    check(auth.bootstrapAdministrator("admin", "Administrator", password, textLength(password), &session)
        == authentication::Result::OkVolatile, "admin");
    managed_execution::Runtime executions(&auth);
    managed_execution::Handle execution{};
    check(executions.beginNativeElf("com.guidexos.recovery-fixture", &execution)
        == managed_execution::Result::Ok, "begin");
    check(executions.markRunning(execution) == managed_execution::Result::Ok, "running");
    namespace r = native_app_recovery;
    r::Runtime recovery{};
    r::Identity id{execution, {42, 1, 1}};
    r::Handle h{}, old{};
    r::SnapshotV1 snap{};
    const auto action = r::Action::SafeCheckpoint;
    check(recovery.bind(id) == r::Result::NotInitialized, "initialize required");
    recovery.initialize();
    check(recovery.request(id, action, {10,true}, 20, executions, &h) == r::Result::Unavailable, "opt-in required");
    check(recovery.bind(id) == r::Result::Ok, "bind");
    check(recovery.bind(id) == r::Result::Duplicate, "duplicate binding");
    check(recovery.request(id, static_cast<r::Action>(9), {10,true}, 20, executions, &h)
        == r::Result::Unsupported, "unsupported action");
    check(recovery.request(id, action, {10,true}, 10, executions, &h) == r::Result::InvalidArgument, "zero duration");
    check(recovery.request(id, action, {10,true}, 6011, executions, &h) == r::Result::InvalidArgument, "duration bound");
    check(recovery.request(id, action, {10,true}, 20, executions, &h) == r::Result::Ok, "authorized request");
    old = h;
    r::Handle unused{};
    check(recovery.request(id, action, {11,true}, 21, executions, &unused) == r::Result::Duplicate, "duplicate request");
    check(recovery.poll(id, {11,true}, &snap) == r::Result::Ok && snap.state == r::State::Pending, "delivery");
    r::Identity wrong = id; ++wrong.scheduler.generation;
    check(recovery.acknowledge(wrong, h, r::Ack::Accepted, 1, {12,true}) == r::Result::WrongOwner, "wrong runtime generation");
    r::Handle stale = h; ++stale.generation;
    check(recovery.acknowledge(id, stale, r::Ack::Accepted, 1, {12,true}) == r::Result::Stale, "stale request generation");
    check(recovery.acknowledge(id, h, r::Ack::Accepted, 1, {12,true}) == r::Result::Ok, "ack");
    check(recovery.query(h, executions, &snap) == r::Result::Ok && snap.state == r::State::Acknowledged, "ack is not recovery");
    check(recovery.progress(id, 1, {13,true}) == r::Result::InvalidArgument, "duplicate progress");
    check(recovery.progress(id, 2, {14,true}) == r::Result::Ok, "subsequent progress");
    check(recovery.query(h, executions, &snap) == r::Result::Ok && snap.state == r::State::Recovered, "recovered");
    check(recovery.request(id, action, {20,true}, 30, executions, &h) == r::Result::Ok, "new request");
    check(recovery.acknowledge(id, old, r::Ack::Accepted, 2, {21,true}) == r::Result::Stale, "old token rejected");
    check(recovery.acknowledge(id, h, r::Ack::Declined, 2, {21,true}) == r::Result::Ok, "decline");
    check(recovery.query(h, executions, &snap) == r::Result::Ok && snap.state == r::State::Declined, "declined state");
    check(recovery.request(id, action, {30,true}, 40, executions, &h) == r::Result::Ok, "timeout request");
    check(recovery.acknowledge(id, h, r::Ack::Accepted, 3, {40,true}) == r::Result::Expired, "deadline exclusive");
    check(recovery.query(h, executions, &snap) == r::Result::Ok && snap.state == r::State::TimedOut, "timeout state");
    check(recovery.request(id, action, {40,true}, 50, executions, &h) == r::Result::Ok, "ack timeout request");
    check(recovery.acknowledge(id, h, r::Ack::Accepted, 4, {41,true}) == r::Result::Ok, "ack before deadline");
    recovery.evaluate(id, {50,true});
    check(recovery.query(h, executions, &snap) == r::Result::Ok && snap.state == r::State::TimedOut, "ack without progress timeout");
    check(recovery.request(id, action, {60,true}, 70, executions, &h) == r::Result::Ok, "clock request");
    recovery.evaluate(id, {62,true}); recovery.evaluate(id, {61,true});
    check(recovery.query(h, executions, &snap) == r::Result::Ok && snap.state == r::State::Indeterminate, "clock reversal");
    check(recovery.request(id, action, {70,true}, 80, executions, &h) == r::Result::Ok, "lifecycle request");
    recovery.finish(id);
    check(recovery.query(h, executions, &snap) == r::Result::Ok && snap.state == r::State::TargetEnded, "target ended");
    check(recovery.poll(id, {71,true}, &snap) == r::Result::WrongOwner, "unbound cannot poll");
    check(recovery.acknowledge(id, h, r::Ack::Accepted, 0, {71,true}) == r::Result::WrongOwner, "ended cannot ack");
    check(recovery.bind(id) == r::Result::Ok, "rebind");
    for (unsigned n = 1; n < r::Runtime::kCapacity; ++n) {
        r::Identity extra{{n+100, 1, static_cast<uint8_t>(n+1), {}}, {n+100, n+1, 1}};
        check(recovery.bind(extra) == r::Result::Ok, "fill bindings");
    }
    r::Identity extra{{200,1,8,{}},{200,5,1}};
    check(recovery.bind(extra) == r::Result::CapacityExhausted, "bounded binding capacity");
    check(recovery.request(id, action, {80,true}, 90, executions, &h) == r::Result::Ok, "fault pending");
    old = h;
    check(executions.complete(execution, true, false, 0, 13, 0, true) == managed_execution::Result::Ok, "fault lifecycle");
    recovery.finish(id);
    check(recovery.query(h, executions, &snap) == r::Result::Ok && snap.state == r::State::TargetEnded, "fault ends request");
    managed_execution::Handle next{};
    check(executions.beginNativeElf("com.guidexos.recovery-fixture", &next) == managed_execution::Result::Ok, "next runtime");
    check(executions.markRunning(next) == managed_execution::Result::Ok, "next running");
    r::Identity nextId{next, {43, 1, 2}};
    check(recovery.bind(nextId) == r::Result::Ok, "new generation binding");
    check(recovery.request(nextId, action, {90,true}, 100, executions, &h) == r::Result::Ok, "new generation request");
    check(recovery.acknowledge(id, h, r::Ack::Accepted, 0, {91,true}) == r::Result::WrongOwner, "old runtime cannot acknowledge");
    check(recovery.acknowledge(nextId, old, r::Ack::Accepted, 0, {91,true}) == r::Result::Stale, "old request cannot acknowledge");
    check(executions.complete(next, false, true, 0, 0, 0, true) == managed_execution::Result::Ok, "completion lifecycle");
    recovery.finish(nextId);
    check(recovery.query(h, executions, &snap) == r::Result::Ok && snap.state == r::State::TargetEnded, "completion ends request");
    // The managed registry currently permits one active execution at a time.
    // Exercise repeated terminal-record reuse without inventing extra owners.
    managed_execution::Handle reusable{};
    check(executions.beginNativeElf("com.guidexos.capacity-fixture", &reusable) == managed_execution::Result::Ok, "reuse begin");
    check(executions.markRunning(reusable) == managed_execution::Result::Ok, "reuse running");
    r::Identity reuseId{reusable, {100, 1, 1}};
    r::Runtime repeated{};
    repeated.initialize();
    check(repeated.bind(reuseId) == r::Result::Ok, "reuse bind");
    r::Handle previous{}, reuseHandle{};
    for (unsigned n = 0; n < 8; ++n) {
        const uint64_t tick = 110 + n * 3;
        check(repeated.request(reuseId, action, {tick,true}, tick + 2, executions, &reuseHandle) == r::Result::Ok, "reuse request");
        if (n) check(repeated.acknowledge(reuseId, previous, r::Ack::Accepted, 0, {tick,true}) == r::Result::Stale, "reused token rejected");
        check(repeated.acknowledge(reuseId, reuseHandle, r::Ack::Declined, 0, {tick + 1,true}) == r::Result::Ok, "reuse decline");
        previous = reuseHandle;
    }
    check(auth.signOutCurrent() == authentication::Result::Ok, "sign out");
    check(recovery.request(nextId, action, {100,true}, 110, executions, &h) == r::Result::Unauthorized, "unauthorized request");
    check(recovery.query(h, executions, &snap) == r::Result::Unauthorized, "unauthorized query");
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
