#pragma once
#include "protected_window_abi.h"
namespace kernel { namespace protected_window_abi {
struct ClippedAxis { uint32_t source, destination, length; };
// Compositor origins may be negative after dragging a window off screen.
inline bool clip_axis(int32_t origin,uint32_t requested,uint32_t surface,
                      uint32_t screen,ClippedAxis& out) {
    out={};
    const int64_t start=origin;
    const uint64_t source=start<0 ? static_cast<uint64_t>(-start) : 0;
    const uint64_t destination=start>0 ? static_cast<uint64_t>(start) : 0;
    const uint32_t limit=requested<surface ? requested : surface;
    if (source>=limit || destination>=screen) return false;
    uint32_t length=limit-static_cast<uint32_t>(source);
    if (length>screen-destination) length=screen-static_cast<uint32_t>(destination);
    out={static_cast<uint32_t>(source),static_cast<uint32_t>(destination),length};
    return length!=0;
}
// A focus change starts a new delivery epoch. Overflow drops the newest event.
struct EventQueue {
    Event entries[protected_window_contract::kMaximumEvents]{};
    uint32_t head=0, count=0;
    void reset() { head=count=0; }
    bool push(Event e) {
        if (count==protected_window_contract::kMaximumEvents) return false;
        entries[(head+count)%protected_window_contract::kMaximumEvents]=e;
        ++count; return true;
    }
    bool peek(Event& e) const {
        if (!count) { e=Event{}; return false; }
        e=entries[head]; return true;
    }
    void pop() {
        if (count) { head=(head+1)%protected_window_contract::kMaximumEvents; --count; }
    }
};
inline void apply_upload(uint32_t* pixels,uint32_t width,const UploadHeader& h,
                         const uint8_t* bytes) {
    for (uint32_t y=0;y<h.height;++y)
        for (uint32_t x=0;x<h.width;++x) {
            uint32_t pixel=0;
            for (unsigned b=0;b<4;++b)
                pixel |= static_cast<uint32_t>(bytes[y*h.stride+x*4+b])<<(8*b);
            pixels[(h.y+y)*width+h.x+x]=pixel;
        }
}
} }
