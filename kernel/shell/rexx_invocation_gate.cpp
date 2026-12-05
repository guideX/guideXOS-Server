// Single-owner gate for bounded REXX invocations and callback registration.

#include "rexx_invocation_gate.h"

#include <stdint.h>

#if defined(_MSC_VER)
#include <intrin.h>
static volatile long s_rexx_invocation_gate;
#else
static uint32_t s_rexx_invocation_gate;
static_assert(__atomic_always_lock_free(sizeof(s_rexx_invocation_gate), 0),
              "REXX admission requires lock-free 32-bit atomics");
#endif

extern "C" int guidexos_rexx_invocation_try_acquire(void)
{
#if defined(_MSC_VER)
    return _InterlockedCompareExchange(&s_rexx_invocation_gate, 1, 0) == 0;
#else
    uint32_t expected = 0u;
    return __atomic_compare_exchange_n(&s_rexx_invocation_gate, &expected, 1u,
                                       false, __ATOMIC_ACQUIRE,
                                       __ATOMIC_RELAXED);
#endif
}

extern "C" void guidexos_rexx_invocation_release(void)
{
#if defined(_MSC_VER)
    (void)_InterlockedExchange(&s_rexx_invocation_gate, 0);
#else
    __atomic_store_n(&s_rexx_invocation_gate, 0u, __ATOMIC_RELEASE);
#endif
}
