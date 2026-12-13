#pragma once

#include <stddef.h>
#include <stdint.h>

#include "task_address_space.h"

namespace kernel {
namespace memory {

static const uint64_t kRexxGuardedStackWindowBase = 0x0000007F00000000ull;
static const uint64_t kRexxGuardedStackUsableBytes = 1024u * 1024u;
static const uint64_t kSupervisorStackPageBytes = 4096u;
static const uint32_t kRexxGuardedStackPages =
    static_cast<uint32_t>(kRexxGuardedStackUsableBytes / kSupervisorStackPageBytes);

enum class GuardedStackStatus : uint8_t {
    Ok = 0,
    InvalidArgument,
    FrameOwnerUnavailable,
    UnsupportedConfiguration,
    AlreadyActive,
    OutOfFrames,
    PhysicalMappingUnavailable,
    VirtualRangeCollision,
    OwnershipMismatch,
    TlbInvalidationFailure,
    ActiveAddressSpaceMismatch
};

struct GuardedSupervisorStack {
    uint64_t guardBase;
    uint64_t usableBase;
    uint64_t usableTop;
    uint64_t usableBytes;
    uint32_t ownerId;
    uint32_t mappedPages;
    bool active;
};

// The window is a reserved 2 MiB-aligned slice of PML4[0]. That page-table
// branch is shared by TaskAddressSpace roots, so mapping and teardown are
// visible under each CR3 without copying stack mappings into a CPL3 window.
// The guard page is the first 4 KiB and remains non-present.
GuardedStackStatus reserve_rexx_supervisor_stack(
    uint32_t ownerId, const AddressSpacePlatform& platform,
    GuardedSupervisorStack* outStack);
GuardedStackStatus release_rexx_supervisor_stack(
    GuardedSupervisorStack* stack, const AddressSpacePlatform& platform);
const char* guarded_stack_status_name(GuardedStackStatus status);

} // namespace memory
} // namespace kernel
