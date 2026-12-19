#pragma once

#include <stdint.h>
#include "kernel/amd64_protected_task_contract.h"

namespace kernel {
namespace amd64_protected_resource_syscall {

static const uint32_t kAbiVersion = 1u;
static const uint64_t kExit = amd64_protected_task::kExitRequestOperation;
static const uint64_t kResourceOpen = 0x1001u;
static const uint64_t kResourceRead = 0x1002u;
static const uint64_t kResourceClose = 0x1003u;
static const uint64_t kDiagnosticWrite = 0x1004u;
static const uint32_t kMaximumDiagnosticBytes = 128u;
static const uint32_t kMaximumTaskHandles = 3u;

static const uint32_t kMaximumServiceHandles = 6u;

inline bool handle_capacity_available(uint32_t taskHandles, uint32_t totalHandles)
{
    return taskHandles < kMaximumTaskHandles && totalHandles < kMaximumServiceHandles;
}

inline bool diagnostic_byte_allowed(uint8_t byte)
{
    return byte == '\n' || (byte >= 0x20u && byte <= 0x7eu);
}
static const uint32_t kPacManManifestResourceId = 1u;
static const uint32_t kMaximumReadBytes = 512u;

// Signed negative errno values are returned in RAX. Read returns a byte
// count, with zero reserved for EOF. Open returns an opaque 64-bit handle.
enum Error : int64_t {
    kPermissionDenied = -1,
    kNoEntry = -2,
    kInterrupted = -4,
    kIoError = -5,
    kBadAddress = -14,
    kBusy = -16,
    kInvalidArgument = -22,
    kTooManyOpenFiles = -24,
    kNotImplemented = -38,
    kBadHandle = -9
};

struct Request {
    uint64_t number;
    uint64_t version;
    uint64_t object;
    uint64_t userBuffer;
    uint64_t length;
};

inline bool decode_request(const amd64_protected_task::UserExitFrame& frame,
                           Request* out)
{
    if (!out) return false;
    *out = Request{};
    out->number = frame.rax;
    out->version = frame.rdi;
    out->object = frame.rsi;
    out->userBuffer = frame.rdx;
    out->length = frame.rcx;
    if (frame.rax == kResourceOpen) {
        return frame.rdi == kAbiVersion && frame.rsi <= UINT32_MAX &&
            frame.rdx == 0u && frame.rcx == 0u;
    }
    if (frame.rax == kResourceRead) {
        return frame.rdi == kAbiVersion && frame.rsi != 0u &&
            frame.rdx != 0u && frame.rcx != 0u &&
            frame.rcx <= kMaximumReadBytes;
    }
    if (frame.rax == kDiagnosticWrite) {
        return frame.rdi == kAbiVersion && frame.rsi == 0u &&
            frame.rdx != 0u && frame.rcx != 0u &&
            frame.rcx <= kMaximumDiagnosticBytes;
    }
    if (frame.rax == kResourceClose) {
        return frame.rdi == kAbiVersion && frame.rsi != 0u &&
            frame.rdx == 0u && frame.rcx == 0u;
    }
    return false;
}

inline bool valid_user_range(uint64_t address, uint64_t length)
{
    const uint64_t limit = amd64_protected_task::kUserCanonicalLimit;
    return length != 0u && address != 0u && address < limit &&
        length <= limit - address;
}

inline bool user_mapping_allows(bool present, bool userAccessible,
                                bool writable, bool taskOwned,
                                bool privateFrame, bool writeAccess)
{
    return present && userAccessible && taskOwned && privateFrame &&
        (!writeAccess || writable);
}

inline bool valid_entry_origin(uint64_t cs, uint64_t ss,
                               uint64_t rip, uint64_t userRsp,
                               uint64_t rflags)
{
    const uint64_t forbidden = (1ull << 8) | (1ull << 10) |
        (3ull << 12) | (1ull << 14) | (1ull << 17);
    return cs == amd64_protected_task::kUserCodeSelector &&
        ss == amd64_protected_task::kUserDataSelector &&
        amd64_protected_task::canonical_user_address(rip) &&
        amd64_protected_task::canonical_user_address(userRsp) &&
        (rflags & 0x202u) == 0x202u && (rflags & forbidden) == 0u;
}

inline bool valid_handle_owner(uint64_t presented,
                               uint64_t expected,
                               uint32_t ownerIdentity,
                               uint32_t callerIdentity,
                               uint32_t ownerGeneration,
                               uint32_t callerGeneration,
                               bool open)
{
    return open && presented != 0u && presented == expected &&
        ownerIdentity != 0u && ownerIdentity == callerIdentity &&
        ownerGeneration != 0u && ownerGeneration == callerGeneration;
}

} // namespace amd64_protected_resource_syscall
} // namespace kernel
