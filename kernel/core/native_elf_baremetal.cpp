#include "include/kernel/native_elf_baremetal.h"
#include "include/kernel/native_elf_fault.h"

#include "include/kernel/arch.h"
#include "include/kernel/desktop.h"
#include "include/kernel/framebuffer.h"
#include "include/kernel/input_manager.h"
#include "include/kernel/kernel_app.h"
#include "include/kernel/kernel_compositor.h"
#include "include/kernel/file_clipboard.h"
#include "include/kernel/pit.h"
#include "include/kernel/ps2keyboard.h"
#include "include/kernel/serial_debug.h"
#include "include/kernel/vfs.h"
#include "include/kernel/block_device.h"
#include "include/kernel/ramdisk.h"
#include "include/kernel/fs_fat.h"
#include "include/kernel/pci_audio.h"
#include "include/kernel/app_audio_stream.h"
#include "include/kernel/native_present_validation.h"

#include "bitmap_font.h"
#include "sdk/include/guidexos/abi.h"
#include "sdk/include/guidexos/app.h"
#include "include/kernel/native_elf_security_policy.h"
#include "include/kernel/native_elf_rebase.h"
#include "include/kernel/native_elf_admission.h"
#if defined(__x86_64__)
#include "include/kernel/amd64_guard_pages.h"
#include "include/kernel/amd64_native_elf_stack.h"
#endif
#include <psa/crypto.h>

extern "C" uint32_t gxos_amd64_record_user_fault(
    uint64_t vector, uint64_t errorCode, uint64_t rip, uint64_t cs, uint64_t cr2);
#if defined(ARCH_AMD64) && defined(__x86_64__)
extern "C" volatile uint32_t gxos_amd64_irq_depth;  // arch/amd64/interrupt_stacks.cpp
#endif
#if defined(GXOS_ENABLE_EXCEPTION_ENTRY_DIAGNOSTIC)
extern "C" bool gxos_exception_entry_selftest_intercept(
    kernel::native_elf::NativeExceptionFrame* frame);
#endif

namespace kernel {
namespace native_elf {

#if defined(ARCH_AMD64)

static const uint32_t kPageSize = 0x1000u;
static const uint32_t kMaxPackages = 8u;
static const uint32_t kMaxManifestBytes = 8192u;
static const uint32_t kReadChunkBytes = 65536u;
static const uint32_t kRuntimeStackBytes = 128u * 1024u;
// Developer Studio's signed amd64 ELF has a large, valid PT_LOAD .bss region.
// Keep the loader bound below the amd64 heap capacity while retaining the
// original conservative bound on other architectures.
#if defined(__x86_64__)
static const uint32_t kMaxLoadedImageBytes = 512u * 1024u * 1024u;
#else
static const uint32_t kMaxLoadedImageBytes = 32u * 1024u * 1024u;
#endif
static const uint32_t kMaxFrameBytes = 16u * 1024u * 1024u;
// MC7: keep the ABI-entry validation header tied to this TU's constants.
static_assert(native_present::kMaxFrameBytes == 16ull * 1024ull * 1024ull,
              "present validation frame cap changed");
static_assert(native_present::kPixelFormatXrgb8888 == GX_PIXEL_FORMAT_XRGB8888,
              "present validation pixel format changed");
static_assert(native_present::kMaxDimension == 4096,
              "present validation dimension cap changed");

using Package = PackageInfo;

struct Runtime;

enum class NativeAbiOperation : uint32_t {
    None = 0,
    GetTicks,
    ReadResource,
    CreateWindow,
    PresentFrame,
    PollEvent,
    CloseWindow,
    RequestExit
};

class NativeWindowOwner final : public app::KernelApp {
public:
    explicit NativeWindowOwner(Runtime* runtime)
        : m_runtime(runtime), m_allocation(nullptr), m_pixels(nullptr), m_pixelBytes(0), m_width(0), m_height(0),
          m_strideBytes(0), m_surface(nullptr), m_surfaceBytes(0), m_pendingEventValue(), m_pendingEvent(false), m_closed(false) {
        m_name[0] = '\0';
    }

    ~NativeWindowOwner() override {
        release_pixels();
    }

    bool init() override { return true; }

    void shutdown() override {
        m_closed = true;
        release_pixels();
    }

    void onMouseMove(int x, int y) override {
        queue_mouse_event(x, y, GX_MOUSE_BUTTON_NONE, GX_MOUSE_ACTION_MOVE, 0);
    }

    void onMouseDown(int x, int y, uint8_t button) override {
        queue_mouse_event(x, y, mouse_button_for_abi(button), GX_MOUSE_ACTION_DOWN, 0);
    }

    void onMouseUp(int x, int y, uint8_t button) override {
        queue_mouse_event(x, y, mouse_button_for_abi(button), GX_MOUSE_ACTION_UP, 0);
    }

    void onMouseWheel(int x, int y, int wheelDelta) override {
        queue_mouse_event(x, y, GX_MOUSE_BUTTON_NONE, GX_MOUSE_ACTION_WHEEL, wheelDelta);
    }

    void draw(uint32_t x, uint32_t y, uint32_t w, uint32_t h) override {
        framebuffer::fill_rect(x, y, w, h, 0xFF000000u);
        const uint32_t* source = m_surface ? m_surface : m_pixels;
        if (!source || m_width == 0 || m_height == 0) return;

        const uint32_t drawX = w > m_width ? x + (w - m_width) / 2u : x;
        const uint32_t drawY = h > m_height ? y + (h - m_height) / 2u : y;
        const uint32_t visibleW = w < m_width ? w : m_width;
        const uint32_t visibleH = h < m_height ? h : m_height;
        uint32_t* output = framebuffer::get_back_buffer();
        const uint32_t pitchWords = framebuffer::get_pitch() / 4u;
        if (!output || pitchWords == 0) return;

        const uint32_t sourceStrideWords = m_surface ? m_width : m_strideBytes / 4u;
        for (uint32_t row = 0; row < visibleH; ++row) {
            for (uint32_t col = 0; col < visibleW; ++col) {
                const uint32_t src = source[row * sourceStrideWords + col];
                output[(drawY + row) * pitchWords + drawX + col] = 0xFF000000u | (src & 0x00FFFFFFu);
            }
        }
    }

    bool create(const char* title, int width, int height, uint32_t flags) {
        if (!title || width <= 0 || height <= 0 || m_window) return false;
        m_window = new app::KernelWindow();
        if (!m_window) return false;
        m_window->owner = this;
        m_window->w = width;
        m_window->h = height;
        m_window->flags = app::WF_VISIBLE | app::WF_TITLEBAR | app::WF_CLOSABLE;
        if (flags & GX_WINDOW_FLAG_RESIZABLE) m_window->flags |= app::WF_RESIZABLE;
        const uint32_t screenW = framebuffer::get_width();
        const uint32_t screenH = framebuffer::get_height();
        if (static_cast<uint32_t>(width) > screenW ||
            static_cast<uint32_t>(height) + compositor::TITLEBAR_HEIGHT > screenH) {
            delete m_window;
            m_window = nullptr;
            return false;
        }
        m_window->x = screenW > static_cast<uint32_t>(width) ?
            static_cast<int>((screenW - static_cast<uint32_t>(width)) / 2u) : 0;
        m_window->y = screenH > static_cast<uint32_t>(height) ?
            static_cast<int>((screenH - static_cast<uint32_t>(height)) / 2u) : 0;
        m_width = static_cast<uint32_t>(width);
        m_height = static_cast<uint32_t>(height);
        setTitle(title);
        if (!compositor::KernelCompositor::registerWindow(m_window)) {
            delete m_window;
            m_window = nullptr;
            return false;
        }
        m_state = app::AppState::Running;
        m_closed = false;
        desktop_request_redraw();
        return true;
    }

    gx_result draw_text(int x, int y, const char* text) {
        if (!text || !ensure_surface()) return GX_ERROR_INVALID_ARGUMENT;
        if (text[0] == '\f' && text[1] == '\0') {
            clear_surface(0xFF000000u);
        } else {
            gxos::gui::BitmapFont::DrawStringToBuffer(
                m_surface, static_cast<int>(m_width * sizeof(uint32_t)),
                static_cast<int>(m_width), static_cast<int>(m_height),
                x, y, text, -1, 0xFFFFFFFFu);
        }
        invalidate();
        return GX_OK;
    }

    gx_result draw_rect(int x, int y, int width, int height, uint32_t color) {
        if (width <= 0 || height <= 0 || !ensure_surface()) return GX_ERROR_INVALID_ARGUMENT;
        const int left = x < 0 ? 0 : x;
        const int top = y < 0 ? 0 : y;
        const int right = x > static_cast<int>(m_width) ? static_cast<int>(m_width) :
            (x > 0x7FFFFFFF - width ? static_cast<int>(m_width) : x + width);
        const int bottom = y > static_cast<int>(m_height) ? static_cast<int>(m_height) :
            (y > 0x7FFFFFFF - height ? static_cast<int>(m_height) : y + height);
        if (left < right && top < bottom) {
            const uint32_t pixel = 0xFF000000u | (color & 0x00FFFFFFu);
            for (int row = top; row < bottom; ++row) {
                for (int col = left; col < right; ++col) {
                    m_surface[static_cast<uint32_t>(row) * m_width + static_cast<uint32_t>(col)] = pixel;
                }
            }
        }
        invalidate();
        return GX_OK;
    }

    bool present(const void* pixels, uint32_t width, uint32_t height, uint32_t strideBytes) {
        if (!pixels || width == 0 || height == 0) return false;
        // MC7 hardening: 64-bit minimum-stride math (no `width * 4u`
        // 32-bit overflow) plus the retained uint32_t staging alignment
        // rule. Dimension caps themselves are enforced by validate_frame
        // at the ABI entry; this stays as defense-in-depth.
        const uint64_t minStride = static_cast<uint64_t>(width) *
            native_present::kBytesPerPixel;
        if ((strideBytes & 3u) != 0u ||
            static_cast<uint64_t>(strideBytes) < minStride) return false;
        const uint64_t bytes64 = static_cast<uint64_t>(strideBytes) * height;
        if (bytes64 > kMaxFrameBytes || (bytes64 & 3u) != 0u) return false;
        release_pixels();
        const uint32_t bytes = static_cast<uint32_t>(bytes64);
        const uint32_t words = bytes / 4u;
        if (words > 0xFFFFFFFFu - 2u) return false;
        m_allocation = new uint32_t[words + 2u];
        if (!m_allocation) return false;
        m_allocation[0] = 0xC0DEC0DEu;
        m_allocation[words + 1u] = 0xFACEB00Cu;
        m_pixels = m_allocation + 1u;
        const uint8_t* source = static_cast<const uint8_t*>(pixels);
        uint8_t* destination = reinterpret_cast<uint8_t*>(m_pixels);
        for (uint32_t i = 0; i < bytes; ++i) destination[i] = source[i];
        m_pixelBytes = bytes;
        m_width = width;
        m_height = height;
        m_strideBytes = strideBytes;
        invalidate();
        if (!guards_intact()) return false;
        return true;
    }

    void release_pixels() {
        if (m_allocation && !guards_intact()) {
            serial::puts("[NATIVE-ELF] retained-frame guard CORRUPT\n");
            record_frame_guard_failure();
        }
        if (m_allocation) delete[] m_allocation;
        m_allocation = nullptr;
        m_pixels = nullptr;
        m_pixelBytes = 0;
        m_width = 0;
        m_height = 0;
        m_strideBytes = 0;
        if (m_surface) delete[] m_surface;
        m_surface = nullptr;
        m_surfaceBytes = 0;
    }

    void clear_surface(uint32_t color) {
        if (!m_surface) return;
        const uint32_t pixels = m_width * m_height;
        for (uint32_t i = 0; i < pixels; ++i) m_surface[i] = color;
    }

    bool ensure_surface() {
        if (m_surface) return true;
        if (m_width == 0 || m_height == 0 || m_width > 0xFFFFFFFFu / m_height) return false;
        const uint64_t bytes64 = static_cast<uint64_t>(m_width) * m_height * sizeof(uint32_t);
        if (bytes64 == 0 || bytes64 > kMaxFrameBytes) return false;
        m_surface = new uint32_t[static_cast<uint32_t>(bytes64 / sizeof(uint32_t))];
        if (!m_surface) return false;
        m_surfaceBytes = static_cast<uint32_t>(bytes64);
        clear_surface(0xFF000000u);
        return true;
    }

    bool closed() const { return m_closed || m_window == nullptr; }
    app::KernelWindow* window() const { return m_window; }

    bool take_pending_event(gx_event* event) {
        if (!event || !m_pendingEvent) return false;
        *event = m_pendingEventValue;
        m_pendingEvent = false;
        return true;
    }

private:
    static int mouse_button_for_abi(uint8_t button) {
        if (button & 0x01u) return GX_MOUSE_BUTTON_LEFT;
        if (button & 0x02u) return GX_MOUSE_BUTTON_RIGHT;
        if (button & 0x04u) return GX_MOUSE_BUTTON_MIDDLE;
        return GX_MOUSE_BUTTON_NONE;
    }

    void queue_mouse_event(int x, int y, int button, int action, int wheelDelta) {
        if (m_closed || !m_window) return;
        m_pendingEventValue.size = sizeof(gx_event);
        m_pendingEventValue.type = GX_EVENT_MOUSE;
        m_pendingEventValue.window = m_window->id;
        m_pendingEventValue.param1 = x;
        m_pendingEventValue.param2 = y;
        m_pendingEventValue.param3 = GX_MOUSE_PACK(button, action);
        m_pendingEventValue.param4 = wheelDelta;
        m_pendingEvent = true;
        if (action != GX_MOUSE_ACTION_MOVE) {
            serial::puts("[NATIVE-ELF] mouse event app=");
            serial::puts(m_window->title);
            serial::puts(" action=");
            serial::puts(action == GX_MOUSE_ACTION_DOWN ? "down" :
                         action == GX_MOUSE_ACTION_UP ? "up" : "wheel");
            serial::puts(" button=0x");
            serial::put_hex32(static_cast<uint32_t>(button));
            serial::putc('\n');
        }
    }

    void record_frame_guard_failure();

    bool guards_intact() const {
        if (!m_allocation || !m_pixels || m_pixelBytes == 0) return true;
        const uint32_t words = m_pixelBytes / 4u;
        return m_allocation[0] == 0xC0DEC0DEu && m_allocation[words + 1u] == 0xFACEB00Cu;
    }

    Runtime* m_runtime;
    uint32_t* m_allocation;
    uint32_t* m_pixels;
    uint32_t m_pixelBytes;
    uint32_t m_width;
    uint32_t m_height;
    uint32_t m_strideBytes;
    uint32_t* m_surface;
    uint32_t m_surfaceBytes;
    gx_event m_pendingEventValue;
    bool m_pendingEvent;
    bool m_closed;
};

struct Runtime {
    Package* package;
    NativeWindowOwner* owner;
    gx_app_context context;
    gx_host_calls host;
    uint8_t* verifiedElf;
    uint32_t verifiedElfBytes;
    // CPU7D5: set only after verifiedElf matched its admission record.
    bool admitted;
    uint8_t* image;
    uint64_t imageBytes;
    gx_result (GX_CALL *entry)(gx_app_context*);
    uint8_t* stack;
#if defined(__x86_64__)
    // CPU7D3: the guarded runtime stack slot this runtime holds.
    memory::guard_pages::RuntimeStack stackLease;
#endif
    bool exitRequested;
    gx_result exitCode;
    bool lastFocus;
    bool focusKnown;
    uint32_t readLogCount;
    uint32_t tickLogCount;
    uint32_t frameGuardFailures;
    NativeAbiOperation currentAbiOperation;
    NativeAbiOperation lastCompletedAbiOperation;
    uint64_t abiCallCount;
    uint64_t appFrameSequence;
    uint64_t inputEventCount;
    bool faulted;
    uint64_t loadMinimum;
    uint64_t loadMaximum;
    uint64_t executableMinimum;
    uint64_t executableMaximum;
    uint64_t faultVector;
    uint64_t faultErrorCode;
    uint64_t faultRip;
    uint64_t faultRsp;
    uint64_t faultRbp;
    uint64_t faultCr2;
    // App Model audio owner id (MC6): the runtime sequence value active
    // while this app runs. Voices are tagged with it so exit cleanup
    // (StopOwner) reclaims exactly this app's sounds.
    uint64_t audioOwner;
};

void NativeWindowOwner::record_frame_guard_failure() {
    if (m_runtime) ++m_runtime->frameGuardFailures;
}

static Package s_packages[kMaxPackages];
static uint32_t s_packageCount = 0;
static char s_manifest[kMaxManifestBytes];
static char s_lifecycleManifestProbe[1024];
static bool s_discovered = false;
static bool s_launchInProgress = false;
static uint64_t s_runtimeSequence = 0;
static Runtime* s_activeRuntime = nullptr;
static uint32_t s_lifecycleCheckpointCount = 0;
static bool s_discoveryOpenFailureReported = false;
static bool s_discoveryEnumerationFailureReported = false;

extern "C" uint64_t gxos_native_fault_recovery_rsp = 0;
extern "C" uint64_t gxos_native_fault_recovery_rip = 0;

extern "C" void gxos_native_set_fault_recovery(uint64_t stack, uint64_t instruction) {
    gxos_native_fault_recovery_rsp = stack;
    gxos_native_fault_recovery_rip = instruction;
}

extern "C" gx_result gxos_native_call_on_stack(
    gx_result (GX_CALL *entry)(gx_app_context*), gx_app_context* context, uint8_t* stackTop);
extern "C" void gxos_native_call_on_stack_end();

static bool text_equal(const char* a, const char* b) {
    if (!a || !b) return false;
    while (*a && *b) {
        char ca = *a;
        char cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca + ('a' - 'A'));
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb + ('a' - 'A'));
        if (ca != cb) return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static uint32_t text_length(const char* value) {
    uint32_t length = 0;
    if (value) while (value[length]) ++length;
    return length;
}

static void serial_put_u32_decimal(uint32_t value) {
    char digits[11];
    uint32_t count = 0;
    do {
        digits[count++] = static_cast<char>('0' + (value % 10u));
        value /= 10u;
    } while (value != 0u && count < sizeof(digits));
    while (count > 0u) serial::putc(digits[--count]);
}

static void serial_put_bounded(const char* value, uint32_t capacity) {
    if (!value) {
        serial::puts("<null>");
        return;
    }
    for (uint32_t index = 0; index < capacity; ++index) {
        if (value[index] == '\0') return;
        serial::putc(value[index]);
    }
    serial::puts("<unterminated>");
}

static bool text_copy(char* destination, uint32_t capacity, const char* source) {
    if (!destination || capacity == 0 || !source) return false;
    uint32_t i = 0;
    while (source[i] && i + 1u < capacity) {
        destination[i] = source[i];
        ++i;
    }
    destination[i] = '\0';
    return source[i] == '\0';
}

static const char* find_text(const char* text, const char* needle) {
    if (!text || !needle || !needle[0]) return text;
    const uint32_t needleLength = text_length(needle);
    for (const char* current = text; *current; ++current) {
        uint32_t i = 0;
        while (i < needleLength && current[i] == needle[i]) ++i;
        if (i == needleLength) return current;
    }
    return nullptr;
}

static bool json_array_contains(const char* json, const char* key, const char* token) {
    // Bounded exact-token scan of a JSON string array (used for the
    // manifest "permissions" list). No allocation, no nesting: find the key,
    // then match the exact quoted token before the closing bracket.
    if (!json || !key || !token) return false;
    const char* cursor = json;
    while ((cursor = find_text(cursor, key)) != nullptr) {
        cursor += text_length(key);
        while (*cursor && *cursor != '[') {
            if (*cursor == '{' || *cursor == '"') break;
            ++cursor;
        }
        if (*cursor != '[') continue;
        ++cursor;
        const uint32_t tokenLength = text_length(token);
        while (*cursor && *cursor != ']') {
            if (*cursor == '"') {
                uint32_t i = 0;
                while (i < tokenLength && cursor[1u + i] == token[i]) ++i;
                if (i == tokenLength && cursor[1u + tokenLength] == '"') return true;
            }
            ++cursor;
        }
    }
    return false;
}

static bool json_string(const char* json, const char* key, char* output, uint32_t capacity) {
    const char* cursor = json;
    while ((cursor = find_text(cursor, key)) != nullptr) {
        cursor += text_length(key);
        while (*cursor && *cursor != ':') ++cursor;
        if (!*cursor) return false;
        ++cursor;
        while (*cursor && *cursor != '"') ++cursor;
        if (!*cursor) return false;
        ++cursor;
        uint32_t length = 0;
        while (cursor[length] && cursor[length] != '"') ++length;
        if (length + 1u > capacity) return false;
        for (uint32_t i = 0; i < length; ++i) output[i] = cursor[i];
        output[length] = '\0';
        return true;
    }
    return false;
}

static void log_package_line(const char* prefix, const Package* package) {
    serial::puts("[NATIVE-ELF] ");
    serial::puts(prefix);
    if (package) {
        serial::puts(" package=");
        serial::puts(package->directory);
        serial::puts(" id=");
        serial::puts(package->id);
        serial::puts(" displayName=");
        serial::puts(package->displayName);
    }
    serial::putc('\n');
}

static void log_runtime(Runtime* runtime, const char* message) {
    serial::puts("[NATIVE-ELF] runtime=");
    serial::put_hex64(s_runtimeSequence);
    if (runtime && runtime->package) {
        serial::puts(" app=");
        serial::puts(runtime->package->displayName);
    }
    serial::puts(" ");
    serial::puts(message ? message : "");
    serial::putc('\n');
}

static const char* abi_operation_name(NativeAbiOperation operation) {
    switch (operation) {
    case NativeAbiOperation::GetTicks: return "GetTicks";
    case NativeAbiOperation::ReadResource: return "ReadResource";
    case NativeAbiOperation::CreateWindow: return "CreateWindow";
    case NativeAbiOperation::PresentFrame: return "PresentFrame";
    case NativeAbiOperation::PollEvent: return "PollEvent";
    case NativeAbiOperation::CloseWindow: return "CloseWindow";
    case NativeAbiOperation::RequestExit: return "RequestExit";
    case NativeAbiOperation::None: break;
    }
    return "None";
}

static const char* native_exception_name(uint64_t vector) {
    switch (vector) {
        case 0: return "DE divide-error";
        case 1: return "DB debug";
        case 2: return "NMI";
        case 3: return "BP breakpoint";
        case 4: return "OF overflow";
        case 5: return "BR bounds";
        case 6: return "UD invalid-opcode";
        case 7: return "NM device-not-available";
        case 8: return "DF double-fault";
        case 10: return "TS invalid-TSS";
        case 11: return "NP segment-not-present";
        case 12: return "SS stack-segment";
        case 13: return "GP general-protection";
        case 14: return "PF page-fault";
        case 16: return "MF x87";
        case 17: return "AC alignment-check";
        case 18: return "MC machine-check";
        case 19: return "XM SIMD";
        case 20: return "VE virtualization";
        case 21: return "CP control-protection";
        default: return "unexpected-exception";
    }
}

static void abi_begin(Runtime* runtime, NativeAbiOperation operation) {
    if (!runtime) return;
    runtime->currentAbiOperation = operation;
    ++runtime->abiCallCount;
}

static void abi_complete(Runtime* runtime, NativeAbiOperation operation) {
    if (!runtime) return;
    runtime->lastCompletedAbiOperation = operation;
    runtime->currentAbiOperation = NativeAbiOperation::None;
}

static gx_result abi_result(Runtime* runtime, NativeAbiOperation operation, gx_result result) {
    abi_complete(runtime, operation);
    return result;
}

static void log_breadcrumb(Runtime* runtime, const char* marker) {
    serial::puts("PACBM ");
    serial::puts(marker ? marker : "UNKNOWN");
    serial::puts(" runtime=");
    serial::put_hex64(runtime ? s_runtimeSequence : 0);
    serial::puts(" window=0x");
    serial::put_hex64(runtime && runtime->owner && runtime->owner->window() ?
        runtime->owner->window()->id : 0);
    serial::putc('\n');
}

static bool package_path(const Package* package, const char* relative, char* output, uint32_t capacity) {
    if (!package || !relative || !relative[0] || relative[0] == '/') return false;
    const char* component = relative;
    while (*component) {
        const char* end = component;
        while (*end && *end != '/') ++end;
        if ((end - component) == 2 && component[0] == '.' && component[1] == '.') return false;
        component = *end ? end + 1 : end;
    }
    const uint32_t rootLength = text_length(package->root);
    const uint32_t relativeLength = text_length(relative);
    if (rootLength + 1u + relativeLength + 1u > capacity) return false;
    for (uint32_t i = 0; i < rootLength; ++i) output[i] = package->root[i];
    output[rootLength] = '/';
    for (uint32_t i = 0; i < relativeLength; ++i) {
        if (relative[i] == '\\') return false;
        output[rootLength + 1u + i] = relative[i];
    }
    output[rootLength + 1u + relativeLength] = '\0';
    return true;
}

static bool s_sha256Initialized = false;
static bool s_sha256InitializationFailed = false;

static bool compute_sha256(const void* bytes, uint32_t length, uint8_t output[32]) {
    if (!bytes || length == 0 || !output || s_sha256InitializationFailed) return false;
    if (!s_sha256Initialized) {
        if (psa_crypto_init() != PSA_SUCCESS) {
            s_sha256InitializationFailed = true;
            return false;
        }
        s_sha256Initialized = true;
    }
    size_t outputLength = 0;
    const psa_status_t status = psa_hash_compute(PSA_ALG_SHA_256,
                                                  static_cast<const uint8_t*>(bytes), length,
                                                  output, 32u, &outputLength);
    return status == PSA_SUCCESS && outputLength == 32u;
}

#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
static bool s_sourceRejectReported = false;

static void copy_digest(uint8_t destination[32], const uint8_t source[32]) {
    for (uint32_t i = 0; i < 32u; ++i) destination[i] = source[i];
}

static bool apps_mount_path(const char* path) {
    static const char prefix[] = "/Apps";
    if (!path) return false;
    for (uint32_t i = 0; i < sizeof(prefix) - 1u; ++i) {
        if (path[i] != prefix[i]) return false;
    }
    return path[sizeof(prefix) - 1u] == '\0' || path[sizeof(prefix) - 1u] == '/';
}

static security::SourceState current_source_state() {
    security::SourceState state{};
    state.mountIndex = 0xFFu;
    state.blockDeviceIndex = 0xFFu;
    state.volumeIndex = 0xFFu;
    const uint8_t mountIndex = vfs::mount_index_for_path("/Apps");
    if (mountIndex == 0xFFu) return state;
    const vfs::MountPoint* mount = vfs::get_mount_by_index(mountIndex);
    if (!mount || !mount->active) return state;

    state.mountPresent = true;
    state.mountIndex = mountIndex;
    state.blockDeviceIndex = mount->blockDevIndex;
    state.volumeIndex = mount->fsVolumeIndex;
    state.deviceGeneration = mount->blockDeviceGeneration;
    state.rootMount = mount->path[0] == '/' && mount->path[1] == '\0';
    state.supportedFilesystem = mount->fsType == vfs::FS_TYPE_FAT32;
    state.vfsReadOnly = mount->readOnly;
    state.alias = mount->alias;

    for (uint8_t i = 0; i < vfs::VFS_MAX_MOUNTS; ++i) {
        const vfs::MountPoint* candidate = vfs::get_mount_by_index(i);
        if (candidate && candidate->active && apps_mount_path(candidate->path)) {
            state.nestedAppsMount = true;
            break;
        }
    }

    const block::BlockDevice* device = block::get_device(mount->blockDevIndex);
    state.blockDevicePresent = device != nullptr;
    state.blockDeviceReadOnly = device && device->type == block::BDEV_RAMDISK &&
        device->writeFn == nullptr;
    state.releaseRamdisk = ramdisk::is_readonly_release_image_device(
        mount->blockDevIndex, mount->blockDeviceGeneration);
    state.generationMatches = mount->blockDeviceGeneration != 0 &&
        block::device_generation(mount->blockDevIndex) == mount->blockDeviceGeneration;
    return state;
}

static const char* source_reject_reason(const security::SourceState& source) {
    if (!source.mountPresent) return "apps-mount-missing";
    if (!source.rootMount) return "apps-not-on-root-mount";
    if (!source.supportedFilesystem) return "filesystem-unsupported";
    if (!source.vfsReadOnly) return "vfs-mount-writable";
    if (source.alias) return "mount-alias";
    if (source.nestedAppsMount) return "apps-shadow-or-overlay";
    if (!source.blockDevicePresent) return "backing-device-missing";
    if (!source.blockDeviceReadOnly) return "backing-device-writable-or-unknown";
    if (!source.releaseRamdisk) return "backing-device-not-release-ramdisk";
    if (!source.generationMatches) return "storage-generation-changed";
    return "source-identity-unknown";
}

static void log_security_reject(const char* reason) {
    serial::puts("[NATIVE-ELF-PREVIEW] decision=REJECT reason=");
    serial::puts(reason ? reason : "unknown");
    serial::putc('\n');
}

static bool package_source_unchanged(const Package* package) {
    if (!package) return false;
    const security::SourceState current = current_source_state();
    return security::same_source(package->sourceState, current);
}

static security::PackageIdentity package_identity(const Package* package,
                                                  const uint8_t* executableDigest) {
    security::PackageIdentity identity{};
    if (!package) return identity;
    identity.directory = package->directory;
    identity.id = package->id;
    identity.displayName = package->displayName;
    identity.kind = "NativeElf";
    identity.runtime = "native-elf";
    identity.executable = package->executable;
    identity.architecture = package->architecture;
    identity.entryPoint = package->entryPoint;
    identity.abi = package->abi;
    identity.minimumServerVersion = package->minimumServerVersion;
    identity.manifestBytes = package->manifestBytes;
    identity.executableBytes = package->executableBytes > 0xFFFFFFFFull
        ? 0u : static_cast<uint32_t>(package->executableBytes);
    identity.manifestSha256 = package->manifestSha256;
    identity.executableSha256 = executableDigest;
    return identity;
}

static bool verify_current_manifest(const Package* package) {
    if (!package || !package_source_unchanged(package)) return false;
    char manifestPath[256];
    if (!package_path(package, "app.json", manifestPath, sizeof(manifestPath))) return false;
    const int32_t count = vfs::read_file(manifestPath, s_manifest, kMaxManifestBytes - 1u);
    if (count < 0 || static_cast<uint32_t>(count) != package->manifestBytes) return false;
    uint8_t digest[32];
    if (!compute_sha256(s_manifest, static_cast<uint32_t>(count), digest) ||
        !security::digest_matches(digest, package->manifestSha256) ||
        !security::digest_matches(digest, security::kPacManManifestSha256)) return false;
    s_manifest[count] = '\0';
    return package_source_unchanged(package);
}
#endif
static bool parse_package(const char* directory, Package* package) {
    if (!directory || !package) return false;
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
    if (!security::exact_text(directory, "PacMan")) { log_security_reject("unexpected-package-directory"); return false; }
    const security::SourceState sourceBefore = current_source_state();
    if (!security::source_allowed(sourceBefore)) { log_security_reject(source_reject_reason(sourceBefore)); return false; }
#endif
    for (uint32_t i = 0; i < sizeof(Package); ++i) reinterpret_cast<uint8_t*>(package)[i] = 0;
    package->valid = false;
    if (!text_copy(package->directory, sizeof(package->directory), directory)) return false;
    package->root[0] = '/';
    package->root[1] = 'A'; package->root[2] = 'p'; package->root[3] = 'p'; package->root[4] = 's';
    package->root[5] = '/';
    if (!text_copy(package->root + 6, sizeof(package->root) - 6u, directory)) return false;

    char manifestPath[256];
    if (!package_path(package, "app.json", manifestPath, sizeof(manifestPath))) return false;
    const int32_t count = vfs::read_file(manifestPath, s_manifest, kMaxManifestBytes - 1u);
    if (count <= 0) return false;
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
    if (static_cast<uint32_t>(count) != security::kPacManManifestBytes ||
        !compute_sha256(s_manifest, static_cast<uint32_t>(count), package->manifestSha256) ||
        !security::digest_matches(package->manifestSha256, security::kPacManManifestSha256)) {
        log_security_reject("manifest-integrity-mismatch");
        return false;
    }
    package->manifestBytes = static_cast<uint32_t>(count);
#else
    // CPU7D5: digest of the exact manifest bytes parsed below. The launch
    // compares it with the admission record; if hashing fails, manifestBytes
    // stays 0 and no record can match.
    if (compute_sha256(s_manifest, static_cast<uint32_t>(count), package->manifestSha256)) {
        package->manifestBytes = static_cast<uint32_t>(count);
    }
#endif
    s_manifest[count] = '\0';
    char kind[32];
    char runtime[32];
    char architecture[32];
    package->startMenuVisible = true;
    if (!json_string(s_manifest, "\"kind\"", kind, sizeof(kind)) ||
        !text_equal(kind, "NativeElf") ||
        !json_string(s_manifest, "\"runtime\"", runtime, sizeof(runtime)) ||
        !text_equal(runtime, "native-elf")) return false;
    if (!json_string(s_manifest, "\"id\"", package->id, sizeof(package->id)) ||
        !json_string(s_manifest, "\"displayName\"", package->displayName, sizeof(package->displayName)) ||
        !json_string(s_manifest, "\"architecture\"", architecture, sizeof(architecture)) ||
        !text_equal(architecture, "amd64") ||
        !text_copy(package->architecture, sizeof(package->architecture), architecture) ||
        !json_string(s_manifest, "\"path\"", package->executable, sizeof(package->executable)) ||
        !json_string(s_manifest, "\"entryPoint\"", package->entryPoint, sizeof(package->entryPoint)) ||
         !json_string(s_manifest, "\"abi\"", package->abi, sizeof(package->abi))) return false;
    (void)json_string(s_manifest, "\"icon\"", package->icon, sizeof(package->icon));
    (void)json_string(s_manifest, "\"minGuideXOSVersion\"", package->minimumServerVersion,
                     sizeof(package->minimumServerVersion));
    char startMenuVisible[16];
    if (json_string(s_manifest, "\"appearsInStartMenu\"", startMenuVisible, sizeof(startMenuVisible))) {
        package->startMenuVisible = !text_equal(startMenuVisible, "false");
    }
    if (!text_equal(package->entryPoint, "gx_main") || !text_equal(package->abi, GX_ABI_NAME)) return false;
    package->hasAudioOutput = json_array_contains(s_manifest, "\"permissions\"", "audio.output");
    char executablePath[256];
    if (!package_path(package, package->executable, executablePath, sizeof(executablePath))) return false;
    vfs::FileInfo info;
    if (vfs::stat(executablePath, &info) != vfs::VFS_OK || info.type != vfs::FILE_TYPE_REGULAR) return false;
    package->executableBytes = info.size;
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
    package->sourceState = sourceBefore;
    const security::PackageIdentity identity = package_identity(package, nullptr);
    if (!security::manifest_allowed(identity)) {
        log_security_reject("manifest-package-contract-mismatch");
        return false;
    }
    const security::SourceState sourceAfter = current_source_state();
    if (!security::same_source(sourceBefore, sourceAfter)) {
        log_security_reject("storage-changed-during-discovery");
        return false;
    }
#endif
    package->valid = true;
    log_package_line("App Model package discovered", package);
    log_breadcrumb(nullptr, "01 DISCOVERED");
    serial::puts("[NATIVE-ELF] kind=NativeElf arch=amd64 entryPoint=");
    serial::puts(package->entryPoint);
    serial::puts(" abi=");
    serial::puts(package->abi);
    serial::puts(" executable=");
    serial::puts(executablePath);
    serial::puts(" bytes=0x");
    serial::put_hex64(package->executableBytes);
    serial::puts(" resources=package-relative VFS\n");
    return true;
}

static const char* apps_checkpoint_name(AppsLifecycleCheckpoint checkpoint) {
    switch (checkpoint) {
        case APPS_CHECKPOINT_INITIAL_MOUNT: return "A_INITIAL_MOUNT_COMPLETE";
        case APPS_CHECKPOINT_PACMAN_REGISTERED: return "B_PACMAN_REGISTERED";
        case APPS_CHECKPOINT_BEFORE_START_MENU_REFRESH: return "C_BEFORE_START_MENU_REFRESH";
        case APPS_CHECKPOINT_AFTER_START_MENU_REFRESH: return "D_AFTER_START_MENU_REFRESH";
        default: return "UNKNOWN";
    }
}

static const char* block_status_name(block::Status status) {
    switch (status) {
        case block::BLOCK_OK: return "BLOCK_OK";
        case block::BLOCK_ERR_IO: return "BLOCK_ERR_IO";
        case block::BLOCK_ERR_TIMEOUT: return "BLOCK_ERR_TIMEOUT";
        case block::BLOCK_ERR_NO_MEDIA: return "BLOCK_ERR_NO_MEDIA";
        case block::BLOCK_ERR_NOT_READY: return "BLOCK_ERR_NOT_READY";
        case block::BLOCK_ERR_INVALID: return "BLOCK_ERR_INVALID";
        case block::BLOCK_ERR_UNSUPPORTED: return "BLOCK_ERR_UNSUPPORTED";
        default: return "BLOCK_UNKNOWN";
    }
}

static bool pacman_registered_in_model() {
    for (uint32_t index = 0; index < s_packageCount; ++index) {
        if (s_packages[index].valid && text_equal(s_packages[index].directory, "PacMan")) {
            return true;
        }
    }
    return false;
}

void log_apps_lifecycle_checkpoint(AppsLifecycleCheckpoint checkpoint,
                                  bool menuStateAvailable,
                                  bool menuHasPacMan,
                                  uint32_t menuAppCount) {
    // Keep this diagnostic bounded even if a UI path requests refresh in a
    // loop. Each checkpoint uses fixed-size state and at most 32 directory
    // entries; no heap allocations or persistent handles are retained.
    static const uint32_t kMaxLifecycleCheckpoints = 16u;
    static const uint32_t kMaxDirectoryEntries = 32u;
    if (s_lifecycleCheckpointCount >= kMaxLifecycleCheckpoints) return;
    ++s_lifecycleCheckpointCount;

    serial::puts("[S22R11-APPS] checkpoint=");
    serial::puts(apps_checkpoint_name(checkpoint));
    serial::puts(" devices=");
    serial_put_u32_decimal(block::device_count());
    for (uint8_t index = 0; index < block::MAX_BLOCK_DEVICES; ++index) {
        const block::BlockDevice* device = block::get_device(index);
        if (!device) continue;
        serial::puts(" dev[");
        serial_put_u32_decimal(index);
        serial::puts("]=");
        serial_put_bounded(device->name, sizeof(device->name));
        serial::puts("@gen");
        serial::put_hex64(block::device_generation(index));
    }
    serial::putc('\n');

    serial::puts("[S22R11-APPS] mountTable count=");
    serial_put_u32_decimal(vfs::mount_count());
    for (uint8_t index = 0; index < vfs::VFS_MAX_MOUNTS; ++index) {
        const vfs::MountPoint* tableMount = vfs::get_mount_by_index(index);
        if (!tableMount) continue;
        const block::BlockDevice* tableDevice = block::get_device(tableMount->blockDevIndex);
        serial::puts(" mount[");
        serial_put_u32_decimal(index);
        serial::puts("]=");
        serial_put_bounded(tableMount->path, sizeof(tableMount->path));
        serial::puts(":");
        serial::puts(vfs::fs_type_name(tableMount->fsType));
        serial::puts(tableMount->alias ? ":alias->" : ":mount->");
        if (tableMount->alias) {
            serial_put_bounded(tableMount->sourcePrefix, sizeof(tableMount->sourcePrefix));
        } else {
            serial_put_bounded(tableMount->path, sizeof(tableMount->path));
        }
        serial::puts("@dev");
        serial_put_u32_decimal(tableMount->blockDevIndex);
        serial::puts(" gen=0x");
        serial::put_hex64(tableMount->blockDeviceGeneration);
        serial::puts("/0x");
        serial::put_hex64(block::device_generation(tableMount->blockDevIndex));
        serial::puts(tableDevice ? " device=present" : " device=missing");
    }
    serial::putc('\n');

    const uint8_t mountIndex = vfs::mount_index_for_path("/Apps");
    const vfs::MountPoint* mount = mountIndex == 0xFF
        ? nullptr : vfs::get_mount_by_index(mountIndex);
    serial::puts("[S22R11-APPS] mount path=/Apps state=");
    if (!mount) {
        serial::puts("absent\n");
    } else {
        const uint64_t currentGeneration = block::device_generation(mount->blockDevIndex);
        const block::BlockDevice* device = block::get_device(mount->blockDevIndex);
        serial::puts("present index=");
        serial_put_u32_decimal(mountIndex);
        serial::puts(" root=");
        serial_put_bounded(mount->path, sizeof(mount->path));
        serial::puts(" fs=");
        serial::puts(vfs::fs_type_name(mount->fsType));
        serial::puts(" devIndex=");
        serial_put_u32_decimal(mount->blockDevIndex);
        serial::puts(" devName=");
        if (device) serial_put_bounded(device->name, sizeof(device->name));
        else serial::puts("missing");
        serial::puts(" mountGen=0x");
        serial::put_hex64(mount->blockDeviceGeneration);
        serial::puts(" deviceGen=0x");
        serial::put_hex64(currentGeneration);
        serial::puts(" generationMatch=");
        serial::puts(device && currentGeneration == mount->blockDeviceGeneration ? "yes" : "no");
        if (mount->fsType == vfs::FS_TYPE_FAT32 || mount->fsType == vfs::FS_TYPE_EXFAT) {
            const fs_fat::FATVolume* volume = fs_fat::get_volume(mount->fsVolumeIndex);
            serial::puts(" volumeIndex=");
            serial_put_u32_decimal(mount->fsVolumeIndex);
            serial::puts(" volumeMounted=");
            serial::puts(volume && volume->mounted ? "yes" : "no");
            if (volume && volume->mounted) {
                serial::puts(" volumeDevIndex=");
                serial_put_u32_decimal(volume->blockDevIndex);
                serial::puts(" fatType=");
                serial_put_u32_decimal(static_cast<uint32_t>(volume->type));
                serial::puts(" rootCluster=0x");
                serial::put_hex32(volume->rootCluster);
                serial::puts(" partitionOffset=0x");
                serial::put_hex64(volume->partitionOffset);
            }
        }
        serial::putc('\n');
    }

    vfs::FileInfo info{};
    const vfs::Status appsStatus = vfs::stat("/Apps", &info);
    const bool appsLookupAttempted = mountIndex != 0xFF;
    const fs_fat::PathLookupStatus appsFatLookup = appsLookupAttempted
        ? fs_fat::last_path_lookup_status() : fs_fat::PATH_LOOKUP_NOT_ATTEMPTED;
    const block::Status appsBlockStatus = appsLookupAttempted
        ? fs_fat::last_io_status() : block::BLOCK_ERR_INVALID;
    const fs_fat::TraversalStatus appsTraversal = appsLookupAttempted
        ? fs_fat::last_traversal_status() : fs_fat::TRAVERSAL_OK;
    const bool appsIsDirectory = appsStatus == vfs::VFS_OK && info.type == vfs::FILE_TYPE_DIRECTORY;

    uint8_t iterator = vfs::opendir("/Apps");
    const vfs::DirectoryOpenResult enumerationOpen = vfs::last_directory_open_result();
    const bool enumerationLookupAttempted = enumerationOpen != vfs::DIRECTORY_OPEN_NO_MOUNT &&
        enumerationOpen != vfs::DIRECTORY_OPEN_NO_ITERATOR &&
        enumerationOpen != vfs::DIRECTORY_OPEN_INVALID_ARGUMENT &&
        enumerationOpen != vfs::DIRECTORY_OPEN_INVALID_PATH;
    const fs_fat::PathLookupStatus enumerationLookup = enumerationLookupAttempted
        ? fs_fat::last_path_lookup_status() : fs_fat::PATH_LOOKUP_NOT_ATTEMPTED;
    const block::Status enumerationBlock = enumerationLookupAttempted
        ? fs_fat::last_io_status() : block::BLOCK_ERR_INVALID;
    const fs_fat::TraversalStatus enumerationTraversal = enumerationLookupAttempted
        ? fs_fat::last_traversal_status() : fs_fat::TRAVERSAL_OK;
    uint32_t entriesSeen = 0;
    bool enumeratedPacMan = false;
    bool enumerationEnded = false;
    bool enumerationFailed = iterator == 0xFF;
    bool enumerationBounded = false;
    if (iterator != 0xFF) {
        vfs::DirEntry entry{};
        while (entriesSeen < kMaxDirectoryEntries) {
            if (!vfs::readdir(iterator, &entry)) {
                const vfs::DirectoryReadResult readResult = vfs::last_directory_read_result();
                enumerationEnded = readResult == vfs::DIRECTORY_READ_END;
                enumerationFailed = readResult == vfs::DIRECTORY_READ_FILESYSTEM_ERROR ||
                    readResult == vfs::DIRECTORY_READ_INVALID_ITERATOR;
                break;
            }
            ++entriesSeen;
            if (entry.type == vfs::FILE_TYPE_DIRECTORY && text_equal(entry.name, "PacMan")) {
                enumeratedPacMan = true;
            }
        }
        enumerationBounded = entriesSeen == kMaxDirectoryEntries && !enumerationEnded;
        vfs::closedir(iterator);
    }

    vfs::FileInfo packageInfo{};
    const vfs::Status packageStatus = vfs::stat("/Apps/PacMan", &packageInfo);
    const bool packageIsDirectory = packageStatus == vfs::VFS_OK &&
        packageInfo.type == vfs::FILE_TYPE_DIRECTORY;
    vfs::FileInfo manifestInfo{};
    const vfs::Status manifestStatus = vfs::stat("/Apps/PacMan/app.json", &manifestInfo);
    int32_t manifestBytes = -1;
    if (manifestStatus == vfs::VFS_OK && manifestInfo.type == vfs::FILE_TYPE_REGULAR) {
        manifestBytes = vfs::read_file("/Apps/PacMan/app.json", s_lifecycleManifestProbe,
                                       sizeof(s_lifecycleManifestProbe));
    }
    const bool manifestComplete = manifestBytes >= 0 &&
        static_cast<uint64_t>(manifestBytes) == manifestInfo.size &&
        manifestInfo.size < sizeof(s_lifecycleManifestProbe);
    const bool manifestLookupAttempted = mountIndex != 0xFF;
    const block::Status manifestBlockStatus = manifestLookupAttempted
        ? fs_fat::last_io_status() : block::BLOCK_ERR_INVALID;
    const fs_fat::TraversalStatus manifestTraversal = manifestLookupAttempted
        ? fs_fat::last_traversal_status() : fs_fat::TRAVERSAL_OK;

    serial::puts("[S22R11-APPS] paths apps=");
    serial::puts(vfs::status_name(appsStatus));
    serial::puts(" appsDir=");
    serial::puts(appsIsDirectory ? "yes" : "no");
    serial::puts(" appsFat=");
    serial::puts(fs_fat::path_lookup_status_name(appsFatLookup));
    serial::puts(" appsBlock=");
    serial::puts(appsLookupAttempted ? block_status_name(appsBlockStatus) : "NOT_ATTEMPTED");
    serial::puts(" appsTraversal=");
    serial::puts(appsLookupAttempted
        ? fs_fat::traversal_status_name(appsTraversal) : "NOT_ATTEMPTED");
    serial::puts(" enumerateOpen=");
    serial::puts(vfs::directory_open_result_name(enumerationOpen));
    serial::puts(" enumerateLookup=");
    serial::puts(fs_fat::path_lookup_status_name(enumerationLookup));
    serial::puts(" enumerateBlock=");
    serial::puts(enumerationLookupAttempted ? block_status_name(enumerationBlock) : "NOT_ATTEMPTED");
    serial::puts(" enumerateTraversal=");
    serial::puts(enumerationLookupAttempted
        ? fs_fat::traversal_status_name(enumerationTraversal) : "NOT_ATTEMPTED");
    serial::puts(" enumerateEntries=");
    serial_put_u32_decimal(entriesSeen);
    serial::puts(" enumeratePacMan=");
    serial::puts(enumeratedPacMan ? "yes" : "no");
    serial::puts(" enumerateEnd=");
    serial::puts(enumerationEnded ? "yes" : "no");
    serial::puts(" enumerateError=");
    serial::puts(enumerationFailed ? "yes" : "no");
    serial::puts(" enumerateLimit=");
    serial::puts(enumerationBounded ? "yes" : "no");
    serial::puts(" packageDir=");
    serial::puts(vfs::status_name(packageStatus));
    serial::puts(" packageIsDir=");
    serial::puts(packageIsDirectory ? "yes" : "no");
    serial::puts(" manifest=");
    serial::puts(vfs::status_name(manifestStatus));
    serial::puts(" manifestBytes=");
    if (manifestBytes < 0) serial::puts("error");
    else serial_put_u32_decimal(static_cast<uint32_t>(manifestBytes));
    serial::puts(" manifestSize=");
    serial_put_u32_decimal(manifestInfo.size > 0xFFFFFFFFull
        ? 0xFFFFFFFFu : static_cast<uint32_t>(manifestInfo.size));
    serial::puts(" manifestComplete=");
    serial::puts(manifestComplete ? "yes" : "no");
    serial::puts(" manifestBlock=");
    serial::puts(manifestLookupAttempted ? block_status_name(manifestBlockStatus) : "NOT_ATTEMPTED");
    serial::puts(" manifestTraversal=");
    serial::puts(manifestLookupAttempted
        ? fs_fat::traversal_status_name(manifestTraversal) : "NOT_ATTEMPTED");
    serial::puts(" registeredPacMan=");
    serial::puts(pacman_registered_in_model() ? "yes" : "no");
    serial::puts(" registeredCount=");
    serial_put_u32_decimal(s_packageCount);
    if (menuStateAvailable) {
        serial::puts(" menuPacManAvailable=");
        serial::puts(menuHasPacMan ? "yes" : "no");
        serial::puts(" menuCount=");
        serial_put_u32_decimal(menuAppCount);
    } else {
        serial::puts(" menuPacManAvailable=na menuCount=na");
    }
    serial::putc('\n');
}

void discover() {
    s_packageCount = 0;
    s_discovered = true;
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
    const security::SourceState sourceBefore = current_source_state();
    if (!security::source_allowed(sourceBefore)) {
        s_packageCount = 0;
        s_discovered = false;
        if (!s_sourceRejectReported) {
            log_security_reject(source_reject_reason(sourceBefore));
            s_sourceRejectReported = true;
        }
        return;
    }
    s_sourceRejectReported = false;
#endif
    serial::puts("[NATIVE-ELF] App Model discovery root=/Apps source=bare-metal-VFS\n");
    const uint8_t iterator = vfs::opendir("/Apps");
    if (iterator == 0xFF) {
        // VFS can be mounted after early desktop probes.  Do not permanently
        // cache a negative result from a not-yet-mounted package root.
        s_discovered = false;
        if (s_discoveryOpenFailureReported) return;
        s_discoveryOpenFailureReported = true;
        const vfs::DirectoryOpenResult openResult = vfs::last_directory_open_result();
        const bool fatLookupAttempted = openResult != vfs::DIRECTORY_OPEN_NO_MOUNT &&
            openResult != vfs::DIRECTORY_OPEN_NO_ITERATOR &&
            openResult != vfs::DIRECTORY_OPEN_INVALID_ARGUMENT &&
            openResult != vfs::DIRECTORY_OPEN_INVALID_PATH;
        serial::puts("[S22R11-APPS] failure=DISCOVERY_OPENDIR code=");
        serial::puts(vfs::directory_open_result_name(openResult));
        serial::puts(" fatLookup=");
        serial::puts(fs_fat::path_lookup_status_name(fatLookupAttempted
            ? fs_fat::last_path_lookup_status() : fs_fat::PATH_LOOKUP_NOT_ATTEMPTED));
        serial::puts(" blockIO=");
        serial::puts(fatLookupAttempted ? block_status_name(fs_fat::last_io_status()) : "NOT_ATTEMPTED");
        serial::puts(" traversal=");
        serial::puts(fatLookupAttempted
            ? fs_fat::traversal_status_name(fs_fat::last_traversal_status()) : "NOT_ATTEMPTED");
        const vfs::MountPoint* mount = vfs::get_mount("/Apps");
        serial::puts(" mount=");
        serial::puts(mount ? "present" : "absent");
        if (mount) {
            const uint64_t currentGeneration = block::device_generation(mount->blockDevIndex);
            const fs_fat::FATVolume* volume =
                (mount->fsType == vfs::FS_TYPE_FAT32 || mount->fsType == vfs::FS_TYPE_EXFAT)
                    ? fs_fat::get_volume(mount->fsVolumeIndex) : nullptr;
            serial::puts(" mountGen=0x");
            serial::put_hex64(mount->blockDeviceGeneration);
            serial::puts(" deviceGen=0x");
            serial::put_hex64(currentGeneration);
            serial::puts(" volumeMounted=");
            serial::puts(volume && volume->mounted ? "yes" : "no");
        }
        serial::putc('\n');
        serial::puts("[NATIVE-ELF] discovery result=NO_APPS_DIRECTORY\n");
        return;
    }
    s_discoveryOpenFailureReported = false;
    vfs::DirEntry entry;
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
    uint32_t packageDirectoryCount = 0;
    bool unexpectedPackageDirectory = false;
#endif
    bool enumerationEnded = false;
    bool enumerationFailed = false;
    while (s_packageCount < kMaxPackages) {
        if (!vfs::readdir(iterator, &entry)) {
            const vfs::DirectoryReadResult readResult = vfs::last_directory_read_result();
            enumerationEnded = readResult == vfs::DIRECTORY_READ_END;
            enumerationFailed = !enumerationEnded;
            break;
        }
        if (entry.type != vfs::FILE_TYPE_DIRECTORY || entry.name[0] == '.') continue;
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
        ++packageDirectoryCount;
        if (!security::exact_text(entry.name, "PacMan")) {
            unexpectedPackageDirectory = true;
            log_security_reject("unexpected-native-package-directory");
            continue;
        }
#endif
        if (parse_package(entry.name, &s_packages[s_packageCount])) ++s_packageCount;
    }
    vfs::closedir(iterator);
    if (enumerationFailed) {
        s_packageCount = 0;
        s_discovered = false;
        if (!s_discoveryEnumerationFailureReported) {
            serial::puts("[S22R11-APPS] failure=DISCOVERY_ENUMERATION code=");
            serial::puts(vfs::directory_read_result_name(vfs::last_directory_read_result()));
            serial::puts(" fatLookup=");
            serial::puts(fs_fat::path_lookup_status_name(fs_fat::last_path_lookup_status()));
            serial::puts(" blockIO=");
            serial::puts(block_status_name(fs_fat::last_io_status()));
            serial::puts(" traversal=");
            serial::puts(fs_fat::traversal_status_name(fs_fat::last_traversal_status()));
            serial::putc('\n');
            serial::puts("[NATIVE-ELF] discovery result=ENUMERATION_FAILED\n");
            s_discoveryEnumerationFailureReported = true;
        }
        return;
    }
    s_discoveryEnumerationFailureReported = false;
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
    const security::SourceState sourceAfter = current_source_state();
    if (!security::same_source(sourceBefore, sourceAfter)) {
        s_packageCount = 0;
        s_discovered = false;
        log_security_reject("source-changed-during-discovery");
        return;
    }
    if (!security::package_inventory_allowed(packageDirectoryCount, unexpectedPackageDirectory,
                                               s_packageCount == 1u)) {
        s_packageCount = 0;
        s_discovered = false;
        log_security_reject("package-inventory-rejected");
        return;
    }
#endif
    serial::puts("[NATIVE-ELF] discovery result packages=0x");
    serial::put_hex32(s_packageCount);
    if (!enumerationEnded && s_packageCount >= kMaxPackages) {
        serial::puts(" limit=PACKAGE_CAP");
    }
    serial::putc('\n');
    if (pacman_registered_in_model()) {
        log_apps_lifecycle_checkpoint(APPS_CHECKPOINT_PACMAN_REGISTERED);
    }
}

static Package* find_package(const char* appName) {
    if (!appName) return nullptr;
    for (uint32_t i = 0; i < s_packageCount; ++i) {
        Package* package = &s_packages[i];
        if (text_equal(appName, package->displayName) || text_equal(appName, package->id) ||
            text_equal(appName, package->directory) ||
            (text_equal(appName, "PacMan") && text_equal(package->directory, "PacMan"))) return package;
    }
    return nullptr;
}

bool is_available(const char* appName) {
    if (!s_discovered) discover();
    return find_package(appName) != nullptr;
}

const PackageInfo* lookup_package(const char* appName) {
    if (!s_discovered) discover();
    return find_package(appName);
}

const PackageInfo* registered_package(const char* appName) {
    return find_package(appName);
}

uint32_t package_count() {
    if (!s_discovered) discover();
    return s_packageCount;
}

const PackageInfo* package_at(uint32_t index) {
    if (!s_discovered) discover();
    return index < s_packageCount ? &s_packages[index] : nullptr;
}

struct Elf64Header {
    uint8_t ident[16];
    uint16_t type;
    uint16_t machine;
    uint32_t version;
    uint64_t entry;
    uint64_t phoff;
    uint64_t shoff;
    uint32_t flags;
    uint16_t ehsize;
    uint16_t phentsize;
    uint16_t phnum;
    uint16_t shentsize;
    uint16_t shnum;
    uint16_t shstrndx;
};

struct Elf64ProgramHeader {
    uint32_t type;
    uint32_t flags;
    uint64_t offset;
    uint64_t vaddr;
    uint64_t paddr;
    uint64_t filesz;
    uint64_t memsz;
    uint64_t align;
};

static const uint32_t kElfLoad = 1u;

static uint64_t align_down(uint64_t value) { return value & ~(static_cast<uint64_t>(kPageSize) - 1u); }
static uint64_t align_up(uint64_t value) {
    return (value + kPageSize - 1u) & ~(static_cast<uint64_t>(kPageSize) - 1u);
}

// CPU7D4: the static rebase lives in kernel/native_elf_rebase.h (shared with the
// hosted rebase test) and never rescans bytes an earlier rebase rewrote.

#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
static bool reject_package_resource(const security::PackageFileIdentity& expected,
                                    const char* reason,
                                    uint64_t observedValue = 0) {
    serial::puts("[NATIVE-ELF-PREVIEW] resource=REJECT path=");
    serial::puts(expected.path ? expected.path : "(null)");
    serial::puts(" reason=");
    serial::puts(reason ? reason : "unknown");
    if (observedValue != 0) {
        serial::puts(" observed=0x");
        serial::put_hex64(observedValue);
        serial::puts(" expectedBytes=0x");
        serial::put_hex32(expected.bytes);
    }
    serial::putc('\n');
    return false;
}

static void log_package_resource_digest_mismatch(
    const security::PackageFileIdentity& expected,
    const uint8_t actual[32]) {
    serial::puts("[NATIVE-ELF-PREVIEW] resource=digest-mismatch path=");
    serial::puts(expected.path ? expected.path : "(null)");
    serial::puts(" actualSha256=");
    for (uint32_t i = 0; i < 32u; ++i) serial::put_hex8(actual[i]);
    serial::puts(" expectedSha256=");
    for (uint32_t i = 0; i < 32u; ++i) serial::put_hex8(expected.sha256[i]);
    serial::putc('\n');
}

static bool verify_one_package_resource(const Package* package,
                                        const security::PackageFileIdentity& expected) {
    if (!package) return reject_package_resource(expected, "package-missing");
    if (expected.bytes == 0 || expected.bytes > security::kMaxPacManResourceBytes) {
        return reject_package_resource(expected, "pin-size-out-of-bounds");
    }
    if (!package_source_unchanged(package)) {
        return reject_package_resource(expected, "source-changed-before-read");
    }
    char path[256];
    if (!package_path(package, expected.path, path, sizeof(path))) {
        return reject_package_resource(expected, "path-invalid");
    }
    vfs::FileInfo info{};
    const vfs::Status statStatus = vfs::stat(path, &info);
    if (statStatus != vfs::VFS_OK) {
        return reject_package_resource(expected, "stat-failed",
                                       static_cast<uint32_t>(statStatus));
    }
    if (info.type != vfs::FILE_TYPE_REGULAR) {
        return reject_package_resource(expected, "not-regular-file",
                                       static_cast<uint64_t>(info.type));
    }
    if (info.size != expected.bytes) {
        return reject_package_resource(expected, "stat-size-mismatch", info.size);
    }

    uint8_t* bytes = new uint8_t[expected.bytes];
    if (!bytes) return reject_package_resource(expected, "buffer-allocation-failed");
    const uint8_t handle = vfs::open(path, vfs::OPEN_READ);
    if (handle == 0xFFu) {
        delete[] bytes;
        return reject_package_resource(expected, "open-failed");
    }
    const int64_t openedSize = vfs::file_size(handle);
    if (openedSize != static_cast<int64_t>(expected.bytes)) {
        if (handle != 0xFFu) vfs::close(handle);
        delete[] bytes;
        return reject_package_resource(expected, "open-size-mismatch",
                                       openedSize < 0 ? 0u : static_cast<uint64_t>(openedSize));
    }
    uint32_t total = 0;
    while (total < expected.bytes) {
        uint32_t requested = expected.bytes - total;
        if (requested > kReadChunkBytes) requested = kReadChunkBytes;
        const int32_t amount = vfs::read(handle, bytes + total, requested);
        if (amount <= 0 || static_cast<uint32_t>(amount) > requested) {
            vfs::close(handle);
            delete[] bytes;
            return reject_package_resource(expected, "read-failed", total);
        }
        total += static_cast<uint32_t>(amount);
    }
    vfs::close(handle);
    uint8_t digest[32];
    if (total != expected.bytes) {
        delete[] bytes;
        return reject_package_resource(expected, "read-size-mismatch", total);
    }
    if (!compute_sha256(bytes, expected.bytes, digest)) {
        delete[] bytes;
        return reject_package_resource(expected, "digest-computation-failed", total);
    }
    if (!security::digest_matches(digest, expected.sha256)) {
        log_package_resource_digest_mismatch(expected, digest);
        delete[] bytes;
        return false;
    }
    const bool sourceUnchanged = package_source_unchanged(package);
    delete[] bytes;
    if (!sourceUnchanged) {
        return reject_package_resource(expected, "source-changed-after-read");
    }
    return true;
}

static bool verify_pacman_resources(const Package* package) {
    for (uint32_t i = 0; i < security::kPacManResourceCount; ++i) {
        if (!verify_one_package_resource(package, security::kPacManResources[i])) {
            log_security_reject("package-resource-integrity-or-source-mismatch");
            return false;
        }
    }
    return true;
}

static bool read_approved_executable_snapshot(Runtime* runtime) {
    if (!runtime || !runtime->package || !package_source_unchanged(runtime->package) ||
        !verify_current_manifest(runtime->package) ||
        !verify_pacman_resources(runtime->package)) {
        log_security_reject("package-or-source-changed-before-load");
        return false;
    }

    char path[256];
    if (!package_path(runtime->package, runtime->package->executable, path, sizeof(path))) {
        log_security_reject("executable-path-invalid");
        return false;
    }
    vfs::FileInfo info{};
    if (vfs::stat(path, &info) != vfs::VFS_OK || info.type != vfs::FILE_TYPE_REGULAR ||
        info.size != security::kPacManExecutableBytes) {
        log_security_reject("executable-size-or-type-mismatch");
        return false;
    }

    const uint32_t expectedBytes = security::kPacManExecutableBytes;
    uint8_t* snapshot = new uint8_t[expectedBytes];
    if (!snapshot) {
        log_security_reject("verified-executable-allocation-failed");
        return false;
    }
    const uint8_t handle = vfs::open(path, vfs::OPEN_READ);
    if (handle == 0xFFu || vfs::file_size(handle) != static_cast<int64_t>(expectedBytes)) {
        if (handle != 0xFFu) vfs::close(handle);
        delete[] snapshot;
        log_security_reject("executable-open-or-size-changed");
        return false;
    }

    uint32_t total = 0;
    bool readOkay = true;
    while (total < expectedBytes) {
        uint32_t amountRequested = expectedBytes - total;
        if (amountRequested > kReadChunkBytes) amountRequested = kReadChunkBytes;
        const int32_t amount = vfs::read(handle, snapshot + total, amountRequested);
        if (amount <= 0 || static_cast<uint32_t>(amount) > amountRequested) {
            readOkay = false;
            break;
        }
        total += static_cast<uint32_t>(amount);
    }
    vfs::close(handle);

    uint8_t digest[32];
    if (!readOkay || total != expectedBytes ||
        !compute_sha256(snapshot, expectedBytes, digest) ||
        !security::package_allowed(package_identity(runtime->package, digest)) ||
        !package_source_unchanged(runtime->package)) {
        delete[] snapshot;
        log_security_reject("executable-integrity-or-source-verification-failed");
        return false;
    }

    runtime->verifiedElf = snapshot;
    runtime->verifiedElfBytes = expectedBytes;
    serial::puts("[NATIVE-ELF-PREVIEW] check=PASS package=com.guidexos.pacman identity=sha256 source=readonly-boot-ramdisk snapshot=verified\n");
    return true;
}
#endif

#if !defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
// CPU7D5: one bounded read of the whole ELF through one handle. Everything
// after this (hash, headers, segments) uses the buffer, never the file.
static bool read_executable_snapshot(Runtime* runtime, uint32_t expectedBytes) {
    char path[256];
    if (!package_path(runtime->package, runtime->package->executable, path, sizeof(path))) return false;
    const uint8_t handle = vfs::open(path, vfs::OPEN_READ);
    if (handle == 0xFFu) return false;
    if (vfs::file_size(handle) != static_cast<int64_t>(expectedBytes)) {
        vfs::close(handle);
        return false;
    }
    uint8_t* snapshot = new uint8_t[expectedBytes];
    uint32_t total = 0;
    while (snapshot && total < expectedBytes) {
        uint32_t requested = expectedBytes - total;
        if (requested > kReadChunkBytes) requested = kReadChunkBytes;
        const int32_t amount = vfs::read(handle, snapshot + total, requested);
        if (amount <= 0 || static_cast<uint32_t>(amount) > requested) break;
        total += static_cast<uint32_t>(amount);
    }
    vfs::close(handle);
    if (!snapshot || total != expectedBytes) {
        delete[] snapshot;
        return false;
    }
    runtime->verifiedElf = snapshot;
    runtime->verifiedElfBytes = expectedBytes;
    return true;
}
#endif

static void put_digest(const uint8_t digest[32]) {
    static const char hex[] = "0123456789abcdef";
    for (uint32_t i = 0; i < 32u; ++i) {
        serial::putc(hex[digest[i] >> 4]);
        serial::putc(hex[digest[i] & 15u]);
    }
}

static bool refuse_admission(const Package* package, const char* reason) {
    serial::puts("[CPU7D5] admission decision=REFUSE package=");
    serial_put_bounded(package->id, sizeof(package->id));
    serial::puts(" directory=");
    serial_put_bounded(package->directory, sizeof(package->directory));
    serial::puts(" reason=");
    serial::puts(reason);
    serial::puts(" fallback=none\n");
    return false;
}

// CPU7D5: the only way an ELF reaches the loader, in every profile. The
// record comes from the table linked into this kernel; the policy it must
// match comes from this kernel's own guard constants.
static bool admit_executable(Runtime* runtime) {
    const Package* package = runtime->package;
    admission::RuntimePolicy policy = {};
#if defined(__x86_64__)
    policy.guardBytes = static_cast<uint32_t>(memory::runtime_stack::kGuardBytes);
    policy.maxGapBytes = static_cast<uint32_t>(memory::guard_pages::kMaxStackStepBytes);
    policy.exceptionFrameBytes = 192u;
#endif
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
    policy.publicPreview = true;
#endif
    const admission::PackageClaim claim = {package->directory, package->id, package->executable,
                                           package->manifestBytes, package->manifestSha256};
    admission::Record record = {};
    bool found = false;
    admission::Decision decision = admission::select_record(
        g_admissionTable, g_admissionTableBytes, policy, claim, &record, &found);
    if (decision != admission::Decision::Admitted) {
        if (found) {
            serial::puts("[CPU7D5] admission record observed-gap=0x"); serial::put_hex64(record.observedGap);
            serial::puts(" record-limit=0x"); serial::put_hex32(record.maxGapBytes);
            serial::puts(" runtime-limit=0x"); serial::put_hex32(policy.maxGapBytes);
            serial::puts(" findings=0x"); serial::put_hex32(record.findings);
            serial::puts(" inspector=0x"); serial::put_hex32(record.inspectorVersion);
            serial::puts(" policy=0x"); serial::put_hex32(record.policyVersion);
            serial::putc('\n');
        }
        return refuse_admission(package, admission::decision_name(decision));
    }
    // load_image bounds its header checks with the size seen at discovery.
    if (package->executableBytes != record.elfBytes) {
        return refuse_admission(package, admission::decision_name(admission::Decision::ElfSizeMismatch));
    }
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
    if (!read_approved_executable_snapshot(runtime)) return refuse_admission(package, "preview-policy-rejected");
#else
    if (!read_executable_snapshot(runtime, record.elfBytes)) return refuse_admission(package, "elf-read-failed-or-size-changed");
#endif
    uint8_t digest[32] = {};
    decision = admission::verify_elf(record, runtime->verifiedElf, runtime->verifiedElfBytes, compute_sha256, digest);
    if (decision != admission::Decision::Admitted) {
        serial::puts("[CPU7D5] admission elf-sha256="); put_digest(digest);
        serial::puts(" record-sha256="); put_digest(record.elfSha256);
        serial::putc('\n');
        return refuse_admission(package, admission::decision_name(decision));
    }
    runtime->admitted = true;
    serial::puts("[CPU7D5] admission decision=ADMIT package=");
    serial::puts(record.id);
    serial::puts(" elf-sha256="); put_digest(digest);
    serial::puts(" bytes=0x"); serial::put_hex32(runtime->verifiedElfBytes);
    serial::puts(" observed-gap=0x"); serial::put_hex64(record.observedGap);
    serial::puts(" limit=0x"); serial::put_hex32(record.maxGapBytes);
    serial::puts(" inspector=0x"); serial::put_hex32(record.inspectorVersion);
    serial::puts(" policy=0x"); serial::put_hex32(record.policyVersion);
    serial::puts(" source=retained-snapshot\n");
    return true;
}

static bool read_executable_at(Runtime* runtime, uint64_t offset, void* buffer, uint32_t length) {
    return runtime->admitted && admission::copy_from_snapshot(
        runtime->verifiedElf, runtime->verifiedElfBytes, offset, buffer, length);
}

static bool load_image(Runtime* runtime) {
    if (!admit_executable(runtime)) {
        log_runtime(runtime, "launch FAIL=admission-refused policy=fail-closed fallback=none");
        return false;
    }
    char path[256];
    if (!package_path(runtime->package, runtime->package->executable, path, sizeof(path))) return false;
    Elf64Header header;
    if (!read_executable_at(runtime, 0, &header, sizeof(header))) {
        log_runtime(runtime, "load FAIL=elf-header-read");
        return false;
    }
    if (header.ident[0] != 0x7F || header.ident[1] != 'E' || header.ident[2] != 'L' || header.ident[3] != 'F' ||
        header.ident[4] != 2 || header.ident[5] != 1 || header.type != 2 || header.machine != 62 ||
        header.phentsize != sizeof(Elf64ProgramHeader) || header.phnum == 0 || header.phnum > 32u ||
        header.entry == 0) {
        log_runtime(runtime, "load FAIL=elf-header-validation");
        return false;
    }

    const uint64_t executableBytes = runtime->verifiedElfBytes;
    const uint64_t programTableBytes = static_cast<uint64_t>(header.phnum) * header.phentsize;
    if (header.phoff > executableBytes || programTableBytes > executableBytes - header.phoff) {
        log_runtime(runtime, "load FAIL=program-table-bounds");
        return false;
    }
    uint64_t minimum = ~0ull;
    uint64_t maximum = 0;
    uint64_t executableMinimum = ~0ull;
    uint64_t executableMaximum = 0;
    uint64_t writableMinimum = ~0ull;
    uint64_t writableMaximum = 0;
    uint64_t readOnlyMinimum = ~0ull;
    uint64_t readOnlyMaximum = 0;
    uint32_t loadCount = 0;
    bool entryInExecutableSegment = false;
    for (uint16_t i = 0; i < header.phnum; ++i) {
        Elf64ProgramHeader program;
        const uint64_t offset = header.phoff + static_cast<uint64_t>(i) * header.phentsize;
        if (offset > executableBytes || sizeof(program) > executableBytes - offset || !read_executable_at(runtime, offset, &program, sizeof(program))) {
            log_runtime(runtime, "load FAIL=program-header-read");
            return false;
        }
        if (program.type != kElfLoad) continue;
        if (program.filesz > program.memsz || program.offset > executableBytes || program.filesz > executableBytes - program.offset ||
            program.vaddr + program.memsz < program.vaddr) {
            log_runtime(runtime, "load FAIL=segment-bounds");
            return false;
        }
        const uint64_t start = align_down(program.vaddr);
        const uint64_t end = align_up(program.vaddr + program.memsz);
        if (start < minimum) minimum = start;
        if (end > maximum) maximum = end;
        if ((program.flags & 1u) != 0u) {
            if (header.entry >= program.vaddr &&
                header.entry - program.vaddr < program.memsz) entryInExecutableSegment = true;
            if (start < executableMinimum) executableMinimum = start;
            if (end > executableMaximum) executableMaximum = end;
        }
        if ((program.flags & 2u) != 0u) {
            if (start < writableMinimum) writableMinimum = start;
            if (end > writableMaximum) writableMaximum = end;
        }
        if ((program.flags & 3u) == 0u) {
            if (start < readOnlyMinimum) readOnlyMinimum = start;
            if (end > readOnlyMaximum) readOnlyMaximum = end;
        }
        ++loadCount;
    }
    if (loadCount == 0 || maximum <= minimum || maximum - minimum > kMaxLoadedImageBytes ||
        header.entry < minimum || header.entry >= maximum || executableMaximum <= executableMinimum || !entryInExecutableSegment) {
        log_runtime(runtime, "load FAIL=load-layout");
        return false;
    }

    const uint64_t imageBytes = maximum - minimum;
    runtime->image = new uint8_t[static_cast<uint32_t>(imageBytes)];
    if (!runtime->image) {
        log_runtime(runtime, "load FAIL=kernel-heap-image-allocation");
        return false;
    }
    // CPU7D4: every rebased absolute (movabs imm64, SIB disp32) must fit in
    // 32 bits. A disp32 rebase would otherwise be refused and leave the word
    // pointing at the unrelocated image, and the build-time stack gate's
    // model of the rewritten code bytes relies on the same bound.
    if (reinterpret_cast<uintptr_t>(runtime->image) + imageBytes > 0x100000000ull) {
        delete[] runtime->image;
        runtime->image = nullptr;
        log_runtime(runtime, "load FAIL=image-above-4gib");
        return false;
    }
    runtime->imageBytes = imageBytes;
    runtime->loadMinimum = minimum;
    runtime->loadMaximum = maximum;
    runtime->executableMinimum = executableMinimum;
    runtime->executableMaximum = executableMaximum;
    runtime->entry = reinterpret_cast<gx_result (GX_CALL *)(gx_app_context*)>(
        runtime->image + (header.entry - minimum));
    for (uint64_t i = 0; i < imageBytes; ++i) runtime->image[i] = 0;

    for (uint16_t i = 0; i < header.phnum; ++i) {
        Elf64ProgramHeader program;
        const uint64_t offset = header.phoff + static_cast<uint64_t>(i) * header.phentsize;
        if (!read_executable_at(runtime, offset, &program, sizeof(program)) || program.type != kElfLoad) continue;
        uint64_t copied = 0;
        while (copied < program.filesz) {
            uint32_t chunk = static_cast<uint32_t>(program.filesz - copied);
            if (chunk > kReadChunkBytes) chunk = kReadChunkBytes;
            if (!read_executable_at(runtime, program.offset + copied,
                         runtime->image + (program.vaddr - minimum) + copied, chunk)) {
                log_runtime(runtime, "load FAIL=segment-copy");
                return false;
            }
            copied += chunk;
        }
    }

    rebase::Ranges ranges = {minimum, maximum, executableMinimum, executableMaximum,
                             writableMinimum, writableMaximum, readOnlyMinimum, readOnlyMaximum};
    const uint64_t rewrittenBitmapBytes = rebase::bitmap_bytes(ranges);
    uint8_t* rewritten = new uint8_t[static_cast<uint32_t>(rewrittenBitmapBytes)];
    if (!rewritten) {
        delete[] runtime->image;
        runtime->image = nullptr;
        log_runtime(runtime, "load FAIL=rebase-bitmap-allocation");
        return false;
    }
    for (uint64_t i = 0; i < rewrittenBitmapBytes; ++i) rewritten[i] = 0;
    rebase::Stats rebaseStats = {};
    const uint64_t rebasedWords = rebase::rebase_static_absolute_words(
        runtime->image, ranges, reinterpret_cast<uintptr_t>(runtime->image) - minimum, rewritten, &rebaseStats);
    delete[] rewritten;
    if (rebaseStats.refused != 0) {
        delete[] runtime->image;
        runtime->image = nullptr;
        log_runtime(runtime, "load FAIL=rebase-refused");
        return false;
    }

    serial::puts("[NATIVE-ELF] runtime="); serial::put_hex64(s_runtimeSequence);
    serial::puts(" load PASS format=ELF64 machine=amd64 segments=0x"); serial::put_hex32(loadCount);
    serial::puts(" source="); serial::puts(path);
    serial::puts(" imageBytes=0x"); serial::put_hex64(imageBytes);
    serial::puts(" minVaddr=0x"); serial::put_hex64(minimum);
    serial::puts(" maxVaddr=0x"); serial::put_hex64(maximum);
    serial::puts(" relocatedBase=0x"); serial::put_hex64(reinterpret_cast<uintptr_t>(runtime->image));
    serial::puts(" rebasedAbsoluteWords=0x"); serial::put_hex64(rebasedWords);
    serial::puts(" rebaseSkippedRewritten=0x"); serial::put_hex64(rebaseStats.skippedRewritten);
    serial::puts(" entry=0x"); serial::put_hex64(reinterpret_cast<uintptr_t>(runtime->image + (header.entry - minimum)));
    serial::puts(" stack=app-owned\n");
    log_breadcrumb(runtime, "02 ELF_VALIDATED");
    return true;
}

static Runtime* runtime_from(gx_app_context* context) {
    return context ? static_cast<Runtime*>(context->userData) : nullptr;
}

static gx_result GX_CALL host_log(gx_app_context* context, const char* message) {
    Runtime* runtime = runtime_from(context);
    if (message && message[0] == 'P' && message[1] == 'A' && message[2] == 'C' &&
        message[3] == 'B' && message[4] == 'M' && message[5] == ' ') {
        log_breadcrumb(runtime, message + 6);
        return GX_OK;
    }
    serial::puts("[NATIVE-ELF] app=");
    serial::puts(runtime && runtime->package ? runtime->package->displayName : "(none)");
    serial::puts(" ");
    serial::puts(message ? message : "");
    serial::putc('\n');
    return GX_OK;
}

static uint32_t GX_CALL host_get_api_version(gx_app_context*) { return GX_API_VERSION; }

static gx_result GX_CALL host_request_window_ex(gx_app_context* context, const char* title,
                                                 int width, int height, uint32_t flags, gx_handle* outWindow) {
    Runtime* runtime = runtime_from(context);
    if (!runtime || !outWindow || !title || runtime->owner) return GX_ERROR_INVALID_ARGUMENT;
    abi_begin(runtime, NativeAbiOperation::CreateWindow);
    if (width <= 0 || height <= 0 || width > 1280 || height > 760) {
        abi_complete(runtime, NativeAbiOperation::CreateWindow);
        return GX_ERROR_UNSUPPORTED;
    }
    runtime->owner = new NativeWindowOwner(runtime);
    if (!runtime->owner || !runtime->owner->create(title, width, height, flags)) {
        if (runtime->owner) delete runtime->owner;
        runtime->owner = nullptr;
        abi_complete(runtime, NativeAbiOperation::CreateWindow);
        return GX_ERROR_FAILED;
    }
    *outWindow = runtime->owner->window()->id;
    serial::puts("[NATIVE-ELF] window PASS app="); serial::puts(runtime->package->displayName);
    serial::puts(" title="); serial::puts(title);
    serial::puts(" size="); serial_put_u32_decimal(static_cast<uint32_t>(width)); serial::putc('x');
    serial_put_u32_decimal(static_cast<uint32_t>(height)); serial::puts(" compositor\n");
    abi_complete(runtime, NativeAbiOperation::CreateWindow);
    return GX_OK;
}

static gx_result GX_CALL host_request_window(gx_app_context* context, const char* title,
                                             int width, int height, gx_handle* outWindow) {
    return host_request_window_ex(context, title, width, height, GX_WINDOW_FLAG_FIXED_SIZE, outWindow);
}

static gx_result GX_CALL host_draw_text(gx_app_context* context, gx_handle window, int x, int y, const char* text) {
    Runtime* runtime = runtime_from(context);
    if (!runtime || !runtime->owner || !runtime->owner->window() ||
        window != runtime->owner->window()->id || !text) return GX_ERROR_INVALID_ARGUMENT;
    return runtime->owner->draw_text(x, y, text);
}

static gx_result GX_CALL host_draw_rect(gx_app_context* context, gx_handle window, int x, int y,
                                        int width, int height, uint32_t color) {
    Runtime* runtime = runtime_from(context);
    if (!runtime || !runtime->owner || !runtime->owner->window() ||
        window != runtime->owner->window()->id) return GX_ERROR_INVALID_ARGUMENT;
    return runtime->owner->draw_rect(x, y, width, height, color);
}

static void pump_desktop(Runtime* runtime) {
    input::poll();
    const int8_t wheel = input::mouse_scroll_y();
    if (input::mouse_dirty()) {
        input::mouse_clear_dirty();
        desktop::handle_mouse(input::mouse_x(), input::mouse_y(), input::mouse_buttons());
    }
    if (wheel != 0) desktop::handle_mouse_wheel(input::mouse_x(), input::mouse_y(), wheel);
    desktop::draw();
    desktop::draw_cursor(input::mouse_x(), input::mouse_y());
    // MC6: feed the bare-metal audio pump at the existing app cadence
    // (frame present / event poll). Bounded, non-blocking, never sleeps;
    // keeps mixer lifetimes real-time and DMA descriptors refilled.
    app_audio::backend_instance().pump();
    (void)runtime;
}

static gx_result GX_CALL host_poll_event(gx_app_context* context, gx_event* outEvent, int timeoutMs) {
    Runtime* runtime = runtime_from(context);
    if (!runtime || !outEvent) return GX_ERROR_INVALID_ARGUMENT;
    abi_begin(runtime, NativeAbiOperation::PollEvent);
    outEvent->size = sizeof(gx_event);
    outEvent->type = GX_EVENT_NONE;
    outEvent->window = runtime->owner && runtime->owner->window() ? runtime->owner->window()->id : 0;
    outEvent->param1 = outEvent->param2 = outEvent->param3 = outEvent->param4 = 0;
    const uint64_t start = pit::ticks();
    const uint64_t deadline = start + (timeoutMs > 0 ? static_cast<uint64_t>((timeoutMs + 9) / 10) : 0);
    for (;;) {
        if (!runtime->owner || runtime->owner->closed()) {
            outEvent->type = GX_EVENT_WINDOW_CLOSE;
            return abi_result(runtime, NativeAbiOperation::PollEvent, GX_OK);
        }

        // Pump the compositor while polling so retained native-app surfaces
        // and window/input ownership stay live between application events.
        pump_desktop(runtime);

        const bool focused = compositor::KernelCompositor::getFocusedWindow() == runtime->owner->window();
        if (!runtime->focusKnown || focused != runtime->lastFocus) {
            runtime->focusKnown = true;
            runtime->lastFocus = focused;
            outEvent->type = focused ? GX_EVENT_WINDOW_FOCUS : GX_EVENT_WINDOW_BLUR;
            return abi_result(runtime, NativeAbiOperation::PollEvent, GX_OK);
        }

        if (runtime->owner->take_pending_event(outEvent)) {
            return abi_result(runtime, NativeAbiOperation::PollEvent, GX_OK);
        }

        ps2keyboard::KeyEvent keyEvent;
        if (ps2keyboard::get_event(&keyEvent)) {
            serial::puts("[NATIVE-ELF] input event key=0x"); serial::put_hex32(keyEvent.key);
            serial::puts(" action=");
            serial::puts(keyEvent.action == ps2keyboard::KeyAction::Down ? "down\n" : "up\n");
            outEvent->type = GX_EVENT_KEY;
            outEvent->param1 = static_cast<int>(keyEvent.key == ps2keyboard::KEY_EVENT_LEFT ? GX_KEY_LEFT :
                keyEvent.key == ps2keyboard::KEY_EVENT_UP ? GX_KEY_UP :
                keyEvent.key == ps2keyboard::KEY_EVENT_RIGHT ? GX_KEY_RIGHT :
                keyEvent.key == ps2keyboard::KEY_EVENT_DOWN ? GX_KEY_DOWN : keyEvent.key);
            outEvent->param2 = keyEvent.action == ps2keyboard::KeyAction::Down ? GX_KEY_ACTION_DOWN : GX_KEY_ACTION_UP;
            outEvent->param3 = ((keyEvent.modifiers & ps2keyboard::KEY_MOD_SHIFT)
                    ? static_cast<uint32_t>(GX_KEY_MOD_SHIFT) : 0u) |
                ((keyEvent.modifiers & ps2keyboard::KEY_MOD_CTRL)
                    ? static_cast<uint32_t>(GX_KEY_MOD_CTRL) : 0u) |
                ((keyEvent.modifiers & ps2keyboard::KEY_MOD_ALT)
                    ? static_cast<uint32_t>(GX_KEY_MOD_ALT) : 0u);
            ++runtime->inputEventCount;
            return abi_result(runtime, NativeAbiOperation::PollEvent, GX_OK);
        }

        if (timeoutMs <= 0 || pit::ticks() >= deadline) {
            return abi_result(runtime, NativeAbiOperation::PollEvent, GX_ERROR_TIMEOUT);
        }
        arch::halt();
    }
}

static gx_result GX_CALL host_wait_for_close(gx_app_context* context, gx_handle window, int timeoutMs) {
    Runtime* runtime = runtime_from(context);
    if (!runtime || !runtime->owner || window != runtime->owner->window()->id) return GX_ERROR_INVALID_ARGUMENT;
    for (;;) {
        gx_event event;
        const gx_result result = host_poll_event(context, &event, timeoutMs);
        if (result != GX_OK) return result;
        if (event.type == GX_EVENT_WINDOW_CLOSE) return GX_OK;
    }
}

static gx_result GX_CALL host_exit(gx_app_context* context, gx_result exitCode) {
    Runtime* runtime = runtime_from(context);
    if (!runtime) return GX_ERROR_INVALID_ARGUMENT;
    abi_begin(runtime, NativeAbiOperation::RequestExit);
    log_breadcrumb(runtime, "20 EXIT_REQUESTED");
    runtime->exitRequested = true;
    runtime->exitCode = exitCode;
    return abi_result(runtime, NativeAbiOperation::RequestExit, GX_OK);
}

static gx_result GX_CALL host_file_exists(gx_app_context* context, const char* relative, uint32_t* outExists) {
    Runtime* runtime = runtime_from(context);
    if (!runtime || !outExists) return GX_ERROR_INVALID_ARGUMENT;
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
    if (!package_source_unchanged(runtime->package)) return GX_ERROR_PERMISSION_DENIED;
#endif
    char path[256];
    if (!package_path(runtime->package, relative, path, sizeof(path))) return GX_ERROR_PERMISSION_DENIED;
    *outExists = vfs::exists(path) ? 1u : 0u;
    return GX_OK;
}

static gx_result GX_CALL host_file_read(gx_app_context* context, const char* relative, uint64_t offset,
                                        void* buffer, uint32_t bufferSize, uint32_t* outBytesRead) {
    Runtime* runtime = runtime_from(context);
    if (outBytesRead) *outBytesRead = 0;
    if (!runtime || !relative || !buffer || !outBytesRead || bufferSize == 0) return GX_ERROR_INVALID_ARGUMENT;
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
    if (!package_source_unchanged(runtime->package)) return GX_ERROR_PERMISSION_DENIED;
#endif
    abi_begin(runtime, NativeAbiOperation::ReadResource);
    char path[256];
    if (!package_path(runtime->package, relative, path, sizeof(path))) {
        return abi_result(runtime, NativeAbiOperation::ReadResource, GX_ERROR_PERMISSION_DENIED);
    }
    const uint8_t handle = vfs::open(path, vfs::OPEN_READ);
    if (handle == 0xFF) return abi_result(runtime, NativeAbiOperation::ReadResource, GX_ERROR_FAILED);
    const int64_t size = vfs::file_size(handle);
    if (size < 0 || offset > static_cast<uint64_t>(size) ||
        vfs::seek(handle, static_cast<int64_t>(offset), vfs::SEEK_SET) != vfs::VFS_OK) {
        vfs::close(handle);
        return abi_result(runtime, NativeAbiOperation::ReadResource, GX_ERROR_FAILED);
    }
    uint32_t requested = bufferSize;
    if (requested > kReadChunkBytes) requested = kReadChunkBytes;
    const int32_t amount = vfs::read(handle, buffer, requested);
    vfs::close(handle);
    if (amount < 0) return abi_result(runtime, NativeAbiOperation::ReadResource, GX_ERROR_FAILED);
    *outBytesRead = static_cast<uint32_t>(amount);
    if (runtime->readLogCount < 80u) {
        ++runtime->readLogCount;
        serial::puts("[NATIVE-ELF] file_read app="); serial::puts(runtime->package->displayName);
        serial::puts(" relative="); serial::puts(relative);
        serial::puts(" offset=0x"); serial::put_hex64(offset);
        serial::puts(" requested=0x"); serial::put_hex32(requested);
        serial::puts(" returned=0x"); serial::put_hex32(static_cast<uint32_t>(amount));
        serial::puts(" size=0x"); serial::put_hex64(static_cast<uint64_t>(size));
        serial::puts(" path="); serial::puts(path); serial::putc('\n');
    }
    return abi_result(runtime, NativeAbiOperation::ReadResource, GX_OK);
}

static gx_result GX_CALL host_file_read_all(gx_app_context* context, const char* relative,
                                            void* buffer, uint32_t bufferSize, uint32_t* outBytesRead) {
    if (!outBytesRead) return GX_ERROR_INVALID_ARGUMENT;
    *outBytesRead = 0;
    uint64_t offset = 0;
    uint8_t* output = static_cast<uint8_t*>(buffer);
    while (offset < bufferSize) {
        uint32_t amount = 0;
        const gx_result result = host_file_read(context, relative, offset, output + offset,
            bufferSize - static_cast<uint32_t>(offset), &amount);
        if (result != GX_OK) return result;
        if (amount == 0) break;
        offset += amount;
        *outBytesRead = static_cast<uint32_t>(offset);
        if (amount < kReadChunkBytes) break;
    }
    return GX_OK;
}

static gx_result GX_CALL host_present_frame(gx_app_context* context, gx_handle window, int x, int y,
                                            int width, int height, uint32_t strideBytes, uint32_t pixelFormat,
                                            const void* pixels, uint32_t pixelBytes) {
    Runtime* runtime = runtime_from(context);
    if (!runtime) return GX_ERROR_INVALID_ARGUMENT;
    abi_begin(runtime, NativeAbiOperation::PresentFrame);
    // Window ownership first (unchanged): only the owning app's window.
    if (!runtime->owner || !runtime->owner->window() ||
        window != runtime->owner->window()->id) {
        return abi_result(runtime, NativeAbiOperation::PresentFrame, GX_ERROR_INVALID_ARGUMENT);
    }
    // MC7 generic frame contract (no app-specific cases, no new ABI):
    // any 1..4096-per-axis XRGB8888 frame with 4-aligned stride,
    // stride >= width*4 (overflow-safe), and exactly stride*height bytes
    // (<= 16 MiB). Matches the hosted compositor limits; the old path
    // accepted only 448x553/1792 here while present()/draw() below were
    // already generic.
    const native_present::ValidationOutcome frameValidation =
        native_present::validate_frame(x, y, width, height, strideBytes, pixelFormat,
                                       pixels != nullptr, pixelBytes);
    if (frameValidation.result != native_present::ValidationResult::Ok) {
        const gx_result mapped =
            (frameValidation.result == native_present::ValidationResult::TooLarge ||
             frameValidation.result == native_present::ValidationResult::ByteCountMismatch)
            ? GX_ERROR_UNSUPPORTED : GX_ERROR_INVALID_ARGUMENT;
        return abi_result(runtime, NativeAbiOperation::PresentFrame, mapped);
    }
    ++runtime->appFrameSequence;
    serial::puts("[NATIVE-ELF] frame copy begin bytes=0x"); serial::put_hex32(pixelBytes); serial::putc('\n');
    if (!runtime->owner->present(pixels, static_cast<uint32_t>(width), static_cast<uint32_t>(height), strideBytes)) {
        return abi_result(runtime, NativeAbiOperation::PresentFrame, GX_ERROR_FAILED);
    }
    pump_desktop(runtime);
    serial::puts("[NATIVE-ELF] frame copy complete\n");
    if (runtime->owner->closed()) {
        return abi_result(runtime, NativeAbiOperation::PresentFrame, GX_ERROR_FAILED);
    }
    serial::puts("[NATIVE-ELF] frame PASS app="); serial::puts(runtime->package->displayName);
    serial::puts(" window=0x"); serial::put_hex64(window);
    serial::puts(" size="); serial_put_u32_decimal(static_cast<uint32_t>(width)); serial::putc('x');
    serial_put_u32_decimal(static_cast<uint32_t>(height));
    serial::puts(" stride="); serial_put_u32_decimal(strideBytes);
    serial::puts(" bytes="); serial_put_u32_decimal(pixelBytes);
    serial::puts(" pixelFormat=XRGB8888\n");
    return abi_result(runtime, NativeAbiOperation::PresentFrame, GX_OK);
}

namespace {

// ================================================================
// MC6 bare-metal App Model audio glue.
//
// Same play_pcm signature and error behavior as the hosted runtime; the
// mixer + streaming backend live in kernel::app_audio (see
// include/kernel/app_audio_stream.h). No ABI change, no game-specific
// path: permitted applications simply start producing sound on
// supported HDA hardware, and degrade to mixer-only silence (like the
// hosted null sink) when no backend is available.
// ================================================================

// Staging buffer: validated requests are converted here before queueing.
// Static (never stack: the largest voice is 176 KiB; never app memory:
// the device only ever sees backend-owned ring buffers).
int16_t s_audioStage[app_audio::kMaxVoiceFrames];

bool s_audioScanDone = false;
uint64_t s_audioPhysBase = 0x100000ULL;

uint8_t audio_mmio_read8(uint64_t mmioBase, uint32_t offset) {
    const volatile uint8_t* reg = reinterpret_cast<volatile uint8_t*>(
        static_cast<uintptr_t>(mmioBase + offset));
    return *reg;
}

uint16_t audio_mmio_read16(uint64_t mmioBase, uint32_t offset) {
    const volatile uint16_t* reg = reinterpret_cast<volatile uint16_t*>(
        static_cast<uintptr_t>(mmioBase + offset));
    return *reg;
}

uint32_t audio_mmio_read32(uint64_t mmioBase, uint32_t offset) {
    const volatile uint32_t* reg = reinterpret_cast<volatile uint32_t*>(
        static_cast<uintptr_t>(mmioBase + offset));
    return *reg;
}

void audio_mmio_write8(uint64_t mmioBase, uint32_t offset, uint8_t value) {
    volatile uint8_t* reg = reinterpret_cast<volatile uint8_t*>(
        static_cast<uintptr_t>(mmioBase + offset));
    *reg = value;
}

void audio_mmio_write16(uint64_t mmioBase, uint32_t offset, uint16_t value) {
    volatile uint16_t* reg = reinterpret_cast<volatile uint16_t*>(
        static_cast<uintptr_t>(mmioBase + offset));
    *reg = value;
}

void audio_mmio_write32(uint64_t mmioBase, uint32_t offset, uint32_t value) {
    volatile uint32_t* reg = reinterpret_cast<volatile uint32_t*>(
        static_cast<uintptr_t>(mmioBase + offset));
    *reg = value;
}

bool audio_send_verb(uint8_t ctrlIndex, uint8_t codecAddr, uint8_t nodeId,
                     uint32_t verb, uint32_t* response) {
    return pci_audio::hda_send_verb(ctrlIndex, codecAddr, nodeId, verb, response);
}

uint64_t audio_virt_to_phys(const void* ptr) {
    // Kernel slide translation (MC6 root-cause fix): the kernel links at
    // 0x100000 but loads at BootInfo.KernelPhysicalBase, so device-visible
    // addresses are base + (virt - 0x100000). Raw virtual addresses
    // misdirect DMA whenever the bases differ (proven on QEMU: CORB verbs
    // read back as zero). Same formula as nic/virtio/mmio.
    const uint64_t virt = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(ptr));
    if (virt < 0x100000ULL) return 0;
    return s_audioPhysBase + (virt - 0x100000ULL);
}

uint64_t audio_ticks_ms() { return pit::ticks() * 10u; }

void audio_log_puts(const char* text) { serial::puts(text); }
void audio_log_hex32(uint32_t value) { serial::put_hex32(value); }
void audio_log_hex64(uint64_t value) { serial::put_hex64(value); }

// Bounded controller/codec diagnostic dump (MC6 triage): controller
// identity, per-codec enumeration results, and raw RIRB state so response
// alignment can be verified from serial logs without guessing.
void report_audio_controller() {
    if (pci_audio::controller_count() == 0) {
        serial::puts("[APP-AUDIO] diag: no controllers\n");
        return;
    }
    const pci_audio::AudioController* ctrl = pci_audio::get_controller(0);
    if (!ctrl) {
        serial::puts("[APP-AUDIO] diag: controller 0 unreadable\n");
        return;
    }
    serial::puts("[APP-AUDIO] diag: pci=");
    serial::put_hex8(ctrl->pciBus);
    serial::putc(':');
    serial::put_hex8(ctrl->pciDev);
    serial::putc('.');
    serial::put_hex8(ctrl->pciFun);
    serial::puts(" ven=0x");
    serial::put_hex16(ctrl->vendorId);
    serial::puts(" dev=0x");
    serial::put_hex16(ctrl->deviceId);
    serial::puts(" mmio=0x");
    serial::put_hex64(ctrl->mmioBase);
    serial::puts(" codecs=0x");
    serial::put_hex32(ctrl->codecCount);
    serial::putc('\n');
    // Raw controller register snapshot (offsets from pci_audio.h).
    {
        const uint64_t mmio = ctrl->mmioBase;
        serial::puts("[APP-AUDIO] diag: gcap=0x");
        serial::put_hex16(audio_mmio_read16(mmio, pci_audio::HDA_GCAP));
        serial::puts(" gctl=0x");
        serial::put_hex32(audio_mmio_read32(mmio, pci_audio::HDA_GCTL));
        serial::puts(" statests=0x");
        serial::put_hex16(audio_mmio_read16(mmio, pci_audio::HDA_STATESTS));
        serial::puts(" intsts=0x");
        serial::put_hex32(audio_mmio_read32(mmio, pci_audio::HDA_INTSTS));
        serial::puts(" corbwp=0x");
        serial::put_hex16(audio_mmio_read16(mmio, pci_audio::HDA_CORBWP));
        serial::puts(" corbrp=0x");
        serial::put_hex16(audio_mmio_read16(mmio, pci_audio::HDA_CORBRP));
        serial::puts(" corbctl=0x");
        serial::put_hex8(audio_mmio_read8(mmio, pci_audio::HDA_CORBCTL));
        serial::puts(" corbsts=0x");
        serial::put_hex8(audio_mmio_read8(mmio, pci_audio::HDA_CORBSTS));
        serial::puts(" corbsize=0x");
        serial::put_hex8(audio_mmio_read8(mmio, pci_audio::HDA_CORBSIZE));
        serial::puts(" rirbwp=0x");
        serial::put_hex16(audio_mmio_read16(mmio, pci_audio::HDA_RIRBWP));
        serial::puts(" rirbctl=0x");
        serial::put_hex8(audio_mmio_read8(mmio, pci_audio::HDA_RIRBCTL));
        serial::puts(" rirbsts=0x");
        serial::put_hex8(audio_mmio_read8(mmio, pci_audio::HDA_RIRBSTS));
        serial::puts(" rirbsize=0x");
        serial::put_hex8(audio_mmio_read8(mmio, pci_audio::HDA_RIRBSIZE));
        serial::puts(" corbbase=0x");
        serial::put_hex64(pci_audio::hda_corb_base(0));
        serial::puts(" rirbbase=0x");
        serial::put_hex64(pci_audio::hda_rirb_base(0));
        serial::puts(" corbreg=0x");
        serial::put_hex32(audio_mmio_read32(mmio, pci_audio::HDA_CORBLBASE));
        serial::put_hex32(audio_mmio_read32(mmio, pci_audio::HDA_CORBUBASE));
        serial::puts(" rirbreg=0x");
        serial::put_hex32(audio_mmio_read32(mmio, pci_audio::HDA_RIRBLBASE));
        serial::put_hex32(audio_mmio_read32(mmio, pci_audio::HDA_RIRBUBASE));
        serial::putc('\n');
    }
    for (uint8_t i = 0; i < ctrl->codecCount && i < 4; ++i) {
        const pci_audio::HDACodec& codec = ctrl->codecs[i];
        serial::puts("[APP-AUDIO] diag: codec addr=0x");
        serial::put_hex8(codec.address);
        serial::puts(" vendor=0x");
        serial::put_hex32(codec.vendorId);
        serial::puts(" rev=0x");
        serial::put_hex32(codec.revisionId);
        serial::puts(" nodes=0x");
        serial::put_hex8(codec.startNode);
        serial::putc('+');
        serial::put_hex8(codec.nodeCount);
        serial::puts(" afg=0x");
        serial::put_hex8(codec.afgNode);
        serial::puts(" dac=0x");
        serial::put_hex8(codec.dacNode);
        serial::puts(" adc=0x");
        serial::put_hex8(codec.adcNode);
        serial::puts(" pinOut=0x");
        serial::put_hex8(codec.pinOutNode);
        serial::puts(" pinIn=0x");
        serial::put_hex8(codec.pinInNode);
        serial::putc('\n');
        // Raw RIRB probe: send one GET vendor verb, then dump the write
        // pointer and the first entries to verify response alignment.
        const uint16_t wpBefore = pci_audio::hda_rirb_wp(0);
        uint32_t resp = 0;
        const bool ok = pci_audio::hda_send_verb(0, codec.address, 0,
            pci_audio::HDA_VERB_GET_PARAM | pci_audio::HDA_PARAM_VENDOR_ID, &resp);
        const uint16_t wpAfter = pci_audio::hda_rirb_wp(0);
        serial::puts(ok ? "[APP-AUDIO] diag: rirb probe ok resp=0x"
                        : "[APP-AUDIO] diag: rirb probe TIMEOUT resp=0x");
        serial::put_hex32(resp);
        serial::puts(" wpBefore=0x");
        serial::put_hex16(wpBefore);
        serial::puts(" wpAfter=0x");
        serial::put_hex16(wpAfter);
        for (uint16_t e = 0; e < 4; ++e) {
            uint64_t entry = 0;
            pci_audio::hda_rirb_entry(0, e, &entry);
            serial::puts(" rirb[");
            serial::put_hex16(e);
            serial::puts("]=0x");
            serial::put_hex64(entry);
        }
        serial::putc('\n');
        // AFG-power probe (diagnostic): node 1 is the audio function group
        // by HDA convention. If the codec answers zeros from D3, powering
        // it should change subsequent responses. Bounded, logged, harmless
        // when node 1 is not the AFG.
        {
            uint32_t powerResp = 0;
            const bool powerOk = pci_audio::hda_send_verb(
                0, codec.address, 1,
                pci_audio::HDA_VERB_SET_POWER_STATE | 0x00u, &powerResp);
            uint32_t vendorAfter = 0;
            const bool vendorOk = pci_audio::hda_send_verb(
                0, codec.address, 0,
                pci_audio::HDA_VERB_GET_PARAM | pci_audio::HDA_PARAM_VENDOR_ID,
                &vendorAfter);
            serial::puts("[APP-AUDIO] diag: afg-power ");
            serial::puts(powerOk ? "ok" : "TIMEOUT");
            serial::puts(" vendor-after ");
            serial::puts(vendorOk ? "ok" : "TIMEOUT");
            serial::puts(" resp=0x");
            serial::put_hex32(vendorAfter);
            serial::putc('\n');
        }
        // Immediate-command probe (diagnostic): same GET vendor verb via
        // IC/IR (no CORB/RIRB DMA). Nonzero here + zero via CORB/RIRB
        // isolates the fault to the ring/DMA path; zero here too isolates
        // it to the codec/model side.
        {
            uint32_t icResp = 0;
            const bool icOk = pci_audio::hda_immediate_verb(
                0, (static_cast<uint32_t>(codec.address) << 28) |
                   pci_audio::HDA_VERB_GET_PARAM | pci_audio::HDA_PARAM_VENDOR_ID,
                &icResp);
            serial::puts("[APP-AUDIO] diag: icir-vendor ");
            serial::puts(icOk ? "ok" : "TIMEOUT");
            serial::puts(" resp=0x");
            serial::put_hex32(icResp);
            serial::putc('\n');
        }
    }
}

// Lazy backend bring-up: runs once per boot at most for discovery, then
// once for the DMA stream. Failure degrades to mixer-only silence (never
// an application error).
bool ensure_audio_backend() {
    using namespace kernel::app_audio;
    Backend& backend = backend_instance();
    if (backend.state() == BackendState::Ready) return true;
    if (backend.state() == BackendState::Failed) return false;
    if (!s_audioScanDone) {
        s_audioScanDone = true;
        if (pci_audio::controller_count() == 0) pci_audio::init();
    }
    if (pci_audio::controller_count() == 0) return false;
    const pci_audio::AudioController* ctrl = pci_audio::get_controller(0);
    if (!ctrl || ctrl->type != pci_audio::AUDIO_HDA || ctrl->mmioBase == 0 ||
        ctrl->codecCount == 0) {
        return false;
    }
    const pci_audio::HDACodec& codec = ctrl->codecs[0];
    // NOTE: dac/pin endpoints may be zero when codec verbs return no usable
    // data (observed with QEMU's hda-duplex: all-zero responses). The path
    // is still passed through: the backend attempts the full codec
    // bring-up when endpoints exist and otherwise a default-route stream
    // start verified by LPIB motion. Only a missing codec degrades here.
    if (!codec.present) {
        serial::puts("[NATIVE-ELF] play_pcm: codec not present\n");
        return false;
    }
    HdaOps ops;
    ops.read8 = audio_mmio_read8;
    ops.read16 = audio_mmio_read16;
    ops.read32 = audio_mmio_read32;
    ops.write8 = audio_mmio_write8;
    ops.write16 = audio_mmio_write16;
    ops.write32 = audio_mmio_write32;
    ops.send_verb = audio_send_verb;
    ops.virt_to_phys = audio_virt_to_phys;
    ops.ticks_ms = audio_ticks_ms;
    ops.log_puts = audio_log_puts;
    ops.log_hex32 = audio_log_hex32;
    ops.log_hex64 = audio_log_hex64;
    backend.bind_ops(&ops, ctrl->mmioBase, 0);
    OutputPath path;
    path.codecAddr = codec.address;
    path.afgNode = codec.afgNode;
    path.dacNode = codec.dacNode;
    path.pinNode = codec.pinOutNode;
    path.valid = true;
    return backend.ensure_ready(&path);
}

} // namespace

static gx_result GX_CALL host_play_pcm(gx_app_context* context, const void* pcmData, uint32_t pcmBytes,
                                        uint32_t sampleRateHz, uint32_t channels, uint32_t bitsPerSample) {
    // Bare-metal App Model audio (MC6): same contract as the hosted
    // runtime (native_app_runtime.cpp::hostPlayPcm). Permission is checked
    // first, then the request is validated and converted exactly like the
    // hosted mixer path, then queued for the HDA streaming backend. When
    // no backend is available the mixer still queues, mixes, and reclaims
    // (explicit null-sink degrade), so applications stay fully playable
    // without audio; only malformed/denied/busy requests report errors.
    Runtime* runtime = runtime_from(context);
    if (!runtime) return GX_ERROR_INVALID_ARGUMENT;
    if (!runtime->package || !runtime->package->hasAudioOutput) {
        return GX_ERROR_PERMISSION_DENIED;
    }
    const app_audio::ValidationResult vr = app_audio::validate_play_request(
        pcmData, pcmBytes, sampleRateHz, channels, bitsPerSample);
    if (vr.error != app_audio::ErrorOk) {
        if (vr.error == app_audio::ErrorUnsupported) return GX_ERROR_UNSUPPORTED;
        return GX_ERROR_INVALID_ARGUMENT;
    }
    uint32_t mixFrames = 0;
    if (!app_audio::convert_to_mix_format(pcmData, pcmBytes, sampleRateHz, bitsPerSample,
                                          s_audioStage, app_audio::kMaxVoiceFrames,
                                          &mixFrames) ||
        mixFrames == 0) {
        return GX_ERROR_UNSUPPORTED;
    }
    // Best-effort streaming start; failure degrades (never fails the app).
    ensure_audio_backend();
    app_audio::Backend& backend = app_audio::backend_instance();
    if (!backend.play(runtime->audioOwner, s_audioStage, mixFrames)) {
        return GX_ERROR_BUSY;
    }
    // Pump once so the first sound starts with bounded latency even if the
    // application never presents another frame; the regular pump_desktop()
    // cadence sustains it afterwards.
    backend.pump();
    return GX_OK;
}

static uint64_t GX_CALL host_get_ticks_ms(gx_app_context* context) {
    Runtime* runtime = runtime_from(context);
    if (runtime) abi_begin(runtime, NativeAbiOperation::GetTicks);
    const uint64_t value = pit::ticks() * 10u;
    if (runtime && runtime->tickLogCount < 3u) {
        ++runtime->tickLogCount;
        serial::puts("[NATIVE-ELF] ticks_ms app="); serial::puts(runtime->package->displayName);
        serial::puts(" value=0x"); serial::put_hex64(value); serial::puts(" source=PIT-100Hz\n");
    }
    if (runtime) abi_complete(runtime, NativeAbiOperation::GetTicks);
    return value;
}

static bool address_in_range(uint64_t address, uint64_t begin, uint64_t end) {
    return begin != 0 && end > begin && address >= begin && address < end;
}

static const char* exception_code_region(Runtime* runtime, uint64_t rip) {
    if (runtime && address_in_range(rip, reinterpret_cast<uintptr_t>(runtime->image),
                                    reinterpret_cast<uintptr_t>(runtime->image) + runtime->imageBytes)) {
        return "PacMan ELF text/data image";
    }
    if (address_in_range(rip, reinterpret_cast<uintptr_t>(&gxos_native_call_on_stack),
                         reinterpret_cast<uintptr_t>(&gxos_native_call_on_stack_end))) {
        return "Native ELF trampoline";
    }
    if (runtime && runtime->currentAbiOperation != NativeAbiOperation::None) {
        return "runtime ABI dispatcher/window/frame path";
    }
    if (rip >= 0x100000ull && rip < 0x2BF000ull) return "kernel text (best-effort range)";
    return "outside known ranges";
}

extern "C" uint64_t gxos_native_exception_dispatch(const NativeExceptionFrame* frame) {
    Runtime* runtime = s_activeRuntime;
    if (!frame) {
        serial::puts("[NATIVE-ELF-FAULT] missing exception frame; kernel halted\n");
        for (;;) arch::halt();
    }

    // CPU7C1: the entry stubs produce one normalized frame. Anything that does
    // not match the architectural frame for this vector (for example a frame
    // shifted by a missing or extra error word) is never eligible for
    // recovery or user-fault accounting; report it and fail-stop.
    const ExceptionFrameStatus frameStatus = classify_exception_frame(*frame);
    if (frameStatus != ExceptionFrameStatus::Valid) {
        serial::puts("[EXCEPTION-FRAME] malformed reason=");
        serial::puts(exception_frame_status_name(frameStatus));
        serial::puts(" vector=0x"); serial::put_hex64(frame->vector);
        serial::puts(" error=0x"); serial::put_hex64(frame->errorCode);
        serial::puts(" RIP=0x"); serial::put_hex64(frame->rip);
        serial::puts(" CS=0x"); serial::put_hex64(frame->cs);
        serial::puts(" RFLAGS=0x"); serial::put_hex64(frame->rflags);
        serial::puts(" RSP=0x"); serial::put_hex64(frame->rsp);
        serial::puts(" SS=0x"); serial::put_hex64(frame->ss);
        serial::puts(" policy=halt-no-recovery\n");
        for (;;) arch::halt();
    }

#if defined(GXOS_ENABLE_EXCEPTION_ENTRY_DIAGNOSTIC)
    // CPU7C1 opt-in self-test: only the one armed probe exception at its own
    // RIP and RSP resumes. The frame lives on the interrupted stack and is
    // writable; the intercept may move the saved RIP past the probe RDMSR.
    if (gxos_exception_entry_selftest_intercept(const_cast<NativeExceptionFrame*>(frame))) {
        return kExceptionDispositionResume;
    }
#endif

    // A CPL3 fault must never enter the ring-0 Native ELF recovery trampoline.
    // The current protected diagnostic is deliberately non-faulting; until a
    // full user-fault return/reaper path is qualified, record and stop safely.
    if ((frame->cs & 3u) == 3u) {
        const uint64_t cr2 = arch::read_cr2();
        const uint32_t taskId = gxos_amd64_record_user_fault(
            frame->vector, frame->errorCode, frame->rip, frame->cs, cr2);
        serial::puts("[USER-FAULT] task=0x"); serial::put_hex32(taskId);
        serial::puts(" vector=0x"); serial::put_hex64(frame->vector);
        serial::puts(" error=0x"); serial::put_hex64(frame->errorCode);
        serial::puts(" RIP=0x"); serial::put_hex64(frame->rip);
        serial::puts(" CS=0x"); serial::put_hex64(frame->cs);
        serial::puts(" CR2=0x"); serial::put_hex64(cr2);
        serial::puts(" policy=halt-no-recovery\n");
        for (;;) arch::halt();
    }

#if defined(__x86_64__)
    // CPU7D2: a kernel access to a live stack guard is never recoverable,
    // whichever runtime or recovery point is armed. Report and halt here,
    // on the exception stack, before any recovery decision.
    if (frame->vector == 14u &&
        memory::guard_pages::report_if_guard_hit("page-fault", arch::read_cr2(), frame->rip,
                                                 frame->rsp, frame->errorCode)) {
        // CPU7D3: a runtime stack guard hit is never an ordinary application
        // fault: the app may have destroyed its own state. No recovery.
        if (runtime) {
            serial::puts("[NATIVE-ELF-FAULT] guard-hit app=");
            serial::puts(runtime->package ? runtime->package->displayName : "(diagnostic)");
            serial::puts(" runtime=0x"); serial::put_hex64(s_runtimeSequence);
            serial::puts(" containment=kernel-fail-stop recovery=refused\n");
        }
        for (;;) arch::halt();
    }
#endif

    // The CPU-saved RSP and SS, not an estimate from the frame address.
    const uint64_t interruptedRsp = frame->rsp;
    const uint64_t ss = frame->ss;
    const uint64_t cr2 = arch::read_cr2();
    const uint64_t cr3 = arch::read_cr3();
    const bool stackInRuntime = runtime && address_in_range(interruptedRsp,
        reinterpret_cast<uintptr_t>(runtime->stack),
        reinterpret_cast<uintptr_t>(runtime->stack) + kRuntimeStackBytes);
    const bool ripInApp = runtime && address_in_range(frame->rip,
        reinterpret_cast<uintptr_t>(runtime->image),
        reinterpret_cast<uintptr_t>(runtime->image) + runtime->imageBytes);

    serial::puts("[NATIVE-ELF-FAULT] exception="); serial::puts(native_exception_name(frame->vector));
    serial::puts(" vector=0x"); serial::put_hex64(frame->vector);
    serial::puts(" name="); serial::puts(native_exception_name(frame->vector));
    serial::puts(" error=0x"); serial::put_hex64(frame->errorCode);
    serial::puts(" RIP=0x"); serial::put_hex64(frame->rip);
    serial::puts(" RSP=0x"); serial::put_hex64(interruptedRsp);
    serial::puts(" RBP=0x"); serial::put_hex64(frame->rbp);
    serial::puts(" RFLAGS=0x"); serial::put_hex64(frame->rflags);
    serial::puts(" CS=0x"); serial::put_hex64(frame->cs);
    serial::puts(" SS=0x"); serial::put_hex64(ss);
    serial::puts(" CR2=0x"); serial::put_hex64(cr2);
    serial::puts(" CR3=0x"); serial::put_hex64(cr3);
    serial::putc('\n');
    serial::puts("[KERNEL-EXCEPTION] vector=0x"); serial::put_hex64(frame->vector);
    serial::puts(" name="); serial::puts(native_exception_name(frame->vector));
    serial::puts(" error=0x"); serial::put_hex64(frame->errorCode);
    serial::puts(" RIP=0x"); serial::put_hex64(frame->rip);
    serial::puts(" RSP=0x"); serial::put_hex64(interruptedRsp);
    serial::puts(" RBP=0x"); serial::put_hex64(frame->rbp);
    serial::puts(" CR2=0x"); serial::put_hex64(cr2);
    serial::puts(" operation="); serial::puts(runtime
        ? abi_operation_name(runtime->currentAbiOperation) : "none");
    serial::putc('\n');
    file_clipboard::trace_exception_context();
    serial::puts("[NATIVE-ELF-FAULT] RAX=0x"); serial::put_hex64(frame->rax);
    serial::puts(" RBX=0x"); serial::put_hex64(frame->rbx);
    serial::puts(" RCX=0x"); serial::put_hex64(frame->rcx);
    serial::puts(" RDX=0x"); serial::put_hex64(frame->rdx);
    serial::puts(" RSI=0x"); serial::put_hex64(frame->rsi);
    serial::puts(" RDI=0x"); serial::put_hex64(frame->rdi);
    serial::puts(" R8=0x"); serial::put_hex64(frame->r8);
    serial::puts(" R9=0x"); serial::put_hex64(frame->r9);
    serial::puts(" R10=0x"); serial::put_hex64(frame->r10);
    serial::puts(" R11=0x"); serial::put_hex64(frame->r11);
    serial::puts(" R12=0x"); serial::put_hex64(frame->r12);
    serial::puts(" R13=0x"); serial::put_hex64(frame->r13);
    serial::puts(" R14=0x"); serial::put_hex64(frame->r14);
    serial::puts(" R15=0x"); serial::put_hex64(frame->r15);
    serial::putc('\n');

    serial::puts("[NATIVE-ELF-FAULT] region=");
    serial::puts(exception_code_region(runtime, frame->rip));
    serial::puts(" symbol=unavailable appRip="); serial::puts(ripInApp ? "1" : "0");
    serial::puts(" stackRip="); serial::puts(stackInRuntime ? "1" : "0");
    serial::putc('\n');

    if (runtime) {
        runtime->faulted = true;
        runtime->faultVector = frame->vector;
        runtime->faultErrorCode = frame->errorCode;
        runtime->faultRip = frame->rip;
        runtime->faultRsp = interruptedRsp;
        runtime->faultRbp = frame->rbp;
        runtime->faultCr2 = cr2;
        serial::puts("[NATIVE-ELF-FAULT] app="); serial::puts(runtime->package ? runtime->package->displayName : "(none)");
        serial::puts(" runtime=0x"); serial::put_hex64(s_runtimeSequence);
        serial::puts(" window=0x"); serial::put_hex64(runtime->owner && runtime->owner->window() ?
            runtime->owner->window()->id : 0);
        serial::puts(" currentAbi="); serial::puts(abi_operation_name(runtime->currentAbiOperation));
        serial::puts(" lastAbi="); serial::puts(abi_operation_name(runtime->lastCompletedAbiOperation));
        serial::puts(" abiCalls=0x"); serial::put_hex64(runtime->abiCallCount);
        serial::puts(" appFrames=0x"); serial::put_hex64(runtime->appFrameSequence);
        serial::puts(" stackRange=0x"); serial::put_hex64(reinterpret_cast<uintptr_t>(runtime->stack));
        serial::puts("..0x"); serial::put_hex64(reinterpret_cast<uintptr_t>(runtime->stack) + kRuntimeStackBytes);
        serial::puts(" elfRange=0x"); serial::put_hex64(reinterpret_cast<uintptr_t>(runtime->image));
        serial::puts("..0x"); serial::put_hex64(reinterpret_cast<uintptr_t>(runtime->image) + runtime->imageBytes);
        serial::puts(" loadVaddr=0x"); serial::put_hex64(runtime->loadMinimum);
        serial::puts("..0x"); serial::put_hex64(runtime->loadMaximum);
        serial::puts(" execVaddr=0x"); serial::put_hex64(runtime->executableMinimum);
        serial::puts("..0x"); serial::put_hex64(runtime->executableMaximum);
        serial::puts(" frameGuardFailures=0x"); serial::put_hex32(runtime->frameGuardFailures);
        serial::putc('\n');
    }

    if (stackInRuntime) {
        serial::puts("[NATIVE-ELF-FAULT] stackDump");
        const uint64_t* words = reinterpret_cast<const uint64_t*>(interruptedRsp);
        for (uint32_t i = 0; i < 16u && address_in_range(
            reinterpret_cast<uintptr_t>(words + i),
            reinterpret_cast<uintptr_t>(runtime->stack),
            reinterpret_cast<uintptr_t>(runtime->stack) + kRuntimeStackBytes); ++i) {
            serial::puts(" ["); serial::put_hex32(i); serial::puts("]=0x"); serial::put_hex64(words[i]);
        }
        serial::putc('\n');
    }

#if defined(__x86_64__)
    // CPU7C2: the recovery continuation abandons the interrupted context. An
    // exception taken during PIC dispatch would abandon an IRQ frame on the
    // IRQ stack and its EOI; never treat that as recoverable.
    if (gxos_amd64_irq_depth != 0) {
        serial::puts("[KERNEL-FAULT] panic=exception-during-irq-dispatch containment=kernel-fault halted=1\n");
        for (;;) arch::halt();
    }
#endif

    // Recover only a fault that occurred while an active Native ELF owns the
    // app stack.  A fault with no active runtime remains a kernel fault and is
    // deliberately halted rather than attempting unsafe global recovery.
    if (runtime && (ripInApp || stackInRuntime)) {
        serial::puts("[NATIVE-ELF-FAULT] containment=runtime-faulted recovery=return-to-desktop\n");
        return kExceptionDispositionRecover;
    }
    serial::puts("[KERNEL-FAULT] panic=unhandled-exception containment=kernel-fault halted=1\n");
    for (;;) arch::halt();
}

static void initialize_host_table(Runtime* runtime) {
    uint8_t* bytes = reinterpret_cast<uint8_t*>(&runtime->host);
    for (uint32_t i = 0; i < sizeof(runtime->host); ++i) bytes[i] = 0;
    runtime->host.size = sizeof(runtime->host);
    runtime->host.version = GX_API_VERSION;
    runtime->host.log = host_log;
    runtime->host.get_api_version = host_get_api_version;
    runtime->host.request_window = host_request_window;
    runtime->host.draw_text = host_draw_text;
    runtime->host.draw_rect = host_draw_rect;
    runtime->host.wait_for_close = host_wait_for_close;
    runtime->host.poll_event = host_poll_event;
    runtime->host.exit = host_exit;
    runtime->host.file_read_all = host_file_read_all;
    runtime->host.file_exists = host_file_exists;
    runtime->host.request_window_ex = host_request_window_ex;
    runtime->host.file_read = host_file_read;
    runtime->host.present_frame = host_present_frame;
    runtime->host.get_ticks_ms = host_get_ticks_ms;
    runtime->host.play_pcm = host_play_pcm;
}

// CPU7D3: the runtime stack comes from the guarded slot (x86_64) and goes
// back to it; never from the heap, never released while it is live.
// CPU7D4: only a Guarded lease is accepted; a refused acquire fails the launch.
static bool acquire_runtime_stack(Runtime* runtime) {
#if defined(__x86_64__)
    using memory::guard_pages::RuntimeStackMode;
    const RuntimeStackMode mode =
        memory::guard_pages::runtime_stack_acquire(s_runtimeSequence, &runtime->stackLease);
    if (mode != RuntimeStackMode::Guarded) return false;
    if (runtime->stackLease.stackTop - runtime->stackLease.stackBase != kRuntimeStackBytes) {
        (void)memory::guard_pages::runtime_stack_release(&runtime->stackLease, 0u);
        return false;
    }
    runtime->stack = reinterpret_cast<uint8_t*>(runtime->stackLease.stackBase);
    return true;
#else
    runtime->stack = new uint8_t[kRuntimeStackBytes];
    return runtime->stack != nullptr;
#endif
}

static bool release_runtime_stack(Runtime* runtime) {
    if (!runtime->stack) return true;
#if defined(__x86_64__)
    const bool released = memory::guard_pages::runtime_stack_release(
        &runtime->stackLease, gxos_native_fault_recovery_rsp);
#else
    delete[] runtime->stack;
    const bool released = true;
#endif
    if (released) runtime->stack = nullptr;
    return released;
}

static bool run_package(Package* package) {
    Runtime runtime{};
    runtime.package = package;
    runtime.exitCode = GX_OK;
    ++s_runtimeSequence;
    runtime.audioOwner = s_runtimeSequence;
    initialize_host_table(&runtime);
    runtime.context.size = sizeof(runtime.context);
    runtime.context.apiVersion = GX_API_VERSION;
    runtime.context.host = &runtime.host;
    runtime.context.userData = &runtime;
    log_breadcrumb(&runtime, "03 RUNTIME_CREATED");
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
    if (!package_source_unchanged(package) || !verify_current_manifest(package)) {
        log_security_reject("package-source-or-manifest-changed-before-launch");
        return false;
    }
#endif
    log_runtime(&runtime, "launch begin path=package-relative runtime=native-elf abi=guidexos-c-abi-v1");
    if (!load_image(&runtime)) {
        delete[] runtime.image;
        delete[] runtime.verifiedElf;
        runtime.image = nullptr;
        runtime.verifiedElf = nullptr;
        return false;
    }
#if !defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
    // The image is built from the verified buffer, which is not needed again.
    // (The preview profile re-hashes it immediately before entry.)
    delete[] runtime.verifiedElf;
    runtime.verifiedElf = nullptr;
    runtime.verifiedElfBytes = 0;
#endif
    if (!acquire_runtime_stack(&runtime)) {
        delete[] runtime.image;
        delete[] runtime.verifiedElf;
        runtime.image = nullptr;
        runtime.verifiedElf = nullptr;
#if defined(__x86_64__)
        log_runtime(&runtime, "launch FAIL=runtime-stack-guard-unavailable policy=fail-closed fallback=none");
#else
        log_runtime(&runtime, "launch FAIL=app-stack-allocation");
#endif
        return false;
    }
    serial::puts("[NATIVE-ELF] runtime="); serial::put_hex64(s_runtimeSequence);
    serial::puts(" stack allocated bytes=0x"); serial::put_hex32(kRuntimeStackBytes);
    serial::puts(" range=0x"); serial::put_hex64(reinterpret_cast<uintptr_t>(runtime.stack));
    serial::puts("..0x"); serial::put_hex64(reinterpret_cast<uintptr_t>(runtime.stack + kRuntimeStackBytes));
#if defined(__x86_64__)
    serial::puts(" source=runtime-stack-slot guard=0x"); serial::put_hex64(runtime.stackLease.guardBase);
    serial::puts("..0x"); serial::put_hex64(runtime.stackLease.guardEnd);
    serial::puts(" generation=0x"); serial::put_hex64(runtime.stackLease.generation);
#endif
    serial::putc('\n');

#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
    uint8_t finalDigest[32];
    if (!package_source_unchanged(package) || !verify_current_manifest(package) ||
        !verify_pacman_resources(package) ||
        !compute_sha256(runtime.verifiedElf, runtime.verifiedElfBytes, finalDigest) ||
        !security::package_allowed(package_identity(package, finalDigest))) {
        (void)release_runtime_stack(&runtime);
        delete[] runtime.image;
        delete[] runtime.verifiedElf;
        runtime.image = nullptr;
        runtime.verifiedElf = nullptr;
        log_security_reject("final-pre-entry-verification-failed");
        return false;
    }
#endif
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
    serial::puts("[NATIVE-ELF-PREVIEW] decision=ALLOW package=com.guidexos.pacman entry=immediate\n");
#endif
#if defined(__x86_64__)
    uint8_t* const stackTop = reinterpret_cast<uint8_t*>(
        memory::guard_pages::runtime_stack_enter(&runtime.stackLease));
#else
    uint8_t* const stackTop = runtime.stack + kRuntimeStackBytes;
#endif
    if (stackTop != runtime.stack + kRuntimeStackBytes || !runtime.admitted) {
        (void)release_runtime_stack(&runtime);
        delete[] runtime.image;
        delete[] runtime.verifiedElf;
        runtime.image = nullptr;
        runtime.verifiedElf = nullptr;
        log_runtime(&runtime, "launch FAIL=app-stack-not-active");
        return false;
    }
    s_activeRuntime = &runtime;
    log_breadcrumb(&runtime, "04 GX_MAIN_ENTER");
    gx_result result = gxos_native_call_on_stack(runtime.entry, &runtime.context, stackTop);
    log_breadcrumb(&runtime, "21 GX_MAIN_RETURN");
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
    const bool pacmanSmokePassed = security::pacman_guest_smoke_allowed(
        text_equal(runtime.package->id, "com.guidexos.pacman"),
        result == GX_OK, runtime.faulted,
        runtime.appFrameSequence, runtime.inputEventCount);
#endif
    serial::puts("[NATIVE-ELF] runtime="); serial::put_hex64(s_runtimeSequence);
    serial::puts(" exit result=0x"); serial::put_hex32(static_cast<uint32_t>(result));
    serial::puts(" requested="); serial::puts(runtime.exitRequested ? "1" : "0");
    serial::puts(" fault="); serial::puts(runtime.faulted ? "native-exception" : "none");
    if (runtime.faulted) {
        serial::puts(" vector=0x"); serial::put_hex64(runtime.faultVector);
        serial::puts(" error=0x"); serial::put_hex64(runtime.faultErrorCode);
        serial::puts(" RIP=0x"); serial::put_hex64(runtime.faultRip);
        serial::puts(" RSP=0x"); serial::put_hex64(runtime.faultRsp);
        serial::puts(" RBP=0x"); serial::put_hex64(runtime.faultRbp);
        serial::puts(" CR2=0x"); serial::put_hex64(runtime.faultCr2);
    }
    serial::puts(" currentAbi="); serial::puts(abi_operation_name(runtime.currentAbiOperation));
    serial::puts(" lastAbi="); serial::puts(abi_operation_name(runtime.lastCompletedAbiOperation));
    serial::puts(" abiCalls=0x"); serial::put_hex64(runtime.abiCallCount);
    serial::puts(" frames=0x"); serial::put_hex64(runtime.appFrameSequence);
    serial::puts(" inputEvents=0x"); serial::put_hex64(runtime.inputEventCount);
    serial::putc('\n');

    log_breadcrumb(&runtime, "22 RUNTIME_CLEANUP");
    // MC6: reclaim this app's audio voices (mirrors hosted Cleanup ->
    // BackendStopOwner). In-flight DMA completes its bounded ring; the
    // stream itself stays up for the next application.
    app_audio::backend_instance().stop_owner(runtime.audioOwner);
    if (runtime.owner) {
        abi_begin(&runtime, NativeAbiOperation::CloseWindow);
        if (runtime.owner->window()) runtime.owner->requestClose();
        delete runtime.owner;
        runtime.owner = nullptr;
        abi_complete(&runtime, NativeAbiOperation::CloseWindow);
    }
    // Back on the kernel stack: release the runtime stack before freeing the
    // image, with the recovery continuation still recorded so release can
    // prove it does not point into the slot.
    s_activeRuntime = nullptr;
    const bool stackReleased = release_runtime_stack(&runtime);
    gxos_native_set_fault_recovery(0, 0);
    delete[] runtime.image;
    delete[] runtime.verifiedElf;
    runtime.image = nullptr;
    if (!stackReleased) {
        log_runtime(&runtime, "lifecycle FAIL runtime-stack-release-refused");
        return false;
    }
    log_runtime(&runtime, result == GX_OK ? "lifecycle PASS window/resource cleanup complete" : "lifecycle FAIL app-returned-error");
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
    if (pacmanSmokePassed) {
        serial::puts("[PACMAN-SMOKE] result=PASS proof=approved-entry-clean-return-presented-frame-key-events\n");
    }
#endif
    return result == GX_OK;
}

#if defined(GXOS_ENABLE_RUNTIME_STACK_DIAGNOSTIC) && defined(__x86_64__)
// CPU7D3 development-only diagnostic. It drives the production slot through
// acquire_runtime_stack / gxos_native_call_on_stack / release_runtime_stack
// with kernel-provided entry points (runtime_stack_diagnostic.asm) in place
// of a loaded ELF; nothing here changes any shipped application.
extern "C" {
gx_result GX_CALL gxos_cpu7d3_probe_entry(gx_app_context*);
gx_result GX_CALL gxos_cpu7d3_ud2_entry(gx_app_context*);
gx_result GX_CALL gxos_cpu7d3_push_until_fault(gx_app_context*);
gx_result GX_CALL gxos_cpu7d3_read_guard_entry(gx_app_context*);
extern uint64_t gxos_cpu7d3_entry_rsp;
extern uint64_t gxos_cpu7d3_read_target;
gx_result GX_CALL gxos_cpu7d4_flags_entry(gx_app_context*);
gx_result GX_CALL gxos_cpu7d4_flags_ud2_entry(gx_app_context*);
gx_result gxos_cpu7d4_call_with_flags(gx_result (GX_CALL *entry)(gx_app_context*), gx_app_context* context,
                                      uint8_t* stackTop, uint64_t flags);
extern uint64_t gxos_cpu7d4_flags_inside;
extern uint64_t gxos_cpu7d4_flags_after;
}

constexpr uint64_t kFlagsIf = 0x200u;
constexpr uint64_t kFlagsDf = 0x400u;
constexpr uint64_t kNoForcedFlags = ~0ull;

[[noreturn]] static void runtime_stack_diag_fail(const char* what) {
    serial::puts("[CPU7D3-DIAG] FAIL "); serial::puts(what); serial::puts(" halted=1\n");
    for (;;) arch::halt();
}

static void runtime_stack_diag_prepare(Runtime* runtime) {
    ++s_runtimeSequence;
    runtime->exitCode = GX_OK;
    runtime->audioOwner = s_runtimeSequence;
    initialize_host_table(runtime);
    runtime->context.size = sizeof(runtime->context);
    runtime->context.apiVersion = GX_API_VERSION;
    runtime->context.host = &runtime->host;
    runtime->context.userData = runtime;
}

// One guarded run of entry. Returns the trampoline result.
// CPU7D4: forcedFlags (IF/DF bits) are installed by gxos_cpu7d4_call_with_flags
// immediately around the trampoline; the caller's own RFLAGS are restored after.
static gx_result runtime_stack_diag_run(Runtime* runtime, gx_result (GX_CALL *entry)(gx_app_context*),
                                        const char* label, uint64_t forcedFlags = kNoForcedFlags) {
    runtime_stack_diag_prepare(runtime);
    if (!acquire_runtime_stack(runtime)) runtime_stack_diag_fail("acquire-refused");
    if (runtime->stackLease.mode != memory::guard_pages::RuntimeStackMode::Guarded) {
        runtime_stack_diag_fail("acquire-not-guarded");
    }
    const uint64_t top = memory::guard_pages::runtime_stack_enter(&runtime->stackLease);
    if (top != runtime->stackLease.stackTop) runtime_stack_diag_fail("enter-refused");
    serial::puts("[CPU7D3-DIAG] run case="); serial::puts(label);
    serial::puts(" runtime=0x"); serial::put_hex64(s_runtimeSequence);
    serial::puts(" generation=0x"); serial::put_hex64(runtime->stackLease.generation);
    serial::puts(" stack-top=0x"); serial::put_hex64(top);
    serial::puts(" guard=0x"); serial::put_hex64(runtime->stackLease.guardBase);
    serial::puts("..0x"); serial::put_hex64(runtime->stackLease.guardEnd);
    serial::puts(" cr3=0x"); serial::put_hex64(arch::read_cr3());
    serial::putc('\n');
    runtime->entry = entry;
    gxos_cpu7d3_entry_rsp = 0;
    uint64_t flagsBefore = 0, flagsAfter = 0;
    asm volatile("pushfq; popq %0" : "=r"(flagsBefore));
    gxos_cpu7d4_flags_inside = 0;
    gxos_cpu7d4_flags_after = 0;
    s_activeRuntime = runtime;
    const gx_result result = forcedFlags == kNoForcedFlags
        ? gxos_native_call_on_stack(runtime->entry, &runtime->context, reinterpret_cast<uint8_t*>(top))
        : gxos_cpu7d4_call_with_flags(runtime->entry, &runtime->context, reinterpret_cast<uint8_t*>(top),
                                      forcedFlags);
    s_activeRuntime = nullptr;
    asm volatile("pushfq; popq %0" : "=r"(flagsAfter));
    // Microsoft x64: the entry sees RSP = top - 32 (home space) - 8 (return address).
    const uint64_t expectedEntryRsp = memory::runtime_stack::entry_call_rsp(top) - 8u;
    serial::puts("[CPU7D3-DIAG] returned case="); serial::puts(label);
    serial::puts(" result=0x"); serial::put_hex32(static_cast<uint32_t>(result));
    serial::puts(" faulted="); serial::puts(runtime->faulted ? "1" : "0");
    serial::puts(" entry-rsp=0x"); serial::put_hex64(gxos_cpu7d3_entry_rsp);
    serial::puts(" expected=0x"); serial::put_hex64(expectedEntryRsp);
    serial::puts(" recovery-rsp=0x"); serial::put_hex64(gxos_native_fault_recovery_rsp);
    serial::puts(" if-before="); serial::puts((flagsBefore & 0x200u) ? "1" : "0");
    serial::puts(" if-after="); serial::puts((flagsAfter & 0x200u) ? "1" : "0");
    if (forcedFlags != kNoForcedFlags) {
        serial::puts(" forced-if="); serial::puts((forcedFlags & kFlagsIf) ? "1" : "0");
        serial::puts(" forced-df="); serial::puts((forcedFlags & kFlagsDf) ? "1" : "0");
        serial::puts(" app-if="); serial::puts((gxos_cpu7d4_flags_inside & kFlagsIf) ? "1" : "0");
        serial::puts(" app-df="); serial::puts((gxos_cpu7d4_flags_inside & kFlagsDf) ? "1" : "0");
        serial::puts(" return-if="); serial::puts((gxos_cpu7d4_flags_after & kFlagsIf) ? "1" : "0");
        serial::puts(" return-df="); serial::puts((gxos_cpu7d4_flags_after & kFlagsDf) ? "1" : "0");
    }
    serial::putc('\n');
    if ((flagsBefore & 0x600u) != (flagsAfter & 0x600u)) runtime_stack_diag_fail("caller-if-df-not-restored");
    if (gxos_cpu7d3_entry_rsp != expectedEntryRsp || ((gxos_cpu7d3_entry_rsp + 8u) & 15u) != 0u) {
        runtime_stack_diag_fail("entry-rsp-abi");
    }
    if (memory::guard_pages::runtime_stack_owns(gxos_native_fault_recovery_rsp)) {
        runtime_stack_diag_fail("recovery-continuation-in-slot");
    }
    memory::guard_pages::RuntimeStack staleCopy = runtime->stackLease;
    if (!release_runtime_stack(runtime)) runtime_stack_diag_fail("release-refused");
    gxos_native_set_fault_recovery(0, 0);
    // A second release of the same lease, and entry with it, are refused.
    if (memory::guard_pages::runtime_stack_release(&staleCopy, 0u)) runtime_stack_diag_fail("double-release");
    if (memory::guard_pages::runtime_stack_enter(&staleCopy) != 0u) runtime_stack_diag_fail("stale-enter");
    return result;
}

// CPU7D4: bounded wait for one PIT tick with interrupts enabled. Returns the
// tick delta (0 when none arrived within the bound).
static uint64_t runtime_stack_diag_timer_progress() {
    const uint64_t start = pit::ticks();
    for (uint32_t spin = 0; spin < 400000000u; ++spin) {
        const uint64_t now = pit::ticks();
        if (now != start) return now - start;
        asm volatile("pause");
    }
    return 0u;
}

void run_runtime_stack_diagnostic() {
    const uint32_t mode = GXOS_ENABLE_RUNTIME_STACK_DIAGNOSTIC;
    serial::puts("[CPU7D3-DIAG] start mode=0x"); serial::put_hex32(mode);
    serial::puts(" cpus=bsp-only\n");
    if (!memory::guard_pages::active()) runtime_stack_diag_fail("fixed-guards-inactive");

    if (mode == 5u) {
        // The slot planner was made to fail at boot (amd64_kernel_guard_pages.cpp).
        // A launch must be refused; the boot and desktop continue.
        Runtime runtime{};
        runtime_stack_diag_prepare(&runtime);
        const bool acquired = acquire_runtime_stack(&runtime);
        serial::puts("[CPU7D4-DIAG] plan-failure acquire=");
        serial::puts(acquired ? "GRANTED" : "refused");
        serial::puts(" mode=0x"); serial::put_hex32(static_cast<uint32_t>(runtime.stackLease.mode));
        serial::puts(" stack=0x"); serial::put_hex64(reinterpret_cast<uintptr_t>(runtime.stack));
        serial::putc('\n');
        if (acquired || runtime.stack != nullptr ||
            runtime.stackLease.mode != memory::guard_pages::RuntimeStackMode::Refused) {
            runtime_stack_diag_fail("plan-failure-not-refused");
        }
        serial::puts("[CPU7D4-DIAG] plan-failure=refused boot=continues\n");
        return;
    }

    if (mode == 4u) {
        uint64_t original = 0;
        asm volatile("pushfq; popq %0" : "=r"(original));
        if ((original & kFlagsIf) == 0u) runtime_stack_diag_fail("if-matrix-caller-if0");
        struct Case { const char* label; uint64_t flags; bool fault; };
        const Case cases[] = {
            {"if1-normal", kFlagsIf, false},
            {"if1-ud2-recovery", kFlagsIf, true},
            {"if0-normal", 0u, false},
            {"if0-ud2-recovery", 0u, true},
            {"df1-if0-normal", kFlagsDf, false},
            {"df1-if0-ud2-recovery", kFlagsDf, true},
        };
        uint32_t passed = 0;
        for (const Case& c : cases) {
            Runtime runtime{};
            const uint64_t ticksBefore = pit::ticks();
            const gx_result r = runtime_stack_diag_run(&runtime,
                c.fault ? &gxos_cpu7d4_flags_ud2_entry : &gxos_cpu7d4_flags_entry, c.label, c.flags);
            const uint64_t ticksDuring = pit::ticks() - ticksBefore;
            uint64_t now = 0;
            asm volatile("pushfq; popq %0" : "=r"(now));
            if (c.fault) {
                if (r != GX_ERROR_FAILED || !runtime.faulted || runtime.faultVector != 6u) {
                    runtime_stack_diag_fail("if-matrix-recovery");
                }
            } else if (r != GX_OK || runtime.faulted) {
                runtime_stack_diag_fail("if-matrix-normal");
            }
            // The application ran with the forced IF/DF and the trampoline
            // returned with them on both paths; the caller's own IF is back.
            if ((gxos_cpu7d4_flags_inside & (kFlagsIf | kFlagsDf)) != c.flags) runtime_stack_diag_fail("if-matrix-app-flags");
            if ((gxos_cpu7d4_flags_after & (kFlagsIf | kFlagsDf)) != c.flags) runtime_stack_diag_fail("if-matrix-return-flags");
            if ((now & (kFlagsIf | kFlagsDf)) != (original & (kFlagsIf | kFlagsDf))) runtime_stack_diag_fail("if-matrix-caller-flags");
            uint64_t progress = 0;
            if (c.flags & kFlagsIf) {
                progress = runtime_stack_diag_timer_progress();
                if (progress == 0u) runtime_stack_diag_fail("if-matrix-no-timer-progress");
            }
            serial::puts("[CPU7D4-DIAG] if-matrix case="); serial::puts(c.label);
            serial::puts(" result=passed ticks-during=0x"); serial::put_hex64(ticksDuring);
            serial::puts(" timer-progress=");
            if (c.flags & kFlagsIf) { serial::puts("0x"); serial::put_hex64(progress); }
            else serial::puts("not-required");
            serial::putc('\n');
            ++passed;
        }
        const uint64_t finalProgress = runtime_stack_diag_timer_progress();
        if (finalProgress == 0u) runtime_stack_diag_fail("if-matrix-final-timer-progress");
        serial::puts("[CPU7D4-DIAG] if-matrix=passed cases=0x"); serial::put_hex32(passed);
        serial::puts(" caller-if=restored timer=progressing\n");
        return;
    }

    if (mode == 1u) {
        uint64_t peak[4] = {};
        for (uint32_t cycle = 0; cycle < 4u; ++cycle) {
            Runtime runtime{};
            const bool faultCase = cycle == 2u;
            const gx_result r = runtime_stack_diag_run(&runtime,
                faultCase ? &gxos_cpu7d3_ud2_entry : &gxos_cpu7d3_probe_entry,
                faultCase ? "ordinary-ud2-recovery" : "normal");
            peak[cycle] = runtime.stackLease.peakBytes;
            if (faultCase) {
                if (r != GX_ERROR_FAILED || !runtime.faulted || runtime.faultVector != 6u) {
                    runtime_stack_diag_fail("ordinary-recovery");
                }
            } else if (r != GX_OK || runtime.faulted || peak[cycle] < 24u * 4096u) {
                runtime_stack_diag_fail("normal-run");
            }
        }
        serial::puts("[CPU7D3-DIAG] runtime-stack-lifecycle=passed cycles=0x4 recovered-faults=0x1");
        serial::puts(" peak-bytes=0x"); serial::put_hex64(peak[0]);
        serial::puts(" reuse=sequential\n");
        return;
    }

    Runtime runtime{};
    runtime_stack_diag_prepare(&runtime);
    if (!acquire_runtime_stack(&runtime) ||
        runtime.stackLease.mode != memory::guard_pages::RuntimeStackMode::Guarded) {
        runtime_stack_diag_fail("acquire");
    }
    const uint64_t top = memory::guard_pages::runtime_stack_enter(&runtime.stackLease);
    if (top == 0u) runtime_stack_diag_fail("enter");
    runtime.entry = mode == 2u ? &gxos_cpu7d3_push_until_fault : &gxos_cpu7d3_read_guard_entry;
    gxos_cpu7d3_read_target = runtime.stackLease.guardBase + 0x800u;
    serial::puts("[CPU7D3-DIAG] armed case=");
    serial::puts(mode == 2u ? "runtime-overflow" : "runtime-guard-read");
    serial::puts(" runtime=0x"); serial::put_hex64(s_runtimeSequence);
    serial::puts(" stack-bottom=0x"); serial::put_hex64(runtime.stackLease.stackBase);
    serial::puts(" guard=0x"); serial::put_hex64(runtime.stackLease.guardBase);
    serial::puts("..0x"); serial::put_hex64(runtime.stackLease.guardEnd);
    if (mode != 2u) { serial::puts(" target=0x"); serial::put_hex64(gxos_cpu7d3_read_target); }
    serial::puts(" recovery=armed expect=");
    serial::puts(mode == 2u ? "pf-then-df-ist3" : "classified-pf-no-recovery");
    serial::putc('\n');
    s_activeRuntime = &runtime;
    (void)gxos_native_call_on_stack(runtime.entry, &runtime.context, reinterpret_cast<uint8_t*>(top));
    s_activeRuntime = nullptr;
    runtime_stack_diag_fail("guard-hit-returned");
}
#endif

bool launch(const char* appName) {
    if (s_launchInProgress) return false;
    if (!s_discovered) discover();
    Package* package = find_package(appName);
    if (!package) {
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
        log_security_reject("package-not-authorized-or-not-discovered");
#endif
        return false;
    }
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
    if (!package_source_unchanged(package) || !verify_current_manifest(package)) {
        log_security_reject("package-source-or-manifest-rejected-at-launch");
        return false;
    }
#endif
    s_launchInProgress = true;
    const bool result = run_package(package);
    s_launchInProgress = false;
    return result;
}

// Kernel slide base for audio DMA translation (see audio_virt_to_phys).
// Wired from BootInfo alongside nic/virtio/mmio.
void audio_set_kernel_physical_base(uint64_t physicalBase) {
    if (physicalBase != 0) s_audioPhysBase = physicalBase;
}

// Kernel main-loop audio pump (MC6, always available): keeps mixer voice
// lifetimes real-time and the DMA ring refilled (or decaying to silence)
// when no application task pump is running. Safe to call when the backend
// was never initialized (pump drains the idle mixer and returns).
void app_audio_pump() {
    app_audio::backend_instance().pump();
}

#if defined(GXOS_AUDIO_BOOT_SELFTEST)
void app_audio_boot_selftest() {
    serial::puts("[APP-AUDIO] boot self-test start (GXOS_AUDIO_BOOT_SELFTEST)\n");
    report_audio_controller();
    if (!ensure_audio_backend()) {
        serial::puts("[APP-AUDIO] boot self-test SKIP: no usable HDA backend\n");
        return;
    }
    app_audio::Backend& backend = app_audio::backend_instance();
    app_audio::Backend::SelfTestReport report;
    const bool pass = backend.self_test(true, &report);
    backend.report_status();
    if (pass) backend.reset_stream_silence();
    serial::puts(pass ? "[APP-AUDIO] boot self-test PASS\n"
                      : "[APP-AUDIO] boot self-test FAIL\n");
}

// App-level proof (MC6, proof builds only): run the REAL AudioBeep sample
// package (manifest grants audio.output) and a permission-denied twin
// (same ELF bytes, manifest without audio.output) through the production
// launch + play_pcm + DMA path. AudioBeep synthesizes two overlapping
// beeps and exits on its own; the twin must stay silent with explicit
// permission-denied results. Results are reported over serial; the
// backend status line distinguishes hardware rendering ("hda-...") from
// mixer-only degrade ("none").
void app_audio_app_proof() {
    serial::puts("[APP-AUDIO] app proof start\n");
    const bool beep = launch("com.guidexos.audiobeep");
    serial::puts("[APP-AUDIO] app proof audiobeep launch=");
    serial::puts(beep ? "PASS\n" : "FAIL(package missing or app error)\n");
    app_audio::backend_instance().report_status();
    const bool denied = launch("com.guidexos.audiobeep.denied");
    serial::puts("[APP-AUDIO] app proof denied-twin launch=");
    serial::puts(denied ? "PASS(app exited silently as designed)\n"
                        : "FAIL(package missing or app error)\n");
    app_audio::backend_instance().report_status();
#if defined(GXOS_AUDIO_MC_PROOF)
    // Missile Command (MC5 integration, unchanged): needs Escape to exit,
    // which the proof harness injects via the QEMU monitor. Without input
    // the game still plays its startup Alarm and ambient combat sounds.
    // Separate flag so the canonical fast proof (beep + denied) stays
    // non-interactive.
    serial::puts("[APP-AUDIO] app proof missilecommand launch begin\n");
    const bool mc = launch("com.guidexos.missilecommand");
    serial::puts("[APP-AUDIO] app proof missilecommand launch=");
    serial::puts(mc ? "PASS(app exited)\n" : "FAIL(package missing or app error)\n");
    app_audio::backend_instance().report_status();
#endif
    serial::puts("[APP-AUDIO] app proof done\n");
}
#endif

#else

void log_apps_lifecycle_checkpoint(AppsLifecycleCheckpoint, bool, bool, uint32_t) {}
void discover() {}
bool launch(const char*) { return false; }
bool is_available(const char*) { return false; }
const PackageInfo* lookup_package(const char*) { return nullptr; }
const PackageInfo* registered_package(const char*) { return nullptr; }
uint32_t package_count() { return 0; }
const PackageInfo* package_at(uint32_t) { return nullptr; }
void app_audio_pump() {}
void audio_set_kernel_physical_base(uint64_t) {}

#endif

} // namespace native_elf
} // namespace kernel
