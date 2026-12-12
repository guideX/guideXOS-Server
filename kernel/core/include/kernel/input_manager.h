//
// Input Manager - Unified Input Abstraction Layer
//
// Provides a single interface for mouse/keyboard input across
// multiple backends with automatic fallback:
//   1. USB HID mouse/keyboard (preferred - absolute positioning)
//   2. PS/2 mouse/keyboard (legacy, relative positioning)
//   3. VirtIO input (virtualization-optimized)
//   4. Platform-specific (ADB, Sun mouse, etc.)
//
// Copyright (c) 2026 guideXOS Server
//

#ifndef KERNEL_INPUT_MANAGER_H
#define KERNEL_INPUT_MANAGER_H

#include "kernel/types.h"
#include "kernel/display_input_mapper.h"
#include "kernel/keyboard_input.h"

namespace kernel {
namespace input {

// ================================================================
// Mouse button flags (compatible with PS/2 and USB HID)
// ================================================================

enum MouseButton : uint8_t {
    ButtonNone   = 0,
    ButtonLeft   = 1,
    ButtonRight  = 2,
    ButtonMiddle = 4,
};

// ================================================================
// Positioning mode
// ================================================================

enum class PositionMode : uint8_t {
    Relative = 0,   // PS/2 style - delta movements
    Absolute = 1,   // USB tablet style - absolute coordinates
};

// ================================================================
// Unified mouse state
// ================================================================

struct MouseState {
    int32_t      x;          // Current X position (screen coords)
    int32_t      y;          // Current Y position (screen coords)
    uint8_t      buttons;    // Button bitmask (MouseButton flags)
    int8_t       scrollX;    // Horizontal scroll delta
    int8_t       scrollY;    // Vertical scroll delta
    PositionMode mode;       // Current positioning mode
    InputSource  source;     // Active input source
    bool         dirty;      // State changed since last clear
    display_input::DisplayPointerEvent mapping; // Last mapped event
};

// ================================================================
// Unified current keyboard state
// ================================================================

struct KeyboardState {
    uint8_t     modifiers;   // Modifier key bitmask
    uint8_t     keys[6];     // Up to 6 simultaneous keys (USB HID style)
    InputSource source;      // Active input source
    bool        dirty;       // State changed since last clear
};

enum class KeyboardSubmitResult : uint8_t {
    Accepted = 0,
    Retry,
    Failed,
};

// ================================================================
// Public API
// ================================================================

// Initialize the input manager with screen dimensions.
// Probes all available input sources and selects the best one.
void init(uint32_t screen_width, uint32_t screen_height);

// Replace the default single-monitor geometry with the active virtual
// desktop. This is called by the QEMU-only display probe after virtio-gpu
// descriptors are known; normal boots retain the single-primary default.
bool configure_display_layout(
    int32_t left, int32_t top, int32_t right, int32_t bottom,
    const display_input::DisplayInputMonitor* monitors, uint8_t monitorCount);

// Diagnostics are bounded and disabled by default for ordinary boots.
void set_mapping_diagnostics(bool enabled, uint32_t eventLimit);

// Poll all active input sources for new data.
// Should be called regularly from the main loop or timer interrupt.
void poll();

// ----------------------------------------------------------------
// Mouse accessors
// ----------------------------------------------------------------

// Get current mouse X position (screen coordinates)
int32_t mouse_x();

// Get current mouse Y position (screen coordinates)
int32_t mouse_y();

// Get current mouse button state
uint8_t mouse_buttons();

// Get vertical scroll delta (reset after read)
int8_t mouse_scroll_y();

// Get horizontal scroll delta (reset after read)
int8_t mouse_scroll_x();

// Check if mouse state changed since last clear
bool mouse_dirty();

// Clear the dirty flag
void mouse_clear_dirty();

// Get the current mouse input source
InputSource mouse_source();

// Get the current positioning mode
PositionMode mouse_position_mode();

// Get the full mouse state structure
const MouseState* get_mouse_state();
const display_input::DisplayPointerEvent* get_last_pointer_event();
const display_input::DisplayInputMapperCounters* get_mapping_counters();
const display_input::DisplayInputMapper* get_display_input_mapper();
// Record delivery by the legacy desktop mouse dispatcher without publishing a
// second input event. The active mapper's last source is used for attribution.
void record_mouse_desktop_delivery();
uint8_t get_configured_sources();
uint8_t get_configured_keyboard_sources();

// ----------------------------------------------------------------
// Keyboard accessors and source publication
// ----------------------------------------------------------------

// Check if keyboard state changed since last clear
bool keyboard_dirty();

// Clear the keyboard dirty flag
void keyboard_clear_dirty();

// Get the current keyboard input source
InputSource keyboard_source();

// Get the full keyboard state structure
const KeyboardState* get_keyboard_state();
InputSource keyboard_source();
bool is_keyboard_source_available(InputSource source);
bool is_keyboard_source_active(InputSource source);
const char* keyboard_source_name(InputSource source);

// Providers submit a validated snapshot. The manager owns state transitions,
// source arbitration, bounded event publication, and device-specific release.
KeyboardSubmitResult submit_keyboard_report(InputSource source,
                                             uint16_t deviceId,
                                             uint8_t modifiers,
                                             const uint8_t usages[6]);
void release_keyboard_device(InputSource source, uint16_t deviceId);
void refresh_keyboard_sources();
bool get_keyboard_event(KeyboardEvent* outEvent);
uint8_t keyboard_modifiers();
bool is_modifier_down(uint8_t modifierMask);
bool is_key_down(uint8_t hidUsage);

// Legacy providers use this for source diagnostics before their existing
// desktop dispatch path. It does not enqueue a second copy of their input.
void note_legacy_keyboard_event(InputSource source, uint32_t keyCode,
                                KeyAction action);
void record_keyboard_desktop_delivery(InputSource source, uint8_t usage,
                                     uint32_t keyCode, KeyAction action,
                                     uint32_t focusedWindowId);

// ----------------------------------------------------------------
// Source management
// ----------------------------------------------------------------

// Force a specific input source (for testing/debugging)
// Returns false if the source is not available
bool set_preferred_source(InputSource source);

// Get list of available input sources
// Returns bitmask of InputSource values
uint8_t get_available_sources();

// Check if a specific source is available
bool is_source_available(InputSource source);

// Get human-readable name for an input source
const char* source_name(InputSource source);

} // namespace input
} // namespace kernel

#endif // KERNEL_INPUT_MANAGER_H
