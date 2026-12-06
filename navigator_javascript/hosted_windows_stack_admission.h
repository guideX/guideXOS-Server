#pragma once

#if !defined(_WIN32) || (defined(GXOS_BARE_METAL) && \
    !defined(GXOS_JS138_TEST_WINDOWS_STACK_ADMISSION))
#error This header is only for hosted Windows integration.
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#if defined(_MSC_VER)
#include <intrin.h>
#endif

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "runtime.h"

namespace gxos {
namespace javascript {

namespace hosted_stack_detail {

using GetStackLimitsFn = void (WINAPI*)(PULONG_PTR, PULONG_PTR);

inline GetStackLimitsFn getStackLimitsFunction() noexcept
{
    static GetStackLimitsFn function = []() noexcept {
        HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
        const FARPROC address = kernel == nullptr ? nullptr :
            GetProcAddress(kernel, "GetCurrentThreadStackLimits");
        GetStackLimitsFn result = nullptr;
        static_assert(sizeof(result) == sizeof(address),
            "Windows procedure pointers must have equal size.");
        std::memcpy(&result, &address, sizeof(result));
        return result;
    }();
    return function;
}

inline std::uintptr_t currentStackPointer() noexcept
{
#if defined(__x86_64__) && defined(__GNUC__)
    std::uintptr_t pointer = 0u;
    __asm__ __volatile__("movq %%rsp, %0" : "=r"(pointer));
    return pointer;
#elif defined(__i386__) && defined(__GNUC__)
    std::uintptr_t pointer = 0u;
    __asm__ __volatile__("movl %%esp, %0" : "=r"(pointer));
    return pointer;
#elif defined(_MSC_VER) && defined(_M_X64)
    // The MSVC return-address intrinsic is above RSP. Subtracting a fixed
    // conservative allowance keeps the estimate below the actual pointer.
    const std::uintptr_t address = reinterpret_cast<std::uintptr_t>(
        _AddressOfReturnAddress());
    constexpr std::uintptr_t kSamplingAllowance = 16u * 1024u;
    return address > kSamplingAllowance ? address - kSamplingAllowance : 0u;
#elif defined(_MSC_VER) && defined(_M_IX86)
    std::uintptr_t pointer = 0u;
    __asm mov pointer, esp
    return pointer;
#else
    return 0u;
#endif
}

} // namespace hosted_stack_detail

// GetCurrentThreadStackLimits supplies the system allocated stack interval.
// VirtualQuery validates that the sampled address belongs to the committed
// stack allocation. One system page is withheld at the low boundary; no guard
// page is read, touched, or changed.
inline HostedStackAdmissionResult admitHostedWindowsStack(
    void*, std::size_t requiredHeadroomBytes) noexcept
{
    const hosted_stack_detail::GetStackLimitsFn getLimits =
        hosted_stack_detail::getStackLimitsFunction();
    if (getLimits == nullptr) return HostedStackAdmissionResult::BoundsUnavailable;

    ULONG_PTR low = 0u;
    ULONG_PTR high = 0u;
    getLimits(&low, &high);
    const std::uintptr_t stackPointer =
        hosted_stack_detail::currentStackPointer();
    if (high <= low || stackPointer == 0u ||
        stackPointer < static_cast<std::uintptr_t>(low) ||
        stackPointer >= static_cast<std::uintptr_t>(high))
        return HostedStackAdmissionResult::BoundsUnavailable;

    MEMORY_BASIC_INFORMATION memory{};
    if (VirtualQuery(reinterpret_cast<const void*>(stackPointer), &memory,
            sizeof(memory)) == 0u || memory.State != MEM_COMMIT ||
        reinterpret_cast<std::uintptr_t>(memory.AllocationBase) !=
            static_cast<std::uintptr_t>(low))
        return HostedStackAdmissionResult::BoundsUnavailable;

    SYSTEM_INFO systemInfo{};
    GetSystemInfo(&systemInfo);
    const std::size_t pageBytes =
        static_cast<std::size_t>(systemInfo.dwPageSize);
    if (pageBytes == 0u) return HostedStackAdmissionResult::BoundsUnavailable;

    const std::size_t reservedHeadroom = static_cast<std::size_t>(
        stackPointer - static_cast<std::uintptr_t>(low));
    if (reservedHeadroom < pageBytes ||
        reservedHeadroom - pageBytes < requiredHeadroomBytes)
        return HostedStackAdmissionResult::BudgetExceeded;
    return HostedStackAdmissionResult::Admitted;
}

} // namespace javascript
} // namespace gxos
