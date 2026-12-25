#include "include/kernel/native_elf_baremetal.h"
#include "include/kernel/native_elf_fault.h"

#include "include/kernel/arch.h"
#include "include/kernel/desktop.h"
#include "include/kernel/framebuffer.h"
#include "include/kernel/input_manager.h"
#include "include/kernel/interrupts.h"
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
#include "include/kernel/native_scheduler.h"
#include "include/kernel/native_elf_layout.h"

#include "bitmap_font.h"
#include "sdk/include/guidexos/abi.h"
#include "sdk/include/guidexos/app.h"
#include "include/kernel/native_elf_security_policy.h"
#include "include/kernel/authentication.h"
#include "include/kernel/managed_execution.h"
#include "include/kernel/native_app_recovery.h"
#include "include/kernel/application_recovery_view.h"
#include "include/kernel/native_app_health.h"
#if (defined(GXOS_SECURITY3H_HEALTH_DIAGNOSTIC) || defined(GXOS_SECURITY3H2_RECOVERY_DIAGNOSTIC)) && !defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
#include "include/kernel/native_app_health.h"
#define GXOS_HEALTH_FIXTURE_ACTIVE 1
#endif
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
#include <psa/crypto.h>
#endif

namespace kernel {
namespace native_elf {

#if defined(ARCH_AMD64)

static const uint32_t kPageSize = 0x1000u;
// The development App Model inventory contains nine Native ELF packages.
// Keep discovery large enough to include the timer-preemption pilot while
// retaining a fixed, bounded package table. Public preview still applies its
// separate single-PacMan inventory restriction below.
static const uint32_t kMaxPackages = 9u;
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
static native_app_health::Runtime s_health;
#if defined(GXOS_HEALTH_FIXTURE_ACTIVE)
static bool health_fixture(const char* id) {
    const char expected[] = "com.guidexos.health-fixture";
    if (!id) return false;
    unsigned n = 0;
    while (expected[n] && id[n] == expected[n]) ++n;
    return expected[n] == 0 && id[n] == 0;
}
#endif
static native_app_health::Clock health_clock() {
    return {pit::ticks(), pit::heartbeat_seen()};
}
static bool diagnostic_health_fixture(const char* id) {
#if defined(GXOS_HEALTH_FIXTURE_ACTIVE)
    return health_fixture(id);
#else
    (void)id;
    return false;
#endif
}

enum class NativeAbiOperation : uint32_t {
    None = 0,
    GetTicks,
    ReadResource,
    CreateWindow,
    PresentFrame,
    PollEvent,
    CloseWindow,
    RequestExit,
    Yield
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
        record_pilot_desktop_input();
        queue_mouse_event(x, y, GX_MOUSE_BUTTON_NONE, GX_MOUSE_ACTION_MOVE, 0);
    }

    void onMouseDown(int x, int y, uint8_t button) override {
        record_pilot_desktop_input();
        queue_mouse_event(x, y, mouse_button_for_abi(button), GX_MOUSE_ACTION_DOWN, 0);
    }

    void onMouseUp(int x, int y, uint8_t button) override {
        record_pilot_desktop_input();
        queue_mouse_event(x, y, mouse_button_for_abi(button), GX_MOUSE_ACTION_UP, 0);
    }

    void onMouseWheel(int x, int y, int wheelDelta) override {
        record_pilot_desktop_input();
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
    void record_pilot_desktop_input();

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
    uint8_t* image;
    uint8_t* imageAllocation;
    uint64_t imageBytes;
    gx_result (GX_CALL *entry)(gx_app_context*);
    uint8_t* stack;
    uintptr_t executionStackLow;
    uintptr_t executionStackTop;
    native_scheduler::Handle schedulerHandle;
    managed_execution::Handle executionHandle;
    bool schedulerManaged;
    bool preemptionPilot;
    bool preemptionPilotActive;
    bool preemptionPilotStarted;
    bool preemptionPilotEnded;
    bool preemptionPilotEligible;
#if defined(GXOS_SECURITY3G_TIMER_PREEMPTION_GUEST_PROOF)
    bool preemptionPilotAwaitingWorkloadStart;
    bool preemptionPilotStartCaptured;
    uint64_t preemptionPilotStartPitTicks;
    uint64_t preemptionPilotEndPitTicks;
    uint64_t preemptionPilotStartIrq0Dispatches;
    uint64_t preemptionPilotEndIrq0Dispatches;
    bool preemptionPilotStartIfEnabled;
    bool preemptionPilotEndIfEnabled;
    uint8_t preemptionPilotStartPicMasterMask;
    uint8_t preemptionPilotEndPicMasterMask;
    native_scheduler::PreemptionDiagnosticSnapshot preemptionPilotStartScheduler;
    native_scheduler::PreemptionDiagnosticSnapshot preemptionPilotEndScheduler;
#endif
    bool recoveryEnabled;
#if defined(GXOS_SECURITY3H2_RECOVERY_DIAGNOSTIC)
    unsigned recoveryFixtureStage;
    native_app_recovery::Handle recoveryFixtureHandle;
#endif
    bool entryStarted;
    bool entryReturned;
    bool entryStackVerified;
    bool schedulerFaulted;
    native_scheduler::FaultKind schedulerFaultKind;
    uint32_t schedulerServiceProgressObservations;
    gx_result entryResult;
    uint64_t yieldCount;
    uint64_t preemptionPilotStartYieldCount;
    uint64_t preemptionPilotEndYieldCount;
    uint64_t preemptionPilotStartTimerInterrupts;
    uint64_t preemptionPilotStartDecisions;
    uint64_t preemptionPilotStartRejections;
    uint64_t preemptionPilotStartTimerSwitches;
    uint64_t preemptionPilotStartDeferred;
    uint64_t preemptionPilotStartResumptions;
    uint64_t preemptionPilotStartKernelDispatches;
    uint64_t preemptionPilotStartDesktopPumps;
    uint64_t preemptionPilotStartDesktopInput;
    uint64_t preemptionPilotEndTimerInterrupts;
    uint64_t preemptionPilotEndDecisions;
    uint64_t preemptionPilotEndRejections;
    uint64_t preemptionPilotEndTimerSwitches;
    uint64_t preemptionPilotEndDeferred;
    uint64_t preemptionPilotEndResumptions;
    uint64_t preemptionPilotEndKernelDispatches;
    uint64_t preemptionPilotEndDesktopPumps;
    uint64_t preemptionPilotEndDesktopInput;
    uint64_t preemptionPilotDesktopPumpCount;
    uint64_t preemptionPilotDesktopInputCount;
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
    uint32_t abiPreemptionGuardDepth;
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

static void release_image(Runtime* runtime)
{
    if (!runtime) return;
    delete[] runtime->imageAllocation;
    runtime->imageAllocation = nullptr;
    runtime->image = nullptr;
    runtime->imageBytes = 0u;
}

void NativeWindowOwner::record_frame_guard_failure() {
    if (m_runtime) ++m_runtime->frameGuardFailures;
}

void NativeWindowOwner::record_pilot_desktop_input() {
    if (m_runtime && m_runtime->preemptionPilotActive &&
        m_runtime->preemptionPilotDesktopInputCount != UINT64_MAX) {
        ++m_runtime->preemptionPilotDesktopInputCount;
    }
}

static Package s_packages[kMaxPackages];
static uint32_t s_packageCount = 0;
static char s_manifest[kMaxManifestBytes];
static char s_lifecycleManifestProbe[1024];
static bool s_discovered = false;
static bool s_launchInProgress = false;
static uint64_t s_runtimeSequence = 0;
static uint64_t s_nextLaunchInstanceId = 1u;
static LaunchAttributionV1 s_lastLaunchAttribution{};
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
    case NativeAbiOperation::Yield: return "Yield";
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

static bool enter_native_preemption_guard(Runtime* runtime) {
    if (!runtime || !runtime->schedulerManaged) return false;
    native_scheduler::Runtime& scheduler = native_scheduler::runtime();
    if (!scheduler.isCurrent(runtime->schedulerHandle)) return false;
    if (scheduler.enterNonPreemptible() != native_scheduler::Result::Ok) {
        serial::puts("[NATIVE-ELF-SCHEDULER] preemption guard entry failed; kernel halted\n");
        for (;;) arch::halt();
    }
    return true;
}

#if defined(GXOS_SECURITY3G_TIMER_PREEMPTION_GUEST_PROOF)
static uint64_t preemption_pilot_disable_interrupts() {
    uint64_t flags = 0u;
    asm volatile("pushfq; cli; popq %0" : "=r"(flags) : : "memory", "cc");
    return flags;
}

static void preemption_pilot_restore_interrupts(uint64_t flags) {
    asm volatile("pushq %0; popfq" : : "r"(flags) : "memory", "cc");
}

static void preemption_pilot_capture_start(Runtime* runtime) {
    native_scheduler::Runtime& scheduler = native_scheduler::runtime();
    const uint64_t flags = preemption_pilot_disable_interrupts();
    const native_scheduler::PreemptionStats stats = scheduler.preemptionStats();
    runtime->preemptionPilotStartYieldCount = runtime->yieldCount;
    runtime->preemptionPilotStartTimerInterrupts = stats.timerInterrupts;
    runtime->preemptionPilotStartDecisions = stats.preemptionDecisions;
    runtime->preemptionPilotStartRejections = stats.eligibilityRejections;
    runtime->preemptionPilotStartTimerSwitches = stats.preemptiveSwitches;
    runtime->preemptionPilotStartDeferred = stats.deferredPreemptions;
    runtime->preemptionPilotStartResumptions = stats.applicationResumptions;
    runtime->preemptionPilotStartKernelDispatches =
        scheduler.trustedKernelDispatchCount();
    runtime->preemptionPilotStartDesktopPumps =
        runtime->preemptionPilotDesktopPumpCount;
    runtime->preemptionPilotStartDesktopInput =
        runtime->preemptionPilotDesktopInputCount;
    runtime->preemptionPilotStartPitTicks = pit::ticks();
    runtime->preemptionPilotStartIrq0Dispatches =
        interrupts::irq_dispatch_count(0u);
    runtime->preemptionPilotStartIfEnabled =
        (flags & 0x200u) != 0u;
    runtime->preemptionPilotStartPicMasterMask =
        interrupts::pic_master_mask_state();
    runtime->preemptionPilotStartScheduler =
        scheduler.preemptionDiagnosticSnapshot();
    runtime->preemptionPilotStartCaptured = true;
    runtime->preemptionPilotAwaitingWorkloadStart = false;
    preemption_pilot_restore_interrupts(flags);
}

static void preemption_pilot_log_boundary(
    const char* label, uint64_t pitTicks, uint64_t irq0Dispatches,
    uint64_t timerInterrupts, bool ifEnabled, uint8_t picMasterMask,
    const native_scheduler::PreemptionDiagnosticSnapshot& snapshot) {
    serial::puts("[NATIVE-ELF-PREEMPTION-DIAG] ");
    serial::puts(label);
    serial::puts(" pitTicks=0x");
    serial::put_hex64(pitTicks);
    serial::puts(" irq0Dispatches=0x");
    serial::put_hex64(irq0Dispatches);
    serial::puts(" schedulerTimerInterrupts=0x");
    serial::put_hex64(timerInterrupts);
    serial::puts(" RFLAGS.IF=");
    serial::puts(ifEnabled ? "1" : "0");
    serial::puts(" picMasterMask=0x");
    serial::put_hex8(picMasterMask);
    serial::puts(" currentSlot=0x");
    serial::put_hex32(snapshot.currentSlot);
    serial::puts(" state=");
    serial::puts(native_scheduler::stateName(snapshot.currentState));
    serial::puts(" owner=");
    serial::puts(snapshot.currentOwnerKind ==
        native_scheduler::OwnerKind::NativeElfApplication ? "NativeElf" : "TrustedKernel");
    serial::puts(" eligible=");
    serial::puts(snapshot.preemptionEligible ? "yes" : "no");
    serial::puts(" preemptionDisableDepth=0x");
    serial::put_hex32(snapshot.preemptionDisableDepth);
    serial::puts(" transition=");
    serial::puts(snapshot.transition ? "yes" : "no");
    serial::puts(" dispatching=");
    serial::puts(snapshot.dispatching ? "yes" : "no");
    serial::puts(" pending=");
    serial::puts(snapshot.preemptionPending ? "yes\n" : "no\n");
}
#endif

static void leave_native_preemption_guard(Runtime* runtime, bool active) {
    if (!active || !runtime) return;
    if (native_scheduler::runtime().leaveNonPreemptible() !=
        native_scheduler::Result::Ok) {
        serial::puts("[NATIVE-ELF-SCHEDULER] preemption guard exit failed; kernel halted\n");
        for (;;) arch::halt();
    }
#if defined(GXOS_SECURITY3G_TIMER_PREEMPTION_GUEST_PROOF)
    if (runtime->preemptionPilot && runtime->preemptionPilotActive &&
        runtime->preemptionPilotAwaitingWorkloadStart) {
        preemption_pilot_capture_start(runtime);
    }
#endif
}

class ScopedNativePreemptionDisable {
public:
    explicit ScopedNativePreemptionDisable(Runtime* runtime)
        : m_runtime(runtime), m_active(enter_native_preemption_guard(runtime)) {}
    ~ScopedNativePreemptionDisable() {
        leave_native_preemption_guard(m_runtime, m_active);
    }
    ScopedNativePreemptionDisable(const ScopedNativePreemptionDisable&) = delete;
    ScopedNativePreemptionDisable& operator=(const ScopedNativePreemptionDisable&) = delete;
private:
    Runtime* m_runtime;
    bool m_active;
};

static void abi_begin(Runtime* runtime, NativeAbiOperation operation) {
    if (!runtime) return;
    if (enter_native_preemption_guard(runtime)) ++runtime->abiPreemptionGuardDepth;
    runtime->currentAbiOperation = operation;
    ++runtime->abiCallCount;
}

static void abi_complete(Runtime* runtime, NativeAbiOperation operation) {
    if (!runtime) return;
    runtime->lastCompletedAbiOperation = operation;
    runtime->currentAbiOperation = NativeAbiOperation::None;
    // The callback has finished mutating kernel-owned state. If a timer tick
    // arrived inside it, the outermost leave resumes the deferred scheduler
    // request from this safe call boundary.
    const bool guardActive = runtime->abiPreemptionGuardDepth != 0u;
    if (guardActive) --runtime->abiPreemptionGuardDepth;
    leave_native_preemption_guard(runtime, guardActive);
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

static bool read_at(const char* path, uint64_t offset, void* buffer, uint32_t length, uint32_t* outRead) {
    if (outRead) *outRead = 0;
    if (!path || !buffer || length == 0) return false;
    const uint8_t handle = vfs::open(path, vfs::OPEN_READ);
    if (handle == 0xFF) return false;
    bool okay = vfs::seek(handle, static_cast<int64_t>(offset), vfs::SEEK_SET) == vfs::VFS_OK;
    uint32_t total = 0;
    while (okay && total < length) {
        const int32_t amount = vfs::read(handle, static_cast<uint8_t*>(buffer) + total, length - total);
        if (amount <= 0) break;
        total += static_cast<uint32_t>(amount);
    }
    vfs::close(handle);
    if (outRead) *outRead = total;
    return okay && total == length;
}

static bool read_file_exact(const char* path, void* buffer, uint32_t length) {
    uint32_t amount = 0;
    return read_at(path, 0, buffer, length, &amount) && amount == length;
}

#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
static bool s_sha256Initialized = false;
static bool s_sha256InitializationFailed = false;
static bool s_sourceRejectReported = false;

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
#endif

static void copy_policy_text(char* output, uint32_t capacity, const char* input) {
    if (!output || capacity == 0u) return;
    uint32_t index = 0u;
    if (input) {
        while (index + 1u < capacity && input[index]) {
            output[index] = input[index];
            ++index;
        }
    }
    output[index] = '\0';
}

static application_policy::ApplicationIdentityV1 policy_identity(
    const Package* package, const uint8_t* digest, bool digestAvailable) {
    application_policy::ApplicationIdentityV1 identity{};
    identity.version = application_policy::kApplicationIdentityVersion;
    identity.publisher.version = application_policy::kPublisherIdentityVersion;
    identity.publisher.signatureStatus =
        application_policy::SignatureStatus::VerificationUnavailable;
    identity.publisher.revocationStatus = application_policy::RevocationStatus::Unknown;
    if (package) {
        copy_policy_text(identity.appId, sizeof(identity.appId), package->id);
        copy_policy_text(identity.architecture, sizeof(identity.architecture), package->architecture);
    }
    // Native ELF currently has no package-version field or signature verifier.
    identity.packageVersion[0] = '\0';
    if (digest && digestAvailable) {
        identity.hasExecutableDigest = 1u;
        for (uint32_t i = 0u; i < 32u; ++i) identity.executableSha256[i] = digest[i];
    }
    return identity;
}

static application_policy::EvaluationResultV1 evaluate_launch_policy(
    const Package* package, const uint8_t* digest, bool digestAvailable,
    bool releaseProfileRejected) {
    application_policy::EvaluationInputV1 input{};
    input.version = application_policy::kEvaluationInputVersion;
    input.mandatoryReleaseRejected = releaseProfileRejected ? 1u : 0u;
    input.trust = application_policy::TrustClassification::UnknownOrUnverifiable;
    // No local trust catalog is active in SECURITY3C. Preserve existing
    // development behavior for unsigned and unverified Native ELF packages.
    input.administratorLocalRule = application_policy::RuleEffect::None;
    input.unknownApplicationRule = application_policy::RuleEffect::None;
    if (input.administratorLocalRule == application_policy::RuleEffect::RequireAdministrator ||
        input.unknownApplicationRule == application_policy::RuleEffect::RequireAdministrator) {
        input.administratorAuthorized = authentication::runtime().authorizeCurrent(
            authorization::Operation::ApplicationLaunchRestricted).allowed() ? 1u : 0u;
    }

    const application_policy::EvaluationResultV1 decision =
        application_policy::evaluate(policy_identity(package, digest, digestAvailable), input);
    s_lastLaunchAttribution.policyResult = decision.result;
    if (!decision.allowed()) s_lastLaunchAttribution.state = LaunchLifecycleState::Rejected;
    serial::puts("[APP-POLICY] appId=");
    serial::puts(package ? package->id : "(invalid)");
    serial::puts(" result=");
    serial::puts(application_policy::resultName(decision.result));
    serial::puts(" launchAllowed=");
    serial::puts(decision.allowed() ? "yes" : "no");
    serial::puts(" publisherVerified=");
    serial::puts(decision.publisherCryptographicallyVerified ? "yes" : "no");
    serial::putc('\n');
    return decision;
}

static bool begin_launch_attribution(const Package* package) {
    if (!package || s_nextLaunchInstanceId == 0u) return false;
    LaunchAttributionV1 attribution{};
    attribution.version = 1u;
    attribution.state = LaunchLifecycleState::Preparing;
    attribution.ownerKind = LaunchOwnerKind::InvalidOrUnavailable;
    attribution.hasIndependentProcessId = 0u;
    attribution.launchInstanceId = s_nextLaunchInstanceId;
    s_nextLaunchInstanceId = s_nextLaunchInstanceId == UINT64_MAX
        ? 0u : s_nextLaunchInstanceId + 1u;
    attribution.userId = identity::kInvalidUserId;
    attribution.policyResult = application_policy::PolicyResult::UnknownTrust;
    copy_policy_text(attribution.appId, sizeof(attribution.appId), package->id);

    authentication::ExecutionAuthorityV1 authority{};
    const authentication::Result query =
        authentication::runtime().queryExecutionAuthority(&authority);
    if (query == authentication::Result::Ok) {
        switch (authority.kind) {
            case authentication::ExecutionAuthorityKind::AuthenticatedAdministrator:
                attribution.ownerKind = LaunchOwnerKind::AuthenticatedAdministrator;
                attribution.userId = authority.userId;
                attribution.sessionGeneration = authority.sessionGeneration;
                break;
            case authentication::ExecutionAuthorityKind::AuthenticatedStandardUser:
                attribution.ownerKind = LaunchOwnerKind::AuthenticatedStandardUser;
                attribution.userId = authority.userId;
                attribution.sessionGeneration = authority.sessionGeneration;
                break;
            case authentication::ExecutionAuthorityKind::InteractiveUnassigned:
                attribution.ownerKind = LaunchOwnerKind::InteractiveUnassigned;
                break;
            case authentication::ExecutionAuthorityKind::Invalidated:
            case authentication::ExecutionAuthorityKind::Unavailable:
            default:
                attribution.ownerKind = LaunchOwnerKind::InvalidOrUnavailable;
                break;
        }
    }
    s_lastLaunchAttribution = attribution;
    return true;
}

static const char* launch_owner_name(LaunchOwnerKind owner)
{
    switch (owner) {
        case LaunchOwnerKind::TrustedKernelSystem: return "system";
        case LaunchOwnerKind::AuthenticatedAdministrator: return "administrator";
        case LaunchOwnerKind::AuthenticatedStandardUser: return "standard-user";
        case LaunchOwnerKind::InteractiveUnassigned: return "unassigned";
        case LaunchOwnerKind::InvalidOrUnavailable: return "unavailable";
        default: return "invalid";
    }
}

#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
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
#endif
    s_manifest[count] = '\0';
    char kind[32];
    char runtime[32];
    char architecture[32];
    package->startMenuVisible = true;
    package->executionModel = ExecutionModel::Synchronous;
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
    char executionModel[48];
    if (json_string(s_manifest, "\"executionModel\"", executionModel,
                    sizeof(executionModel))) {
        if (text_equal(executionModel, "cooperative-scheduler-v1")) {
            package->executionModel = ExecutionModel::CooperativeSchedulerV1;
        } else if (text_equal(executionModel, "timer-preemption-pilot-v1") &&
                   text_equal(package->id, "com.guidexos.schedulerpreemptionpilot")) {
            package->executionModel = ExecutionModel::TimerPreemptionPilotV1;
        } else {
            return false;
        }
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

static uint32_t read_u32(const uint8_t* bytes) {
    return static_cast<uint32_t>(bytes[0]) |
        (static_cast<uint32_t>(bytes[1]) << 8u) |
        (static_cast<uint32_t>(bytes[2]) << 16u) |
        (static_cast<uint32_t>(bytes[3]) << 24u);
}

static uint64_t read_u64(const uint8_t* bytes) {
    uint64_t value = 0;
    for (uint32_t byte = 0; byte < sizeof(uint64_t); ++byte) {
        value |= static_cast<uint64_t>(bytes[byte]) << (byte * 8u);
    }
    return value;
}

static void write_u32(uint8_t* bytes, uint32_t value) {
    for (uint32_t byte = 0; byte < sizeof(uint32_t); ++byte) {
        bytes[byte] = static_cast<uint8_t>(value >> (byte * 8u));
    }
}

static void write_u64(uint8_t* bytes, uint64_t value) {
    for (uint32_t byte = 0; byte < sizeof(uint64_t); ++byte) {
        bytes[byte] = static_cast<uint8_t>(value >> (byte * 8u));
    }
}

static bool opcode_has_modrm(uint8_t opcode) {
    switch (opcode) {
        case 0x00u: case 0x01u: case 0x02u: case 0x03u:
        case 0x08u: case 0x09u: case 0x0Au: case 0x0Bu:
        case 0x10u: case 0x11u: case 0x12u: case 0x13u:
        case 0x18u: case 0x19u: case 0x1Au: case 0x1Bu:
        case 0x20u: case 0x21u: case 0x22u: case 0x23u:
        case 0x28u: case 0x29u: case 0x2Au: case 0x2Bu:
        case 0x30u: case 0x31u: case 0x32u: case 0x33u:
        case 0x38u: case 0x39u: case 0x3Au: case 0x3Bu:
        case 0x62u: case 0x63u: case 0x69u: case 0x6Bu:
        case 0x80u: case 0x81u: case 0x82u: case 0x83u:
        case 0x84u: case 0x85u: case 0x86u: case 0x87u:
        case 0x88u: case 0x89u: case 0x8Au: case 0x8Bu:
        case 0x8Cu: case 0x8Du: case 0x8Eu: case 0x8Fu:
        case 0xC0u: case 0xC1u: case 0xC6u: case 0xC7u:
        case 0xD0u: case 0xD1u: case 0xD2u: case 0xD3u:
        case 0xD8u: case 0xD9u: case 0xDAu: case 0xDBu:
        case 0xDCu: case 0xDDu: case 0xDEu: case 0xDFu:
        case 0xF6u: case 0xF7u: case 0xFEu: case 0xFFu:
            return true;
        default:
            return false;
    }
}

static bool two_byte_opcode_has_modrm(uint8_t opcode) {
    if ((opcode >= 0x10u && opcode <= 0x17u) ||
        (opcode >= 0x28u && opcode <= 0x2Fu) ||
        (opcode >= 0x40u && opcode <= 0x4Fu) ||
        (opcode >= 0x50u && opcode <= 0x6Fu) ||
        (opcode >= 0x70u && opcode <= 0x7Fu) ||
        (opcode >= 0x90u && opcode <= 0x9Fu)) return true;
    switch (opcode) {
        case 0xA3u: case 0xA4u: case 0xA5u: case 0xABu: case 0xAFu:
        case 0xB0u: case 0xB1u: case 0xB3u: case 0xB6u: case 0xB7u:
        case 0xBAu: case 0xBBu: case 0xBCu: case 0xBDu: case 0xBEu: case 0xBFu:
        case 0xC0u: case 0xC1u: case 0xC7u:
        case 0xD0u: case 0xD1u: case 0xD2u: case 0xD3u:
        case 0xE6u: case 0xE7u:
            return true;
        default:
            return false;
    }
}

static bool absolute_disp32_offset(const uint8_t* bytes, uint64_t offset, uint64_t end,
                                   uint64_t* displacementOffset) {
    uint64_t cursor = offset;
    uint32_t prefixCount = 0;
    while (cursor < end && prefixCount < 6u) {
        const uint8_t prefix = bytes[cursor];
        if (prefix == 0xF0u || prefix == 0xF2u || prefix == 0xF3u ||
            prefix == 0x2Eu || prefix == 0x36u || prefix == 0x3Eu ||
            prefix == 0x26u || prefix == 0x64u || prefix == 0x65u ||
            prefix == 0x66u || prefix == 0x67u ||
            (prefix >= 0x40u && prefix <= 0x4Fu)) {
            ++cursor;
            ++prefixCount;
            continue;
        }
        break;
    }
    if (cursor >= end) return false;

    const uint8_t opcode = bytes[cursor++];
    if (opcode == 0x0Fu) {
        if (cursor >= end) return false;
        const uint8_t extended = bytes[cursor++];
        if (extended == 0x38u || extended == 0x3Au) {
            if (cursor >= end) return false;
            ++cursor;
        } else if (!two_byte_opcode_has_modrm(extended)) {
            return false;
        }
    } else if (!opcode_has_modrm(opcode)) {
        return false;
    }

    if (cursor + 6u > end) return false;
    const uint8_t modrm = bytes[cursor];
    // A mod=00, r/m=100 ModRM selects a SIB byte.  Base=101 means the
    // following disp32 is absolute; the index may be none (0x25) or an
    // indexed jump-table form such as 0xC5 ([rax*8 + disp32]).
    if ((modrm & 0xC7u) != 0x04u || (bytes[cursor + 1u] & 0x07u) != 0x05u) return false;
    *displacementOffset = cursor + 2u;
    return true;
}

static bool rebase_absolute_disp32(Runtime* runtime, uint64_t minimum, uint64_t maximum,
                                   uint64_t delta, uint64_t displacementOffset) {
    const uint64_t value = read_u32(runtime->image + displacementOffset);
    if (value < minimum || value >= maximum || value + delta > 0xFFFFFFFFull) return false;
    write_u32(runtime->image + displacementOffset, static_cast<uint32_t>(value + delta));
    return true;
}

static uint64_t rebase_static_absolute_words(Runtime* runtime, uint64_t minimum, uint64_t maximum,
                                              uint64_t executableMinimum, uint64_t executableMaximum,
                                              uint64_t writableMinimum, uint64_t writableMaximum,
                                              uint64_t readOnlyMinimum, uint64_t readOnlyMaximum) {
    // The production package is intentionally static ET_EXEC and has no
    // dynamic relocation table.  Its small-model x86-64 code uses three
    // forms of absolute address: aligned data pointers, movabs imm64 values,
    // and SIB disp32 fields.  Rebase only those instruction encodings and
    // aligned data words; RIP-relative code remains valid under one delta.
    const uint64_t delta = reinterpret_cast<uintptr_t>(runtime->image) - minimum;
    uint64_t count = 0;
    const uint64_t executableStart = executableMinimum - minimum;
    const uint64_t executableEnd = executableMaximum - minimum;

    // REX.W + MOV r64, imm64 (48..4F B8..BF imm64).  The immediate begins at
    // an intentionally unaligned offset in several gx_main call sites.
    for (uint64_t offset = executableStart; offset + 10u <= executableEnd; ++offset) {
        const uint8_t rex = runtime->image[offset];
        const uint8_t opcode = runtime->image[offset + 1u];
        if ((rex & 0xF8u) != 0x48u || opcode < 0xB8u || opcode > 0xBFu) continue;
        const uint64_t value = read_u64(runtime->image + offset + 2u);
        if (value < minimum || value >= maximum) continue;
        write_u64(runtime->image + offset + 2u, value + delta);
        ++count;
    }

    // Absolute disp32 memory operands use a no-base SIB (04/0C/14/... 25)
    // after an optional x86 prefix and opcode.  This covers the static ELF's
    // direct global loads/stores without treating arbitrary instruction words
    // as pointers.
    uint64_t lastDisplacementOffset = ~0ull;
    for (uint64_t offset = executableStart; offset < executableEnd; ++offset) {
        uint64_t displacementOffset = 0;
        if (!absolute_disp32_offset(runtime->image, offset, executableEnd, &displacementOffset)) continue;
        if (displacementOffset == lastDisplacementOffset) continue;
        lastDisplacementOffset = displacementOffset;
        if (rebase_absolute_disp32(runtime, minimum, maximum, delta, displacementOffset)) ++count;
    }

    // Static pointer tables are naturally eight-byte aligned in writable or
    // read-only PT_LOAD data.  Do not scan executable bytes as arbitrary
    // words: large code-model immediates and instruction operands can look
    // like addresses and corrupt otherwise valid instructions.
    if (writableMaximum > writableMinimum) {
        const uint64_t writableStart = writableMinimum - minimum;
        const uint64_t writableEnd = writableMaximum - minimum;
        for (uint64_t offset = writableStart; offset + sizeof(uint64_t) <= writableEnd; offset += sizeof(uint64_t)) {
            const uint64_t value = read_u64(runtime->image + offset);
            if (value < minimum || value >= maximum) continue;
            write_u64(runtime->image + offset, value + delta);
            ++count;
        }
    }
    if (readOnlyMaximum > readOnlyMinimum) {
        const uint64_t readOnlyStart = readOnlyMinimum - minimum;
        const uint64_t readOnlyEnd = readOnlyMaximum - minimum;
        for (uint64_t offset = readOnlyStart; offset + sizeof(uint64_t) <= readOnlyEnd; offset += sizeof(uint64_t)) {
            const uint64_t value = read_u64(runtime->image + offset);
            if (value < minimum || value >= maximum) continue;
            write_u64(runtime->image + offset, value + delta);
            ++count;
        }
    }
    return count;
}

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

static bool read_executable_at(Runtime* runtime, const char* path, uint64_t offset,
                               void* buffer, uint32_t length, uint32_t* outRead = nullptr) {
    if (outRead) *outRead = 0;
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
    if (!runtime || !runtime->verifiedElf || !buffer || length == 0 ||
        offset > runtime->verifiedElfBytes ||
        static_cast<uint64_t>(length) > runtime->verifiedElfBytes - offset) return false;
    const uint8_t* source = runtime->verifiedElf + static_cast<uint32_t>(offset);
    uint8_t* destination = static_cast<uint8_t*>(buffer);
    for (uint32_t i = 0; i < length; ++i) destination[i] = source[i];
    if (outRead) *outRead = length;
    return true;
#else
    (void)runtime;
    return read_at(path, offset, buffer, length, outRead);
#endif
}
static bool load_image(Runtime* runtime) {
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
    if (!read_approved_executable_snapshot(runtime)) return false;
#endif
    char path[256];
    if (!package_path(runtime->package, runtime->package->executable, path, sizeof(path))) return false;
    Elf64Header header;
    if (!read_executable_at(runtime, path, 0, &header, sizeof(header))) {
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

    const uint64_t executableBytes = runtime->package->executableBytes;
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
    uint64_t maximumLoadAlignment = kPageSize;
    uint32_t loadCount = 0;
    bool entryInExecutableSegment = false;
    for (uint16_t i = 0; i < header.phnum; ++i) {
        Elf64ProgramHeader program;
        const uint64_t offset = header.phoff + static_cast<uint64_t>(i) * header.phentsize;
        if (offset > runtime->package->executableBytes || sizeof(program) > runtime->package->executableBytes - offset || !read_executable_at(runtime, path, offset, &program, sizeof(program))) {
            log_runtime(runtime, "load FAIL=program-header-read");
            return false;
        }
        if (program.type != kElfLoad) continue;
        if (program.filesz > program.memsz || program.offset > executableBytes || program.filesz > executableBytes - program.offset ||
            program.vaddr + program.memsz < program.vaddr) {
            log_runtime(runtime, "load FAIL=segment-bounds");
            return false;
        }
        if (!layout::valid_load_segment_alignment(program.align,
                program.offset, program.vaddr)) {
            log_runtime(runtime, "load FAIL=segment-alignment");
            return false;
        }
        if (program.align > maximumLoadAlignment)
            maximumLoadAlignment = program.align;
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
    const uint64_t maximumAllocationBytes = 0xFFFFFFFFull;
    const uint64_t alignmentPadding = maximumLoadAlignment - 1u;
    if (alignmentPadding > maximumAllocationBytes ||
        imageBytes > maximumAllocationBytes - alignmentPadding) {
        log_runtime(runtime, "load FAIL=aligned-image-size-overflow");
        return false;
    }
    const uint32_t allocationBytes = static_cast<uint32_t>(imageBytes + alignmentPadding);
    runtime->imageAllocation = new uint8_t[allocationBytes];
    if (!runtime->imageAllocation) {
        log_runtime(runtime, "load FAIL=kernel-heap-image-allocation");
        return false;
    }
    uintptr_t imageAddress = 0u;
    if (!layout::calculate_runtime_image_address(
            reinterpret_cast<uintptr_t>(runtime->imageAllocation), minimum,
            imageBytes, allocationBytes, maximumLoadAlignment, &imageAddress)) {
        release_image(runtime);
        log_runtime(runtime, "load FAIL=image-alignment-placement");
        return false;
    }
    runtime->image = reinterpret_cast<uint8_t*>(imageAddress);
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
        if (!read_executable_at(runtime, path, offset, &program, sizeof(program)) || program.type != kElfLoad) continue;
        uint64_t copied = 0;
        while (copied < program.filesz) {
            uint32_t chunk = static_cast<uint32_t>(program.filesz - copied);
            if (chunk > kReadChunkBytes) chunk = kReadChunkBytes;
            uint32_t amount = 0;
            if (!read_executable_at(runtime, path, program.offset + copied,
                         runtime->image + (program.vaddr - minimum) + copied, chunk, &amount) || amount != chunk) {
                log_runtime(runtime, "load FAIL=segment-copy");
                return false;
            }
            copied += chunk;
        }
    }

    const uint64_t rebasedWords = rebase_static_absolute_words(runtime, minimum, maximum,
        executableMinimum, executableMaximum, writableMinimum, writableMaximum,
        readOnlyMinimum, readOnlyMaximum);

    serial::puts("[NATIVE-ELF] runtime="); serial::put_hex64(s_runtimeSequence);
    serial::puts(" load PASS format=ELF64 machine=amd64 segments=0x"); serial::put_hex32(loadCount);
    serial::puts(" source="); serial::puts(path);
    serial::puts(" imageBytes=0x"); serial::put_hex64(imageBytes);
    serial::puts(" minVaddr=0x"); serial::put_hex64(minimum);
    serial::puts(" maxVaddr=0x"); serial::put_hex64(maximum);
    serial::puts(" relocatedBase=0x"); serial::put_hex64(reinterpret_cast<uintptr_t>(runtime->image));
    serial::puts(" loadBiasAlignment=0x"); serial::put_hex64(maximumLoadAlignment);
    serial::puts(" rebasedAbsoluteWords=0x"); serial::put_hex64(rebasedWords);
    serial::puts(" entry=0x"); serial::put_hex64(reinterpret_cast<uintptr_t>(runtime->image + (header.entry - minimum)));
    serial::puts(" stack=app-owned\n");
    log_breadcrumb(runtime, "02 ELF_VALIDATED");
    return true;
}

static Runtime* runtime_from(gx_app_context* context) {
    return context ? static_cast<Runtime*>(context->userData) : nullptr;
}

static Runtime* recovery_caller(gx_app_context* context) {
    Runtime* r = runtime_from(context);
    return r && r == s_activeRuntime && r->schedulerManaged &&
        native_scheduler::runtime().isCurrent(r->schedulerHandle) ? r : nullptr;
}
static gx_result GX_CALL host_recovery_enable(gx_app_context* context, uint32_t version) {
    Runtime* r = recovery_caller(context);
    if (!r || version != GX_RECOVERY_VERSION) return GX_ERROR_UNSUPPORTED;
    ScopedNativePreemptionDisable guard(r);
    if (r->recoveryEnabled) return GX_OK;
    auto& recovery = native_app_recovery::runtime();
    recovery.initialize();
    application_recovery_policy::runtime().initialize();
    native_app_health::Identity id{r->executionHandle, r->schedulerHandle};
    if (recovery.bind(id) != native_app_recovery::Result::Ok) return GX_ERROR_BUSY;
    // The existing health fixture owns its diagnostic binding.
    if (!diagnostic_health_fixture(r->package->id)) {
        s_health.initialize();
        const native_app_health::Policy policy{1u, 1u, 100u, 3u, 2u};
        if (s_health.bind(id, policy, health_clock()) != native_app_health::Result::Ok) {
            recovery.finish(id);
            return GX_ERROR_BUSY;
        }
    }
    r->recoveryEnabled = true;
    return GX_OK;
}
static gx_result GX_CALL host_recovery_poll(gx_app_context* context, gx_recovery_request_v1* out) {
    Runtime* r = recovery_caller(context);
    if (!r || !r->recoveryEnabled) return GX_ERROR_UNSUPPORTED;
    if (!out || out->size < sizeof(*out) || out->version != GX_RECOVERY_VERSION)
        return GX_ERROR_INVALID_ARGUMENT;
    ScopedNativePreemptionDisable guard(r);
    native_app_recovery::SnapshotV1 s{};
    native_app_health::Identity id{r->executionHandle, r->schedulerHandle};
    if (native_app_recovery::runtime().poll(id, {pit::ticks(), pit::heartbeat_seen()}, &s) !=
        native_app_recovery::Result::Ok) return GX_ERROR_NOT_FOUND;
    *out = gx_recovery_request_v1{sizeof(*out), GX_RECOVERY_VERSION,
        {s.handle.id, s.handle.generation, s.handle.slot},
        static_cast<uint32_t>(s.action), 0u, s.createdTick, s.deadlineTick};
#if defined(GXOS_SECURITY3H3R1_RECOVERY_DIAGNOSTIC)
    serial::puts("[SECURITY3H3R1] application received request boundary=recovery_poll target=0x");
    serial::put_hex64(id.execution.runtimeId);
    serial::puts(" generation=0x"); serial::put_hex32(id.execution.generation);
    serial::puts(" schedulerGeneration=0x"); serial::put_hex32(id.scheduler.generation);
    serial::puts(" token=0x"); serial::put_hex64(s.handle.id);
    serial::puts(" tokenGeneration=0x"); serial::put_hex32(s.handle.generation);
    serial::puts(" createdTick=0x"); serial::put_hex64(s.createdTick);
    serial::puts(" deadlineTick=0x"); serial::put_hex64(s.deadlineTick);
    serial::putc('\n');
#endif
    return GX_OK;
}
static gx_result GX_CALL host_recovery_ack(gx_app_context* context, gx_recovery_token token,
                                            uint32_t result) {
    Runtime* r = recovery_caller(context);
    if (!r || !r->recoveryEnabled) return GX_ERROR_UNSUPPORTED;
    if (result != GX_RECOVERY_ACCEPT && result != GX_RECOVERY_DECLINE)
        return GX_ERROR_INVALID_ARGUMENT;
    ScopedNativePreemptionDisable guard(r);
    native_app_health::Identity id{r->executionHandle, r->schedulerHandle};
    const auto ack = result == GX_RECOVERY_ACCEPT ? native_app_recovery::Ack::Accepted :
                                                   native_app_recovery::Ack::Declined;
    const auto status = native_app_recovery::runtime().acknowledge(id,
        {token.id, token.generation, token.slot}, ack, r->appFrameSequence,
        {pit::ticks(), pit::heartbeat_seen()});
    if (status != native_app_recovery::Result::Ok) return GX_ERROR_FAILED;
#if defined(GXOS_SECURITY3H3_UI_DIAGNOSTIC)
    serial::puts("[SECURITY3H3] application acknowledgement=");
    serial::puts(result == GX_RECOVERY_ACCEPT ? "accepted" : "declined");
    serial::puts(" target=0x"); serial::put_hex64(id.execution.runtimeId);
    serial::puts(" generation=0x"); serial::put_hex32(id.execution.generation);
    serial::puts(" schedulerGeneration=0x"); serial::put_hex32(id.scheduler.generation);
    serial::putc('\n');
#endif
#if defined(GXOS_SECURITY3H2_RECOVERY_DIAGNOSTIC)
    serial::puts("[SECURITY3H2] application acknowledgement=");
    serial::puts(result == GX_RECOVERY_ACCEPT ? "accepted\n" : "declined\n");
#endif
    return GX_OK;
}

static bool text_starts_with(const char* text, const char* prefix)
{
    if (!text || !prefix) return false;
    while (*prefix) {
        if (*text++ != *prefix++) return false;
    }
    return true;
}

#if defined(GXOS_SECURITY3G_TIMER_PREEMPTION_GUEST_PROOF)
static bool parse_hex_field(const char** cursor, const char* field,
                           uint64_t* output)
{
    if (!cursor || !*cursor || !field || !output) return false;
    while (**cursor == ' ') ++*cursor;
    while (*field) {
        if (**cursor != *field) return false;
        ++*cursor;
        ++field;
    }
    if ((*cursor)[0] != '0' || ((*cursor)[1] != 'x' && (*cursor)[1] != 'X'))
        return false;
    *cursor += 2;
    uint64_t value = 0u;
    uint32_t digits = 0u;
    for (;;) {
        const char current = **cursor;
        uint32_t digit = 0u;
        if (current >= '0' && current <= '9') digit = current - '0';
        else if (current >= 'a' && current <= 'f') digit = current - 'a' + 10u;
        else if (current >= 'A' && current <= 'F') digit = current - 'A' + 10u;
        else break;
        if (value > (~static_cast<uint64_t>(0) - digit) / 16u)
            return false;
        value = value * 16u + digit;
        ++digits;
        ++*cursor;
    }
    if (digits == 0u || (**cursor != ' ' && **cursor != '\0')) return false;
    *output = value;
    return true;
}

static bool parse_rflags_probe_begin(const char* message, uint32_t* pattern,
                                     uintptr_t* loopBegin,
                                     uintptr_t* loopEnd)
{
    static const char prefix[] = "SECURITY3G-R10-PROBE-BEGIN ";
    if (!text_starts_with(message, prefix) || !pattern || !loopBegin || !loopEnd)
        return false;
    const char* cursor = message + sizeof(prefix) - 1u;
    uint64_t parsedPattern = 0u;
    uint64_t parsedBegin = 0u;
    uint64_t parsedEnd = 0u;
    if (!parse_hex_field(&cursor, "pattern=", &parsedPattern) ||
        !parse_hex_field(&cursor, "loopBegin=", &parsedBegin) ||
        !parse_hex_field(&cursor, "loopEnd=", &parsedEnd) || *cursor != '\0' ||
        parsedPattern == 0u || parsedPattern > 2u ||
        parsedBegin > static_cast<uint64_t>(~static_cast<uintptr_t>(0)) ||
        parsedEnd > static_cast<uint64_t>(~static_cast<uintptr_t>(0)))
        return false;
    *pattern = static_cast<uint32_t>(parsedPattern);
    *loopBegin = static_cast<uintptr_t>(parsedBegin);
    *loopEnd = static_cast<uintptr_t>(parsedEnd);
    return true;
}
#endif

static gx_result GX_CALL host_log(gx_app_context* context, const char* message) {
    Runtime* runtime = runtime_from(context);
    ScopedNativePreemptionDisable preemptionGuard(runtime);
#if defined(GXOS_SECURITY3G_TIMER_PREEMPTION_GUEST_PROOF)
    if (runtime && runtime->preemptionPilot &&
        text_starts_with(message, "SECURITY3G-R10-PROBE-BEGIN ")) {
        uint32_t pattern = 0u;
        uintptr_t loopBegin = 0u;
        uintptr_t loopEnd = 0u;
        if (!parse_rflags_probe_begin(message, &pattern, &loopBegin, &loopEnd))
            return GX_ERROR_INVALID_ARGUMENT;
        native_scheduler::Runtime& scheduler = native_scheduler::runtime();
        if (scheduler.beginRflagsProbe(pattern, loopBegin, loopEnd) !=
            native_scheduler::Result::Ok)
            return GX_ERROR_INTERNAL;
        serial::puts("[SECURITY3G-R10-PROBE-ARMED] pattern=0x");
        serial::put_hex32(pattern);
        serial::puts(" loopBegin=0x"); serial::put_hex64(loopBegin);
        serial::puts(" loopEnd=0x"); serial::put_hex64(loopEnd);
        serial::putc('\n');
        return GX_OK;
    }
    if (runtime && runtime->preemptionPilot &&
        text_equal(message, "SECURITY3G-R10-PROBE-END")) {
        native_scheduler::RflagsProbeCounters counters{};
        if (!native_scheduler::runtime().finishRflagsProbe(&counters))
            return GX_ERROR_INVALID_ARGUMENT;
        serial::puts("[SECURITY3G-R10-PROBE-COUNTS] pattern=0x");
        serial::put_hex32(counters.pattern);
        serial::puts(" loopBegin=0x"); serial::put_hex64(counters.loopBegin);
        serial::puts(" loopEnd=0x"); serial::put_hex64(counters.loopEnd);
        serial::puts(" irq0InsideLoop=0x");
        serial::put_hex64(counters.timerInterrupts);
        serial::puts(" timerSwitches=0x");
        serial::put_hex64(counters.timerSwitches);
        serial::puts(" resumptions=0x");
        serial::put_hex64(counters.applicationResumptions);
        serial::putc('\n');
        return counters.timerInterrupts >= 3u && counters.timerSwitches >= 3u &&
            counters.timerSwitches == counters.applicationResumptions
            ? GX_OK : GX_ERROR_INTERNAL;
    }
#else
    if (runtime && runtime->preemptionPilot &&
        (text_starts_with(message, "SECURITY3G-R10-PROBE-BEGIN ") ||
         text_equal(message, "SECURITY3G-R10-PROBE-END")))
        return GX_ERROR_UNSUPPORTED;
#endif
    if (runtime && runtime->preemptionPilot &&
        text_equal(message, "SECURITY3G-NONYIELD-BEGIN")) {
        if (runtime->preemptionPilotStarted || runtime->preemptionPilotEnded)
            return GX_ERROR_BUSY;
#if defined(GXOS_SECURITY3G_TIMER_PREEMPTION_GUEST_PROOF)
        const native_scheduler::Result eligibility =
            native_scheduler::runtime().setCurrentPreemptionEligible(true);
        if (eligibility != native_scheduler::Result::Ok)
            return GX_ERROR_INTERNAL;
        runtime->preemptionPilotStarted = true;
        runtime->preemptionPilotActive = true;
        runtime->preemptionPilotEligible = true;
        runtime->preemptionPilotAwaitingWorkloadStart = true;
        serial::puts("[SECURITY3G-R6-WORKLOAD-BEGIN]\n");
#else
        const native_scheduler::PreemptionStats stats =
            native_scheduler::runtime().preemptionStats();
        runtime->preemptionPilotStartYieldCount = runtime->yieldCount;
        runtime->preemptionPilotStartTimerInterrupts = stats.timerInterrupts;
        runtime->preemptionPilotStartDecisions = stats.preemptionDecisions;
        runtime->preemptionPilotStartRejections = stats.eligibilityRejections;
        runtime->preemptionPilotStartTimerSwitches = stats.preemptiveSwitches;
        runtime->preemptionPilotStartDeferred = stats.deferredPreemptions;
        runtime->preemptionPilotStartResumptions = stats.applicationResumptions;
        runtime->preemptionPilotStartKernelDispatches =
            native_scheduler::runtime().trustedKernelDispatchCount();
        runtime->preemptionPilotStartDesktopPumps =
            runtime->preemptionPilotDesktopPumpCount;
        runtime->preemptionPilotStartDesktopInput =
            runtime->preemptionPilotDesktopInputCount;
        runtime->preemptionPilotStarted = true;
        runtime->preemptionPilotActive = true;
        const native_scheduler::Result eligibility =
            native_scheduler::runtime().setCurrentPreemptionEligible(true);
        runtime->preemptionPilotEligible = eligibility ==
            native_scheduler::Result::Ok;
        if (!runtime->preemptionPilotEligible) return GX_ERROR_INTERNAL;
#endif
        return GX_OK;
    }
    if (runtime && runtime->preemptionPilot &&
        text_equal(message, "SECURITY3G-NONYIELD-END")) {
        if (!runtime->preemptionPilotStarted || runtime->preemptionPilotEnded)
            return GX_ERROR_INVALID_ARGUMENT;
#if defined(GXOS_SECURITY3G_TIMER_PREEMPTION_GUEST_PROOF)
        native_scheduler::Runtime& scheduler = native_scheduler::runtime();
        const uint64_t flags = preemption_pilot_disable_interrupts();
        const native_scheduler::PreemptionStats stats =
            scheduler.preemptionStats();
        runtime->preemptionPilotEndPitTicks = pit::ticks();
        runtime->preemptionPilotEndIrq0Dispatches =
            interrupts::irq_dispatch_count(0u);
        runtime->preemptionPilotEndIfEnabled =
            (flags & 0x200u) != 0u;
        runtime->preemptionPilotEndPicMasterMask =
            interrupts::pic_master_mask_state();
        runtime->preemptionPilotEndScheduler = scheduler.preemptionDiagnosticSnapshot();
        runtime->preemptionPilotEndYieldCount = runtime->yieldCount;
        runtime->preemptionPilotEndTimerInterrupts = stats.timerInterrupts;
        runtime->preemptionPilotEndDecisions = stats.preemptionDecisions;
        runtime->preemptionPilotEndRejections = stats.eligibilityRejections;
        runtime->preemptionPilotEndTimerSwitches = stats.preemptiveSwitches;
        runtime->preemptionPilotEndDeferred = stats.deferredPreemptions;
        runtime->preemptionPilotEndResumptions = stats.applicationResumptions;
        runtime->preemptionPilotEndKernelDispatches =
            scheduler.trustedKernelDispatchCount();
        runtime->preemptionPilotEndDesktopPumps =
            runtime->preemptionPilotDesktopPumpCount;
        runtime->preemptionPilotEndDesktopInput =
            runtime->preemptionPilotDesktopInputCount;
        preemption_pilot_restore_interrupts(flags);
        serial::puts("[SECURITY3G-R6-WORKLOAD-END]\n");
#else
        const native_scheduler::PreemptionStats stats =
            native_scheduler::runtime().preemptionStats();
        runtime->preemptionPilotEndYieldCount = runtime->yieldCount;
        runtime->preemptionPilotEndTimerInterrupts = stats.timerInterrupts;
        runtime->preemptionPilotEndDecisions = stats.preemptionDecisions;
        runtime->preemptionPilotEndRejections = stats.eligibilityRejections;
        runtime->preemptionPilotEndTimerSwitches = stats.preemptiveSwitches;
        runtime->preemptionPilotEndDeferred = stats.deferredPreemptions;
        runtime->preemptionPilotEndResumptions = stats.applicationResumptions;
        runtime->preemptionPilotEndKernelDispatches =
            native_scheduler::runtime().trustedKernelDispatchCount();
        runtime->preemptionPilotEndDesktopPumps =
            runtime->preemptionPilotDesktopPumpCount;
        runtime->preemptionPilotEndDesktopInput =
            runtime->preemptionPilotDesktopInputCount;
#endif
        const native_scheduler::Result eligibility =
            native_scheduler::runtime().setCurrentPreemptionEligible(false);
        runtime->preemptionPilotEligible = false;
        runtime->preemptionPilotActive = false;
        runtime->preemptionPilotEnded = eligibility ==
            native_scheduler::Result::Ok;
        return runtime->preemptionPilotEnded ? GX_OK : GX_ERROR_INTERNAL;
    }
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
    ScopedNativePreemptionDisable preemptionGuard(runtime);
    if (!runtime || !runtime->owner || !runtime->owner->window() ||
        window != runtime->owner->window()->id || !text) return GX_ERROR_INVALID_ARGUMENT;
    return runtime->owner->draw_text(x, y, text);
}

static gx_result GX_CALL host_draw_rect(gx_app_context* context, gx_handle window, int x, int y,
                                        int width, int height, uint32_t color) {
    Runtime* runtime = runtime_from(context);
    ScopedNativePreemptionDisable preemptionGuard(runtime);
    if (!runtime || !runtime->owner || !runtime->owner->window() ||
        window != runtime->owner->window()->id) return GX_ERROR_INVALID_ARGUMENT;
    return runtime->owner->draw_rect(x, y, width, height, color);
}

static gx_result yield_scheduler_context(Runtime* runtime) {
    if (!runtime || !runtime->schedulerManaged ||
        (runtime->currentAbiOperation != NativeAbiOperation::Yield &&
         runtime->currentAbiOperation != NativeAbiOperation::PollEvent)) {
        return GX_ERROR_UNSUPPORTED;
    }
    native_scheduler::Runtime& scheduler = native_scheduler::runtime();
    if (!scheduler.isCurrent(runtime->schedulerHandle)) return GX_ERROR_UNSUPPORTED;

    managed_execution::Runtime& executions = managed_execution::runtime();
    const managed_execution::Result yielded =
        executions.markYielded(runtime->executionHandle);
    if (yielded != managed_execution::Result::Ok) return GX_ERROR_INTERNAL;

    const native_scheduler::Result yieldGuard =
        scheduler.suspendPreemptionForCooperativeYield();
    if (yieldGuard != native_scheduler::Result::Ok) {
        (void)executions.markRunning(runtime->executionHandle);
        return GX_ERROR_INTERNAL;
    }
    const native_scheduler::Result switchResult = scheduler.yieldCurrent();
    if (switchResult != native_scheduler::Result::Ok) {
        if (scheduler.cancelPreemptionSuspendForCooperativeYield() !=
            native_scheduler::Result::Ok) {
            serial::puts("[NATIVE-ELF-SCHEDULER] failed-yield guard restoration failed; kernel halted\n");
            for (;;) arch::halt();
        }
        (void)executions.markRunning(runtime->executionHandle);
        return GX_ERROR_INTERNAL;
    }

    if (executions.markRunning(runtime->executionHandle) !=
        managed_execution::Result::Ok) {
        serial::puts("[MANAGED-EXECUTION] lifecycle resume transition failed; kernel-fatal scheduler invariant\n");
        for (;;) arch::halt();
    }
    ++runtime->yieldCount;
    if (runtime->yieldCount <= 4u) {
        serial::puts("[NATIVE-ELF-SCHEDULER] appId=");
        serial::puts(runtime->package ? runtime->package->id : "(unknown)");
        serial::puts(" event=yield-resume count=0x");
        serial::put_hex64(runtime->yieldCount);
        serial::puts(" schedulerId=0x");
        serial::put_hex64(runtime->schedulerHandle.runtimeId);
        serial::putc('\n');
    }
    return GX_OK;
}

static gx_result GX_CALL host_yield(gx_app_context* context) {
    Runtime* runtime = runtime_from(context);
    if (!runtime || !runtime->schedulerManaged) return GX_ERROR_UNSUPPORTED;
    if (runtime->currentAbiOperation != NativeAbiOperation::None)
        return GX_ERROR_BUSY;
    abi_begin(runtime, NativeAbiOperation::Yield);
    return abi_result(runtime, NativeAbiOperation::Yield,
                      yield_scheduler_context(runtime));
}

static void pump_desktop(Runtime* runtime) {
    static bool pumping = false;
    if (pumping) return;
    pumping = true;
    if (runtime && runtime->preemptionPilotActive &&
        !native_scheduler::runtime().isCurrent(runtime->schedulerHandle) &&
        runtime->preemptionPilotDesktopPumpCount != UINT64_MAX) {
        ++runtime->preemptionPilotDesktopPumpCount;
    }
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
    pumping = false;
}

static uint64_t counter_delta(uint64_t end, uint64_t start) {
    return end >= start ? end - start : 0u;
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
        if (runtime->schedulerManaged) {
            const gx_result yielded = yield_scheduler_context(runtime);
            if (yielded != GX_OK) {
                return abi_result(runtime, NativeAbiOperation::PollEvent, yielded);
            }
            continue;
        }
        arch::halt();
    }
}

static gx_result GX_CALL host_wait_for_close(gx_app_context* context, gx_handle window, int timeoutMs) {
    Runtime* runtime = runtime_from(context);
    ScopedNativePreemptionDisable preemptionGuard(runtime);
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
    ScopedNativePreemptionDisable preemptionGuard(runtime);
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
    // Each VFS read chunk owns its own narrow ABI guard. The aggregation loop
    // mutates only this Native ELF stack and output buffer, so holding the
    // shared-kernel guard across an arbitrarily large caller buffer would
    // delay safe timer preemption longer than necessary.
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
    if (runtime->recoveryEnabled &&
        native_scheduler::runtime().isCurrent(runtime->schedulerHandle)) {
        native_app_health::Identity id{runtime->executionHandle, runtime->schedulerHandle};
        const auto recoveryProgress = native_app_recovery::runtime().progress(
            id, runtime->appFrameSequence, {pit::ticks(), pit::heartbeat_seen()});
#if defined(GXOS_SECURITY3H3_UI_DIAGNOSTIC)
        if (recoveryProgress == native_app_recovery::Result::Ok) {
            serial::puts("[SECURITY3H3] recovery confirmed target=0x");
            serial::put_hex64(id.execution.runtimeId); serial::putc('\n');
        }
#else
        (void)recoveryProgress;
#endif
        if (!diagnostic_health_fixture(runtime->package->id))
            (void)s_health.progress(id, runtime->appFrameSequence, health_clock());
    }
#if defined(GXOS_HEALTH_FIXTURE_ACTIVE)
    // A successfully presented frame is the fixture's declared progress event.
    // The ABI guard still protects this update from timer preemption.
    if (runtime->schedulerManaged && health_fixture(runtime->package->id) &&
        native_scheduler::runtime().isCurrent(runtime->schedulerHandle)) {
        native_app_health::Identity id{runtime->executionHandle, runtime->schedulerHandle};
        (void)s_health.progress(id, runtime->appFrameSequence, health_clock());
    }
#endif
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
    ScopedNativePreemptionDisable preemptionGuard(runtime);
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

    const uint64_t interruptedRsp = reinterpret_cast<uintptr_t>(frame) + sizeof(NativeExceptionFrame);
    uint16_t ss = 0;
    asm volatile ("mov %%ss, %0" : "=r"(ss));
    const uint64_t cr2 = arch::read_cr2();
    const uint64_t cr3 = arch::read_cr3();
    const bool stackInRuntime = runtime && address_in_range(interruptedRsp,
        runtime->executionStackLow, runtime->executionStackTop);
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
        serial::puts(" stackRange=0x"); serial::put_hex64(runtime->executionStackLow);
        serial::puts("..0x"); serial::put_hex64(runtime->executionStackTop);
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
            runtime->executionStackLow,
            runtime->executionStackTop); ++i) {
            serial::puts(" ["); serial::put_hex32(i); serial::puts("]=0x"); serial::put_hex64(words[i]);
        }
        serial::putc('\n');
    }

    if (runtime && runtime->schedulerManaged && (ripInApp || stackInRuntime)) {
        serial::puts("[NATIVE-ELF-FAULT] scheduled-context recovery=unsupported outcome=kernel-fatal\n");
        for (;;) arch::halt();
    }

    // Recover only a fault that occurred while an active synchronous Native
    // ELF owns its dedicated stack. Scheduled contexts have no verified fault
    // unwind path and remain kernel-fatal.
    if (runtime && (ripInApp || stackInRuntime)) {
        serial::puts("[NATIVE-ELF-FAULT] containment=runtime-faulted recovery=return-to-desktop\n");
        return 1;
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
    if (runtime->schedulerManaged) {
        runtime->host.yield = host_yield;
        runtime->host.recovery_enable = host_recovery_enable;
        runtime->host.recovery_poll = host_recovery_poll;
        runtime->host.recovery_ack = host_recovery_ack;
    }
}

static int32_t scheduled_native_elf_entry(void* opaque) {
    Runtime* runtime = static_cast<Runtime*>(opaque);
    if (!runtime || !runtime->schedulerManaged || !runtime->entry) return GX_ERROR_INVALID_ARGUMENT;
    managed_execution::Runtime& executions = managed_execution::runtime();
    const managed_execution::Result start = executions.markRunning(runtime->executionHandle);
    if (start != managed_execution::Result::Ok) {
        serial::puts("[MANAGED-EXECUTION] scheduled entry rejected result=");
        serial::puts(managed_execution::resultName(start));
        serial::putc('\n');
        return GX_ERROR_INTERNAL;
    }
    uintptr_t currentStack = 0u;
    asm volatile("mov %%rsp, %0" : "=r"(currentStack));
    runtime->entryStackVerified = currentStack >= runtime->executionStackLow &&
        currentStack < runtime->executionStackTop;
    if (!runtime->entryStackVerified) {
        serial::puts("[NATIVE-ELF-SCHEDULER] entry stack verification failed before app entry; kernel-fatal\n");
        for (;;) arch::halt();
    }
    runtime->entryStarted = true;
    s_lastLaunchAttribution.state = LaunchLifecycleState::Running;
    log_breadcrumb(runtime, "04 GX_MAIN_ENTER_SCHEDULER_STACK");
    runtime->entryResult = runtime->entry(&runtime->context);
    runtime->entryReturned = true;
    log_breadcrumb(runtime, "21 GX_MAIN_RETURN_SCHEDULER_STACK");
    return static_cast<int32_t>(runtime->entryResult);
}

static bool drive_scheduled_native_elf(Runtime* runtime,
    native_scheduler::Snapshot* terminalSnapshot) {
    if (!runtime || !terminalSnapshot || !runtime->schedulerManaged) return false;
    native_scheduler::Runtime& scheduler = native_scheduler::runtime();
    for (;;) {
        pump_desktop(runtime);
        native_scheduler::Snapshot beforeSnapshot{};
        if (!scheduler.query(runtime->schedulerHandle, &beforeSnapshot)) {
            serial::puts("[NATIVE-ELF-SCHEDULER] lost generation-safe scheduler handle; kernel-fatal\n");
            for (;;) arch::halt();
        }
#if defined(GXOS_HEALTH_FIXTURE_ACTIVE)
        if ((health_fixture(runtime->package->id) || runtime->recoveryEnabled) &&
            beforeSnapshot.state != native_scheduler::State::Completed &&
            beforeSnapshot.state != native_scheduler::State::Faulted) {
            native_app_health::Identity id{runtime->executionHandle, beforeSnapshot.handle};
            (void)s_health.evaluate(id, health_clock());
        }
#endif
        if (runtime->recoveryEnabled) {
            native_app_health::Identity id{runtime->executionHandle, runtime->schedulerHandle};
#if !defined(GXOS_HEALTH_FIXTURE_ACTIVE)
            (void)s_health.evaluate(id, health_clock());
#endif
            native_app_recovery::runtime().evaluate(id, {pit::ticks(), pit::heartbeat_seen()});
            native_app_health::SnapshotV1 observed{};
            if (s_health.inspect(id, &observed) == native_app_health::Result::Ok)
                application_recovery_policy::runtime().observe(observed, health_clock());
#if defined(GXOS_SECURITY3H2_RECOVERY_DIAGNOSTIC)
            const char fixtureId[] = "com.guidexos.recovery-fixture";
            unsigned n = 0;
            while (fixtureId[n] && runtime->package->id[n] == fixtureId[n]) ++n;
            if (!fixtureId[n] && !runtime->package->id[n] &&
                beforeSnapshot.state != native_scheduler::State::Completed &&
                beforeSnapshot.state != native_scheduler::State::Faulted) {
                auto& recovery = native_app_recovery::runtime();
                auto& executions = managed_execution::runtime();
                const auto clock = native_app_health::Clock{pit::ticks(), pit::heartbeat_seen()};
                if (!runtime->recoveryFixtureStage) {
                    native_app_health::SnapshotV1 health{};
                    if (s_health.query(id, executions, &health) != native_app_health::Result::Ok ||
                        health.state != native_app_health::State::PersistentStall) {
                        // Wait for the diagnostic deadline before requesting recovery.
                    } else {
                    native_app_recovery::Handle h{};
                    if (clock.available && clock.tick < UINT64_MAX - 500 &&
                        recovery.requestFromKernel(id, native_app_recovery::Action::SafeCheckpoint,
                            clock, clock.tick + 500, executions, &h) == native_app_recovery::Result::Ok) {
                        runtime->recoveryFixtureHandle = h;
                        runtime->recoveryFixtureStage = 1;
                        serial::puts("[SECURITY3H2] request pending negative\n");
                    }
                    }
                } else {
                    native_app_recovery::SnapshotV1 snapshot{};
                    if (recovery.query(runtime->recoveryFixtureHandle, executions, &snapshot) ==
                        native_app_recovery::Result::Ok) {
                        if (runtime->recoveryFixtureStage == 1 &&
                            snapshot.state == native_app_recovery::State::Declined) {
                            native_app_recovery::Handle h{};
                            if (clock.tick < UINT64_MAX - 500 &&
                                recovery.requestFromKernel(id, native_app_recovery::Action::SafeCheckpoint,
                                    clock, clock.tick + 500, executions, &h) == native_app_recovery::Result::Ok) {
                                runtime->recoveryFixtureHandle = h;
                                runtime->recoveryFixtureStage = 2;
                                serial::puts("[SECURITY3H2] decline observed; request pending positive\n");
                            }
                        } else if (runtime->recoveryFixtureStage == 2 &&
                                   snapshot.state == native_app_recovery::State::Recovered) {
                            native_app_health::SnapshotV1 health{};
                            if (s_health.query(id, executions, &health) == native_app_health::Result::Ok &&
                                (health.state == native_app_health::State::Recovered ||
                                 health.state == native_app_health::State::Responsive)) {
                                runtime->recoveryFixtureStage = 3;
                                serial::puts("[SECURITY3H2] subsequent progress observed; monitor recovered\n");
                            }
                        }
                    }
                }
            }
#endif
        }
        if (beforeSnapshot.state == native_scheduler::State::Completed ||
            beforeSnapshot.state == native_scheduler::State::Faulted) {
#if defined(GXOS_HEALTH_FIXTURE_ACTIVE)
            if (health_fixture(runtime->package->id) || runtime->recoveryEnabled) {
                native_app_health::Identity id{runtime->executionHandle, runtime->schedulerHandle};
                (void)s_health.finish(id, beforeSnapshot.state == native_scheduler::State::Faulted);
            }
#endif
            if (runtime->recoveryEnabled) {
                native_app_health::Identity id{runtime->executionHandle, runtime->schedulerHandle};
                native_app_recovery::runtime().finish(id);
                application_recovery_policy::runtime().finish(id);
#if !defined(GXOS_HEALTH_FIXTURE_ACTIVE)
                (void)s_health.finish(id, beforeSnapshot.state == native_scheduler::State::Faulted);
#endif
#if defined(GXOS_SECURITY3H2_RECOVERY_DIAGNOSTIC)
                serial::puts("[SECURITY3H2] terminal stage=0x");
                serial::put_hex32(runtime->recoveryFixtureStage); serial::putc('\n');
#endif
            }
            if (beforeSnapshot.stackAllocated) {
                serial::puts("[NATIVE-ELF-SCHEDULER] terminal context retained active stack; kernel-fatal\n");
                for (;;) arch::halt();
            }
            *terminalSnapshot = beforeSnapshot;
            return beforeSnapshot.state == native_scheduler::State::Completed;
        }
        const bool applicationSuspended = runtime->entryStarted &&
            !runtime->entryReturned && beforeSnapshot.state == native_scheduler::State::Ready &&
            ((runtime->currentAbiOperation == NativeAbiOperation::Yield ||
              runtime->currentAbiOperation == NativeAbiOperation::PollEvent) ||
             (runtime->preemptionPilotActive && runtime->preemptionPilotEligible));
        const uint64_t kernelDispatchesBefore =
            scheduler.trustedKernelDispatchCount();
        bool dispatched = false;
        const native_scheduler::Result dispatch = scheduler.dispatchOne(&dispatched);
        const uint64_t kernelDispatchesAfter =
            scheduler.trustedKernelDispatchCount();
        if (applicationSuspended && kernelDispatchesAfter > kernelDispatchesBefore &&
            runtime->schedulerServiceProgressObservations < 4u) {
            ++runtime->schedulerServiceProgressObservations;
            serial::puts("[NATIVE-ELF-SCHEDULER] event=service-progress-during-app-suspension count=0x");
            serial::put_hex32(runtime->schedulerServiceProgressObservations);
            serial::puts(" trustedKernelDispatches=0x");
            serial::put_hex64(kernelDispatchesAfter);
            serial::puts(" appId=");
            serial::puts(runtime->package ? runtime->package->id : "(unknown)");
            serial::putc('\n');
        }
        native_scheduler::Snapshot snapshot{};
        if (!scheduler.query(runtime->schedulerHandle, &snapshot)) {
            serial::puts("[NATIVE-ELF-SCHEDULER] lost generation-safe scheduler handle; kernel-fatal\n");
            for (;;) arch::halt();
        }
        if (snapshot.state == native_scheduler::State::Completed ||
            snapshot.state == native_scheduler::State::Faulted) {
#if defined(GXOS_HEALTH_FIXTURE_ACTIVE)
            if (health_fixture(runtime->package->id) || runtime->recoveryEnabled) {
                native_app_health::Identity id{runtime->executionHandle, runtime->schedulerHandle};
                (void)s_health.finish(id, snapshot.state == native_scheduler::State::Faulted);
            }
#endif
            if (runtime->recoveryEnabled) {
                native_app_health::Identity id{runtime->executionHandle, runtime->schedulerHandle};
                native_app_recovery::runtime().finish(id);
                application_recovery_policy::runtime().finish(id);
#if !defined(GXOS_HEALTH_FIXTURE_ACTIVE)
                (void)s_health.finish(id, snapshot.state == native_scheduler::State::Faulted);
#endif
#if defined(GXOS_SECURITY3H2_RECOVERY_DIAGNOSTIC)
                serial::puts("[SECURITY3H2] terminal stage=0x");
                serial::put_hex32(runtime->recoveryFixtureStage); serial::putc('\n');
#endif
            }
            if (snapshot.stackAllocated) {
                serial::puts("[NATIVE-ELF-SCHEDULER] terminal context retained active stack; kernel-fatal\n");
                for (;;) arch::halt();
            }
            *terminalSnapshot = snapshot;
            return snapshot.state == native_scheduler::State::Completed;
        }
        if (dispatch != native_scheduler::Result::Ok || !dispatched) {
            serial::puts("[NATIVE-ELF-SCHEDULER] runnable context failed to dispatch result=");
            serial::puts(native_scheduler::resultName(dispatch));
            serial::puts(" state=");
            serial::puts(native_scheduler::stateName(snapshot.state));
            serial::puts("; refusing to free a resumable application\n");
            for (;;) arch::halt();
        }
    }
}

static bool run_package(Package* package) {
    Runtime runtime{};
    runtime.package = package;
    runtime.exitCode = GX_OK;
    runtime.entryResult = GX_ERROR_INTERNAL;
    runtime.schedulerManaged = package && package->executionModel !=
        ExecutionModel::Synchronous;
    runtime.preemptionPilot = package && package->executionModel ==
        ExecutionModel::TimerPreemptionPilotV1;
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
        (void)evaluate_launch_policy(package, nullptr, false, true);
        log_security_reject("package-source-or-manifest-changed-before-launch");
        return false;
    }
#endif
    log_runtime(&runtime, runtime.preemptionPilot
        ? "launch begin executionModel=timer-preemption-pilot-v1 path=package-relative runtime=native-elf abi=guidexos-c-abi-v1"
        : (runtime.schedulerManaged
            ? "launch begin executionModel=cooperative-scheduler-v1 path=package-relative runtime=native-elf abi=guidexos-c-abi-v1"
            : "launch begin executionModel=synchronous path=package-relative runtime=native-elf abi=guidexos-c-abi-v1"));
    if (!load_image(&runtime)) {
        release_image(&runtime);
        delete[] runtime.verifiedElf;
        runtime.image = nullptr;
        runtime.verifiedElf = nullptr;
        return false;
    }
    if (!runtime.schedulerManaged) {
        runtime.stack = new uint8_t[kRuntimeStackBytes];
        if (!runtime.stack) {
            release_image(&runtime);
            delete[] runtime.verifiedElf;
            runtime.image = nullptr;
            runtime.verifiedElf = nullptr;
            log_runtime(&runtime, "launch FAIL=app-stack-allocation");
            return false;
        }
        runtime.executionStackLow = reinterpret_cast<uintptr_t>(runtime.stack);
        runtime.executionStackTop = runtime.executionStackLow + kRuntimeStackBytes;
        serial::puts("[NATIVE-ELF] runtime="); serial::put_hex64(s_runtimeSequence);
        serial::puts(" synchronous-stack allocated bytes=0x"); serial::put_hex32(kRuntimeStackBytes);
        serial::puts(" range=0x"); serial::put_hex64(runtime.executionStackLow);
        serial::puts("..0x"); serial::put_hex64(runtime.executionStackTop);
        serial::putc('\n');
    }

    uint8_t finalDigest[32]{};
    bool finalDigestAvailable = false;
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
    finalDigestAvailable = compute_sha256(runtime.verifiedElf,
        runtime.verifiedElfBytes, finalDigest);
    const bool releaseProfileAccepted = package_source_unchanged(package) &&
        verify_current_manifest(package) && verify_pacman_resources(package) &&
        finalDigestAvailable &&
        security::package_allowed(package_identity(package, finalDigest));
    if (!releaseProfileAccepted) {
        (void)evaluate_launch_policy(package, finalDigest,
            finalDigestAvailable, true);
        delete[] runtime.stack;
        release_image(&runtime);
        delete[] runtime.verifiedElf;
        runtime.stack = nullptr;
        runtime.image = nullptr;
        runtime.verifiedElf = nullptr;
        log_security_reject("final-pre-entry-verification-failed");
        return false;
    }
#endif
    const application_policy::EvaluationResultV1 policyDecision =
        evaluate_launch_policy(package, finalDigest, finalDigestAvailable, false);
    if (!policyDecision.allowed()) {
        delete[] runtime.stack;
        release_image(&runtime);
        delete[] runtime.verifiedElf;
        runtime.stack = nullptr;
        runtime.image = nullptr;
        runtime.verifiedElf = nullptr;
        log_runtime(&runtime, "launch rejected by application execution policy");
        return false;
    }
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
    serial::puts("[NATIVE-ELF-PREVIEW] decision=ALLOW package=com.guidexos.pacman entry=immediate\n");
#endif
    managed_execution::Handle executionHandle{};
    managed_execution::Runtime& executions = managed_execution::runtime();
    const managed_execution::Result createExecution =
        executions.beginNativeElf(package->id, &executionHandle);
    if (createExecution != managed_execution::Result::Ok) {
        delete[] runtime.stack;
        release_image(&runtime);
        delete[] runtime.verifiedElf;
        runtime.stack = nullptr;
        runtime.image = nullptr;
        runtime.verifiedElf = nullptr;
        serial::puts("[NATIVE-ELF] managed execution creation failed result=");
        serial::puts(managed_execution::resultName(createExecution));
        serial::putc('\n');
        return false;
    }
    runtime.executionHandle = executionHandle;
    if (runtime.schedulerManaged) {
        const native_scheduler::Result schedulerCreate =
            native_scheduler::runtime().createNativeElfTask(
                scheduled_native_elf_entry, &runtime, &runtime.schedulerHandle);
        if (schedulerCreate != native_scheduler::Result::Ok) {
            (void)executions.discardBeforeEntry(runtime.executionHandle);
            release_image(&runtime);
            delete[] runtime.verifiedElf;
            runtime.image = nullptr;
            runtime.verifiedElf = nullptr;
            serial::puts("[NATIVE-ELF-SCHEDULER] launch rejected result=");
            serial::puts(native_scheduler::resultName(schedulerCreate));
            serial::puts(" fallback=synchronous-disabled\n");
            return false;
        }
        if (!native_scheduler::runtime().executionStackBounds(
                runtime.schedulerHandle, &runtime.executionStackLow,
                &runtime.executionStackTop)) {
            serial::puts("[NATIVE-ELF-SCHEDULER] fresh context has no stack range; kernel-fatal\n");
            for (;;) arch::halt();
        }
#if defined(GXOS_HEALTH_FIXTURE_ACTIVE)
        if (health_fixture(package->id)) {
            s_health.initialize();
            native_app_health::Identity id{runtime.executionHandle, runtime.schedulerHandle};
            const native_app_health::Policy policy{1u, 1u, 100u, 3u, 2u};
            (void)s_health.bind(id, policy, health_clock());
        }
#endif
        s_activeRuntime = &runtime;
        gxos_native_set_fault_recovery(0u, 0u);
        serial::puts("[NATIVE-ELF-SCHEDULER] create appId=");
        serial::puts(package->id);
        serial::puts(" schedulerId=0x");
        serial::put_hex64(runtime.schedulerHandle.runtimeId);
        serial::puts(" schedulerSlot=0x");
        serial::put_hex32(runtime.schedulerHandle.slot);
        serial::puts(" schedulerGeneration=0x");
        serial::put_hex32(runtime.schedulerHandle.generation);
        serial::puts(" managedId=0x");
        serial::put_hex64(runtime.executionHandle.runtimeId);
        serial::puts(" managedGeneration=0x");
        serial::put_hex32(runtime.executionHandle.generation);
        serial::puts(" appSlots=");
        serial_put_u32_decimal(native_scheduler::Runtime::kNativeElfTaskSlots);
        serial::puts(" stackBytes=0x");
        serial::put_hex64(runtime.executionStackTop - runtime.executionStackLow);
        serial::puts(" stack=0x");
        serial::put_hex64(runtime.executionStackLow);
        serial::puts("..");
        serial::put_hex64(runtime.executionStackTop);
        serial::puts(" owner=");
        serial::puts(launch_owner_name(s_lastLaunchAttribution.ownerKind));
        serial::puts(" sessionGeneration=0x");
        serial::put_hex64(s_lastLaunchAttribution.sessionGeneration);
        serial::putc('\n');

        native_scheduler::Snapshot terminalSnapshot{};
        const bool contextCompleted = drive_scheduled_native_elf(
            &runtime, &terminalSnapshot);
        runtime.schedulerFaulted = terminalSnapshot.state ==
            native_scheduler::State::Faulted;
        runtime.schedulerFaultKind = terminalSnapshot.faultKind;
        runtime.entryStackVerified = runtime.entryStackVerified && runtime.entryStarted;
        if (runtime.schedulerFaulted && runtime.entryStarted) runtime.faulted = true;
        if (runtime.entryReturned && terminalSnapshot.exitCode !=
            static_cast<int32_t>(runtime.entryResult)) {
            runtime.schedulerFaulted = true;
            runtime.schedulerFaultKind = native_scheduler::FaultKind::SchedulerInvariant;
            runtime.faulted = true;
        }
        const gx_result scheduledResult = runtime.entryReturned
            ? runtime.entryResult : GX_ERROR_INTERNAL;
        bool preemptionPilotPassed = false;
        if (runtime.preemptionPilot) {
            const uint64_t timerInterrupts = counter_delta(
                runtime.preemptionPilotEndTimerInterrupts,
                runtime.preemptionPilotStartTimerInterrupts);
            const uint64_t decisions = counter_delta(
                runtime.preemptionPilotEndDecisions,
                runtime.preemptionPilotStartDecisions);
            const uint64_t rejections = counter_delta(
                runtime.preemptionPilotEndRejections,
                runtime.preemptionPilotStartRejections);
            const uint64_t timerSwitches = counter_delta(
                runtime.preemptionPilotEndTimerSwitches,
                runtime.preemptionPilotStartTimerSwitches);
            const uint64_t deferred = counter_delta(
                runtime.preemptionPilotEndDeferred,
                runtime.preemptionPilotStartDeferred);
            const uint64_t resumptions = counter_delta(
                runtime.preemptionPilotEndResumptions,
                runtime.preemptionPilotStartResumptions);
            const uint64_t trustedDispatches = counter_delta(
                runtime.preemptionPilotEndKernelDispatches,
                runtime.preemptionPilotStartKernelDispatches);
            const uint64_t desktopPumps = counter_delta(
                runtime.preemptionPilotEndDesktopPumps,
                runtime.preemptionPilotStartDesktopPumps);
            const uint64_t desktopInputCallbacks = counter_delta(
                runtime.preemptionPilotEndDesktopInput,
                runtime.preemptionPilotStartDesktopInput);
            const bool noVoluntaryYield = runtime.preemptionPilotEndYieldCount ==
                runtime.preemptionPilotStartYieldCount;
#if defined(GXOS_SECURITY3G_TIMER_PREEMPTION_GUEST_PROOF)
            const uint64_t pitTickDelta = counter_delta(
                runtime.preemptionPilotEndPitTicks,
                runtime.preemptionPilotStartPitTicks);
            const uint64_t irq0DispatchDelta = counter_delta(
                runtime.preemptionPilotEndIrq0Dispatches,
                runtime.preemptionPilotStartIrq0Dispatches);
            const native_scheduler::PreemptionDiagnosticSnapshot& beginState =
                runtime.preemptionPilotStartScheduler;
            const native_scheduler::PreemptionDiagnosticSnapshot& endState =
                runtime.preemptionPilotEndScheduler;
            const bool beginStateValid = runtime.preemptionPilotStartCaptured &&
                beginState.currentSlot < native_scheduler::Runtime::kMaximumContexts &&
                beginState.currentState == native_scheduler::State::Running &&
                beginState.currentOwnerKind ==
                    native_scheduler::OwnerKind::NativeElfApplication &&
                beginState.preemptionEligible && beginState.dispatching &&
                !beginState.transition && !beginState.preemptionPending &&
                beginState.preemptionDisableDepth == 0u;
            const bool endStateValid =
                endState.currentState == native_scheduler::State::Running &&
                endState.currentOwnerKind ==
                    native_scheduler::OwnerKind::NativeElfApplication &&
                endState.preemptionEligible && endState.dispatching &&
                !endState.transition;
            const bool irqChainConsistent = pitTickDelta >= 3u &&
                irq0DispatchDelta == pitTickDelta &&
                timerInterrupts == irq0DispatchDelta;
            const bool interruptStateValid =
                runtime.preemptionPilotStartIfEnabled &&
                runtime.preemptionPilotEndIfEnabled &&
                (runtime.preemptionPilotStartPicMasterMask & 1u) == 0u &&
                (runtime.preemptionPilotEndPicMasterMask & 1u) == 0u;
            preemptionPilotPassed = runtime.preemptionPilotStarted &&
                runtime.preemptionPilotEnded && irqChainConsistent &&
                timerSwitches >= 3u && resumptions >= 3u &&
                trustedDispatches != 0u && desktopPumps != 0u &&
                noVoluntaryYield && beginStateValid && endStateValid &&
                interruptStateValid && !runtime.preemptionPilotEligible &&
                !runtime.preemptionPilotActive && scheduledResult == GX_OK;
            preemption_pilot_log_boundary("begin",
                runtime.preemptionPilotStartPitTicks,
                runtime.preemptionPilotStartIrq0Dispatches,
                runtime.preemptionPilotStartTimerInterrupts,
                runtime.preemptionPilotStartIfEnabled,
                runtime.preemptionPilotStartPicMasterMask, beginState);
            preemption_pilot_log_boundary("end",
                runtime.preemptionPilotEndPitTicks,
                runtime.preemptionPilotEndIrq0Dispatches,
                runtime.preemptionPilotEndTimerInterrupts,
                runtime.preemptionPilotEndIfEnabled,
                runtime.preemptionPilotEndPicMasterMask, endState);
            serial::puts("[NATIVE-ELF-PREEMPTION-DIAG] deltas pitTicks=0x");
            serial::put_hex64(pitTickDelta);
            serial::puts(" irq0Dispatches=0x");
            serial::put_hex64(irq0DispatchDelta);
            serial::puts(" schedulerTimerInterrupts=0x");
            serial::put_hex64(timerInterrupts);
            serial::puts(" chainConsistent=");
            serial::puts(irqChainConsistent ? "yes\n" : "no\n");
#else
            preemptionPilotPassed = runtime.preemptionPilotStarted &&
                runtime.preemptionPilotEnded && timerInterrupts >= 3u &&
                timerSwitches >= 3u && resumptions >= 3u &&
                trustedDispatches != 0u &&
                desktopPumps != 0u && noVoluntaryYield &&
                !runtime.preemptionPilotEligible &&
                !runtime.preemptionPilotActive && scheduledResult == GX_OK;
#endif
            serial::puts("[NATIVE-ELF-PREEMPTION] appId=");
            serial::puts(package->id);
            serial::puts(" result=");
            serial::puts(preemptionPilotPassed ? "PASS" : "FAIL");
            serial::puts(" timerInterrupts=0x");
            serial::put_hex64(timerInterrupts);
            serial::puts(" preemptionDecisions=0x");
            serial::put_hex64(decisions);
            serial::puts(" timerDrivenSwitches=0x");
            serial::put_hex64(timerSwitches);
            serial::puts(" deferredRequests=0x");
            serial::put_hex64(deferred);
            serial::puts(" applicationResumptions=0x");
            serial::put_hex64(resumptions);
            serial::puts(" trustedDispatchesDuringWork=0x");
            serial::put_hex64(trustedDispatches);
            serial::puts(" desktopPumpsDuringWork=0x");
            serial::put_hex64(desktopPumps);
            serial::puts(" desktopInputCallbacksDuringWork=0x");
            serial::put_hex64(desktopInputCallbacks);
            serial::puts(" eligibilityRejections=0x");
            serial::put_hex64(rejections);
            serial::puts(" voluntaryYieldsDuringWork=0x");
            serial::put_hex64(noVoluntaryYield ? 0u :
                counter_delta(runtime.preemptionPilotEndYieldCount,
                              runtime.preemptionPilotStartYieldCount));
            serial::puts(" workload=bounded-no-host-calls\n");
        }
        serial::puts("[NATIVE-ELF] runtime="); serial::put_hex64(s_runtimeSequence);
        serial::puts(" execution=scheduled entryStackVerified=");
        serial::puts(runtime.entryStackVerified ? "yes" : "no");
        serial::puts(" exit result=0x");
        serial::put_hex32(static_cast<uint32_t>(scheduledResult));
        serial::puts(" returned="); serial::puts(runtime.entryReturned ? "yes" : "no");
        serial::puts(" schedulerState=");
        serial::puts(native_scheduler::stateName(terminalSnapshot.state));
        serial::puts(" dispatches=0x");
        serial::put_hex64(terminalSnapshot.dispatchCount);
        serial::puts(" stackReleased=");
        serial::puts(terminalSnapshot.stackAllocated ? "no" : "yes");
        serial::puts(" schedulerFaultKind=0x");
        serial::put_hex32(static_cast<uint32_t>(runtime.schedulerFaultKind));
        serial::puts(" yields=0x"); serial::put_hex64(runtime.yieldCount);
        serial::puts(" inputEvents=0x"); serial::put_hex64(runtime.inputEventCount);
        serial::putc('\n');

        log_breadcrumb(&runtime, "22 RUNTIME_CLEANUP");
        app_audio::backend_instance().stop_owner(runtime.audioOwner);
        if (runtime.owner) {
            abi_begin(&runtime, NativeAbiOperation::CloseWindow);
            if (runtime.owner->window()) runtime.owner->requestClose();
            delete runtime.owner;
            runtime.owner = nullptr;
            abi_complete(&runtime, NativeAbiOperation::CloseWindow);
        }
        release_image(&runtime);
        delete[] runtime.verifiedElf;
        runtime.image = nullptr;
        runtime.verifiedElf = nullptr;
        s_activeRuntime = nullptr;
        gxos_native_set_fault_recovery(0u, 0u);

        const managed_execution::Result lifecycleResult = runtime.entryStarted
            ? executions.complete(runtime.executionHandle, runtime.faulted,
                !runtime.faulted, static_cast<uint32_t>(scheduledResult),
                static_cast<uint32_t>(runtime.faultVector),
                static_cast<uint32_t>(runtime.faultErrorCode), true)
            : executions.discardBeforeEntry(runtime.executionHandle);
        if (lifecycleResult != managed_execution::Result::Ok) {
            serial::puts("[NATIVE-ELF-SCHEDULER] lifecycle finalization failed result=");
            serial::puts(managed_execution::resultName(lifecycleResult));
            serial::putc('\n');
        } else if (runtime.entryStarted) {
            serial::puts("[MANAGED-EXECUTION] id=0x");
            serial::put_hex64(runtime.executionHandle.runtimeId);
            serial::puts(" generation=0x");
            serial::put_hex32(runtime.executionHandle.generation);
            serial::puts(" state=");
            serial::puts(runtime.faulted ? "Faulted" : "Exited");
            serial::puts(" hasExitStatus=");
            serial::puts(runtime.faulted ? "no" : "yes");
            if (!runtime.faulted) {
                serial::puts(" exitStatus=0x");
                serial::put_hex32(static_cast<uint32_t>(scheduledResult));
            }
            serial::puts(" resourcesReleased=yes schedulerStackReaped=yes\n");
        }
        const bool cooperativeYieldProved = runtime.yieldCount != 0u;
        const bool schedulerExecutionProved = runtime.preemptionPilot
            ? preemptionPilotPassed : cooperativeYieldProved;
        log_runtime(&runtime, runtime.faulted
            ? "scheduled lifecycle FAULT resources released after execution stopped"
            : (contextCompleted && runtime.entryReturned && schedulerExecutionProved &&
               scheduledResult == GX_OK
                ? (runtime.preemptionPilot
                    ? "scheduled lifecycle PASS timer-preempt/resume/return/cleanup"
                    : "scheduled lifecycle PASS yield/resume/return/cleanup")
                : "scheduled lifecycle FAIL entry, scheduling, or cleanup result"));
        return contextCompleted && runtime.entryReturned &&
            (runtime.preemptionPilot ? preemptionPilotPassed : cooperativeYieldProved) &&
            runtime.entryStackVerified && !runtime.faulted &&
            scheduledResult == GX_OK;
    }
    const managed_execution::Result startExecution = executions.markRunning(executionHandle);
    if (startExecution != managed_execution::Result::Ok) {
        (void)executions.discardBeforeEntry(executionHandle);
        delete[] runtime.stack;
        release_image(&runtime);
        delete[] runtime.verifiedElf;
        runtime.stack = nullptr;
        runtime.image = nullptr;
        runtime.verifiedElf = nullptr;
        serial::puts("[NATIVE-ELF] managed execution start failed result=");
        serial::puts(managed_execution::resultName(startExecution));
        serial::putc('\n');
        return false;
    }
    serial::puts("[MANAGED-EXECUTION] id=0x");
    serial::put_hex64(executionHandle.runtimeId);
    serial::puts(" generation=0x");
    serial::put_hex32(executionHandle.generation);
    serial::puts(" kind=managed-native-elf state=Running appId=");
    serial::puts(package->id);
    serial::puts(" launchAttributionId=0x");
    serial::put_hex64(s_lastLaunchAttribution.launchInstanceId);
    serial::puts(" owner=");
    serial::puts(launch_owner_name(s_lastLaunchAttribution.ownerKind));
    serial::puts(" userId=0x");
    serial::put_hex64(s_lastLaunchAttribution.userId);
    serial::puts(" sessionGeneration=0x");
    serial::put_hex64(s_lastLaunchAttribution.sessionGeneration);
    serial::putc('\n');
    s_lastLaunchAttribution.state = LaunchLifecycleState::Running;
    s_activeRuntime = &runtime;
    log_breadcrumb(&runtime, "04 GX_MAIN_ENTER");
    gx_result result = gxos_native_call_on_stack(runtime.entry, &runtime.context,
        runtime.stack + kRuntimeStackBytes);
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
    delete[] runtime.stack;
    release_image(&runtime);
    delete[] runtime.verifiedElf;
    runtime.stack = nullptr;
    runtime.image = nullptr;
    runtime.verifiedElf = nullptr;
    s_activeRuntime = nullptr;
    gxos_native_set_fault_recovery(0, 0);
    const managed_execution::Result completedExecution = executions.complete(
        executionHandle, runtime.faulted, !runtime.faulted,
        static_cast<uint32_t>(result), static_cast<uint32_t>(runtime.faultVector),
        static_cast<uint32_t>(runtime.faultErrorCode), true);
    if (completedExecution != managed_execution::Result::Ok) {
        serial::puts("[NATIVE-ELF] managed execution completion failed result=");
        serial::puts(managed_execution::resultName(completedExecution));
        serial::putc('\n');
    } else {
        serial::puts("[MANAGED-EXECUTION] id=0x");
        serial::put_hex64(executionHandle.runtimeId);
        serial::puts(" generation=0x");
        serial::put_hex32(executionHandle.generation);
        serial::puts(" state=");
        serial::puts(runtime.faulted ? "Faulted" : "Exited");
        serial::puts(" hasExitStatus=");
        serial::puts(runtime.faulted ? "no" : "yes");
        if (!runtime.faulted) {
            serial::puts(" exitStatus=0x");
            serial::put_hex32(static_cast<uint32_t>(result));
        } else {
            serial::puts(" faultVector=0x");
            serial::put_hex32(static_cast<uint32_t>(runtime.faultVector));
            serial::puts(" faultErrorCode=0x");
            serial::put_hex32(static_cast<uint32_t>(runtime.faultErrorCode));
        }
        serial::puts(" resourcesReleased=yes\n");
    }
    log_runtime(&runtime, result == GX_OK ? "lifecycle PASS window/resource cleanup complete" : "lifecycle FAIL app-returned-error");
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
    if (pacmanSmokePassed) {
        serial::puts("[PACMAN-SMOKE] result=PASS proof=approved-entry-clean-return-presented-frame-key-events\n");
    }
#endif
    return result == GX_OK;
}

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
    if (!begin_launch_attribution(package)) return false;
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
    if (!package_source_unchanged(package) || !verify_current_manifest(package)) {
        (void)evaluate_launch_policy(package, nullptr, false, true);
        log_security_reject("package-source-or-manifest-rejected-at-launch");
        s_lastLaunchAttribution.state = LaunchLifecycleState::Rejected;
        return false;
    }
#endif
    s_launchInProgress = true;
    const bool result = run_package(package);
    s_launchInProgress = false;
    if (s_lastLaunchAttribution.state != LaunchLifecycleState::Rejected) {
        s_lastLaunchAttribution.state = result
            ? LaunchLifecycleState::Completed : LaunchLifecycleState::Failed;
    }
    return result;
}

bool queryLastLaunchAttribution(LaunchAttributionV1* output) {
    if (!output || s_lastLaunchAttribution.version != 1u) return false;
    *output = s_lastLaunchAttribution;
    return true;
}

managed_execution::Result queryExecutionInstance(
    const managed_execution::Handle& handle,
    managed_execution::SnapshotV1* output) {
    return managed_execution::runtime().query(handle, output);
}

managed_execution::Result enumerateExecutionInstances(
    managed_execution::SnapshotV1* output, size_t outputCapacity,
    size_t* outputCount) {
    return managed_execution::runtime().enumerate(output, outputCapacity, outputCount);
}

managed_execution::Result requestExecutionTermination(
    const managed_execution::Handle& handle) {
    return managed_execution::runtime().requestTermination(handle);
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
bool queryLastLaunchAttribution(LaunchAttributionV1*) { return false; }
managed_execution::Result queryExecutionInstance(
    const managed_execution::Handle&, managed_execution::SnapshotV1*) {
    return managed_execution::Result::NotFound;
}
managed_execution::Result enumerateExecutionInstances(
    managed_execution::SnapshotV1* output, size_t outputCapacity,
    size_t* outputCount) {
    if (!outputCount || (outputCapacity != 0u && !output))
        return managed_execution::Result::InvalidArgument;
    *outputCount = 0u;
    return managed_execution::Result::Ok;
}
managed_execution::Result requestExecutionTermination(
    const managed_execution::Handle&) {
    return managed_execution::Result::TerminationUnsupported;
}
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

namespace kernel { namespace application_recovery_view {
size_t enumerate(Row* rows, size_t capacity) {
#if defined(ARCH_AMD64)
    if (!rows || !capacity) return 0;
    auto& executions = managed_execution::runtime();
    managed_execution::SnapshotV1 records[managed_execution::kMaximumRecords]{};
    size_t count = 0;
    if (executions.enumerate(records, managed_execution::kMaximumRecords, &count) !=
        managed_execution::Result::Ok) return 0;
    size_t written = 0;
    // Show the most recently started records first.
    while (written < capacity && written < count) {
        size_t best = count;
        for (size_t n = 0; n < count; ++n)
            if (records[n].version && (best == count ||
                records[n].startSequence > records[best].startSequence)) best = n;
        if (best == count) break;
        const auto& x = records[best];
        native_app_health::SnapshotV1 h{};
        native_app_recovery::SnapshotV1 r{}, outcome{};
        bool monitored = native_elf::s_health.queryExecution(x.handle, executions, &h) ==
            native_app_health::Result::Ok;
        auto& recovery = native_app_recovery::runtime();
        bool supported = monitored && recovery.supports(h.identity);
        bool requested = monitored && recovery.queryTarget(h.identity, executions, &r) ==
            native_app_recovery::Result::Ok;
        application_recovery_policy::Decision decision{
            application_recovery_policy::Eligibility::MonitoringUnavailable, 0, 0};
        if (monitored) decision = application_recovery_policy::runtime().evaluate(
            h.identity, native_elf::health_clock(), native_elf::s_health, recovery, executions);
        bool terminal = monitored && application_recovery_policy::runtime().lastOutcome(
            h.identity, executions, &outcome);
        native_app_recovery::SnapshotV1 latestTerminal{};
        if (monitored && recovery.queryLastTerminal(h.identity, executions, &latestTerminal) ==
            native_app_recovery::Result::Ok && (!terminal || latestTerminal.handle.id > outcome.handle.id)) {
            outcome = latestTerminal; terminal = true;
        }
        rows[written++] = makeRow(x, monitored ? &h : nullptr, supported,
                                  requested ? &r : nullptr, terminal ? &outcome : nullptr, decision);
        records[best].version = 0;
    }
    return written;
#else
    (void)rows; (void)capacity; return 0;
#endif
}
native_app_recovery::Result request(native_app_health::Identity selected) {
#if defined(ARCH_AMD64)
    native_app_recovery::Handle handle{};
    return application_recovery_policy::runtime().request(selected, native_elf::health_clock(),
        native_elf::s_health, native_app_recovery::runtime(), managed_execution::runtime(), &handle);
#else
    (void)selected; return native_app_recovery::Result::Unavailable;
#endif
}
} }
