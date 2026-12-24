#pragma once

/* RECOVERY3-R3B2: binding of one task-owned arena to the NativeAOT allocator.
 *
 * Plain C, shared by the kernel adapter, the runtime pack, the application
 * startup wrapper and the hosted tests. Only images built with
 * GUIDEXOS_NATIVEAOT_TASK_ARENA_BINDING consume it; every other image keeps
 * its image-backed arena. The addresses are supervisor addresses: managed
 * code runs in the kernel's trusted context, not under the task's root.
 */

#include <stdint.h>

#define GUIDEXOS_TASK_ARENA_CONTRACT_VERSION 1u
#define GUIDEXOS_TASK_ARENA_BINDING_MAGIC 0x4732423342444E31ull /* "G2B3BDN1" */
#define GUIDEXOS_TASK_ARENA_STARTUP_MAGIC 0x4732423353555031ull /* "G2B3SUP1" */
#define GUIDEXOS_TASK_ARENA_RECORD_MAGIC 0x52334232u            /* "R3B2" */
#define GUIDEXOS_TASK_ARENA_BYTES 65536u
#define GUIDEXOS_TASK_ARENA_ALIGNMENT 4096u

#define GUIDEXOS_TASK_ARENA_ENTRY_MARKER 0x5233454Eu      /* "R3EN" */
#define GUIDEXOS_TASK_ARENA_COMPLETION_MARKER 0x5233444Eu /* "R3DN" */
#define GUIDEXOS_TASK_ARENA_FIXTURE_ELEMENTS 256u
#define GUIDEXOS_TASK_ARENA_FIXTURE_RETURN 0x3B2
#define GUIDEXOS_TASK_ARENA_CHECKSUM_SEED 2166136261u
#define GUIDEXOS_TASK_ARENA_CHECKSUM_PRIME 16777619u
/* record.command. Exhaust is for the hosted harness only: it ends in the
 * runtime's bounded fail-fast and never returns. */
#define GUIDEXOS_TASK_ARENA_COMMAND_RUN 0u
#define GUIDEXOS_TASK_ARENA_COMMAND_EXHAUST 0xEAu

/* Runtime cell inside the image's TLS block (0x110 bytes): allocation pointer
 * and limit first, then the transition-frame slot. In the persistent bump
 * profile RhpReversePInvoke stores the live frame there and
 * RhpReversePInvokeReturn restores the previous value, so the slot is null
 * exactly when no managed entry is outstanding. */
#define GUIDEXOS_TASK_ARENA_TLS_THREAD_OFFSET 0x30u
#define GUIDEXOS_TASK_ARENA_TRANSITION_FRAME_OFFSET 0x40u
#define GUIDEXOS_TASK_ARENA_TRANSITION_IDLE 0u

typedef struct guidexos_nativeaot_task_arena_binding {
    uint64_t magic;
    uint32_t version;
    uint32_t structure_size;
    uint32_t task_id;
    uint32_t owner_slot;
    uint32_t owner_generation;
    uint32_t lease;
    uint64_t base;
    uint64_t bytes;
    uint32_t alignment;
    uint32_t reserved;
} guidexos_nativeaot_task_arena_binding;

/* Lives on the owning task's own data page. */
typedef struct guidexos_nativeaot_task_arena_record {
    uint32_t magic;             /* native in */
    uint32_t version;
    uint32_t command;
    uint32_t task_id;
    uint64_t arena_base;
    uint64_t arena_bytes;
    uint32_t entry_marker;      /* managed out */
    uint32_t completion_marker;
    uint64_t array_object;
    uint64_t array_data;
    uint32_t array_length;
    uint32_t checksum;
    uint64_t node_object;
    uint32_t node_value;
    uint32_t reserved;
} guidexos_nativeaot_task_arena_record;

enum {
    GUIDEXOS_TASK_ARENA_BIND_OK = 0,
    GUIDEXOS_TASK_ARENA_BIND_BAD_HEADER = 1,
    GUIDEXOS_TASK_ARENA_BIND_BAD_IDENTITY = 2,
    GUIDEXOS_TASK_ARENA_BIND_BAD_RANGE = 3,
    GUIDEXOS_TASK_ARENA_BIND_OVERLAPS_IMAGE = 4,
    GUIDEXOS_TASK_ARENA_BIND_NOT_ZERO = 5,
    GUIDEXOS_TASK_ARENA_BIND_ALREADY_BOUND = 6
};

/* Validates a binding against the image it is about to serve. Reads the
 * arena only after the range has been accepted. */
static __inline int guidexos_nativeaot_task_arena_check(
    const guidexos_nativeaot_task_arena_binding* binding,
    uint64_t image_base, uint64_t image_bytes)
{
    uint64_t index;
    const volatile uint64_t* words;
    if (binding == 0 || binding->magic != GUIDEXOS_TASK_ARENA_BINDING_MAGIC ||
        binding->version != GUIDEXOS_TASK_ARENA_CONTRACT_VERSION ||
        binding->structure_size != sizeof(guidexos_nativeaot_task_arena_binding) ||
        binding->reserved != 0u) {
        return GUIDEXOS_TASK_ARENA_BIND_BAD_HEADER;
    }
    if (binding->task_id == 0u || binding->owner_generation == 0u || binding->lease == 0u) {
        return GUIDEXOS_TASK_ARENA_BIND_BAD_IDENTITY;
    }
    if (binding->base == 0u || binding->bytes != GUIDEXOS_TASK_ARENA_BYTES ||
        binding->alignment != GUIDEXOS_TASK_ARENA_ALIGNMENT ||
        (binding->base & (GUIDEXOS_TASK_ARENA_ALIGNMENT - 1u)) != 0u ||
        binding->base > UINT64_MAX - binding->bytes) {
        return GUIDEXOS_TASK_ARENA_BIND_BAD_RANGE;
    }
    if (image_bytes == 0u || image_base > UINT64_MAX - image_bytes ||
        (binding->base < image_base + image_bytes && image_base < binding->base + binding->bytes)) {
        return GUIDEXOS_TASK_ARENA_BIND_OVERLAPS_IMAGE;
    }
    words = (const volatile uint64_t*)(uintptr_t)binding->base;
    for (index = 0; index < binding->bytes / sizeof(uint64_t); ++index) {
        if (words[index] != 0u) return GUIDEXOS_TASK_ARENA_BIND_NOT_ZERO;
    }
    return GUIDEXOS_TASK_ARENA_BIND_OK;
}
