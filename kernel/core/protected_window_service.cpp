#include "include/kernel/protected_window_service.h"
#if defined(GXOS_ENABLE_S22R42_PROTECTED_WINDOWS) && defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC) && defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE) && (defined(__x86_64__) || defined(_M_X64))
#include "include/kernel/protected_window_state.h"
#include "include/kernel/protected_task.h"
#include "include/kernel/protected_launch_policy.h"
#include "include/kernel/kernel_app.h"
#include "include/kernel/kernel_compositor.h"
#include "include/kernel/desktop.h"
#include "include/kernel/framebuffer.h"
#include "include/kernel/serial_debug.h"

namespace kernel { namespace protected_window_service {
namespace {
using namespace protected_window_abi;
using namespace protected_window_contract;
using namespace amd64_protected_resource_syscall;
using protected_resource_service::Caller;

class Window final : public app::KernelApp {
public:
    uint32_t identity=0, generation=0, width=0, height=0;
    uint64_t token=0;
    uint32_t* pixels=nullptr;
    EventQueue queue;
    bool registered=false;
#if defined(GXOS_S22R45_VIEWER_QUALIFICATION) || (defined(GXOS_S22R47_CALCULATOR_QUALIFICATION) || (defined(GXOS_S22R49_PAINT_QUALIFICATION) || defined(GXOS_S22R51_NOTEPAD_QUALIFICATION)))
    bool qualificationProbed=false;
#endif
    ~Window() override {
        if (m_window) compositor::KernelCompositor::unregisterWindow(m_window);
        delete[] pixels;
    }
    bool init() override { return true; }
    void shutdown() override {}
    void push(EventType type, int x=0, int y=0, uint32_t value=0, uint32_t modifiers=0) {
        queue.push({static_cast<uint32_t>(type),x,y,value,modifiers});
    }
    void onWindowFocus() override { queue.reset(); push(EventType::Focus); }
    void onWindowBlur() override { queue.reset(); push(EventType::Blur); }
    bool focused() const { return m_window && (m_window->flags & app::WF_FOCUSED) &&
        (m_window->flags & app::WF_VISIBLE) && !(m_window->flags & app::WF_MINIMIZED); }
    void onKeyDownWithModifiers(uint32_t key,uint32_t modifiers) override {
        if (focused()) push(EventType::KeyDown,0,0,key,modifiers);
    }
    void onKeyChar(char c) override {
        if (focused()) push(EventType::KeyChar,0,0,static_cast<uint8_t>(c));
    }
    void onMouseMove(int x,int y) override { mouse(EventType::MouseMove,x,y,0); }
    void onMouseDown(int x,int y,uint8_t b) override { mouse(EventType::MouseDown,x,y,b); }
    void onMouseUp(int x,int y,uint8_t b) override { mouse(EventType::MouseUp,x,y,b); }
    void onMouseWheel(int x,int y,int d) override { mouse(EventType::Wheel,x,y,static_cast<uint32_t>(d)); }
    void mouse(EventType type,int x,int y,uint32_t v) {
        if (focused() && x>=0 && y>=0 && static_cast<uint32_t>(x)<width &&
            static_cast<uint32_t>(y)<height) push(type,x,y,v);
    }
    void draw(uint32_t x,uint32_t y,uint32_t w,uint32_t h) override {
        if (!pixels) return;
        const uint32_t sw=framebuffer::get_width(), sh=framebuffer::get_height();
        ClippedAxis cx{},cy{};
        if (!clip_axis(static_cast<int32_t>(x),w,width,sw,cx) ||
            !clip_axis(static_cast<int32_t>(y),h,height,sh,cy)) return;
        for (uint32_t row=0;row<cy.length;++row)
            for (uint32_t col=0;col<cx.length;++col)
                framebuffer::put_pixel(cx.destination+col,cy.destination+row,0xff000000u |
                    (pixels[(cy.source+row)*width+cx.source+col]&0xffffffu));
    }
    bool create(uint32_t w,uint32_t h) {
        const uint32_t sw=framebuffer::get_width(), sh=framebuffer::get_height();
        if (!valid_surface(w,h) || w<200 || h+compositor::TITLEBAR_HEIGHT>sh || w>sw) return false;
        width=w; height=h;
        pixels=new uint32_t[w*h];
        if (!pixels) return false;
        for (uint32_t i=0;i<w*h;++i) pixels[i]=0xff202830u;
        m_window=new app::KernelWindow();
        if (!m_window) return false;
        m_window->owner=this;
        m_window->w=w; m_window->h=h+compositor::TITLEBAR_HEIGHT;
        m_window->x=(sw-w)/2; m_window->y=(sh-m_window->h)/2;
        m_window->flags=app::WF_VISIBLE|app::WF_TITLEBAR|app::WF_CLOSABLE;
#if defined(GXOS_S22R51_NOTEPAD)
        setTitle("Notepad");
#elif defined(GXOS_S22R49_PAINT)
        setTitle("Paint");
#elif defined(GXOS_S22R47_CALCULATOR)
        setTitle("Calculator");
#elif defined(GXOS_ENABLE_S22R43_TALLY_COUNTER)
        setTitle("Tally Counter");
#else
        setTitle("Protected Manifest Viewer");
#endif
        if (!compositor::KernelCompositor::registerWindow(m_window)) return false;
        registered=true;
        desktop_request_redraw();
        return true;
    }
};

Window* slots[kMaximumWindows]{};
uint64_t sequence=1;
bool authorized(const Caller& c) {
    return c.identity && c.generation && c.addressSpace &&
        (c.grants & protected_launch::WindowAccess) &&
#if defined(GXOS_S22R51_NOTEPAD)
        c.capability==protected_resource_service::Capability::S22R51Notepad;
#elif defined(GXOS_S22R49_PAINT)
        c.capability==protected_resource_service::Capability::S22R49Paint;
#elif defined(GXOS_S22R47_CALCULATOR)
        c.capability==protected_resource_service::Capability::S22R47Calculator;
#elif defined(GXOS_ENABLE_S22R43_TALLY_COUNTER)
        c.capability==protected_resource_service::Capability::S22R43TallyCounter;
#else
        c.capability==protected_resource_service::Capability::S22R40ManifestViewer;
#endif
}
Window* lookup(uint64_t token,const Caller& c,int64_t& error) {
    error=kBadHandle;
    for (auto* w:slots) if (w && w->token==token) {
        if (w->identity!=c.identity || w->generation!=c.generation) {
            error=kPermissionDenied; return nullptr;
        }
        return w;
    }
    return nullptr;
}
void retire(unsigned i) {
    Window* w=slots[i];
    if (!w) return;
    slots[i]=nullptr;
    // Base destructor unregisters the window before releasing its storage.
    delete w;
    desktop_request_redraw();
}
}
bool operation(uint64_t n) { return n>=Create && n<=Close; }
int64_t dispatch(const Caller& c,uint64_t n,uint64_t version,uint64_t object,
                 uint64_t buffer,uint64_t length) {
    if (!authorized(c)) return kPermissionDenied;
    if (version!=Version) return kInvalidArgument;
    if (n==Create) {
        if (object>UINT32_MAX || buffer>UINT32_MAX || length ||
            !valid_surface(static_cast<uint32_t>(object),static_cast<uint32_t>(buffer)))
            return kInvalidArgument;
        unsigned freeSlot=kMaximumWindows;
        for (unsigned i=0;i<kMaximumWindows;++i) {
            if (slots[i] && slots[i]->identity==c.identity && slots[i]->generation==c.generation)
                return kTooManyOpenFiles;
            if (!slots[i]) freeSlot=i;
        }
        if (freeSlot==kMaximumWindows || sequence==0 || sequence>0x0000ffffffffffffull)
            return kTooManyOpenFiles;
        Window* w=new Window();
        if (!w) return kIoError;
        w->identity=c.identity; w->generation=c.generation;
        w->token=0x5757000000000000ull | sequence++;
        if (!w->create(static_cast<uint32_t>(object),static_cast<uint32_t>(buffer))) {
            delete w; return kIoError;
        }
        slots[freeSlot]=w;
        serial::puts("[S22R42] window-created=PASS owner=0x");
        serial::put_hex32(c.identity); serial::putc('\n');
        for (auto* peer:slots) if (peer && peer!=w) {
            int64_t error=0;
            if (lookup(peer->token,c,error)==nullptr && error==kPermissionDenied)
                serial::puts("[S22R42] cross-owner-denied=PASS\n");
        }
        return static_cast<int64_t>(w->token);
    }
    int64_t error;
    Window* w=lookup(object,c,error);
    if (!w) return error;
#if defined(GXOS_S22R45_VIEWER_QUALIFICATION)
    if (n==Upload && !w->qualificationProbed) {
        w->qualificationProbed=true;
        Caller restricted=c;
        restricted.grants &= ~protected_launch::WindowAccess;
        const bool windowDenied=dispatch(restricted,Create,Version,240,96,0)==kPermissionDenied;
        restricted=c;
        restricted.grants &= ~protected_launch::ResourceRead;
        const bool resourceDenied=protected_resource_service::open(restricted,1)==kPermissionDenied;
        const bool invalidBuffer=dispatch(c,Upload,Version,object,0x00007f8000002000ull,20)==kBadAddress;
        serial::puts(windowDenied && resourceDenied && invalidBuffer ?
            "[S22R45] viewer-grant-and-buffer-denials=PASS CPL=3\n" :
            "[S22R45] viewer-grant-and-buffer-denials=FAIL\n");
    }
#endif
#if defined(GXOS_S22R51_NOTEPAD_QUALIFICATION)
    if (n==Upload && !w->qualificationProbed) {
        w->qualificationProbed=true;
        Caller restricted=c;
        restricted.grants &= ~protected_launch::WindowAccess;
        const bool denied=dispatch(restricted,Create,Version,240,120,0)==kPermissionDenied &&
            protected_resource_service::open(c,1)==kPermissionDenied &&
            dispatch(c,Upload,Version,object,0x00007f8000002000ull,20)==kBadAddress;
        serial::puts(denied ? "[S22R51R3] window-denials=PASS CPL=3\n" :
                              "[S22R51R3] window-denials=FAIL\n");
    }
#endif
#if defined(GXOS_S22R49_PAINT_QUALIFICATION)
    if (n==Upload && !w->qualificationProbed) {
        w->qualificationProbed=true;
        Caller restricted=c;
        restricted.grants &= ~protected_launch::WindowAccess;
        const bool windowDenied=dispatch(restricted,Create,Version,240,96,0)==kPermissionDenied;
        const bool resourceDenied=protected_resource_service::open(c,1)==kPermissionDenied;
        const bool invalidBuffer=dispatch(c,Upload,Version,object,0x00007f8000002000ull,20)==kBadAddress;
        serial::puts(windowDenied && resourceDenied && invalidBuffer ?
            "[S22R49] paint-denials=PASS CPL=3\n" : "[S22R49] paint-denials=FAIL\n");
    }
#endif
#if defined(GXOS_S22R47_CALCULATOR_QUALIFICATION)
    if (n==Upload && !w->qualificationProbed) {
        w->qualificationProbed=true;
        Caller restricted=c;
        restricted.grants &= ~protected_launch::WindowAccess;
        const bool windowDenied=dispatch(restricted,Create,Version,240,96,0)==kPermissionDenied;
        const bool resourceDenied=protected_resource_service::open(c,1)==kPermissionDenied;
        const bool invalidBuffer=dispatch(c,Upload,Version,object,0x00007f8000002000ull,20)==kBadAddress;
        serial::puts(windowDenied && resourceDenied && invalidBuffer ?
            "[S22R47] calculator-denials=PASS CPL=3\n" : "[S22R47] calculator-denials=FAIL\n");
    }
#endif
    if (n==Upload) {
        if (length<sizeof(UploadHeader) || length>kMaximumTransferBytes) return kInvalidArgument;
        alignas(4) uint8_t staging[kMaximumTransferBytes];
        if (!protected_resource_service::copy_from_user(c,buffer,staging,static_cast<uint32_t>(length)))
            return kBadAddress;
        UploadHeader h{};
        for (unsigned i=0;i<sizeof(h);++i) reinterpret_cast<uint8_t*>(&h)[i]=staging[i];
        if (!upload_size(h,w->width,w->height,static_cast<uint32_t>(length))) return kInvalidArgument;
        apply_upload(w->pixels,w->width,h,staging+sizeof(h));
        if (h.y+h.height==w->height && h.x+h.width==w->width)
            serial::puts("[S22R42] surface-upload=complete\n");
        w->invalidate();
        return 0;
    }
    if (n==Poll) {
        if (length!=sizeof(Event) || !buffer) return kInvalidArgument;
        Event e{};
        const bool available=w->queue.peek(e);
        if (!protected_resource_service::copy_to_user(c,buffer,&e,sizeof(e))) return kBadAddress;
        if (!available) return 0;
        w->queue.pop();
        if (e.type==static_cast<uint32_t>(EventType::KeyChar) ||
            e.type==static_cast<uint32_t>(EventType::MouseDown)) {
            serial::puts("[S22R42] input-event=");
            serial::puts(e.type==static_cast<uint32_t>(EventType::KeyChar) ? "keyboard" : "mouse");
            serial::puts(" owner=0x"); serial::put_hex32(c.identity); serial::putc('\n');
        }
        return 1;
    }
    if (buffer || length) return kInvalidArgument;
    if (n==Redraw) { w->invalidate(); return 0; }
    if (n==Close) {
        for (unsigned i=0;i<kMaximumWindows;++i) if (slots[i]==w) retire(i);
        serial::puts("[S22R42] window-close=PASS\n");
        return 0;
    }
    return kNotImplemented;
}
bool close_task(uint32_t id,uint32_t gen) {
    for (unsigned i=0;i<kMaximumWindows;++i)
        if (slots[i] && slots[i]->identity==id && slots[i]->generation==gen) retire(i);
    return true;
}
uint32_t owned_count(uint32_t id,uint32_t gen) {
    uint32_t n=0;
    for (auto* w:slots) if (w && w->identity==id && w->generation==gen) ++n;
    return n;
}
#if defined(GXOS_ENABLE_S22R43R2_SECURITY_DIAGNOSTIC) || defined(GXOS_S22R45_VIEWER_QUALIFICATION) || (defined(GXOS_S22R47_CALCULATOR_QUALIFICATION) || (defined(GXOS_S22R49_PAINT_QUALIFICATION) || defined(GXOS_S22R51_NOTEPAD_QUALIFICATION)))
Accounting accounting() {
    Accounting a{};
    for (auto* w:slots) if (w) {
        ++a.windows;
        if (w->registered) ++a.surfaces;
        ++a.queues; a.events+=w->queue.count;
        if (w->pixels) a.surfaceBytes+=static_cast<uint64_t>(w->width)*w->height*4;
    }
    return a;
}
uint64_t diagnostic_peer_token(uint32_t id,uint32_t gen) {
    for (auto* w:slots) if (w && (w->identity!=id || w->generation!=gen)) return w->token;
    return 0;
}
// Snapshot all live windows while the syscall gate has interrupts disabled.
uint64_t diagnostic_fingerprint() {
    uint64_t h=1469598103934665603ull;
    auto mix=[&](uint64_t v) { h=(h^v)*1099511628211ull; };
    for (auto* w:slots) if (w) {
        mix(w->token); mix(w->identity); mix(w->generation);
        mix(w->width); mix(w->height); mix(w->registered);
        if (w->getWindow()) {
            mix(w->getWindow()->x); mix(w->getWindow()->y);
            mix(w->getWindow()->flags); mix(w->getWindow()->w); mix(w->getWindow()->h);
        }
        mix(w->queue.head); mix(w->queue.count);
        for (uint32_t i=0;i<w->queue.count;++i) {
            const auto& e=w->queue.entries[(w->queue.head+i)%protected_window_contract::kMaximumEvents];
            mix(e.type); mix(e.x); mix(e.y); mix(e.value); mix(e.modifiers);
        }
        if (w->pixels) for (uint32_t i=0;i<w->width*w->height;++i) mix(w->pixels[i]);
    }
    return h;
}
#endif
uint32_t window_count() { uint32_t n=0; for (auto* w:slots) if (w) ++n; return n; }
#if defined(GXOS_S22R51_NOTEPAD_QUALIFICATION)
bool request_fault(const void* owner) {
    for (auto* w:slots) if (w && static_cast<const app::KernelApp*>(w)==owner)
        return protected_task::fault_window_pilot(w->identity,w->generation);
    return false;
}
#endif
bool owns_window(const void* owner) {
    for (auto* w:slots) if (w && static_cast<const app::KernelApp*>(w)==owner) return true;
    return false;
}
bool request_close(const void* owner) {
    for (unsigned i=0;i<kMaximumWindows;++i)
        if (slots[i] && static_cast<const app::KernelApp*>(slots[i])==owner) {
            protected_task::cancel_window_pilot(slots[i]->identity,slots[i]->generation);
            retire(i); return true;
        }
    return false;
}
} }
#else
namespace kernel { namespace protected_window_service {
bool operation(uint64_t) { return false; }
int64_t dispatch(const protected_resource_service::Caller&,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t) { return -38; }
bool close_task(uint32_t,uint32_t) { return true; }
uint32_t owned_count(uint32_t,uint32_t) { return 0; }
uint32_t window_count() { return 0; }
bool request_close(const void*) { return false; }
bool owns_window(const void*) { return false; }
} }
#endif
