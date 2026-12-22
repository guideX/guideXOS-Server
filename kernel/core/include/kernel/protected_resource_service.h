#pragma once

#include <stdint.h>
#include "kernel/task_address_space.h"
#include "kernel/native_elf_baremetal.h"

namespace kernel {
namespace protected_resource_service {

static const uint32_t kMaximumHandles = 6u;
static const uint32_t kMaximumUserTransfer = 512u;

enum class Capability : uint8_t {
    None = 0,
    S22R36ReadOnlyDiagnostic,
    S22R39AuthenticatedElf,
    S22R40ManifestViewer,
    S22R43TallyCounter,
    S22R47Calculator,
    S22R49Paint,
    S22R51Notepad
};
inline bool can_use_resources(Capability capability) {
    return capability==Capability::S22R36ReadOnlyDiagnostic ||
        capability==Capability::S22R39AuthenticatedElf ||
        capability==Capability::S22R40ManifestViewer;
}
inline bool can_copy_user(Capability capability) {
    return can_use_resources(capability) || capability==Capability::S22R51Notepad || capability==Capability::S22R43TallyCounter || capability==Capability::S22R47Calculator || capability==Capability::S22R49Paint;
}

struct Caller {
    uint32_t identity;
    uint32_t generation;
    memory::TaskAddressSpace* addressSpace;
    Capability capability;
    uint32_t grants;
    uint32_t handleLimit;
    uint32_t transferLimit;
    uint32_t outputLimit;
};

// These bounded copies require the CPL3 int-gate dispatch context: one vCPU,
// local interrupts disabled, and no task/page-table teardown until return.
// They translate through the task's validated, owned page mappings; they do
// not dereference the caller's virtual address in kernel C++.
bool copy_from_user(const Caller& caller, uint64_t source,
                    void* destination, uint32_t length);
bool copy_to_user(const Caller& caller, uint64_t destination,
                  const void* source, uint32_t length);

int64_t diagnostic_write(const Caller& caller, uint64_t userBuffer, uint32_t length);
int64_t open(const Caller& caller, uint32_t resourceId);
int64_t read(const Caller& caller, uint64_t handle,
             uint64_t userBuffer, uint32_t length);
int64_t close(const Caller& caller, uint64_t handle);

// Idempotently retire only handles owned by this task generation. Call this
// from every terminal lifecycle path, including fault and forced cancellation.
bool close_task(uint32_t identity, uint32_t generation);
uint32_t open_handle_count();
uint32_t owned_handle_count(uint32_t identity, uint32_t generation);

// Kernel-only prediction used to seed the isolated two-task diagnostic. It
// exposes no pointer and returns zero unless the table can allocate now.
uint64_t diagnostic_next_handle_token();

} // namespace protected_resource_service
} // namespace kernel
