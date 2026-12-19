// Invocation-local REXX allocation boundary backed by Mainline's kernel heap.
// REXX C objects are compiled with their standard allocation names mapped to
// these functions, so the shim cannot replace allocation behavior elsewhere.

#include "rexx_alloc.h"

#include <stdint.h>
#include <string.h>

void* operator new(size_t size) throw();
void operator delete(void* pointer) noexcept;

namespace {

struct RexxAllocationHeader {
    size_t size;
    uint64_t cookie;
};

static const uint64_t kRexxAllocationCookie = UINT64_C(0x525833414C4C4F43);
static size_t s_live_allocations;
static size_t s_live_bytes;

#if defined(GXOS_REXX_ALLOCATOR_TEST)
#if defined(GXOS_REXX_OWNERSHIP_TEST)
extern "C" void rexx_qualification_allocation_observer();
#endif
static size_t s_fail_on_attempt;
static size_t s_allocation_attempts;

static bool should_fail_allocation()
{
#if defined(GXOS_REXX_OWNERSHIP_TEST)
    rexx_qualification_allocation_observer();
#endif
    ++s_allocation_attempts;
    return s_fail_on_attempt != 0u &&
           s_allocation_attempts == s_fail_on_attempt;
}
#else
static bool should_fail_allocation()
{
    return false;
}
#endif

static RexxAllocationHeader* header_for(void* pointer)
{
    return reinterpret_cast<RexxAllocationHeader*>(pointer) - 1;
}

static bool valid_header(const RexxAllocationHeader* header)
{
    return header != NULL && header->cookie == kRexxAllocationCookie;
}

} // namespace

extern "C" void* guidexos_rexx_malloc(size_t size)
{
    if (size == 0u) size = 1u;
    if (size > static_cast<size_t>(-1) - sizeof(RexxAllocationHeader) ||
        should_fail_allocation()) {
        return NULL;
    }

    RexxAllocationHeader* header = static_cast<RexxAllocationHeader*>(
        ::operator new(sizeof(RexxAllocationHeader) + size));
    if (header == NULL) return NULL;
    header->size = size;
    header->cookie = kRexxAllocationCookie;
    ++s_live_allocations;
    s_live_bytes += size;
    return header + 1;
}

extern "C" void* guidexos_rexx_calloc(size_t count, size_t size)
{
    if (count != 0u && size > static_cast<size_t>(-1) / count) return NULL;
    const size_t bytes = count * size;
    void* allocation = guidexos_rexx_malloc(bytes);
    if (allocation != NULL) memset(allocation, 0, bytes);
    return allocation;
}

extern "C" void* guidexos_rexx_realloc(void* pointer, size_t size)
{
    if (pointer == NULL) return guidexos_rexx_malloc(size);
    if (size == 0u) {
        guidexos_rexx_free(pointer);
        return NULL;
    }

    RexxAllocationHeader* old_header = header_for(pointer);
    if (!valid_header(old_header)) return NULL;
    void* replacement = guidexos_rexx_malloc(size);
    if (replacement == NULL) return NULL;

    const size_t copy_bytes = old_header->size < size ? old_header->size : size;
    memcpy(replacement, pointer, copy_bytes);
    guidexos_rexx_free(pointer);
    return replacement;
}

extern "C" void guidexos_rexx_free(void* pointer)
{
    if (pointer == NULL) return;
    RexxAllocationHeader* header = header_for(pointer);
    if (!valid_header(header)) return;

    const size_t size = header->size;
    header->cookie = 0u;
    if (s_live_allocations != 0u) --s_live_allocations;
    if (s_live_bytes >= size) s_live_bytes -= size;
    ::operator delete(header);
}

extern "C" size_t guidexos_rexx_live_allocations(void)
{
    return s_live_allocations;
}

extern "C" size_t guidexos_rexx_live_bytes(void)
{
    return s_live_bytes;
}

#if defined(GXOS_REXX_ALLOCATOR_TEST)
extern "C" void guidexos_rexx_test_fail_on(size_t allocation_attempt)
{
    s_fail_on_attempt = allocation_attempt;
    s_allocation_attempts = 0u;
}

extern "C" size_t guidexos_rexx_test_allocation_attempts(void)
{
    return s_allocation_attempts;
}
#endif
