// Single-owner gate for bounded REXX invocations and callback registration.

#include "rexx_invocation_gate.h"

#if defined(_MSC_VER)
#include <intrin.h>
static void* volatile s_rexx_invocation_gate;
#else
static const void* s_rexx_invocation_gate;
static_assert(__atomic_always_lock_free(sizeof(s_rexx_invocation_gate), 0),
              "REXX admission requires lock-free pointer atomics");
#endif

extern "C" int guidexos_rexx_invocation_try_acquire(const void* owner)
{
    if (owner == nullptr) return 0;
#if defined(_MSC_VER)
    return _InterlockedCompareExchangePointer(
        &s_rexx_invocation_gate, const_cast<void*>(owner), nullptr) == nullptr;
#else
    const void* expected = nullptr;
    return __atomic_compare_exchange_n(&s_rexx_invocation_gate, &expected, owner,
                                       false, __ATOMIC_ACQUIRE,
                                       __ATOMIC_RELAXED);
#endif
}

extern "C" int guidexos_rexx_invocation_release(const void* owner)
{
    if (owner == nullptr) return 0;
#if defined(_MSC_VER)
    return _InterlockedCompareExchangePointer(
        &s_rexx_invocation_gate, nullptr, const_cast<void*>(owner)) == owner;
#else
    return __atomic_compare_exchange_n(&s_rexx_invocation_gate, &owner, nullptr,
                                       false, __ATOMIC_RELEASE, __ATOMIC_RELAXED);
#endif
}
