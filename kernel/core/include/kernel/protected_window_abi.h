#pragma once
#include <stdint.h>
#include "protected_window_contract.h"

namespace kernel { namespace protected_window_abi {
static const uint64_t Create=0x1101, Upload=0x1102, Poll=0x1103,
    Redraw=0x1104, Close=0x1105;
static const uint64_t Version=1;
enum class EventType : uint32_t {
    None, Focus, Blur, KeyDown, KeyChar, MouseMove, MouseDown, MouseUp, Wheel, Close
};
// Little endian, fixed-width wire structures. Upload contains a header followed
// immediately by stride*height XRGB8888 bytes, with no embedded pointers.
struct UploadHeader { uint32_t x,y,width,height,stride; };
struct Event { uint32_t type; int32_t x,y; uint32_t value, modifiers; };
static_assert(sizeof(UploadHeader)==20 && sizeof(Event)==20, "window ABI layout");
inline bool upload_size(const UploadHeader& h, uint32_t surfaceW, uint32_t surfaceH,
                        uint32_t bytes) {
    using namespace protected_window_contract;
    if (!valid_rect(surfaceW,surfaceH,{h.x,h.y,h.width,h.height}) ||
        bytes < sizeof(UploadHeader) || bytes > kMaximumTransferBytes ||
        (h.stride & 3u) || h.width > UINT32_MAX/4u ||
        h.stride < h.width*4u) return false;
    return h.height <= (bytes-sizeof(UploadHeader))/h.stride &&
        h.height*h.stride == bytes-sizeof(UploadHeader);
}
} }
