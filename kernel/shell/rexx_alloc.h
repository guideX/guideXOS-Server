#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

void* guidexos_rexx_malloc(size_t size);
void* guidexos_rexx_calloc(size_t count, size_t size);
void* guidexos_rexx_realloc(void* pointer, size_t size);
void guidexos_rexx_free(void* pointer);
size_t guidexos_rexx_live_allocations(void);
size_t guidexos_rexx_live_bytes(void);

#if defined(GXOS_REXX_ALLOCATOR_TEST)
void guidexos_rexx_test_fail_on(size_t allocation_attempt);
size_t guidexos_rexx_test_allocation_attempts(void);
#endif

#ifdef __cplusplus
}
#endif
