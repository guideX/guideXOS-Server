//
// Input Manager - Implementation
//
// Unified input abstraction layer with automatic fallback between
// input sources based on priority and availability.
//
// Copyright (c) 2026 guideXOS Server
//

#include "include/kernel/input_manager.h"
#include "include/kernel/arch.h"
#include "include/kernel/modern_input_diagnostics.h"
#include "include/kernel/serial_debug.h"

// Include available input backends
#if ARCH_HAS_PS2
#include "include/kernel/ps2mouse.h"
#include "include/kernel/ps2keyboard.h"
#endif

#if ARCH_HAS_USB
#include "include/kernel/xhci.h"
#endif

#if ARCH_HAS_USB
#include "include/kernel/usb_hid.h"
#endif

// VirtIO input is optional
#if defined(KERNEL_HAS_VIRTIO_INPUT)
#include "include/kernel/virtio_input.h"
#endif

namespace kernel {
namespace input {

// ================================================================
// Internal state
// ================================================================

static MouseState    s_mouse;
static KeyboardState s_keyboard;

static int32_t s_screenWidth  = 1024;
static int32_t s_screenHeight = 768;

// Available sources bitmask
static uint8_t s_availableSources = 0;
static uint8_t s_availableKeyboardSources = 0;
static uint8_t s_configuredSources = 0;
static uint8_t s_configuredKeyboardSources = 0;
static uint8_t s_initializedSources = 0;
static uint8_t s_initializedKeyboardSources = 0;

// Active sources
static InputSource s_activeMouseSource    = InputSource::None;
static InputSource s_activeKeyboardSource = InputSource::None;

// Preferred source override (0 = auto)
static InputSource s_preferredSource = InputSource::None;

struct KeyboardDeviceState {
    bool active;
    bool pendingRelease;
    InputSource source;
    uint16_t deviceId;
    KeyboardReportState state;
};

static const uint8_t kKeyboardDeviceCapacity = 8u;
static KeyboardDeviceState s_keyboardDevices[kKeyboardDeviceCapacity] = {};
static KeyboardEventQueue s_keyboardEvents;
static uint32_t s_keyboardTraceCount = 0u;
static bool s_keyboardOverflowLogged = false;

static display_input::DisplayInputMapper s_displayMapper;
static bool s_mappingDiagnosticsEnabled = false;
static uint32_t s_mappingDiagnosticLimit = 0;
static uint32_t s_mappingDiagnosticCount = 0;
static int32_t s_lastPs2X = 0;
static int32_t s_lastPs2Y = 0;

static void select_keyboard_source(bool verbose = true);
static void flush_pending_keyboard_releases();

static void publish_provider_state()
{
    modern_input_diagnostics::record_input_provider_state(
        s_configuredKeyboardSources, s_availableKeyboardSources,
        s_initializedKeyboardSources,
        static_cast<uint8_t>(s_preferredSource),
        static_cast<uint8_t>(s_activeKeyboardSource),
        s_configuredSources, s_availableSources, s_initializedSources,
        static_cast<uint8_t>(s_preferredSource),
        static_cast<uint8_t>(s_activeMouseSource));
}

// ================================================================
// Helpers
// ================================================================

static void memzero(void* dst, uint32_t len)
{
    uint8_t* p = static_cast<uint8_t*>(dst);
    for (uint32_t i = 0; i < len; ++i) p[i] = 0;
}

static void put_decimal(int32_t value)
{
    char buffer[12];
    uint32_t index = sizeof(buffer) - 1u;
    buffer[index] = '\0';
    bool negative = value < 0;
    uint32_t magnitude = negative
        ? static_cast<uint32_t>(-(static_cast<int64_t>(value)))
        : static_cast<uint32_t>(value);
    do {
        buffer[--index] = static_cast<char>('0' + (magnitude % 10u));
        magnitude /= 10u;
    } while (magnitude != 0u && index > 0u);
    if (negative && index > 0u) buffer[--index] = '-';
    serial::puts(&buffer[index]);
}

static void log_mapping_event(const display_input::DisplayPointerEvent& event)
{
    if (!s_mappingDiagnosticsEnabled ||
        s_mappingDiagnosticCount >= s_mappingDiagnosticLimit) return;
    ++s_mappingDiagnosticCount;
    serial::puts("[INPUT-MAP] seq=");
    serial::put_hex32(event.sequence);
    serial::puts(" source=");
    serial::puts(display_input::pointerSourceName(event.sourceType));
    serial::puts(" mode=");
    serial::puts(display_input::pointerCoordinateModeName(event.coordinateMode));
    serial::puts(" head=");
    put_decimal(event.sourceHead);
    serial::puts(" monitor=");
    put_decimal(event.sourceMonitor);
    serial::puts(" raw=");
    put_decimal(event.rawX);
    serial::puts(",");
    put_decimal(event.rawY);
    serial::puts(" local=");
    put_decimal(event.localX);
    serial::puts(",");
    put_decimal(event.localY);
    serial::puts(" virtual=");
    put_decimal(event.virtualX);
    serial::puts(",");
    put_decimal(event.virtualY);
    serial::puts(" dxdy=");
    put_decimal(event.relativeDx);
    serial::puts(",");
    put_decimal(event.relativeDy);
    serial::puts(" buttons=");
    serial::put_hex8(event.buttonMask);
    serial::puts(" wheel=");
    put_decimal(event.wheelDelta);
    serial::puts(" fallback=");
    serial::puts(event.fallbackUsed ? "yes" : "no");
    serial::puts(" clamped=");
    serial::puts(event.clamped ? "yes" : "no");
    serial::puts(" capture=external mappingReason=");
    serial::puts(event.mappingReason);
    serial::puts(" valid=");
    serial::puts(event.valid ? "yes\n" : "no\n");
}

static void apply_mapping_event(const display_input::DisplayPointerEvent& event,
                                InputSource source)
{
    const bool moved = event.virtualX != s_mouse.x || event.virtualY != s_mouse.y;
    const bool buttonsChanged = event.buttonMask != s_mouse.buttons;
    const bool rejectedActivity = event.relativeDx != 0 || event.relativeDy != 0 ||
        buttonsChanged || event.wheelDelta != 0;
    modern_input_diagnostics::record_mouse_event(
        static_cast<uint8_t>(source), event.virtualX, event.virtualY,
        event.buttonMask, moved, buttonsChanged,
        event.valid || !rejectedActivity);
    s_mouse.mapping = event;
    s_mouse.x = event.virtualX;
    s_mouse.y = event.virtualY;
    s_mouse.mode = event.coordinateMode == display_input::PointerCoordinateMode::Relative
        ? PositionMode::Relative : PositionMode::Absolute;
    s_mouse.source = source;
    s_mouse.buttons = event.buttonMask;
    s_mouse.scrollY = static_cast<int8_t>(event.wheelDelta);
    s_mouse.scrollX = 0;
    log_mapping_event(event);
}

static bool keyboard_states_equal(const KeyboardReportState& left,
                                  const KeyboardReportState& right)
{
    if (left.modifiers != right.modifiers) return false;
    for (uint32_t i = 0u; i < 6u; ++i) {
        if (left.usages[i] != right.usages[i]) return false;
    }
    return true;
}

static int32_t find_keyboard_device(InputSource source, uint16_t deviceId)
{
    for (uint8_t i = 0u; i < kKeyboardDeviceCapacity; ++i) {
        if (s_keyboardDevices[i].active &&
            s_keyboardDevices[i].source == source &&
            s_keyboardDevices[i].deviceId == deviceId) return i;
    }
    return -1;
}

static int32_t allocate_keyboard_device()
{
    for (uint8_t i = 0u; i < kKeyboardDeviceCapacity; ++i) {
        if (!s_keyboardDevices[i].active &&
            !s_keyboardDevices[i].pendingRelease) return i;
    }
    return -1;
}

static void log_keyboard_transition(const KeyboardEvent& event)
{
    if (s_keyboardTraceCount >= 128u) return;
    ++s_keyboardTraceCount;
    serial::puts("[INPUT-R12] source=");
    serial::puts(keyboard_source_name(event.source));
    serial::puts(" device=0x");
    serial::put_hex32(event.deviceId);
    serial::puts(" usage=0x");
    serial::put_hex8(event.usage);
    serial::puts(" logical=0x");
    serial::put_hex32(event.keyCode);
    serial::puts(" action=");
    serial::puts(event.action == KeyAction::Down ? "DOWN" : "UP");
    serial::puts(" modifiers=0x");
    serial::put_hex8(event.modifiers);
    serial::puts(" text=0x");
    serial::put_hex8(static_cast<uint8_t>(event.text));
    serial::puts(" queue=PUBLISHED\n");
}

static void record_keyboard_batch(const KeyboardEvent* events, uint32_t count)
{
    for (uint32_t i = 0u; i < count; ++i) {
        const KeyboardEvent& event = events[i];
        modern_input_diagnostics::record_keyboard_transition(
            static_cast<uint8_t>(event.source), event.usage, event.keyCode,
            event.modifiers, static_cast<uint8_t>(event.action));
        log_keyboard_transition(event);
    }
}

static void clear_keyboard_device(KeyboardDeviceState* device)
{
    if (device == nullptr) return;
    device->active = false;
    device->pendingRelease = false;
    device->source = InputSource::None;
    device->deviceId = 0u;
    device->state = {};
}

static void update_active_keyboard_state()
{
    for (uint8_t i = 0u; i < kKeyboardDeviceCapacity; ++i) {
        if (s_keyboardDevices[i].active &&
            s_keyboardDevices[i].source == s_activeKeyboardSource) {
            s_keyboard.modifiers = s_keyboardDevices[i].state.modifiers;
            for (uint32_t k = 0u; k < 6u; ++k)
                s_keyboard.keys[k] = s_keyboardDevices[i].state.usages[k];
            s_keyboard.source = s_activeKeyboardSource;
            s_keyboard.dirty = true;
            return;
        }
    }
    s_keyboard.modifiers = keyboard_modifiers();
    for (uint32_t k = 0u; k < 6u; ++k) s_keyboard.keys[k] = 0u;
    s_keyboard.source = s_activeKeyboardSource;
    s_keyboard.dirty = true;
}

static void flush_pending_keyboard_releases()
{
    KeyboardReportState released = {};
    KeyboardEvent events[kKeyboardMaxReportTransitions] = {};
    for (uint8_t i = 0u; i < kKeyboardDeviceCapacity; ++i) {
        KeyboardDeviceState* device = &s_keyboardDevices[i];
        if (!device->pendingRelease) continue;
        uint32_t count = 0u;
        if (!build_keyboard_transitions(device->source, device->deviceId,
                device->state, released, events,
                kKeyboardMaxReportTransitions, &count)) {
            continue;
        }
        if (count != 0u && !s_keyboardEvents.push_batch(events, count)) continue;
        record_keyboard_batch(events, count);
        clear_keyboard_device(device);
    }
}

// ================================================================
// Source detection and initialization
// ================================================================

static void detect_sources(bool verbose = true)
{
    s_availableSources = 0;
    s_availableKeyboardSources = 0;

#if ARCH_HAS_USB && defined(KERNEL_HAS_USB_HID)
    if (usb_hid::has_mouse()) {
        s_availableSources |= (1 << static_cast<uint8_t>(InputSource::USB_HID));
        if (verbose) serial::puts("[INPUT] USB HID mouse detected\n");
    }
#endif

#if ARCH_HAS_USB
    if (usb_hid::has_keyboard()) {
        s_availableKeyboardSources |= (1u << static_cast<uint8_t>(InputSource::USB_HID));
        if (verbose) serial::puts("[INPUT] USB HID keyboard detected\n");
    }
#endif

#if ARCH_HAS_PS2
    s_availableSources |= (1 << static_cast<uint8_t>(InputSource::PS2));
    if (verbose) serial::puts("[INPUT] PS/2 mouse available\n");
    s_availableKeyboardSources |= (1u << static_cast<uint8_t>(InputSource::PS2));
    if (verbose) serial::puts("[INPUT] PS/2 keyboard available\n");
#endif

#if defined(KERNEL_HAS_VIRTIO_INPUT)
    if (virtio_input::has_mouse()) {
        s_availableSources |= (1 << static_cast<uint8_t>(InputSource::VirtIO));
        if (verbose) serial::puts("[INPUT] VirtIO input detected\n");
    }
    if (virtio_input::has_keyboard()) {
        s_availableKeyboardSources |= (1u << static_cast<uint8_t>(InputSource::VirtIO));
        if (verbose) serial::puts("[INPUT] VirtIO keyboard detected\n");
    }
#endif

    // Platform-specific sources would be detected here
    // (ADB on Mac, Sun mouse on SPARC, etc.)
}

static void select_best_source(bool verbose = true)
{
    // Select mouse source based on priority
    // Priority: USB_HID > PS2 > VirtIO > Platform
    
    InputSource candidates[] = {
        InputSource::USB_HID,
        InputSource::PS2,
        InputSource::VirtIO,
        InputSource::Platform,
    };

    // Mouse selection remains independent from keyboard source ownership.
    bool preferredMouseSelected = false;
    if (s_preferredSource != InputSource::None) {
        if (is_source_available(s_preferredSource)) {
            s_activeMouseSource = s_preferredSource;
            preferredMouseSelected = true;
            if (verbose) {
                serial::puts("[INPUT] Using preferred source: ");
                serial::puts(source_name(s_preferredSource));
                serial::putc('\n');
            }
        }
    }

    // Auto-select best available source
    if (!preferredMouseSelected) {
        s_activeMouseSource = InputSource::None;
        for (auto src : candidates) {
            if (is_source_available(src)) {
                s_activeMouseSource = src;
                break;
            }
        }
    }

    select_keyboard_source(verbose);
    publish_provider_state();

    if (verbose) {
        if (s_activeMouseSource != InputSource::None) {
            serial::puts("[INPUT] Active mouse source: ");
            serial::puts(source_name(s_activeMouseSource));
            serial::putc('\n');
        } else {
            serial::puts("[INPUT] WARNING: No mouse input source available\n");
        }
    }
}

static void select_keyboard_source(bool verbose)
{
    const InputSource oldSource = s_activeKeyboardSource;
    s_activeKeyboardSource = choose_keyboard_source(
        s_availableKeyboardSources, s_preferredSource);

    if (oldSource != s_activeKeyboardSource && verbose) {
        serial::puts("[INPUT-R12] active keyboard source=");
        serial::puts(keyboard_source_name(s_activeKeyboardSource));
        serial::putc('\n');
    }
    if (oldSource != s_activeKeyboardSource) {
        modern_input_diagnostics::record_keyboard_source_selected(
            static_cast<uint8_t>(s_activeKeyboardSource));
        s_keyboard.source = s_activeKeyboardSource;
        s_keyboard.dirty = true;
        if (s_activeKeyboardSource == InputSource::USB_HID) {
            s_keyboard.modifiers = 0u;
            for (uint32_t k = 0u; k < 6u; ++k) s_keyboard.keys[k] = 0u;
            for (uint8_t i = 0u; i < kKeyboardDeviceCapacity; ++i) {
                if (s_keyboardDevices[i].active &&
                    s_keyboardDevices[i].source == InputSource::USB_HID) {
                    s_keyboard.modifiers = s_keyboardDevices[i].state.modifiers;
                    for (uint32_t k = 0u; k < 6u; ++k)
                        s_keyboard.keys[k] = s_keyboardDevices[i].state.usages[k];
                    break;
                }
            }
        } else {
            s_keyboard.modifiers = 0u;
            for (uint32_t k = 0u; k < 6u; ++k) s_keyboard.keys[k] = 0u;
            if (s_activeKeyboardSource == InputSource::PS2) {
                s_keyboard.modifiers = keyboard_modifiers();
            }
        }
    }
}

// ================================================================
// Poll handlers for each source
// ================================================================

#if ARCH_HAS_PS2
static void poll_ps2_mouse()
{
    // PS/2 uses interrupt-driven updates, so we just read current state
    // The IRQ handler has already updated the internal state
    
    int32_t x = ps2mouse::get_x();
    int32_t y = ps2mouse::get_y();
    int32_t dx = x - s_lastPs2X;
    int32_t dy = y - s_lastPs2Y;
    s_lastPs2X = x;
    s_lastPs2Y = y;
    uint8_t buttons = ps2mouse::get_buttons();
    int8_t scroll = ps2mouse::get_scroll_delta();

    display_input::DisplayPointerEvent event = s_displayMapper.mapRelativePointer(
        display_input::PointerSourceType::Ps2Relative, dx, dy, buttons, scroll);
    // Check if anything changed
    if (event.virtualX != s_mouse.x || event.virtualY != s_mouse.y ||
        buttons != s_mouse.buttons || scroll != 0) {
        s_mouse.dirty = true;
    }
    apply_mapping_event(event, InputSource::PS2);
}
#endif

#if ARCH_HAS_USB && defined(KERNEL_HAS_USB_HID)
static void poll_usb_hid_mouse()
{
    // Poll USB HID subsystem
    usb_hid::poll();
    
    const usb_hid::MouseState* usbMouse = usb_hid::get_mouse_state();
    if (!usbMouse) return;
    
    int32_t dx = usbMouse->dx;
    int32_t dy = usbMouse->dy;
    display_input::DisplayPointerEvent event = s_displayMapper.mapRelativePointer(
        display_input::PointerSourceType::UsbRelative, dx, dy,
        usbMouse->buttons, usbMouse->wheel);
    // Check if anything changed
    if (event.virtualX != s_mouse.x || event.virtualY != s_mouse.y ||
        usbMouse->buttons != s_mouse.buttons || usbMouse->wheel != 0) {
        s_mouse.dirty = true;
    }
    apply_mapping_event(event, InputSource::USB_HID);
}
#endif // ARCH_HAS_USB && KERNEL_HAS_USB_HID

#if defined(KERNEL_HAS_VIRTIO_INPUT)
static void poll_virtio_input()
{
    virtio_input::poll();
    
    const virtio_input::MouseState* vioMouse = virtio_input::get_mouse_state();
    if (!vioMouse) return;
    
    // VirtIO input typically provides absolute coordinates
    display_input::DisplayPointerEvent event;
    if (vioMouse->is_absolute) {
        event = s_displayMapper.mapUnknownHeadAbsolute(
            display_input::PointerSourceType::VirtioInputAbsolute,
            vioMouse->x, vioMouse->y, 0, 32767, 0, 32767,
            s_screenWidth, s_screenHeight, vioMouse->buttons, vioMouse->wheel);
    } else {
        event = s_displayMapper.mapRelativePointer(
            display_input::PointerSourceType::VirtioInputRelative,
            vioMouse->x, vioMouse->y, vioMouse->buttons, vioMouse->wheel);
    }
    if (event.virtualX != s_mouse.x || event.virtualY != s_mouse.y ||
        vioMouse->buttons != s_mouse.buttons || vioMouse->wheel != 0) {
        s_mouse.dirty = true;
    }
    apply_mapping_event(event, InputSource::VirtIO);
}
#endif

// ================================================================
// Public API implementation
// ================================================================

void init(uint32_t screen_width, uint32_t screen_height)
{
    serial::puts("[INPUT] Initializing input manager\n");
    
    s_screenWidth = static_cast<int32_t>(screen_width);
    s_screenHeight = static_cast<int32_t>(screen_height);
    
    // Initialize state
    memzero(&s_mouse, sizeof(s_mouse));
    memzero(&s_keyboard, sizeof(s_keyboard));
    memzero(s_keyboardDevices, sizeof(s_keyboardDevices));
    s_availableSources = 0u;
    s_availableKeyboardSources = 0u;
    s_configuredSources = 0u;
    s_configuredKeyboardSources = 0u;
    s_initializedSources = 0u;
    s_initializedKeyboardSources = 0u;
    s_activeMouseSource = InputSource::None;
    s_activeKeyboardSource = InputSource::None;
    s_keyboardEvents.reset();
    s_keyboardTraceCount = 0u;
    s_keyboardOverflowLogged = false;
    
    // Center mouse on screen
    s_mouse.x = s_screenWidth / 2;
    s_mouse.y = s_screenHeight / 2;
    s_displayMapper.reset();
    s_displayMapper.configureVirtualDesktop(0, 0, s_screenWidth, s_screenHeight);
    s_displayMapper.setMonitor(0, 1, 0, 0, s_screenWidth, s_screenHeight, true);
    s_displayMapper.setCursor(s_mouse.x, s_mouse.y);
    s_lastPs2X = s_mouse.x;
    s_lastPs2Y = s_mouse.y;
    s_mappingDiagnosticCount = 0;
    
#if ARCH_HAS_USB
    s_configuredSources |= static_cast<uint8_t>(1u << static_cast<uint8_t>(InputSource::USB_HID));
    s_configuredKeyboardSources |= static_cast<uint8_t>(1u << static_cast<uint8_t>(InputSource::USB_HID));
    // Initialize USB HID subsystem
    usb_hid::init();
    s_initializedSources |= static_cast<uint8_t>(1u << static_cast<uint8_t>(InputSource::USB_HID));
    s_initializedKeyboardSources |= static_cast<uint8_t>(1u << static_cast<uint8_t>(InputSource::USB_HID));
#endif
    
#if ARCH_HAS_PS2
    s_configuredSources |= static_cast<uint8_t>(1u << static_cast<uint8_t>(InputSource::PS2));
    s_configuredKeyboardSources |= static_cast<uint8_t>(1u << static_cast<uint8_t>(InputSource::PS2));
    // PS/2 is initialized separately in main.cpp for now
    // (needs IRQ handler registration)
    s_initializedSources |= static_cast<uint8_t>(1u << static_cast<uint8_t>(InputSource::PS2));
    s_initializedKeyboardSources |= static_cast<uint8_t>(1u << static_cast<uint8_t>(InputSource::PS2));
#endif

#if defined(KERNEL_HAS_VIRTIO_INPUT)
    s_configuredSources |= static_cast<uint8_t>(1u << static_cast<uint8_t>(InputSource::VirtIO));
    s_configuredKeyboardSources |= static_cast<uint8_t>(1u << static_cast<uint8_t>(InputSource::VirtIO));
    virtio_input::init(screen_width, screen_height);
    s_initializedSources |= static_cast<uint8_t>(1u << static_cast<uint8_t>(InputSource::VirtIO));
    s_initializedKeyboardSources |= static_cast<uint8_t>(1u << static_cast<uint8_t>(InputSource::VirtIO));
#endif
    
    // Detect available sources
    detect_sources();
    
    // Select best source
    select_best_source();
    
    serial::puts("[INPUT] Input manager initialized\n");
}

bool configure_display_layout(
    int32_t left, int32_t top, int32_t right, int32_t bottom,
    const display_input::DisplayInputMonitor* monitors, uint8_t monitorCount)
{
    if (monitors == nullptr || monitorCount == 0 ||
        monitorCount > display_input::kDisplayInputMaxMonitors) return false;
    s_displayMapper.reset();
    s_displayMapper.configureVirtualDesktop(left, top, right, bottom);
    for (uint8_t i = 0; i < monitorCount; ++i) {
        const display_input::DisplayInputMonitor& monitor = monitors[i];
        if (!s_displayMapper.setMonitor(
                i, monitor.id, monitor.virtualX, monitor.virtualY,
                monitor.width, monitor.height, monitor.primary,
                monitor.enabled, monitor.assignedX, monitor.assignedY,
                monitor.assignedWidth, monitor.assignedHeight)) {
            return false;
        }
    }
    s_displayMapper.configureVirtualDesktop(left, top, right, bottom);
    s_displayMapper.setCursor(s_mouse.x, s_mouse.y);
#if ARCH_HAS_PS2
    s_lastPs2X = ps2mouse::get_x();
    s_lastPs2Y = ps2mouse::get_y();
#else
    s_lastPs2X = s_mouse.x;
    s_lastPs2Y = s_mouse.y;
#endif
    return true;
}

void set_mapping_diagnostics(bool enabled, uint32_t eventLimit)
{
    s_mappingDiagnosticsEnabled = enabled;
    s_mappingDiagnosticLimit = eventLimit;
    s_mappingDiagnosticCount = 0;
}

void poll()
{
    flush_pending_keyboard_releases();
    refresh_keyboard_sources();
#if ARCH_HAS_USB
    // Drain asynchronous xHCI report completions independently of the selected
    // pointer source. The HID class driver publishes keyboard state transitions
    // to this manager; desktop dispatch happens after this bounded poll returns.
    usb::xhci::controller::poll_events();
#endif
    refresh_keyboard_sources();

    // Poll based on active source
    switch (s_activeMouseSource) {
#if ARCH_HAS_USB && defined(KERNEL_HAS_USB_HID)
        case InputSource::USB_HID:
            poll_usb_hid_mouse();
            break;
#endif
            
#if ARCH_HAS_PS2
        case InputSource::PS2:
            poll_ps2_mouse();
            break;
#endif

#if defined(KERNEL_HAS_VIRTIO_INPUT)
        case InputSource::VirtIO:
            poll_virtio_input();
            break;
#endif

        case InputSource::Platform:
            // Platform-specific polling would go here
            break;
            
        case InputSource::None:
        default:
            break;
    }
    
    // Periodically re-check for new devices (e.g., USB hotplug)
    // This could be optimized with a counter to avoid checking every poll
    static uint32_t pollCount = 0;
    if (++pollCount >= 1000) {
        pollCount = 0;
        
        InputSource oldSource = s_activeMouseSource;
        detect_sources(false);
        select_best_source(false);
        
        if (s_activeMouseSource != oldSource) {
            serial::puts("[INPUT] Input source changed to: ");
            serial::puts(source_name(s_activeMouseSource));
            serial::putc('\n');
        }
    }
}

// ----------------------------------------------------------------
// Mouse accessors
// ----------------------------------------------------------------

int32_t mouse_x()       { return s_mouse.x; }
int32_t mouse_y()       { return s_mouse.y; }
uint8_t mouse_buttons() { return s_mouse.buttons; }

int8_t mouse_scroll_y()
{
    int8_t scroll = s_mouse.scrollY;
    s_mouse.scrollY = 0;
    return scroll;
}

int8_t mouse_scroll_x()
{
    int8_t scroll = s_mouse.scrollX;
    s_mouse.scrollX = 0;
    return scroll;
}

bool mouse_dirty()       { return s_mouse.dirty; }
void mouse_clear_dirty() { s_mouse.dirty = false; }

InputSource mouse_source()         { return s_activeMouseSource; }
PositionMode mouse_position_mode() { return s_mouse.mode; }

const MouseState* get_mouse_state() { return &s_mouse; }
const display_input::DisplayPointerEvent* get_last_pointer_event() { return &s_mouse.mapping; }
const display_input::DisplayInputMapperCounters* get_mapping_counters() { return &s_displayMapper.counters(); }
const display_input::DisplayInputMapper* get_display_input_mapper() { return &s_displayMapper; }

void record_mouse_desktop_delivery()
{
    modern_input_diagnostics::record_mouse_desktop_delivery(
        static_cast<uint8_t>(s_mouse.source));
}

uint8_t get_configured_sources() { return s_configuredSources; }
uint8_t get_configured_keyboard_sources() { return s_configuredKeyboardSources; }

// ----------------------------------------------------------------
// Keyboard accessors
// ----------------------------------------------------------------

bool keyboard_dirty()       { return s_keyboard.dirty; }
void keyboard_clear_dirty() { s_keyboard.dirty = false; }

InputSource keyboard_source()           { return s_activeKeyboardSource; }
const KeyboardState* get_keyboard_state() { return &s_keyboard; }

bool is_keyboard_source_available(InputSource source)
{
    const uint8_t bit = static_cast<uint8_t>(1u << static_cast<uint8_t>(source));
    return (s_availableKeyboardSources & bit) != 0u;
}

bool is_keyboard_source_active(InputSource source)
{
    return source != InputSource::None && source == s_activeKeyboardSource;
}

const char* keyboard_source_name(InputSource source)
{
    switch (source) {
        case InputSource::None: return "NONE";
        case InputSource::USB_HID: return "USB_HID_KEYBOARD";
        case InputSource::PS2: return "PS2_KEYBOARD";
        case InputSource::VirtIO: return "VIRTIO_KEYBOARD";
        case InputSource::Platform: return "PLATFORM_KEYBOARD";
        default: return "UNKNOWN_KEYBOARD";
    }
}

uint8_t keyboard_modifiers()
{
#if ARCH_HAS_PS2
    if (s_activeKeyboardSource == InputSource::PS2) {
        uint8_t modifiers = 0u;
        if (ps2keyboard::is_ctrl_down()) modifiers |= ModifierLeftCtrl;
        if (ps2keyboard::is_shift_down()) modifiers |= ModifierLeftShift;
        if (ps2keyboard::is_left_alt_down()) modifiers |= ModifierLeftAlt;
        if (ps2keyboard::is_right_alt_down()) modifiers |= ModifierRightAlt;
        return modifiers;
    }
#endif
    return s_keyboard.modifiers;
}

bool is_modifier_down(uint8_t modifierMask)
{
    return (keyboard_modifiers() & modifierMask) != 0u;
}

bool is_key_down(uint8_t hidUsage)
{
    if (s_activeKeyboardSource == InputSource::USB_HID) {
        for (uint32_t i = 0u; i < 6u; ++i) {
            if (s_keyboard.keys[i] == hidUsage) return true;
        }
        return false;
    }
#if ARCH_HAS_PS2
    if (s_activeKeyboardSource == InputSource::PS2 && hidUsage == 0x3Du) {
        return ps2keyboard::is_f4_down();
    }
#endif
    return false;
}

void refresh_keyboard_sources()
{
    const uint8_t oldAvailable = s_availableKeyboardSources;
    const InputSource oldActive = s_activeKeyboardSource;
    uint8_t available = 0u;
#if ARCH_HAS_USB
    if (usb_hid::has_keyboard()) {
        available |= static_cast<uint8_t>(1u << static_cast<uint8_t>(InputSource::USB_HID));
    }
#endif
#if ARCH_HAS_PS2
    available |= static_cast<uint8_t>(1u << static_cast<uint8_t>(InputSource::PS2));
#endif
#if defined(KERNEL_HAS_VIRTIO_INPUT)
    if (virtio_input::has_keyboard()) {
        available |= static_cast<uint8_t>(1u << static_cast<uint8_t>(InputSource::VirtIO));
    }
#endif
    s_availableKeyboardSources = available;
    select_keyboard_source(false);
    if (oldAvailable != s_availableKeyboardSources ||
        oldActive != s_activeKeyboardSource) {
        publish_provider_state();
    }
}

KeyboardSubmitResult submit_keyboard_report(InputSource source,
                                            uint16_t deviceId,
                                            uint8_t modifiers,
                                            const uint8_t usages[6])
{
    if (source == InputSource::None || usages == nullptr) {
        if (source != InputSource::None) {
            modern_input_diagnostics::record_keyboard_rejected(
                static_cast<uint8_t>(source));
        }
        return KeyboardSubmitResult::Failed;
    }
    KeyboardReportState next = {};
    next.modifiers = modifiers;
    for (uint32_t i = 0u; i < 6u; ++i) next.usages[i] = usages[i];
    if (!validate_keyboard_report_state(next)) {
        modern_input_diagnostics::record_keyboard_rejected(
            static_cast<uint8_t>(source));
        return KeyboardSubmitResult::Failed;
    }

    refresh_keyboard_sources();
    if (!is_keyboard_source_available(source)) {
        modern_input_diagnostics::record_keyboard_rejected(
            static_cast<uint8_t>(source));
        return KeyboardSubmitResult::Failed;
    }
    int32_t deviceIndex = find_keyboard_device(source, deviceId);
    bool newDevice = deviceIndex < 0;
    if (newDevice) deviceIndex = allocate_keyboard_device();
    if (deviceIndex < 0) {
        modern_input_diagnostics::record_keyboard_rejected(
            static_cast<uint8_t>(source));
        return KeyboardSubmitResult::Failed;
    }

    KeyboardDeviceState* device = &s_keyboardDevices[static_cast<uint8_t>(deviceIndex)];
    const KeyboardReportState previous = newDevice ? KeyboardReportState{} : device->state;
    const bool stateChanged = !keyboard_states_equal(previous, next);
    modern_input_diagnostics::record_keyboard_report(
        static_cast<uint8_t>(source), stateChanged);

    KeyboardEvent events[kKeyboardMaxReportTransitions] = {};
    uint32_t eventCount = 0u;
    if (!build_keyboard_transitions(source, deviceId, previous, next, events,
            kKeyboardMaxReportTransitions, &eventCount)) {
        modern_input_diagnostics::record_keyboard_rejected(
            static_cast<uint8_t>(source));
        return KeyboardSubmitResult::Failed;
    }
    if (eventCount != 0u && !s_keyboardEvents.push_batch(events, eventCount)) {
        if (!s_keyboardOverflowLogged) {
            serial::puts("[INPUT-R12] keyboard queue full; report state retained for retry\n");
            s_keyboardOverflowLogged = true;
        }
        modern_input_diagnostics::record_keyboard_queue_overflow();
        return KeyboardSubmitResult::Retry;
    }
    record_keyboard_batch(events, eventCount);

    device->active = true;
    device->pendingRelease = false;
    device->source = source;
    device->deviceId = deviceId;
    device->state = next;
    if (source == s_activeKeyboardSource) update_active_keyboard_state();
    return KeyboardSubmitResult::Accepted;
}

void release_keyboard_device(InputSource source, uint16_t deviceId)
{
    const int32_t index = find_keyboard_device(source, deviceId);
    if (index < 0) return;
    KeyboardDeviceState* device = &s_keyboardDevices[static_cast<uint8_t>(index)];
    KeyboardReportState released = {};
    KeyboardEvent events[kKeyboardMaxReportTransitions] = {};
    uint32_t count = 0u;
    if (build_keyboard_transitions(source, deviceId, device->state,
            released, events, kKeyboardMaxReportTransitions, &count) &&
        (count == 0u || s_keyboardEvents.push_batch(events, count))) {
        record_keyboard_batch(events, count);
        clear_keyboard_device(device);
    } else {
        device->active = false;
        device->pendingRelease = true;
    }
    if (source == s_activeKeyboardSource) {
        s_keyboard.modifiers = 0u;
        for (uint32_t k = 0u; k < 6u; ++k) s_keyboard.keys[k] = 0u;
        update_active_keyboard_state();
    }
}

bool get_keyboard_event(KeyboardEvent* outEvent)
{
    if (!s_keyboardEvents.pop(outEvent)) return false;
    modern_input_diagnostics::record_keyboard_event_consumed(
        static_cast<uint8_t>(outEvent->source), outEvent->usage,
        outEvent->keyCode, static_cast<uint8_t>(outEvent->action));
    if (s_keyboardTraceCount < 128u) {
        ++s_keyboardTraceCount;
        serial::puts("[INPUT-R12] queue=CONSUMED source=");
        serial::puts(keyboard_source_name(outEvent->source));
        serial::puts(" usage=0x");
        serial::put_hex8(outEvent->usage);
        serial::puts(" logical=0x");
        serial::put_hex32(outEvent->keyCode);
        serial::puts(" modifiers=0x");
        serial::put_hex8(outEvent->modifiers);
        serial::puts(" text=0x");
        serial::put_hex8(static_cast<uint8_t>(outEvent->text));
        serial::puts(" action=");
        serial::puts(outEvent->action == KeyAction::Down ? "DOWN\n" : "UP\n");
    }
    flush_pending_keyboard_releases();
    return true;
}

void note_legacy_keyboard_event(InputSource source, uint32_t keyCode,
                                KeyAction action)
{
    modern_input_diagnostics::record_keyboard_legacy_event(
        static_cast<uint8_t>(source), keyCode,
        static_cast<uint8_t>(action), 1u);
    if (s_keyboardTraceCount >= 128u) return;
    ++s_keyboardTraceCount;
    serial::puts("[INPUT-R12] source=");
    serial::puts(keyboard_source_name(source));
    serial::puts(" logical=0x");
    serial::put_hex32(keyCode);
    serial::puts(" action=");
    serial::puts(action == KeyAction::Down ? "DOWN" : "UP");
    serial::puts(source == s_activeKeyboardSource
        ? " route=ACTIVE_DELIVERED\n" : " route=NONSELECTED_DELIVERED\n");
}

void record_keyboard_desktop_delivery(InputSource source, uint8_t usage,
                                     uint32_t keyCode, KeyAction action,
                                     uint32_t focusedWindowId)
{
    modern_input_diagnostics::record_keyboard_desktop_delivery(
        static_cast<uint8_t>(source), usage, keyCode,
        static_cast<uint8_t>(action), focusedWindowId);
    if (s_keyboardTraceCount >= 128u) return;
    ++s_keyboardTraceCount;
    serial::puts("[INPUT-R12] desktop=DELIVERED source=");
    serial::puts(keyboard_source_name(source));
    serial::puts(" window=0x");
    serial::put_hex32(focusedWindowId);
    serial::puts(" usage=0x");
    serial::put_hex8(usage);
    serial::puts(" logical=0x");
    serial::put_hex32(keyCode);
    serial::puts(" action=");
    serial::puts(action == KeyAction::Down ? "DOWN\n" : "UP\n");
}

// ----------------------------------------------------------------
// Source management
// ----------------------------------------------------------------

bool set_preferred_source(InputSource source)
{
    if (source == InputSource::None || is_source_available(source) ||
        is_keyboard_source_available(source)) {
        s_preferredSource = source;
        select_best_source();
        publish_provider_state();
        return true;
    }
    return false;
}

uint8_t get_available_sources()
{
    return s_availableSources;
}

bool is_source_available(InputSource source)
{
    return (s_availableSources & (1 << static_cast<uint8_t>(source))) != 0;
}

const char* source_name(InputSource source)
{
    switch (source) {
        case InputSource::None:     return "None";
        case InputSource::USB_HID:  return "USB HID";
        case InputSource::PS2:      return "PS/2";
        case InputSource::VirtIO:   return "VirtIO";
        case InputSource::Platform: return "Platform";
        default:                    return "Unknown";
    }
}

} // namespace input
} // namespace kernel
