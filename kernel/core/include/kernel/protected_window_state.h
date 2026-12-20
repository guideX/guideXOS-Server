#pragma once
#include "protected_window_abi.h"
namespace kernel { namespace protected_window_abi {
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
