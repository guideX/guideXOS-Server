#pragma once
#include "protected_resource_service.h"
namespace kernel { namespace protected_window_service {
bool operation(uint64_t number);
int64_t dispatch(const protected_resource_service::Caller&, uint64_t number,
                 uint64_t version, uint64_t object, uint64_t buffer, uint64_t length);
bool close_task(uint32_t identity, uint32_t generation);
uint32_t owned_count(uint32_t identity, uint32_t generation);
uint32_t window_count();
#if defined(GXOS_ENABLE_S22R43R2_SECURITY_DIAGNOSTIC) || defined(GXOS_S22R45_VIEWER_QUALIFICATION) || (defined(GXOS_S22R47_CALCULATOR_QUALIFICATION) || (defined(GXOS_S22R49_PAINT_QUALIFICATION) || defined(GXOS_S22R51_NOTEPAD_QUALIFICATION)))
struct Accounting { uint32_t windows, surfaces, queues, events; uint64_t surfaceBytes; };
Accounting accounting();
uint64_t diagnostic_peer_token(uint32_t identity, uint32_t generation);
uint64_t diagnostic_fingerprint();
#endif
// Called by the compositor before its normal synchronous close.
bool request_close(const void* owner);
bool owns_window(const void* owner);
#if defined(GXOS_S22R51_NOTEPAD_QUALIFICATION)
bool request_fault(const void* owner);
#endif
} }
