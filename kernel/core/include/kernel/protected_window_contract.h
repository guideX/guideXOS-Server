#pragma once

#include <stdint.h>
#include "kernel/amd64_protected_resource_syscall_contract.h"

// S22R42 design-stage predicates. These are not connected to a syscall,
// compositor, allocator, or process lifecycle and do not grant access.
namespace kernel { namespace protected_window_contract {

static const uint32_t kMaximumWidth = 512;
static const uint32_t kMaximumHeight = 256;
static const uint32_t kBytesPerPixel = 4;
static const uint32_t kMaximumSurfaceBytes = 512 * 1024;
static const uint32_t kMaximumTransferBytes = 512;
static const uint32_t kMaximumWindowsPerTask = 1;
static const uint32_t kMaximumWindows = 2;
static const uint32_t kMaximumEvents = 32;

struct Owner { uint32_t identity, generation; };
struct Rect { uint32_t x, y, width, height; };

inline bool valid_owner(Owner owner) {
    return owner.identity != 0 && owner.generation != 0;
}
inline bool same_owner(Owner a, Owner b) {
    return valid_owner(a) && a.identity == b.identity && a.generation == b.generation;
}
inline bool capacity_available(uint32_t owned, uint32_t total) {
    return owned < kMaximumWindowsPerTask && total < kMaximumWindows;
}
inline bool valid_surface(uint32_t width, uint32_t height) {
    if (!width || !height || width > kMaximumWidth || height > kMaximumHeight)
        return false;
    // Division precedes multiplication, including for hostile 32-bit inputs.
    return width <= kMaximumSurfaceBytes / kBytesPerPixel / height;
}
inline bool valid_rect(uint32_t surfaceWidth, uint32_t surfaceHeight, Rect rect) {
    return valid_surface(surfaceWidth, surfaceHeight) && rect.width && rect.height &&
        rect.x < surfaceWidth && rect.y < surfaceHeight &&
        rect.width <= surfaceWidth - rect.x && rect.height <= surfaceHeight - rect.y;
}
inline bool valid_transfer(uint64_t address, uint64_t bytes) {
    // This is only a range/size check. Real copies must also validate every
    // task-owned page and its effective permissions through the user-copy API.
    return bytes <= kMaximumTransferBytes &&
        amd64_protected_resource_syscall::valid_user_range(address, bytes);
}
inline bool valid_handle(uint64_t presented, uint64_t token, Owner stored,
                         Owner caller, bool open) {
    return open && presented != 0 && presented == token && same_owner(stored, caller);
}

} }
