#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "navigator_javascript_js135_memory_diagnostics.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>

extern "C" int navigator_javascript_js135_run_case(std::uint32_t caseId,
    std::uint32_t* checks, std::uint32_t* failures);

namespace {

constexpr std::uint64_t kAllocationMagic = 0x4a53313335414c4cull;

struct AllocationHeader {
    std::size_t payloadBytes;
    std::size_t heapRequestBytes;
    void* base;
    std::uint64_t magic;
};

volatile LONG64 g_currentTrackedBytes = 0;
volatile LONG64 g_peakTrackedBytes = 0;
volatile LONG64 g_allocationCount = 0;
volatile LONG64 g_freeCount = 0;
volatile LONG64 g_scratchCurrent[
    static_cast<std::size_t>(gxos::javascript::js135::JsonScratchKind::Count)]{};
volatile LONG64 g_scratchPeak[
    static_cast<std::size_t>(gxos::javascript::js135::JsonScratchKind::Count)]{};
volatile LONG g_activeOperations[
    static_cast<std::size_t>(gxos::javascript::js135::JsonOperationKind::Count)]{};
volatile LONG g_maximumActiveOperations[
    static_cast<std::size_t>(gxos::javascript::js135::JsonOperationKind::Count)]{};

struct Job {
    std::uint32_t caseId = 0u;
    std::uint32_t checks = 0u;
    std::uint32_t failures = 0u;
    DWORD testExit = 1u;
    std::uintptr_t stackLow = 0u;
    std::uintptr_t stackHigh = 0u;
    std::uintptr_t minimumStackPointer =
        static_cast<std::uintptr_t>(-1);
    std::size_t stackReserveBytes = 0u;
    std::size_t pageSize = 0u;
    bool guardFound = false;
};

Job g_job;
volatile bool g_trackStack = false;
DWORD g_stackOwnerThread = 0u;

std::uintptr_t g_minimumStackPointer =
    static_cast<std::uintptr_t>(-1);

__attribute__((no_instrument_function))
void updateMinimumStackPointer()
{
    if (GetCurrentThreadId() != g_stackOwnerThread) return;
    std::uintptr_t currentStackPointer = 0u;
    __asm__ __volatile__("movq %%rsp, %0" : "=r"(currentStackPointer));
    if (currentStackPointer < g_minimumStackPointer)
        g_minimumStackPointer = currentStackPointer;
}

__attribute__((no_instrument_function))
void updatePeak(volatile LONG64* target, LONG64 value)
{
    LONG64 observed = InterlockedCompareExchange64(target, 0, 0);
    while (value > observed) {
        const LONG64 previous = InterlockedCompareExchange64(target, value,
            observed);
        if (previous == observed) return;
        observed = previous;
    }
}

__attribute__((no_instrument_function))
void* allocateBytes(std::size_t payloadBytes, std::size_t alignment)
{
    if (alignment < alignof(std::max_align_t))
        alignment = alignof(std::max_align_t);
    if ((alignment & (alignment - 1u)) != 0u) throw std::bad_alloc();
    const std::size_t payload = payloadBytes == 0u ? 1u : payloadBytes;
    if (payload > (std::numeric_limits<std::size_t>::max)() -
            sizeof(AllocationHeader) - (alignment - 1u)) {
        throw std::bad_alloc();
    }
    const std::size_t request = sizeof(AllocationHeader) + alignment - 1u +
        payload;
    void* base = std::malloc(request);
    if (base == nullptr) throw std::bad_alloc();
    const std::uintptr_t first = reinterpret_cast<std::uintptr_t>(base) +
        sizeof(AllocationHeader);
    const std::uintptr_t aligned = (first + alignment - 1u) &
        ~(static_cast<std::uintptr_t>(alignment) - 1u);
    auto* header = reinterpret_cast<AllocationHeader*>(aligned -
        sizeof(AllocationHeader));
    header->payloadBytes = payload;
    header->heapRequestBytes = request;
    header->base = base;
    header->magic = kAllocationMagic;

    const LONG64 current = InterlockedAdd64(&g_currentTrackedBytes,
        static_cast<LONG64>(request));
    InterlockedIncrement64(&g_allocationCount);
    updatePeak(&g_peakTrackedBytes, current);
    return reinterpret_cast<void*>(aligned);
}

__attribute__((no_instrument_function))
void freeBytes(void* pointer) noexcept
{
    if (pointer == nullptr) return;
    auto* header = reinterpret_cast<AllocationHeader*>(
        reinterpret_cast<std::uintptr_t>(pointer) - sizeof(AllocationHeader));
    if (header->magic != kAllocationMagic) {
        // A C++ runtime DLL may retain allocations made by its own operator
        // new. Such pointers still belong to the same MinGW CRT malloc heap.
        std::free(pointer);
        return;
    }
    const std::size_t request = header->heapRequestBytes;
    void* base = header->base;
    header->magic = 0u;
    InterlockedAdd64(&g_currentTrackedBytes,
        -static_cast<LONG64>(request));
    InterlockedIncrement64(&g_freeCount);
    std::free(base);
}

DWORD WINAPI runCaseOnDedicatedStack(void* opaque)
{
    auto* job = static_cast<Job*>(opaque);
    HMODULE kernel = GetModuleHandleA("kernel32.dll");
    const FARPROC getLimitsAddress = kernel == nullptr ? nullptr :
        GetProcAddress(kernel, "GetCurrentThreadStackLimits");
    using StackLimitsFunction = void (WINAPI*)(PULONG_PTR, PULONG_PTR);
    StackLimitsFunction getLimits = nullptr;
    static_assert(sizeof(getLimits) == sizeof(getLimitsAddress),
        "Windows procedure pointers must have equal size.");
    std::memcpy(&getLimits, &getLimitsAddress, sizeof(getLimits));
    if (getLimits == nullptr) return 2u;

    ULONG_PTR low = 0u;
    ULONG_PTR high = 0u;
    getLimits(&low, &high);
    if (high <= low) return 3u;
    job->stackLow = static_cast<std::uintptr_t>(low);
    job->stackHigh = static_cast<std::uintptr_t>(high);
    job->stackReserveBytes = static_cast<std::size_t>(high - low);

    SYSTEM_INFO systemInfo;
    GetSystemInfo(&systemInfo);
    job->pageSize = systemInfo.dwPageSize;
    std::uintptr_t cursor = job->stackLow;
    while (cursor < job->stackHigh) {
        MEMORY_BASIC_INFORMATION info;
        if (VirtualQuery(reinterpret_cast<const void*>(cursor), &info,
                sizeof(info)) == 0u) break;
        if (reinterpret_cast<std::uintptr_t>(info.AllocationBase) ==
                job->stackLow && (info.Protect & PAGE_GUARD) != 0u) {
            job->guardFound = true;
            break;
        }
        const std::uintptr_t regionEnd =
            reinterpret_cast<std::uintptr_t>(info.BaseAddress) +
            static_cast<std::uintptr_t>(info.RegionSize);
        if (regionEnd <= cursor) break;
        cursor = regionEnd;
    }

    g_minimumStackPointer = static_cast<std::uintptr_t>(-1);
    g_stackOwnerThread = GetCurrentThreadId();
    g_trackStack = true;
    job->testExit = static_cast<DWORD>(navigator_javascript_js135_run_case(
        job->caseId, &job->checks, &job->failures));
    updateMinimumStackPointer();
    g_trackStack = false;
    g_stackOwnerThread = 0u;
    job->minimumStackPointer = g_minimumStackPointer;
    return job->testExit;
}

} // namespace

extern "C" __attribute__((no_instrument_function, noinline))
void __cyg_profile_func_enter(void*, void*)
{
    if (g_trackStack && GetCurrentThreadId() == g_stackOwnerThread)
        updateMinimumStackPointer();
}

extern "C" __attribute__((no_instrument_function, noinline))
void __cyg_profile_func_exit(void*, void*)
{
    if (g_trackStack && GetCurrentThreadId() == g_stackOwnerThread)
        updateMinimumStackPointer();
}

namespace gxos {
namespace javascript {
namespace js135 {

void noteJsonScratch(JsonScratchKind kind, std::int64_t byteDelta)
{
    const std::size_t index = static_cast<std::size_t>(kind);
    const LONG64 current = InterlockedAdd64(&g_scratchCurrent[index],
        static_cast<LONG64>(byteDelta));
    if (current >= 0) updatePeak(&g_scratchPeak[index], current);
}

void noteJsonOperation(JsonOperationKind kind, int depthDelta)
{
    const std::size_t index = static_cast<std::size_t>(kind);
    const LONG current = depthDelta > 0
        ? InterlockedIncrement(&g_activeOperations[index])
        : InterlockedDecrement(&g_activeOperations[index]);
    if (current > 0) {
        LONG observed = InterlockedCompareExchange(
            &g_maximumActiveOperations[index], 0, 0);
        while (current > observed) {
            const LONG previous = InterlockedCompareExchange(
                &g_maximumActiveOperations[index], current, observed);
            if (previous == observed) break;
            observed = previous;
        }
    }
}

AllocationSnapshot allocationSnapshot()
{
    AllocationSnapshot snapshot;
    snapshot.currentBytes = static_cast<std::uint64_t>(
        InterlockedCompareExchange64(&g_currentTrackedBytes, 0, 0));
    snapshot.peakBytes = static_cast<std::uint64_t>(
        InterlockedCompareExchange64(&g_peakTrackedBytes, 0, 0));
    snapshot.allocationCount = static_cast<std::uint64_t>(
        InterlockedCompareExchange64(&g_allocationCount, 0, 0));
    snapshot.freeCount = static_cast<std::uint64_t>(
        InterlockedCompareExchange64(&g_freeCount, 0, 0));
    return snapshot;
}

void resetAllocationPeak()
{
    InterlockedExchange64(&g_peakTrackedBytes,
        InterlockedCompareExchange64(&g_currentTrackedBytes, 0, 0));
}

void resetJsonDiagnostics()
{
    for (std::size_t index = 0u; index <
            static_cast<std::size_t>(JsonScratchKind::Count); ++index) {
        InterlockedExchange64(&g_scratchCurrent[index], 0);
        InterlockedExchange64(&g_scratchPeak[index], 0);
    }
    for (std::size_t index = 0u; index <
            static_cast<std::size_t>(JsonOperationKind::Count); ++index) {
        InterlockedExchange(&g_activeOperations[index], 0);
        InterlockedExchange(&g_maximumActiveOperations[index], 0);
    }
}

JsonDiagnosticsSnapshot jsonDiagnosticsSnapshot()
{
    JsonDiagnosticsSnapshot snapshot;
    for (std::size_t index = 0u; index <
            static_cast<std::size_t>(JsonScratchKind::Count); ++index) {
        snapshot.scratchCurrentBytes[index] = static_cast<std::uint64_t>(
            InterlockedCompareExchange64(&g_scratchCurrent[index], 0, 0));
        snapshot.scratchPeakBytes[index] = static_cast<std::uint64_t>(
            InterlockedCompareExchange64(&g_scratchPeak[index], 0, 0));
    }
    for (std::size_t index = 0u; index <
            static_cast<std::size_t>(JsonOperationKind::Count); ++index) {
        snapshot.activeOperations[index] = static_cast<std::uint32_t>(
            InterlockedCompareExchange(&g_activeOperations[index], 0, 0));
        snapshot.maximumActiveOperations[index] = static_cast<std::uint32_t>(
            InterlockedCompareExchange(&g_maximumActiveOperations[index],
                0, 0));
    }
    return snapshot;
}

} // namespace js135
} // namespace javascript
} // namespace gxos

void* operator new(std::size_t bytes)
{
    return allocateBytes(bytes, alignof(std::max_align_t));
}

void* operator new[](std::size_t bytes)
{
    return allocateBytes(bytes, alignof(std::max_align_t));
}

void* operator new(std::size_t bytes, std::align_val_t alignment)
{
    return allocateBytes(bytes, static_cast<std::size_t>(alignment));
}

void* operator new[](std::size_t bytes, std::align_val_t alignment)
{
    return allocateBytes(bytes, static_cast<std::size_t>(alignment));
}

void* operator new(std::size_t bytes, const std::nothrow_t&) noexcept
{
    try { return ::operator new(bytes); } catch (...) { return nullptr; }
}

void* operator new[](std::size_t bytes, const std::nothrow_t&) noexcept
{
    try { return ::operator new[](bytes); } catch (...) { return nullptr; }
}

void* operator new(std::size_t bytes, std::align_val_t alignment,
    const std::nothrow_t&) noexcept
{
    try { return ::operator new(bytes, alignment); }
    catch (...) { return nullptr; }
}

void* operator new[](std::size_t bytes, std::align_val_t alignment,
    const std::nothrow_t&) noexcept
{
    try { return ::operator new[](bytes, alignment); }
    catch (...) { return nullptr; }
}

void operator delete(void* pointer) noexcept { freeBytes(pointer); }
void operator delete[](void* pointer) noexcept { freeBytes(pointer); }
void operator delete(void* pointer, std::size_t) noexcept { freeBytes(pointer); }
void operator delete[](void* pointer, std::size_t) noexcept { freeBytes(pointer); }
void operator delete(void* pointer, std::align_val_t) noexcept
{
    freeBytes(pointer);
}
void operator delete[](void* pointer, std::align_val_t) noexcept
{
    freeBytes(pointer);
}
void operator delete(void* pointer, std::size_t, std::align_val_t) noexcept
{
    freeBytes(pointer);
}
void operator delete[](void* pointer, std::size_t, std::align_val_t) noexcept
{
    freeBytes(pointer);
}
void operator delete(void* pointer, const std::nothrow_t&) noexcept
{
    freeBytes(pointer);
}
void operator delete[](void* pointer, const std::nothrow_t&) noexcept
{
    freeBytes(pointer);
}
void operator delete(void* pointer, std::align_val_t,
    const std::nothrow_t&) noexcept
{
    freeBytes(pointer);
}
void operator delete[](void* pointer, std::align_val_t,
    const std::nothrow_t&) noexcept
{
    freeBytes(pointer);
}

int main(int argc, char** argv)
{
    if (argc != 3) {
        std::printf("usage: js135-hosted-stack-harness CASE_ID STACK_RESERVE_BYTES\n");
        return 2;
    }
    const unsigned long caseId = std::strtoul(argv[1], nullptr, 10);
    const unsigned long long reserveBytes =
        std::strtoull(argv[2], nullptr, 10);
    if (caseId < 1u || caseId > 12u || reserveBytes < 256u * 1024u ||
        reserveBytes > 8u * 1024u * 1024u) {
        std::printf("invalid case or stack reservation\n");
        return 2;
    }
    g_job.caseId = static_cast<std::uint32_t>(caseId);
    HANDLE thread = CreateThread(nullptr, static_cast<SIZE_T>(reserveBytes),
        runCaseOnDedicatedStack, &g_job, STACK_SIZE_PARAM_IS_A_RESERVATION,
        nullptr);
    if (thread == nullptr) {
        std::printf("thread_create_error=%lu\n",
            static_cast<unsigned long>(GetLastError()));
        return 3;
    }
    constexpr DWORD kBoundedTimeoutMilliseconds = 120000u;
    const DWORD wait = WaitForSingleObject(thread,
        kBoundedTimeoutMilliseconds);
    if (wait == WAIT_TIMEOUT) {
        std::printf("test_timeout_ms=%lu\n",
            static_cast<unsigned long>(kBoundedTimeoutMilliseconds));
        TerminateProcess(GetCurrentProcess(), 124u);
        return 124;
    }
    DWORD threadExit = 1u;
    GetExitCodeThread(thread, &threadExit);
    CloseHandle(thread);

    const std::size_t highWater = g_job.minimumStackPointer < g_job.stackHigh
        ? static_cast<std::size_t>(g_job.stackHigh -
            g_job.minimumStackPointer) : 0u;
    const std::size_t margin = g_job.stackReserveBytes >= g_job.pageSize +
            highWater
        ? g_job.stackReserveBytes - g_job.pageSize - highWater : 0u;
    const auto allocations =
        gxos::javascript::js135::allocationSnapshot();
    const auto json =
        gxos::javascript::js135::jsonDiagnosticsSnapshot();

    const char* qualification = g_job.caseId >= 10u ? "JS138" :
        (g_job.caseId >= 7u ? "JS137" : "JS135");
    std::printf("%s guarded hosted case %s\n", qualification,
        wait == WAIT_OBJECT_0 && threadExit == 0u &&
            g_job.testExit == 0u && g_job.failures == 0u &&
            g_job.guardFound && highWater != 0u
            ? "PASS" : "FAIL");
    std::printf("case_id=%lu\n", caseId);
    std::printf("process_exit=%lu\n", static_cast<unsigned long>(threadExit));
    std::printf("case_exit=%lu\n", static_cast<unsigned long>(g_job.testExit));
    std::printf("checks=%u\ncheck_failures=%u\n", g_job.checks,
        g_job.failures);
    std::printf("stack_reservation_requested_bytes=%llu\n",
        reserveBytes);
    std::printf("stack_reservation_observed_bytes=%zu\n",
        g_job.stackReserveBytes);
    std::printf("guard_page_bytes=%zu\nguard_page_verified=%s\n",
        g_job.pageSize, g_job.guardFound ? "true" : "false");
    std::printf("instrumented_stack_high_water_bytes=%zu\n", highWater);
    std::printf("observed_stack_margin_bytes=%zu\n", margin);
    std::printf("tracked_heap_current_bytes=%llu\n",
        static_cast<unsigned long long>(allocations.currentBytes));
    std::printf("tracked_heap_peak_bytes=%llu\n",
        static_cast<unsigned long long>(allocations.peakBytes));
    std::printf("tracked_heap_allocation_count=%llu\n",
        static_cast<unsigned long long>(allocations.allocationCount));
    std::printf("tracked_heap_free_count=%llu\n",
        static_cast<unsigned long long>(allocations.freeCount));
    for (std::size_t index = 0u; index <
            static_cast<std::size_t>(gxos::javascript::js135::JsonScratchKind::Count);
        ++index) {
        std::printf("json_scratch_%zu_current_bytes=%llu\n", index,
            static_cast<unsigned long long>(json.scratchCurrentBytes[index]));
        std::printf("json_scratch_%zu_peak_bytes=%llu\n", index,
            static_cast<unsigned long long>(json.scratchPeakBytes[index]));
    }
    for (std::size_t index = 0u; index <
            static_cast<std::size_t>(gxos::javascript::js135::JsonOperationKind::Count);
        ++index) {
        std::printf("json_operation_%zu_max_active=%u\n", index,
            json.maximumActiveOperations[index]);
        std::printf("json_operation_%zu_active_after_case=%u\n", index,
            json.activeOperations[index]);
    }
    std::printf("forced_stack_overflow=false\n");
    return wait == WAIT_OBJECT_0 && threadExit == 0u &&
            g_job.testExit == 0u && g_job.failures == 0u &&
            g_job.guardFound && highWater != 0u && margin != 0u
        ? 0 : 1;
}
