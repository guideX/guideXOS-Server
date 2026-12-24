// RECOVERY3-R3B2 hosted regression for the task-owned arena: ownership,
// budget, binding, lease, teardown refusal, reuse and stale identities, using
// the production adapter and shared frame owner.
//
// The session cases write the managed result from native code to exercise the
// kernel's checks and their rejections. That is a simulation of the writer,
// not NativeAOT evidence; dotnet_task_arena_image_test.cpp runs the real image.

#include "dotnet_task_arena_rig.h"

using namespace arena_rig;

static uint32_t s_checks = 0u;
static uint32_t s_failures = 0u;

static void expect(bool condition, const char* label)
{
    ++s_checks;
    if (!condition) {
        std::printf("FAIL: %s\n", label);
        ++s_failures;
    }
}

typedef TaskMemoryStatus S;

static uint32_t id_of(TaskMemoryHandle h)
{
    uint32_t id = 0u;
    (void)task_identity(h, &id, nullptr);
    return id;
}

static TaskMemoryHandle make_task()
{
    TaskMemoryHandle h{};
    expect(create_task_memory(&h) == S::Ok, "task created");
    return h;
}

static S arena_64k(TaskMemoryHandle h, TaskArenaDescriptor* d)
{
    return allocate_task_arena(h, kTaskArenaVirtualBase, kManagedArenaBytes, 4096u, d);
}

static ArenaQuiescence full_evidence()
{
    ArenaQuiescence q{};
    q.managedReturned = q.transitionFramesBalanced = true;
    q.runtimeShutdownCompleted = q.referenceCensusComplete = true;
    return q;
}

static void test_contract()
{
    const FrameAccounting base = accounting();
    TaskMemoryHandle a = make_task();
    TaskArenaDescriptor d{};
    expect(query_task_arena(a, &d) == S::ArenaInvalid, "no arena before allocation");
    expect(verify_task_arena(a) == S::ArenaInvalid, "absent arena does not verify");
    expect(map_task_page(a, kTaskUserDataAddress, FrameKind::TaskPrivateData, nullptr) == S::Ok, "data page");
    uint32_t before = 0u, after = 0u, budget = 0u;
    (void)task_memory_usage(a, &before, &budget);
    expect(budget == 128u && before == 5u, "root, three tables and the data page are charged");
    expect(arena_64k(a, &d) == S::Ok, "64 KiB arena allocates");
    (void)task_memory_usage(a, &after, nullptr);
    expect(d.pageBytes == 4096u && d.pageCount == 65536u / 4096u && d.bytes == 65536u, "frame count follows the page size");
    expect(after - before == d.pageCount, "exactly the arena pages are charged to the budget");
    expect(d.taskId == id_of(a) && d.owner.slot == a.slot && d.owner.generation == a.generation, "owner recorded");
    expect(d.state == TaskArenaState::Allocated && d.lease == 0u, "allocated, not bound");
    expect(d.taskVirtualBase == kTaskArenaVirtualBase && (d.kernelVirtualBase & 4095u) == 0u &&
           (d.physicalBase & 4095u) == 0u, "bases aligned");
    expect(verify_task_arena(a) == S::Ok && verify_task_arena_zero(a) == S::Ok, "owned, mapped RW+NX, zero");
    for (uint32_t i = 0; i < d.pageCount; ++i) {
        MappingPermissions p{};
        expect(query_task_page(a, d.taskVirtualBase + i * kPage, &p) == S::Ok && p.writable && !p.executable &&
               p.userAccessible && p.physicalAddress == d.physicalBase + i * kPage, "page mapped by the owner's root");
        FrameInfo info{};
        expect(query_frame(d.physicalBase + i * kPage, &info) == FrameStatus::Ok && info.mapped &&
               info.kind == FrameKind::TaskPrivateData && info.taskId == d.taskId, "page owned by the task");
    }
    MappingPermissions p{};
    expect(query_task_page(a, d.taskVirtualBase + d.bytes, &p) != S::Ok, "nothing mapped past the arena");
    TaskArenaDescriptor second{};
    expect(allocate_task_arena(a, kTaskArenaVirtualBase + 0x80000u, 65536u, 4096u, &second) == S::ArenaInUse &&
           second.state == TaskArenaState::None, "one arena per task");
    // A dirty arena is never handed to a runtime.
    uint32_t lease = 7u;
    uint8_t* memory = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(d.kernelVirtualBase));
    memory[65535] = 1u;
    expect(bind_task_arena(a, d.taskId, d.kernelVirtualBase, d.bytes, 4096u, &lease) == S::ArenaNotZero && lease == 0u,
           "dirty arena refused, last byte checked");
    expect(destroy_task_memory(a) == S::Ok, "unbound arena goes back with its owner");
    expect(memory[65535] == 0u, "arena scrubbed on release");
    expect(same_accounting(base, accounting()), "accounting returns to baseline");
    expect(verify_task_arena(a) == S::StaleHandle && query_task_arena(a, &d) == S::StaleHandle &&
           verify_task_arena_zero(a) == S::StaleHandle && arena_64k(a, &d) == S::StaleHandle, "stale owner refused");
}

static void test_arguments_and_budget()
{
    const FrameAccounting base = accounting();
    TaskMemoryHandle a = make_task();
    const FrameAccounting live = accounting();
    TaskArenaDescriptor d{};
    expect(allocate_task_arena(a, kTaskArenaVirtualBase, 65536u, 4096u, nullptr) == S::InvalidArgument, "null output");
    expect(allocate_task_arena(a, kTaskArenaVirtualBase, 0u, 4096u, &d) == S::InvalidArgument, "zero size");
    expect(allocate_task_arena(a, kTaskArenaVirtualBase, 65535u, 4096u, &d) == S::InvalidArgument, "partial page size");
    expect(allocate_task_arena(a, kTaskArenaVirtualBase + 8u, 65536u, 4096u, &d) == S::InvalidArgument, "unaligned base");
    expect(allocate_task_arena(a, kTaskArenaVirtualBase, 65536u, 0u, &d) == S::InvalidArgument, "zero alignment");
    expect(allocate_task_arena(a, kTaskArenaVirtualBase, 65536u, 24u, &d) == S::InvalidArgument, "non power of two alignment");
    expect(allocate_task_arena(a, kTaskArenaVirtualBase, 65536u, 8192u, &d) == S::InvalidArgument, "alignment above a page");
    expect(allocate_task_arena(a, 0x100000u, 65536u, 4096u, &d) == S::InvalidArgument, "base outside the private window");
    expect(allocate_task_arena(a, kTaskUserWindowBase + 0x1F8000u, 65536u, 4096u, &d) == S::InvalidArgument,
           "run crossing a page table refused");
    expect(allocate_task_arena(a, kTaskArenaVirtualBase, UINT64_MAX & ~4095ull, 4096u, &d) == S::InvalidArgument, "overflowing size");
    expect(same_accounting(live, accounting()), "rejected arguments allocate nothing");

    // Budget 128, one root: 125 pages need 3 tables too = 129 > 128.
    expect(allocate_task_arena(a, kTaskArenaVirtualBase, 125u * kPage, 4096u, &d) == S::BudgetExceeded, "one frame over budget");
    expect(same_accounting(live, accounting()) && query_task_arena(a, &d) == S::ArenaInvalid, "budget refusal allocates nothing");
    expect(allocate_task_arena(a, kTaskArenaVirtualBase, 124u * kPage, 4096u, &d) == S::Ok, "exactly at budget");
    uint32_t owned = 0u;
    expect(task_memory_usage(a, &owned, nullptr) == S::Ok && owned == 128u, "budget filled exactly");
    expect(map_task_page(a, kTaskUserDataAddress, FrameKind::TaskPrivateData, nullptr) == S::BudgetExceeded, "nothing beyond");
    expect(destroy_task_memory(a) == S::Ok && same_accounting(base, accounting()), "returned");
}

static void test_partial_and_fragmented()
{
    const FrameAccounting base = accounting();
    // A page already mapped inside the run stops allocation part way.
    TaskMemoryHandle a = make_task();
    TaskArenaDescriptor d{};
    expect(map_task_page(a, kTaskArenaVirtualBase + 5u * kPage, FrameKind::TaskPrivateData, nullptr) == S::Ok, "blocker");
    expect(arena_64k(a, &d) == S::MappingFailure && d.state == TaskArenaState::None, "partial allocation reported");
    expect(query_task_arena(a, &d) == S::Ok && d.state == TaskArenaState::Incomplete, "marked incomplete");
    uint32_t lease = 0u;
    expect(bind_task_arena(a, d.taskId, d.kernelVirtualBase, d.bytes, 4096u, &lease) == S::ArenaInvalid && lease == 0u,
           "incomplete arena cannot be bound");
    expect(verify_task_arena(a) == S::ArenaInvalid && verify_task_arena_zero(a) == S::ArenaInvalid, "nor verified");
    expect(arena_64k(a, &d) == S::ArenaInUse, "nor retried in place");
    expect(destroy_task_memory(a) == S::Ok && same_accounting(base, accounting()), "partial arena reclaimed with its owner");

    // Free frames with a hole: first-fit cannot give a contiguous run.
    TaskMemoryHandle low = make_task();
    TaskMemoryHandle high = make_task();
    expect(map_task_page(high, kTaskUserDataAddress, FrameKind::TaskPrivateData, nullptr) == S::Ok, "pin above the hole");
    expect(destroy_task_memory(low) == S::Ok, "open a one-frame hole");
    TaskMemoryHandle c{};
    // The root takes the hole; shift it so the hole falls inside the run.
    TaskMemoryHandle filler = make_task();
    expect(create_task_memory(&c) == S::Ok, "victim");
    expect(map_task_page(c, kTaskUserDataAddress, FrameKind::TaskPrivateData, nullptr) == S::Ok, "victim tables");
    expect(destroy_task_memory(filler) == S::Ok, "hole below the run");
    expect(arena_64k(c, &d) == S::ArenaNotContiguous, "fragmented run refused");
    expect(query_task_arena(c, &d) == S::ArenaInvalid, "fragmented run leaves no arena and no leaf");
    expect(destroy_task_memory(c) == S::Ok && destroy_task_memory(high) == S::Ok &&
           same_accounting(base, accounting()), "fragmented run reclaimed");

    // Mapper faults at every point of construction leave nothing behind.
    uint32_t injected = 0u, leaked = 0u, bound = 0u;
    for (uint32_t at = 1u; at < 4000u; ++at) {
        TaskMemoryHandle h{};
        if (create_task_memory(&h) != S::Ok) { ++leaked; break; }
        s_mapCalls = 0u;
        s_failMapAt = at;
        const S status = arena_64k(h, &d);
        const bool reached = s_mapCalls >= at;
        s_failMapAt = 0u;
        if (!reached) {
            if (status != S::Ok) ++leaked;
            (void)destroy_task_memory(h);
            break;
        }
        ++injected;
        TaskArenaDescriptor q{};
        if (status != S::Ok && query_task_arena(h, &q) == S::Ok &&
            bind_task_arena(h, id_of(h), q.kernelVirtualBase, q.bytes, 4096u, &lease) == S::Ok) ++bound;
        if (bound != 0u || destroy_task_memory(h) != S::Ok || !same_accounting(base, accounting())) { ++leaked; break; }
    }
    std::printf("arena construction fault points=%u leaks=%u\n", injected, leaked);
    expect(injected > 50u && leaked == 0u && bound == 0u, "no construction fault leaks or yields a bindable arena");
}

static void test_binding()
{
    const FrameAccounting base = accounting();
    TaskMemoryHandle a = make_task();
    TaskMemoryHandle b = make_task();
    TaskArenaDescriptor da{}, db{};
    expect(arena_64k(a, &da) == S::Ok && arena_64k(b, &db) == S::Ok, "two owners, two arenas");
    expect(da.physicalBase + da.bytes <= db.physicalBase || db.physicalBase + db.bytes <= da.physicalBase, "disjoint");
    uint32_t la = 0u, lb = 0u;
    const uint64_t v = da.kernelVirtualBase;
    expect(bind_task_arena(a, da.taskId, v, da.bytes, 4096u, nullptr) == S::InvalidArgument, "lease output required");
    expect(bind_task_arena(a, 0u, v, da.bytes, 4096u, &la) == S::ArenaOwnerMismatch, "zero identity");
    expect(bind_task_arena(a, db.taskId, v, da.bytes, 4096u, &la) == S::ArenaOwnerMismatch, "wrong owner identity");
    expect(bind_task_arena(a, da.taskId, db.kernelVirtualBase, da.bytes, 4096u, &la) == S::ArenaInvalid, "another task's base");
    expect(bind_task_arena(a, da.taskId, v + 4096u, da.bytes, 4096u, &la) == S::ArenaInvalid, "shifted base");
    expect(bind_task_arena(a, da.taskId, v, da.bytes * 2u, 4096u, &la) == S::ArenaInvalid, "inflated size");
    expect(bind_task_arena(a, da.taskId, v, da.bytes, 16u, &la) == S::ArenaInvalid, "wrong alignment");
    expect(la == 0u, "no lease from any refusal");
    TaskMemoryHandle forged = a;
    ++forged.generation;
    expect(bind_task_arena(forged, da.taskId, v, da.bytes, 4096u, &la) == S::StaleHandle, "forged generation");
    expect(bind_task_arena(a, da.taskId, v, da.bytes, 4096u, &la) == S::Ok && la != 0u, "bound");
    expect(bind_task_arena(b, db.taskId, db.kernelVirtualBase, db.bytes, 4096u, &lb) == S::Ok && lb != la, "leases unique");
    uint32_t again = 0u;
    expect(bind_task_arena(a, da.taskId, v, da.bytes, 4096u, &again) == S::ArenaInUse && again == 0u, "double bind refused");
    expect(verify_task_arena(a) == S::Ok, "bound arena still verifies");

    // Teardown and reuse while referenced.
    expect(destroy_task_memory(a) == S::ArenaInUse, "owner cannot be destroyed under a runtime");
    expect(id_of(a) == da.taskId && verify_task_arena(a) == S::Ok, "refusal changes nothing");
    expect(release_task_frame(da.physicalBase, FrameKind::TaskPrivateData, da.taskId) == FrameStatus::FrameMapped,
           "arena frame cannot be released underneath the owner");
    expect(release_task_frame(da.physicalBase, FrameKind::TaskPrivateData, db.taskId) == FrameStatus::OwnershipMismatch,
           "wrong-owner frame release refused");
    ArenaQuiescence q = full_evidence();
    expect(unbind_task_arena(a, 0u, q) == S::ArenaLeaseMismatch, "zero lease");
    expect(unbind_task_arena(a, lb, q) == S::ArenaLeaseMismatch, "another owner's lease");
    expect(unbind_task_arena(forged, la, q) == S::StaleHandle, "forged owner");
    q = full_evidence(); q.managedReturned = false;
    expect(unbind_task_arena(a, la, q) == S::ArenaReferenced, "managed code still running");
    q = full_evidence(); q.transitionFramesBalanced = false;
    expect(unbind_task_arena(a, la, q) == S::ArenaReferenced, "transition frame outstanding");
    q = full_evidence(); q.runtimeShutdownCompleted = false;
    expect(unbind_task_arena(a, la, q) == S::ArenaReferenced, "runtime not shut down");
    q = full_evidence(); q.referenceCensusComplete = false;
    expect(unbind_task_arena(a, la, q) == S::ArenaReferenced, "census incomplete");
    q = full_evidence(); q.outstandingReferences = 1u;
    expect(unbind_task_arena(a, la, q) == S::ArenaReferenced, "one outstanding reference");
    expect(destroy_task_memory(a) == S::ArenaInUse, "still bound after every refusal");

    // Reference census.
    uint64_t words[6] = {v, v + da.bytes, v + 65535u, v - 1u, v + da.bytes + 1u, 0u};
    uint32_t references = 0u;
    expect(count_arena_references(a, words, 6u, &references) == S::Ok && references == 3u,
           "base, interior and limit counted; outside values not");
    expect(count_arena_references(b, words, 6u, &references) == S::Ok && references == 3u + 0u, "census is per arena");
    expect(count_arena_references(a, nullptr, 1u, &references) == S::InvalidArgument, "null census range");
    references = UINT32_MAX;
    expect(count_arena_references(a, words, 6u, &references) == S::Ok && references == UINT32_MAX, "census saturates");

    expect(unbind_task_arena(a, la, full_evidence()) == S::Ok, "complete evidence unbinds");
    expect(unbind_task_arena(a, la, full_evidence()) == S::ArenaInvalid, "double release refused");
    uint32_t next = 0u;
    expect(bind_task_arena(a, da.taskId, v, da.bytes, 4096u, &next) == S::Ok && next > lb, "leases are never reused");
    expect(unbind_task_arena(a, la, full_evidence()) == S::ArenaLeaseMismatch, "old lease refused after rebind");
    expect(unbind_task_arena(a, next, full_evidence()) == S::Ok, "current lease accepted");
    expect(destroy_task_memory(a) == S::Ok && destroy_task_memory(a) == S::StaleHandle, "destroyed once");
    // Reuse by a new owner.
    std::memset(reinterpret_cast<void*>(static_cast<uintptr_t>(db.kernelVirtualBase)), 0x5A, 65536u);
    TaskMemoryHandle c = make_task();
    TaskArenaDescriptor dc{};
    expect(arena_64k(c, &dc) == S::Ok && dc.physicalBase == da.physicalBase && dc.taskId != da.taskId, "frames reused");
    expect(verify_task_arena_zero(c) == S::Ok, "reused arena is zero");
    expect(bind_task_arena(a, da.taskId, v, da.bytes, 4096u, &again) == S::StaleHandle, "old handle cannot reach the reuse");
    expect(bind_task_arena(c, da.taskId, v, da.bytes, 4096u, &again) == S::ArenaOwnerMismatch, "old identity cannot either");
    expect(verify_task_arena(b) == S::Ok && verify_task_arena_zero(b) == S::ArenaNotZero, "neighbour untouched");
    expect(destroy_task_memory(c) == S::Ok, "reuse released");
    expect(unbind_task_arena(b, lb, full_evidence()) == S::Ok && destroy_task_memory(b) == S::Ok &&
           same_accounting(base, accounting()), "baseline");
}

static void test_contract_check()
{
    alignas(4096) static uint8_t memory[65536u + 4096u];
    guidexos_nativeaot_task_arena_binding good{};
    good.magic = GUIDEXOS_TASK_ARENA_BINDING_MAGIC;
    good.version = GUIDEXOS_TASK_ARENA_CONTRACT_VERSION;
    good.structure_size = sizeof(good);
    good.task_id = 1u; good.owner_generation = 1u; good.lease = 1u;
    good.base = reinterpret_cast<uintptr_t>(memory);
    good.bytes = 65536u; good.alignment = 4096u;
    const uint64_t image = 0x100000000ull, span = 0x200000u;
    const auto check = [&](const guidexos_nativeaot_task_arena_binding& b) {
        return guidexos_nativeaot_task_arena_check(&b, image, span);
    };
    expect(sizeof(good) == 56u && sizeof(guidexos_nativeaot_task_arena_record) == 80u, "contract layout");
    expect(check(good) == GUIDEXOS_TASK_ARENA_BIND_OK, "valid binding");
    expect(guidexos_nativeaot_task_arena_check(nullptr, image, span) == GUIDEXOS_TASK_ARENA_BIND_BAD_HEADER, "null binding");
    auto b = good; b.magic ^= 1u;
    expect(check(b) == GUIDEXOS_TASK_ARENA_BIND_BAD_HEADER, "bad magic");
    b = good; b.version = 2u; expect(check(b) == GUIDEXOS_TASK_ARENA_BIND_BAD_HEADER, "bad version");
    b = good; b.structure_size = 8u; expect(check(b) == GUIDEXOS_TASK_ARENA_BIND_BAD_HEADER, "bad size");
    b = good; b.reserved = 1u; expect(check(b) == GUIDEXOS_TASK_ARENA_BIND_BAD_HEADER, "reserved set");
    b = good; b.task_id = 0u; expect(check(b) == GUIDEXOS_TASK_ARENA_BIND_BAD_IDENTITY, "no task");
    b = good; b.owner_generation = 0u; expect(check(b) == GUIDEXOS_TASK_ARENA_BIND_BAD_IDENTITY, "no generation");
    b = good; b.lease = 0u; expect(check(b) == GUIDEXOS_TASK_ARENA_BIND_BAD_IDENTITY, "no lease");
    b = good; b.base = 0u; expect(check(b) == GUIDEXOS_TASK_ARENA_BIND_BAD_RANGE, "null base");
    b = good; b.base += 16u; expect(check(b) == GUIDEXOS_TASK_ARENA_BIND_BAD_RANGE, "unaligned base");
    b = good; b.bytes = 32768u; expect(check(b) == GUIDEXOS_TASK_ARENA_BIND_BAD_RANGE, "smaller arena");
    b = good; b.bytes = 131072u; expect(check(b) == GUIDEXOS_TASK_ARENA_BIND_BAD_RANGE, "larger arena");
    b = good; b.alignment = 16u; expect(check(b) == GUIDEXOS_TASK_ARENA_BIND_BAD_RANGE, "wrong alignment");
    b = good; b.base = 0xFFFFFFFFFFFFF000ull; expect(check(b) == GUIDEXOS_TASK_ARENA_BIND_BAD_RANGE, "wrapping base");
    b = good; b.base = image + 0x1000u; expect(check(b) == GUIDEXOS_TASK_ARENA_BIND_OVERLAPS_IMAGE, "inside the image");
    b = good; b.base = image - 0xF000u; expect(check(b) == GUIDEXOS_TASK_ARENA_BIND_OVERLAPS_IMAGE, "straddles the image");
    memory[65535] = 1u; expect(check(good) == GUIDEXOS_TASK_ARENA_BIND_NOT_ZERO, "dirty arena");
    memory[65535] = 0u; memory[65536] = 1u; expect(check(good) == GUIDEXOS_TASK_ARENA_BIND_OK, "reads only the arena");
}

// Simulated writer: lays out what the fixture leaves behind.
static const uint64_t kFakeImage = 0x100000000ull;
static TaskArenaExecution simulate_managed(TaskArenaSession& s)
{
    guidexos_nativeaot_task_arena_record* r = static_cast<guidexos_nativeaot_task_arena_record*>(s.record);
    uint64_t* w = reinterpret_cast<uint64_t*>(static_cast<uintptr_t>(s.arena.kernelVirtualBase));
    w[0] = kFakeImage + 0x1000u;
    w[1] = 256u;
    uint8_t* data = reinterpret_cast<uint8_t*>(w + 2);
    uint32_t sum = 2166136261u;
    for (uint32_t i = 0; i < 256u; ++i) {
        data[i] = static_cast<uint8_t>(i * 7u + (s.taskAId & 0xFFu));
        sum = (sum ^ data[i]) * 16777619u;
    }
    uint64_t* node = w + 34;
    node[0] = kFakeImage + 0x2000u;
    node[1] = sum ^ s.taskAId;
    r->entry_marker = GUIDEXOS_TASK_ARENA_ENTRY_MARKER;
    r->array_object = reinterpret_cast<uintptr_t>(w);
    r->array_data = r->array_object + 16u;
    r->array_length = 256u;
    r->checksum = sum;
    r->node_object = reinterpret_cast<uintptr_t>(node);
    r->node_value = sum ^ s.taskAId;
    r->completion_marker = GUIDEXOS_TASK_ARENA_COMPLETION_MARKER;
    TaskArenaExecution e{};
    e.managedReturn = GUIDEXOS_TASK_ARENA_FIXTURE_RETURN;
    e.managedReturned = e.transitionFramesBalanced = true;
    e.allocationCursor = r->node_object + 24u;
    e.allocationLimit = s.arena.kernelVirtualBase + s.arena.bytes;
    e.imageBase = kFakeImage;
    e.imageBytes = 0x200000u;
    e.outstandingReferences = 2u;
    return e;
}

static void force_reclaim(TaskArenaSession& s)
{
    expect(unbind_task_arena(s.taskA, s.arena.lease, full_evidence()) == S::Ok && destroy_task_memory(s.taskA) == S::Ok,
           "test-only reclaim of the retained arena");
}

static void test_session()
{
    const FrameAccounting base = accounting();
    TaskArenaSession s{};
    TaskArenaSessionReport r{};
    expect(begin_task_arena_session(nullptr) == S::InvalidArgument, "null session");
    expect(finish_task_arena_session(&s, TaskArenaExecution{}, &r) == S::InvalidArgument, "inactive session");
    expect(begin_task_arena_session(&s) == S::Ok && s.active && s.ownedFrames == 21u && s.budgetFrames == 128u,
           "session holds 21 of 128 frames");
    expect(s.arena.state == TaskArenaState::Bound && s.arena.lease != 0u, "session arena bound");
    TaskArenaExecution e = simulate_managed(s);
    expect(finish_task_arena_session(&s, e, &r) == S::Ok && r.status == S::Ok && r.failedCheck == 0u, "session passes");
    if (r.status != S::Ok) std::printf("  session failed at check %u\n", r.failedCheck);
    expect(r.managedVerified && r.objectsVerified == 2u && r.consumedBytes == 296u, "managed result verified");
    expect(r.unbindDecision == S::ArenaReferenced && r.destroyDecision == S::ArenaInUse && !r.arenaReclaimed && r.arenaRetained,
           "live managed arena is retained, not reclaimed");
    expect(r.nativeArenaReclaimed && r.framesReusedByB == 16u && r.taskBFresh, "native-only arena reclaimed and reused by B");
    expect(r.staleRefusals == 8u && r.budgetEnforced && r.sentinelIntact && r.kernelRootUnchanged, "refusals, budget, sentinel");
    expect(accounting().freeFrames == base.freeFrames - 21u && r.retainedFrames == 21u, "only A's frames stay owned");
    expect(finish_task_arena_session(&s, e, &r) == S::InvalidArgument, "a session finishes once");
    expect(destroy_task_memory(s.taskA) == S::ArenaInUse, "A still protected afterwards");
    force_reclaim(s);
    expect(same_accounting(base, accounting()), "baseline after test-only reclaim");

    // Each tampering must be caught, and must not free A.
    for (uint32_t kind = 0; kind < 17u; ++kind) {
        expect(begin_task_arena_session(&s) == S::Ok, "session begins");
        e = simulate_managed(s);
        guidexos_nativeaot_task_arena_record* record = static_cast<guidexos_nativeaot_task_arena_record*>(s.record);
        uint64_t* w = reinterpret_cast<uint64_t*>(static_cast<uintptr_t>(s.arena.kernelVirtualBase));
        switch (kind) {
        case 0: e.managedReturn = 0; break;
        case 1: record->entry_marker = 0u; break;
        case 2: record->completion_marker = 0u; break;
        case 3: record->task_id += 1u; break;
        case 4: record->arena_base += 4096u; break;
        case 5: reinterpret_cast<uint8_t*>(w)[16 + 100] ^= 1u; break;
        case 6: record->checksum ^= 1u; break;
        case 7: record->array_object = kFakeImage + 0x3000u; record->array_data = record->array_object + 16u; break;
        case 8: record->node_object = s.arena.kernelVirtualBase + s.arena.bytes - 8u; break;
        case 9: w[0] = 0x1234u; break;
        case 10: w[34] = 0x1234u; break;
        case 11: e.allocationCursor = s.arena.kernelVirtualBase; break;
        case 12: e.allocationLimit = kFakeImage + 0x20000u; break;
        case 13: e.allocationCursor = record->array_object + 64u; break;
        case 14: e.managedReturned = false; break;
        case 15: // the sentinel is damaged by someone else
            static_cast<uint64_t*>(task_frame_pointer(s.sentinelData, FrameKind::TaskPrivateData, s.sentinelTask))[9] ^= 1u;
            break;
        case 16: e.allocationLimit += 4096u; break; // the runtime believes the arena is larger
        }
        const S status = finish_task_arena_session(&s, e, &r);
        char label[64];
        std::snprintf(label, sizeof(label), "tampering %u is detected and A stays owned", kind);
        expect(status == S::LifecycleMismatch && r.failedCheck != 0u && !r.arenaRetained && !r.arenaReclaimed &&
               destroy_task_memory(s.taskA) == S::ArenaInUse, label);
        force_reclaim(s);
        expect(same_accounting(base, accounting()), "no other frame leaks on failure");
    }

    // Startup failure before managed entry, and refusal after it.
    expect(begin_task_arena_session(&s) == S::Ok, "session begins");
    expect(abandon_task_arena_session(&s, true) == S::ArenaInUse && s.active, "no abandon after managed entry");
    expect(abandon_task_arena_session(&s, false) == S::Ok && !s.active && same_accounting(base, accounting()),
           "never-entered session is reclaimed");
    expect(abandon_task_arena_session(&s, false) == S::InvalidArgument, "abandon once");

    // Begin fails closed when no slot is left.
    TaskMemoryHandle fill[3];
    for (TaskMemoryHandle& h : fill) h = make_task();
    expect(begin_task_arena_session(&s) == S::NoFreeSlot && !s.active, "begin fails closed without slots");
    for (TaskMemoryHandle& h : fill) (void)destroy_task_memory(h);
    expect(same_accounting(base, accounting()), "failed begin leaves nothing");
}

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (!arena_rig::initialize()) return 2;
    test_contract();
    test_arguments_and_budget();
    test_partial_and_fragmented();
    test_binding();
    test_contract_check();
    test_session();
    TaskLifecycleReport life{};
    expect(run_task_lifecycle_fixture(4u, &life) == S::Ok, "R3B1 lifecycle fixture still passes afterwards");
    std::printf("DOTNET_TASK_MANAGED_ARENA checks=%u failures=%u\n", s_checks, s_failures);
    return s_failures == 0u ? 0 : 1;
}
