// RECOVERY3-R3B2 hosted execution of the real fixture image.
//
// Maps the converted ELF at its fixed base in a Windows process, gives it an
// arena owned by a task of the production adapter, and calls its real entry
// point: the same startup wrapper, runtime pack, allocator and compiled C#
// that the guest runs. Only the platform tables, the serial port and the TLS
// vector are host stand-ins. It proves code paths, not the guest environment:
// no guideXOS paging, interrupts or stacks are involved.
//
// usage: dotnet_task_arena_image_test <fixture.elf> <run|exhaust|header|
//        identity|range|image|dirty|nomagic|unbound>

#define _WIN32_WINNT 0x0A00
#include "dotnet_task_arena_rig.h"

#include <windows.h>

#include <cstdlib>
#include <string>
#include <vector>

#include "../tools/dotnet/runtime-pack/src/platform/guidexos_nativeaot_gc_startup_platform_contract.h"
#include "../tools/dotnet/runtime-pack/src/platform/guidexos_nativeaot_pal_contract.h"

using namespace arena_rig;

static const uint64_t kImageBase = 0x100000000ull;
static uint64_t s_imageBytes = 0u;
alignas(16) static uint8_t s_tlsBlock[0x110];
static const uint32_t kCell = GUIDEXOS_TASK_ARENA_TLS_THREAD_OFFSET;
static const uint32_t kTransitionFrame = kCell + GUIDEXOS_TASK_ARENA_TRANSITION_FRAME_OFFSET;
static uint64_t tls_word(uint32_t offset) { return *reinterpret_cast<const volatile uint64_t*>(s_tlsBlock + offset); }
static uint32_t s_liveFrames = 0u;
static std::string s_serial;
static uint32_t s_checks = 0u, s_failures = 0u;
static uint32_t s_logs = 0u, s_workers = 0u;
static std::string s_mode;
static TaskArenaSession s_session;

static void expect(bool condition, const char* label)
{
    ++s_checks;
    if (!condition) { std::printf("FAIL: %s\n", label); ++s_failures; }
}

[[noreturn]] static void done()
{
    std::printf("DOTNET_TASK_ARENA_IMAGE mode=%s checks=%u failures=%u\n", s_mode.c_str(), s_checks, s_failures);
    std::fflush(stdout);
    ExitProcess(s_failures == 0u ? 0u : 1u);
}

struct Segment { uint64_t va, memory; uint32_t flags; };
static std::vector<Segment> s_segments;

static bool load(const char* path, uint64_t* entry)
{
    FILE* file = std::fopen(path, "rb");
    if (!file) return false;
    std::vector<uint8_t> elf;
    uint8_t buffer[65536];
    size_t got;
    while ((got = std::fread(buffer, 1, sizeof(buffer), file)) != 0) elf.insert(elf.end(), buffer, buffer + got);
    std::fclose(file);
    if (elf.size() < 64 || std::memcmp(elf.data(), "\x7f" "ELF", 4) != 0) return false;
    *entry = *reinterpret_cast<uint64_t*>(&elf[24]);
    const uint64_t ph = *reinterpret_cast<uint64_t*>(&elf[32]);
    const uint16_t count = *reinterpret_cast<uint16_t*>(&elf[56]);
    uint64_t high = 0;
    for (uint16_t i = 0; i < count; ++i) {
        const uint8_t* p = &elf[ph + i * 56u];
        if (*reinterpret_cast<const uint32_t*>(p) != 1u) continue;
        const Segment s = {*reinterpret_cast<const uint64_t*>(p + 16), *reinterpret_cast<const uint64_t*>(p + 40),
                           *reinterpret_cast<const uint32_t*>(p + 4)};
        s_segments.push_back(s);
        if (s.va + s.memory > high) high = s.va + s.memory;
    }
    s_imageBytes = ((high + 4095u) & ~4095ull) - kImageBase;
    if (VirtualAlloc(reinterpret_cast<void*>(kImageBase), s_imageBytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) !=
        reinterpret_cast<void*>(kImageBase)) {
        return false;
    }
    for (uint16_t i = 0; i < count; ++i) {
        const uint8_t* p = &elf[ph + i * 56u];
        if (*reinterpret_cast<const uint32_t*>(p) != 1u) continue;
        std::memcpy(reinterpret_cast<void*>(*reinterpret_cast<const uint64_t*>(p + 16)),
                    &elf[*reinterpret_cast<const uint64_t*>(p + 8)], *reinterpret_cast<const uint64_t*>(p + 32));
    }
    for (const Segment& s : s_segments) {
        DWORD old = 0;
        const DWORD protection = (s.flags & 1u) ? PAGE_EXECUTE_READ : (s.flags & 2u) ? PAGE_READWRITE : PAGE_READONLY;
        if (!VirtualProtect(reinterpret_cast<void*>(s.va), s.memory, protection, &old)) return false;
    }
    return true;
}

// guideXosFailFast ends in __fastfail(7), which Windows does not let a process
// observe. Exhaust mode alone replaces that one int 29h in the mapped copy with
// ud2, so memory can be inspected at the point of refusal.
static uint64_t s_fastFailSite = 0u;
static bool arm_fast_fail()
{
    static const uint8_t pattern[7] = {0xB9u, 0x07u, 0u, 0u, 0u, 0xCDu, 0x29u};
    uint32_t found = 0u;
    for (const Segment& s : s_segments) {
        if ((s.flags & 1u) == 0u) continue;
        for (uint64_t at = s.va; at + 7u <= s.va + s.memory; ++at) {
            if (std::memcmp(reinterpret_cast<const void*>(at), pattern, 7) == 0) { s_fastFailSite = at + 5u; ++found; }
        }
    }
    if (found != 1u) return false;
    DWORD old = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(s_fastFailSite), 2, PAGE_EXECUTE_READWRITE, &old)) return false;
    uint8_t* site = reinterpret_cast<uint8_t*>(s_fastFailSite);
    site[0] = 0x0Fu; site[1] = 0x0Bu;
    return VirtualProtect(site, 2, old, &old) != 0;
}
[[noreturn]] static void bounded_fail_fast();

// COM1 stand-in: the runtime pack writes its telemetry with in/out.
static LONG CALLBACK serial_port(EXCEPTION_POINTERS* info)
{
    CONTEXT* c = info->ContextRecord;
    const uint8_t* ip = reinterpret_cast<const uint8_t*>(c->Rip);
    if (info->ExceptionRecord->ExceptionCode == static_cast<DWORD>(EXCEPTION_PRIV_INSTRUCTION) &&
        c->Rip >= kImageBase && c->Rip < kImageBase + s_imageBytes) {
        if (*ip == 0xECu) { // in al, dx
            c->Rax = (c->Rax & ~0xFFull) | 0x20u;
            ++c->Rip;
            return EXCEPTION_CONTINUE_EXECUTION;
        }
        if (*ip == 0xEEu) { // out dx, al
            if ((c->Rdx & 0xFFFFu) == 0x3F8u) s_serial.push_back(static_cast<char>(c->Rax));
            ++c->Rip;
            return EXCEPTION_CONTINUE_EXECUTION;
        }
    }
    if (s_fastFailSite != 0u && c->Rip == s_fastFailSite) bounded_fail_fast();
    std::printf("%s\nunexpected exception %08lX rip=%llX\n", s_serial.c_str(), info->ExceptionRecord->ExceptionCode,
                static_cast<unsigned long long>(c->Rip));
    std::fflush(stdout);
    ExitProcess(3);
}

static void check_exhaustion()
{
    const guidexos_nativeaot_task_arena_record* r =
        static_cast<const guidexos_nativeaot_task_arena_record*>(s_session.record);
    // 4096-byte arrays cost 4112 (16-byte header, 8-byte alignment).
    std::printf("exhaust arrays=%u last=%llX\n", r->array_length, static_cast<unsigned long long>(r->array_object));
    expect(r->array_length >= 10u && r->array_length <= 65536u / 4112u, "allocations stop at the arena bound");
    expect(r->array_object >= s_session.arena.kernelVirtualBase &&
           r->array_object + 4112u <= s_session.arena.kernelVirtualBase + 65536u, "the last object is inside the arena");
    const uint8_t* after = reinterpret_cast<const uint8_t*>(
        static_cast<uintptr_t>(s_session.arena.kernelVirtualBase + 65536u));
    bool clean = true;
    for (uint32_t i = 0; i < 4096u; ++i) clean = clean && after[i] == 0u;
    expect(clean, "nothing is written past the arena");
    expect(s_serial.find("[NATIVEAOT-HEAP-STAT] phase=failfast") != std::string::npos, "telemetry reports the fail-fast");
    expect(destroy_task_memory(s_session.taskA) == TaskMemoryStatus::ArenaInUse, "a dead runtime still blocks reclamation");
}

[[noreturn]] static void bounded_fail_fast()
{
    std::printf("%s\n", s_serial.c_str());
    expect(s_serial.find("phase=failfast") != std::string::npos &&
           s_serial.find("reason=0000000000000006") != std::string::npos,
           "exhaustion is the runtime's bounded reason-6 fail-fast");
    check_exhaustion();
    done();
}

static void GUIDEXOS_NATIVEAOT_PAL_CALL fail_fast(uint32_t reason, uintptr_t detail)
{
    std::printf("%s\nFAIL_FAST reason=%X detail=%llX\n", s_serial.c_str(), reason, static_cast<unsigned long long>(detail));
    expect(false, "unexpected PAL fail-fast");
    done();
}

typedef uintptr_t U;
static uint64_t GUIDEXOS_NATIVEAOT_PAL_CALL tid() { return GetCurrentThreadId(); }
static int32_t GUIDEXOS_NATIVEAOT_PAL_CALL bounds(guidexos_nativeaot_pal_stack_bounds_value* v)
{
    ULONG_PTR low = 0, high = 0;
    GetCurrentThreadStackLimits(&low, &high);
    v->low = low; v->high = high; v->current = reinterpret_cast<U>(&low);
    return 0;
}
static void* s_fls[64];
static uint32_t s_flsCount = 0u;
static uint32_t GUIDEXOS_NATIVEAOT_PAL_CALL fls_alloc(guidexos_nativeaot_pal_win64_detach_callback) { return s_flsCount++; }
static int32_t GUIDEXOS_NATIVEAOT_PAL_CALL fls_free(uint32_t) { return 0; }
static void* GUIDEXOS_NATIVEAOT_PAL_CALL fls_get(uint32_t i) { return i < 64u ? s_fls[i] : nullptr; }
static int32_t GUIDEXOS_NATIVEAOT_PAL_CALL fls_set(uint32_t i, void* v) { if (i >= 64u) return -1; s_fls[i] = v; return 0; }
// Accepted, never scheduled: the guest enters with interrupts disabled, so no
// worker runs before the fixture returns there either.
static int32_t GUIDEXOS_NATIVEAOT_PAL_CALL worker(guidexos_nativeaot_pal_win64_worker_entry, void*, U,
                                                 guidexos_nativeaot_pal_worker_handle* h)
{ *h = guidexos_nativeaot_pal_worker_handle{s_workers++, 1u, 1u, 0u}; return 0; }
static int32_t GUIDEXOS_NATIVEAOT_PAL_CALL join(guidexos_nativeaot_pal_worker_handle, uint32_t, U*) { return 1; }
static int32_t GUIDEXOS_NATIVEAOT_PAL_CALL destroy(guidexos_nativeaot_pal_worker_handle) { return 0; }
static uint64_t GUIDEXOS_NATIVEAOT_PAL_CALL ticks() { return GetTickCount64() / 10u; }
static uint64_t GUIDEXOS_NATIVEAOT_PAL_CALL frequency() { return 100u; }
static uint64_t GUIDEXOS_NATIVEAOT_PAL_CALL millis() { return GetTickCount64() + 1u; }
static void GUIDEXOS_NATIVEAOT_PAL_CALL sleep_ms(uint32_t) {}
static void GUIDEXOS_NATIVEAOT_PAL_CALL yield_now() {}

static uint64_t GUIDEXOS_NATIVEAOT_PAL_CALL l_tid(void*) { return tid(); }
static int32_t GUIDEXOS_NATIVEAOT_PAL_CALL l_bounds(void*, U* low, U* high, U* current)
{
    guidexos_nativeaot_pal_stack_bounds_value v{};
    bounds(&v);
    *low = v.low; *high = v.high; *current = v.current;
    return 0;
}
static uint64_t GUIDEXOS_NATIVEAOT_PAL_CALL l_counter(void*) { return ticks(); }
static uint64_t GUIDEXOS_NATIVEAOT_PAL_CALL l_frequency(void*) { return 100u; }
static int32_t GUIDEXOS_NATIVEAOT_PAL_CALL l_sleep(void*, uint32_t) { return 0; }
static int32_t GUIDEXOS_NATIVEAOT_PAL_CALL l_yield(void*) { return 0; }
static void* GUIDEXOS_NATIVEAOT_PAL_CALL l_module(void*, const void*) { return reinterpret_cast<void*>(kImageBase); }
static void* GUIDEXOS_NATIVEAOT_PAL_CALL l_resolve(void*, void*, const char*) { return nullptr; }
static void GUIDEXOS_NATIVEAOT_PAL_CALL l_fail(void*, uint32_t reason) { fail_fast(reason, 0u); }
static void* GUIDEXOS_NATIVEAOT_PAL_CALL l_alloc(void*, void* at, U size, uint32_t type, uint32_t)
{ return VirtualAlloc(at, size, type | MEM_RESERVE, PAGE_READWRITE); }
static int32_t GUIDEXOS_NATIVEAOT_PAL_CALL l_free(void*, void* at, U size, uint32_t type)
{ return VirtualFree(at, type == MEM_RELEASE ? 0u : size, type) ? 0 : -1; }
static int32_t GUIDEXOS_NATIVEAOT_PAL_CALL l_protect(void*, void*, U, uint32_t, uint32_t* old)
{ if (old) *old = 4u; return 1; }

static void* GUIDEXOS_NATIVEAOT_PAL_CALL g_event(uint32_t manual, uint32_t initial) { return CreateEventA(nullptr, manual != 0, initial != 0, nullptr); }
static int32_t GUIDEXOS_NATIVEAOT_PAL_CALL g_set(void* h) { return SetEvent(h) ? 0 : -1; }
static int32_t GUIDEXOS_NATIVEAOT_PAL_CALL g_reset_event(void* h) { return ResetEvent(h) ? 0 : -1; }
static int32_t GUIDEXOS_NATIVEAOT_PAL_CALL g_wait(void* h, uint32_t t) { return static_cast<int32_t>(WaitForSingleObject(h, t)); }
static int32_t GUIDEXOS_NATIVEAOT_PAL_CALL g_close(void* h) { return CloseHandle(h) ? 0 : -1; }
static void* GUIDEXOS_NATIVEAOT_PAL_CALL g_reserve(U size, U, uint32_t, uint16_t) { return VirtualAlloc(nullptr, size, MEM_RESERVE, PAGE_READWRITE); }
static int32_t GUIDEXOS_NATIVEAOT_PAL_CALL g_commit(void* a, U s, uint16_t) { return VirtualAlloc(a, s, MEM_COMMIT, PAGE_READWRITE) ? 0 : -1; }
static int32_t GUIDEXOS_NATIVEAOT_PAL_CALL g_decommit(void* a, U s, uint16_t) { return VirtualFree(a, s, MEM_DECOMMIT) ? 0 : -1; }
static int32_t GUIDEXOS_NATIVEAOT_PAL_CALL g_release(void* a, U, uint16_t) { return VirtualFree(a, 0, MEM_RELEASE) ? 0 : -1; }
static int32_t GUIDEXOS_NATIVEAOT_PAL_CALL g_reset(void*, U, uint32_t) { return 0; }
static uint32_t GUIDEXOS_NATIVEAOT_PAL_CALL g_page() { return 4096u; }
static uint64_t GUIDEXOS_NATIVEAOT_PAL_CALL g_limit() { return 1ull << 32; }
static uint64_t GUIDEXOS_NATIVEAOT_PAL_CALL g_physical(uint32_t* r) { if (r) *r = 0u; return 1ull << 30; }
static void GUIDEXOS_NATIVEAOT_PAL_CALL g_status(uint64_t, uint32_t* l, uint64_t* p, uint64_t* f)
{ if (l) *l = 0u; if (p) *p = 1ull << 30; if (f) *f = 1ull << 30; }

struct Host { uint32_t size, version; int32_t (GUIDEXOS_NATIVEAOT_PAL_CALL* log)(void*, uint8_t*); uint64_t rest[14]; };
struct App { uint32_t size, api; Host* host; void* userData; uint64_t rest[5]; };
struct Startup {
    void *legacy, *pal, *gc, *app;
    int (*installTls)(void);
    void (*marker)(uint32_t);
    uint64_t magic;
    const guidexos_nativeaot_task_arena_binding* binding;
};

static int32_t GUIDEXOS_NATIVEAOT_PAL_CALL host_log(void*, uint8_t* text)
{
    ++s_logs;
    if (tls_word(kTransitionFrame) != GUIDEXOS_TASK_ARENA_TRANSITION_IDLE) ++s_liveFrames;
    s_serial += "[C102-MANAGED-OUTPUT] ";
    s_serial += reinterpret_cast<const char*>(text);
    s_serial += "\n";
    return 0;
}

// The image reads its TLS block through gs:[0x58][_tls_index], index 0. The
// process keeps its own vector; slot 0 is swapped while the image runs.
static void* s_tlsVector[256];
static int install_tls(void) { return 0; }
static uint32_t s_lastStage = 0u;
static void marker(uint32_t stage) { s_lastStage = stage; }

typedef int32_t (GUIDEXOS_NATIVEAOT_PAL_CALL* Entry)(void*);
static int32_t enter_image(Entry entry, Startup* startup)
{
    void** original = reinterpret_cast<void**>(__readgsqword(0x58));
    std::memcpy(s_tlsVector, original, 64u * sizeof(void*));
    s_tlsVector[0] = s_tlsBlock;
    __writegsqword(0x58, reinterpret_cast<uint64_t>(s_tlsVector));
    const int32_t result = entry(startup);
    __writegsqword(0x58, reinterpret_cast<uint64_t>(original));
    return result;
}

int main(int argc, char** argv)
{
    if (argc != 3) return 2;
    s_mode = argv[2];
    AddVectoredExceptionHandler(1, &serial_port);
    uint64_t entryAddress = 0u;
    if (!load(argv[1], &entryAddress) || !arena_rig::initialize()) { std::printf("setup failed\n"); return 2; }
    const FrameAccounting baseline = accounting();
    expect(begin_task_arena_session(&s_session) == TaskMemoryStatus::Ok, "native owner A and its arena exist");
    guidexos_nativeaot_task_arena_record* record = static_cast<guidexos_nativeaot_task_arena_record*>(s_session.record);

    guidexos_nativeaot_pal_hooks legacy{};
    legacy.size = sizeof(legacy); legacy.abi_version = GUIDEXOS_NATIVEAOT_PAL_ABI_VERSION;
    legacy.current_thread_id = l_tid; legacy.stack_bounds = l_bounds; legacy.counter = l_counter;
    legacy.frequency = l_frequency; legacy.sleep_milliseconds = l_sleep; legacy.yield = l_yield;
    legacy.static_module_from_pointer = l_module; legacy.static_resolve = l_resolve; legacy.fail_fast = l_fail;
    legacy.virtual_alloc = l_alloc; legacy.virtual_free = l_free; legacy.virtual_protect = l_protect;
    guidexos_nativeaot_pal_hook_table_v1 pal{};
    pal.magic = GUIDEXOS_NATIVEAOT_PAL_HOOK_MAGIC; pal.abi_version = GUIDEXOS_NATIVEAOT_PAL_HOOK_ABI_VERSION;
    pal.structure_size = sizeof(pal); pal.capability_bits = GUIDEXOS_NATIVEAOT_PAL_CAP_REQUIRED;
    pal.installation_generation = 1u; pal.artifact_base = kImageBase; pal.artifact_size = s_imageBytes;
    pal.current_thread_id = tid; pal.query_current_stack_bounds = bounds;
    pal.fls_allocate = fls_alloc; pal.fls_release = fls_free; pal.fls_get = fls_get; pal.fls_set = fls_set;
    pal.create_worker = worker; pal.join_worker = join; pal.destroy_worker_handle = destroy;
    pal.query_counter = ticks; pal.query_counter_frequency = frequency; pal.monotonic_milliseconds = millis;
    pal.sleep_milliseconds = sleep_ms; pal.yield_thread = yield_now; pal.fail_fast = fail_fast;
    guidexos_nativeaot_gc_startup_platform_table_v1 gc{};
    gc.magic = GUIDEXOS_NATIVEAOT_GC_PLATFORM_MAGIC; gc.abi_version = GUIDEXOS_NATIVEAOT_GC_PLATFORM_ABI_VERSION;
    gc.structure_size = sizeof(gc); gc.capability_bits = GUIDEXOS_NATIVEAOT_GC_CAP_REQUIRED; gc.installation_generation = 1u;
    gc.create_event = g_event; gc.set_event = g_set; gc.reset_event = g_reset_event; gc.wait_event = g_wait; gc.close_event = g_close;
    gc.reserve = g_reserve; gc.commit = g_commit; gc.decommit = g_decommit; gc.release = g_release; gc.reset = g_reset;
    gc.page_size = g_page; gc.allocation_granularity = g_page; gc.virtual_memory_limit = g_limit;
    gc.physical_memory_limit = g_physical; gc.memory_status = g_status;

    Host host{128u, 4u, host_log, {}};
    App app{64u, 0u, &host, record, {}};
    guidexos_nativeaot_task_arena_binding binding{};
    make_task_arena_binding(s_session, &binding);
    Startup startup{&legacy, &pal, &gc, &app, install_tls, marker, GUIDEXOS_TASK_ARENA_STARTUP_MAGIC, &binding};
    const Entry entry = reinterpret_cast<Entry>(entryAddress);

    int32_t expectedFailure = -107;
    bool negative = true;
    if (s_mode == "header") binding.magic ^= 1u;
    else if (s_mode == "identity") binding.lease = 0u;
    else if (s_mode == "range") binding.bytes = 131072u;
    else if (s_mode == "image") binding.base = kImageBase + 0xF1000u;
    else if (s_mode == "dirty") reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(binding.base))[40000] = 1u;
    else if (s_mode == "unbound") startup.binding = nullptr;
    else if (s_mode == "nomagic") { startup.magic = 0u; expectedFailure = -106; }
    else if (s_mode == "run" || s_mode == "exhaust") negative = false;
    else return 2;
    if (negative) {
        const int32_t result = enter_image(entry, &startup);
        expect(result == expectedFailure, "bad binding is refused before the runtime starts");
        expect(s_logs == 0u && record->entry_marker == 0u && s_lastStage == 0u, "no managed code ran");
        if (s_mode != "nomagic") {
            // A failed startup is terminal; a good binding does not revive it.
            make_task_arena_binding(s_session, &binding);
            startup.binding = &binding;
            expect(enter_image(entry, &startup) == -108, "failed image cannot be restarted");
        }
        expect(abandon_task_arena_session(&s_session, false) == TaskMemoryStatus::Ok &&
               same_accounting(baseline, accounting()), "never-entered arena is reclaimed");
        done();
    }

    if (s_mode == "exhaust") {
        record->command = GUIDEXOS_TASK_ARENA_COMMAND_EXHAUST;
        if (!arm_fast_fail()) { std::printf("fast-fail site not unique\n"); return 2; }
    }
    const uint64_t transitionBefore = tls_word(kTransitionFrame);
    const int32_t returned = enter_image(entry, &startup);
    std::printf("%s", s_serial.c_str());
    const uint64_t transitionAfter = tls_word(kTransitionFrame);
    std::printf("returned=%X stage=%u workers=%u transition-before=%llX after=%llX\n", static_cast<uint32_t>(returned),
                s_lastStage, s_workers, static_cast<unsigned long long>(transitionBefore),
                static_cast<unsigned long long>(transitionAfter));
    expect(returned == GUIDEXOS_TASK_ARENA_FIXTURE_RETURN, "real managed code returned the expected value");
    expect(s_logs == 2u && s_serial.find("C102-MANAGED-ENTRY") != std::string::npos &&
           s_serial.find("C102-MANAGED-PASS") != std::string::npos, "managed host callbacks ran");
    expect(s_liveFrames == 2u, "a transition frame is live while managed code runs");
    expect(transitionBefore == GUIDEXOS_TASK_ARENA_TRANSITION_IDLE &&
           transitionAfter == GUIDEXOS_TASK_ARENA_TRANSITION_IDLE, "no transition frame is live after return");
    char line[96];
    std::snprintf(line, sizeof(line), "action=bind-task-arena task=%016llX", static_cast<unsigned long long>(s_session.taskAId));
    expect(s_serial.find("[NATIVEAOT-HEAP] action=bind-task-arena") != std::string::npos, "runtime logged the binding");
    std::snprintf(line, sizeof(line), "%016llX", static_cast<unsigned long long>(s_session.arena.kernelVirtualBase));
    std::string upper = s_serial;
    for (char& ch : upper) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    expect(upper.find(line) != std::string::npos, "runtime reports the task arena base");
    expect(s_serial.find("context=foreign") == std::string::npos, "telemetry never saw a foreign arena");

    // Census: writable image, TLS block, FLS values.
    uint32_t imageRefs = 0u, tlsRefs = 0u, flsRefs = 0u;
    for (const Segment& s : s_segments) {
        if ((s.flags & 2u) == 0u) continue;
        expect(count_arena_references(s_session.taskA, reinterpret_cast<const uint64_t*>(static_cast<uintptr_t>(s.va)),
                                      s.memory / 8u, &imageRefs) == TaskMemoryStatus::Ok, "image census");
    }
    (void)count_arena_references(s_session.taskA, reinterpret_cast<const uint64_t*>(s_tlsBlock), sizeof(s_tlsBlock) / 8u, &tlsRefs);
    (void)count_arena_references(s_session.taskA, reinterpret_cast<const uint64_t*>(s_fls), 64u, &flsRefs);
    std::printf("references image=%u tls=%u fls=%u\n", imageRefs, tlsRefs, flsRefs);
    expect(imageRefs != 0u && tlsRefs >= 2u, "the resident runtime still points into the arena");

    TaskArenaExecution e{};
    e.managedReturn = returned;
    e.managedReturned = true;
    e.transitionFramesBalanced = transitionAfter == GUIDEXOS_TASK_ARENA_TRANSITION_IDLE;
    e.allocationCursor = tls_word(kCell);
    e.allocationLimit = tls_word(kCell + 8u);
    e.imageBase = kImageBase;
    e.imageBytes = s_imageBytes;
    e.outstandingReferences = imageRefs + tlsRefs + flsRefs;
    TaskArenaSessionReport r{};
    const TaskMemoryStatus status = finish_task_arena_session(&s_session, e, &r);
    std::printf("session=%s failed-check=%u consumed=%u objects=%u checksum=%08X\n", task_memory_status_name(status),
                r.failedCheck, r.consumedBytes, r.objectsVerified, r.checksum);
    expect(status == TaskMemoryStatus::Ok && r.managedVerified && r.objectsVerified == 2u,
           "kernel-side checks accept the real managed objects");
    expect(r.unbindDecision == TaskMemoryStatus::ArenaReferenced && r.destroyDecision == TaskMemoryStatus::ArenaInUse &&
           r.arenaRetained && !r.arenaReclaimed, "live managed arena retained");
    expect(enter_image(entry, &startup) == -108, "second initialization is unsupported and refused");
    expect(accounting().freeFrames == baseline.freeFrames - 21u, "only A's 21 frames stay owned");
    done();
}
