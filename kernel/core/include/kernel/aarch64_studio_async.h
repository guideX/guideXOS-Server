#pragma once
#include "guidexos/studio_extensions_v1.h"

namespace kernel { namespace studio_async {
// Owners are issued by the kernel and bound to a scheduler task incarnation.
uint64_t open_owner();
void close_owner(uint64_t owner);
void task_exited(uint64_t incarnation);
void maintenance();
bool owner_current(uint64_t owner);
int32_t build_identity(uint64_t owner, uint64_t handle, const char* project,
                       gx_studio_build_identity_v1* output);
// Kernel-only preparation. No public submission or start is enabled.
int32_t prepare(uint64_t owner, const gx_studio_build_identity_v1* identity,
                uint64_t budget_us, uint64_t* request);
int32_t start(uint64_t owner, uint64_t request, uint64_t execution,
              const gx_studio_build_identity_v1* identity);
int32_t query_details(uint64_t owner, uint64_t request, gx_studio_async_result_v2* result);
int32_t query(uint64_t owner, uint64_t request, gx_studio_async_result_v1* result);
int32_t cancel(uint64_t owner, uint64_t request);
int32_t reap(uint64_t owner, uint64_t request);
int32_t release(uint64_t owner, uint64_t request);

struct Services {
    uint64_t owner;
    int32_t (*build_identity)(uint64_t, uint64_t, const char*, gx_studio_build_identity_v1*);
    int32_t (*query)(uint64_t, uint64_t, gx_studio_async_result_v1*);
    int32_t (*cancel)(uint64_t, uint64_t);
    int32_t (*reap)(uint64_t, uint64_t);
    int32_t (*release)(uint64_t, uint64_t);
    int32_t (*prepare)(uint64_t, const gx_studio_build_identity_v1*, uint64_t, uint64_t*);
    int32_t (*start)(uint64_t, uint64_t, uint64_t, const gx_studio_build_identity_v1*);
    int32_t (*query_details)(uint64_t, uint64_t, gx_studio_async_result_v2*);
};
} }
