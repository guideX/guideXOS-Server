#pragma once
#include "types.h"

// Version 1 cooperative recovery. Tokens are scoped to the calling runtime.
#define GX_RECOVERY_VERSION 1u
#define GX_RECOVERY_SAFE_CHECKPOINT 1u
#define GX_RECOVERY_ACCEPT 1u
#define GX_RECOVERY_DECLINE 2u
typedef struct gx_recovery_token {
    uint64_t id;
    uint32_t generation;
    uint32_t slot;
} gx_recovery_token;
typedef struct gx_recovery_request_v1 {
    uint32_t size;
    uint32_t version;
    gx_recovery_token token;
    uint32_t action;
    uint32_t reserved;
    uint64_t created_tick;
    uint64_t deadline_tick;
} gx_recovery_request_v1;
