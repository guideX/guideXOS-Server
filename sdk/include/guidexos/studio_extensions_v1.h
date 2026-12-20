#pragma once
#include <stdint.h>
#include <stddef.h>

/* Reconstructed trusted EL1 Studio contract. The v0.5 table stays 464 bytes. */
#define GX_STUDIO_V06_ABI_ID "guidexos-c-abi-v1-studio-v06-472"
#define GX_STUDIO_EXTENSION_ID UINT32_C(0x47585306)
#define GX_STUDIO_EXTENSION_VERSION 1u
#define GX_STUDIO_HOST_VERSION 6u
#define GX_STUDIO_BUILD_IDENTITY_VERSION 1u
#define GX_STUDIO_CAP_BUILD_IDENTITY UINT64_C(1)
#define GX_STUDIO_CAP_ASYNC_RECORDS UINT64_C(2)

#if defined(__x86_64__)
#define GX_STUDIO_CALL __attribute__((ms_abi))
#else
#define GX_STUDIO_CALL
#endif

/* Fixed-size, pointer-free copy of a successful resident Build. */
typedef struct gx_studio_build_identity_v1 {
    uint32_t size;
    uint32_t version;
    uint64_t owner;
    uint64_t build_handle;
    uint64_t generation;
    uint64_t artifact_size;
    uint64_t package_generation;
    char project_id[96];
    char artifact_path[160];
    char package_path[160];
    char architecture[32];
    char abi[80];
    char source_sha256[65];
    char artifact_sha256[65];
    uint8_t reserved[14];
} gx_studio_build_identity_v1;

typedef struct gx_studio_async_result_v1 {
    uint32_t size;
    uint32_t version;
    uint64_t request_id;
    uint64_t execution_id;
    uint32_t state;
    uint32_t result_kind;
    uint64_t result_value;
} gx_studio_async_result_v1;

enum {
    GX_STUDIO_CREATED = 1, GX_STUDIO_READY = 2, GX_STUDIO_RUNNING = 3,
    GX_STUDIO_COMPLETED = 4, GX_STUDIO_FAULTED = 5, GX_STUDIO_TIMED_OUT = 6,
    GX_STUDIO_CANCELLED = 7, GX_STUDIO_START_FAILED = 8, GX_STUDIO_REAPED = 9
};

/* Context is the trusted Studio application context. Submission is currently
 * disabled. There is deliberately no public start callback. */
typedef struct gx_studio_extension_v1 {
    uint32_t size;
    uint32_t version;
    uint64_t capabilities;
    int32_t (GX_STUDIO_CALL *build_identity)(void*, uint64_t, const char*, gx_studio_build_identity_v1*);
    int32_t (GX_STUDIO_CALL *submit)(void*, const gx_studio_build_identity_v1*, uint64_t*);
    int32_t (GX_STUDIO_CALL *query)(void*, uint64_t, gx_studio_async_result_v1*);
    int32_t (GX_STUDIO_CALL *cancel)(void*, uint64_t);
    int32_t (GX_STUDIO_CALL *reap)(void*, uint64_t);
    int32_t (GX_STUDIO_CALL *release)(void*, uint64_t);
} gx_studio_extension_v1;

/* Version 2 adds separate preparation and authorization. Version 1 stays unchanged. */
#define GX_STUDIO_EXTENSION_VERSION_2 2u
#define GX_STUDIO_CAP_EXPLICIT_START UINT64_C(4)
typedef struct gx_studio_async_result_v2 {
    gx_studio_async_result_v1 base;
    uint64_t fault_esr, fault_elr, fault_spsr, fault_far;
    uint64_t resources_cleaned;
} gx_studio_async_result_v2;
typedef struct gx_studio_extension_v2 {
    uint32_t size, version;
    uint64_t capabilities;
    int32_t (GX_STUDIO_CALL *build_identity)(void*, uint64_t, const char*, gx_studio_build_identity_v1*);
    int32_t (GX_STUDIO_CALL *prepare)(void*, const gx_studio_build_identity_v1*, uint64_t, uint64_t*);
    int32_t (GX_STUDIO_CALL *start)(void*, uint64_t, uint64_t, const gx_studio_build_identity_v1*);
    int32_t (GX_STUDIO_CALL *query)(void*, uint64_t, gx_studio_async_result_v2*);
    int32_t (GX_STUDIO_CALL *cancel)(void*, uint64_t);
    int32_t (GX_STUDIO_CALL *reap)(void*, uint64_t);
    int32_t (GX_STUDIO_CALL *release)(void*, uint64_t);
} gx_studio_extension_v2;

typedef int32_t (GX_STUDIO_CALL *gx_studio_lookup_v1)(
    void*, uint32_t, uint32_t, uint32_t, const void**);

#if defined(__cplusplus)
static_assert(sizeof(gx_studio_build_identity_v1) == 720, "Build identity size");
static_assert(alignof(gx_studio_build_identity_v1) == 8, "Build identity alignment");
static_assert(sizeof(gx_studio_async_result_v1) == 40, "Async result size");
#endif
