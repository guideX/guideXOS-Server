#pragma once
#include <stdint.h>

namespace kernel { namespace dma_authority {
// Kernel service lock. Disable local interrupts before taking the lock so an
// interrupt on the same CPU cannot deadlock its interrupted owner.
class ServiceLock {
    unsigned held_=0;
public:
    ServiceLock()=default;
    ServiceLock(const ServiceLock&)=delete;
    ServiceLock& operator=(const ServiceLock&)=delete;
    class Guard {
        ServiceLock& lock_;
        uint64_t flags_=0;
    public:
        explicit Guard(ServiceLock& lock) : lock_(lock) {
#if defined(GXOS_BARE_METAL) && defined(__x86_64__)
            asm volatile("pushfq; popq %0; cli" : "=r"(flags_) :: "memory");
#endif
            while (__atomic_exchange_n(&lock_.held_,1u,__ATOMIC_ACQUIRE)) {
#if defined(__x86_64__) || defined(__i386__)
                asm volatile("pause" ::: "memory");
#endif
            }
        }
        ~Guard() {
            __atomic_store_n(&lock_.held_,0u,__ATOMIC_RELEASE);
#if defined(GXOS_BARE_METAL) && defined(__x86_64__)
            if (flags_ & (1ULL<<9)) asm volatile("sti" ::: "memory");
#endif
        }
        Guard(const Guard&)=delete;
        Guard& operator=(const Guard&)=delete;
    };
};
} }
