#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

int navigator_javascript_js110_test_entry();

namespace {

constexpr std::size_t kReservedStackBytes = 1024u * 1024u;

using StackLimitsFunction = void (WINAPI*)(PULONG_PTR, PULONG_PTR);

struct StackReport {
    std::uintptr_t stackLimit = 0u;
    std::uintptr_t stackBase = 0u;
    std::uintptr_t minimumStackPointer = 0u;
    std::size_t reserveBytes = 0u;
    std::size_t highWaterBytes = 0u;
    std::size_t pageSize = 0u;
    bool guardPageFound = false;
    DWORD testExit = 1u;
};

bool g_trackStack = false;
std::uintptr_t g_minimumStackPointer =
    static_cast<std::uintptr_t>(-1);
StackReport g_report;

__attribute__((no_instrument_function))
void updateMinimumStackPointer()
{
    std::uintptr_t currentStackPointer = 0u;
    __asm__ __volatile__("movq %%rsp, %0" : "=r"(currentStackPointer));
    if (currentStackPointer < g_minimumStackPointer)
        g_minimumStackPointer = currentStackPointer;
}
DWORD WINAPI runJs110Suite(void*)
{
    HMODULE kernel = GetModuleHandleA("kernel32.dll");
    const FARPROC getLimitsAddress = kernel == nullptr ? nullptr :
        GetProcAddress(kernel, "GetCurrentThreadStackLimits");
    StackLimitsFunction getLimits = nullptr;
    static_assert(sizeof(getLimits) == sizeof(getLimitsAddress),
        "Windows procedure pointers must have equal size.");
    std::memcpy(&getLimits, &getLimitsAddress, sizeof(getLimits));
    if (getLimits == nullptr) return 2u;

    ULONG_PTR low = 0u;
    ULONG_PTR high = 0u;
    getLimits(&low, &high);
    if (high <= low) return 3u;
    g_report.stackLimit = static_cast<std::uintptr_t>(low);
    g_report.stackBase = static_cast<std::uintptr_t>(high);
    g_report.reserveBytes = static_cast<std::size_t>(high - low);

    SYSTEM_INFO systemInfo;
    GetSystemInfo(&systemInfo);
    g_report.pageSize = systemInfo.dwPageSize;
    std::uintptr_t cursor = static_cast<std::uintptr_t>(low);
    while (cursor < static_cast<std::uintptr_t>(high)) {
        MEMORY_BASIC_INFORMATION info;
        if (VirtualQuery(reinterpret_cast<const void*>(cursor), &info,
                sizeof(info)) == 0u) break;
        if (reinterpret_cast<std::uintptr_t>(info.AllocationBase) ==
                static_cast<std::uintptr_t>(low) &&
            (info.Protect & PAGE_GUARD) != 0u) {
            g_report.guardPageFound = true;
            break;
        }
        const std::uintptr_t regionEnd =
            reinterpret_cast<std::uintptr_t>(info.BaseAddress) +
            static_cast<std::uintptr_t>(info.RegionSize);
        if (regionEnd <= cursor) break;
        cursor = regionEnd;
    }

    g_minimumStackPointer = static_cast<std::uintptr_t>(-1);
    g_trackStack = true;
    g_report.testExit = static_cast<DWORD>(
        navigator_javascript_js110_test_entry());
    updateMinimumStackPointer();
    g_trackStack = false;

    g_report.minimumStackPointer = g_minimumStackPointer;
    if (g_report.minimumStackPointer < g_report.stackBase) {
        g_report.highWaterBytes = static_cast<std::size_t>(
            g_report.stackBase - g_report.minimumStackPointer);
    }
    return g_report.testExit;
}

} // namespace

extern "C" __attribute__((no_instrument_function, noinline))
void __cyg_profile_func_enter(void*, void*)
{
    if (g_trackStack) updateMinimumStackPointer();
}

extern "C" __attribute__((no_instrument_function, noinline))
void __cyg_profile_func_exit(void*, void*)
{
    if (g_trackStack) updateMinimumStackPointer();
}

int main()
{
    DWORD threadId = 0u;
    HANDLE thread = CreateThread(nullptr, kReservedStackBytes,
        runJs110Suite, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, &threadId);
    if (thread == nullptr) {
        std::printf("JS134 hosted stack thread creation failed: %lu\n",
            static_cast<unsigned long>(GetLastError()));
        return 2;
    }
    const DWORD wait = WaitForSingleObject(thread, INFINITE);
    DWORD exitCode = 1u;
    GetExitCodeThread(thread, &exitCode);
    CloseHandle(thread);
    if (wait != WAIT_OBJECT_0 || exitCode != 0u ||
        g_report.reserveBytes < kReservedStackBytes ||
        !g_report.guardPageFound || g_report.highWaterBytes == 0u ||
        g_report.highWaterBytes + g_report.pageSize >=
            g_report.reserveBytes) {
        std::printf("JS134 hosted stack harness FAIL wait=%lu exit=%lu\n",
            static_cast<unsigned long>(wait),
            static_cast<unsigned long>(exitCode));
        return 1;
    }
    const std::size_t margin = g_report.reserveBytes - g_report.pageSize -
        g_report.highWaterBytes;
    std::printf("JS134 hosted JS110 guarded stack PASS\n");
    std::printf("stack_reserve_bytes=%zu\n", g_report.reserveBytes);
    std::printf("guard_page_bytes=%zu\nguard_page_found=%s\n",
        g_report.pageSize, g_report.guardPageFound ? "true" : "false");
    std::printf("instrumented_stack_high_water_bytes=%zu\n",
        g_report.highWaterBytes);
    std::printf("observed_stack_margin_bytes=%zu\n", margin);
    std::printf("js110_test_exit=%lu\n",
        static_cast<unsigned long>(g_report.testExit));
    std::printf("forced_stack_overflow=false\n");
    return 0;
}
