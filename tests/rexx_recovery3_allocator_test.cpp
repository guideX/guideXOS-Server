#include "rexx_alloc.h"

#include <stddef.h>
#include <stdint.h>

extern "C" void* malloc(size_t size);
extern "C" void free(void* pointer);

static int s_fail_next_kernel_allocation;
static int s_failures;

void* operator new(size_t size) throw()
{
    if (s_fail_next_kernel_allocation) {
        s_fail_next_kernel_allocation = 0;
        return NULL;
    }
    return malloc(size);
}

void operator delete(void* pointer) noexcept
{
    free(pointer);
}

void operator delete(void* pointer, size_t) noexcept
{
    free(pointer);
}

static void check(bool condition)
{
    if (!condition) ++s_failures;
}

int main()
{
    check(guidexos_rexx_live_allocations() == 0u);
    check(guidexos_rexx_live_bytes() == 0u);

    unsigned char* zeroed = static_cast<unsigned char*>(
        guidexos_rexx_calloc(4u, 3u));
    check(zeroed != NULL);
    if (zeroed != NULL) {
        for (size_t index = 0u; index < 12u; ++index)
            check(zeroed[index] == 0u);
        check(guidexos_rexx_live_allocations() == 1u);
        check(guidexos_rexx_live_bytes() == 12u);
        zeroed[0] = 0x41u;
        zeroed[11] = 0x5Au;

        s_fail_next_kernel_allocation = 1;
        check(guidexos_rexx_realloc(zeroed, 64u) == NULL);
        check(zeroed[0] == 0x41u && zeroed[11] == 0x5Au);
        check(guidexos_rexx_live_allocations() == 1u);
        check(guidexos_rexx_live_bytes() == 12u);

        unsigned char* grown = static_cast<unsigned char*>(
            guidexos_rexx_realloc(zeroed, 64u));
        check(grown != NULL);
        if (grown != NULL) {
            check(grown[0] == 0x41u && grown[11] == 0x5Au);
            check(guidexos_rexx_live_allocations() == 1u);
            check(guidexos_rexx_live_bytes() == 64u);
            check(guidexos_rexx_realloc(grown, 0u) == NULL);
        }
    }

    check(guidexos_rexx_calloc(static_cast<size_t>(-1), 2u) == NULL);
    check(guidexos_rexx_live_allocations() == 0u);
    check(guidexos_rexx_live_bytes() == 0u);
    guidexos_rexx_free(NULL);

    s_fail_next_kernel_allocation = 1;
    check(guidexos_rexx_malloc(1u) == NULL);
    check(guidexos_rexx_live_allocations() == 0u);
    check(guidexos_rexx_live_bytes() == 0u);

    return s_failures == 0 ? 0 : 1;
}
