#include <cstdio>
#include <cstdlib>

#include "kernel/input_manager.h"
#include "kernel/modern_input_diagnostics.h"
#include "kernel/usb_hid.h"

using namespace kernel;

static uint32_t s_passed = 0u;
static uint32_t s_failed = 0u;
static bool s_usbKeyboardPresent = true;

static void expect(bool condition, const char* message)
{
    if (condition) {
        ++s_passed;
        std::printf("PASS: %s\n", message);
    } else {
        ++s_failed;
        std::printf("FAIL: %s\n", message);
    }
}

namespace kernel {
namespace usb_hid {
void init() { }
bool has_keyboard() { return s_usbKeyboardPresent; }
}
namespace ps2keyboard {
bool is_ctrl_down() { return false; }
bool is_shift_down() { return false; }
bool is_left_alt_down() { return false; }
bool is_right_alt_down() { return false; }
bool is_f4_down() { return false; }
}
namespace ps2mouse {
int32_t get_x() { return 512; }
int32_t get_y() { return 384; }
uint8_t get_buttons() { return 0u; }
int8_t get_scroll_delta() { return 0; }
}
namespace usb {
namespace xhci {
namespace controller {
uint32_t poll_events() { return 0u; }
}
}
}
}

static bool submit(input::InputSource source, uint16_t deviceId,
                   uint8_t modifiers, const input::KeyboardReportState& state)
{
    return input::submit_keyboard_report(source, deviceId, modifiers,
        state.usages) == input::KeyboardSubmitResult::Accepted;
}

static bool next_event(input::KeyboardEvent* event)
{
    return input::get_keyboard_event(event);
}

static uint32_t drain_events()
{
    uint32_t count = 0u;
    input::KeyboardEvent event = {};
    while (next_event(&event)) ++count;
    return count;
}

static input::KeyboardReportState state(uint8_t a = 0u, uint8_t b = 0u,
                                        uint8_t c = 0u, uint8_t d = 0u,
                                        uint8_t e = 0u, uint8_t f = 0u)
{
    input::KeyboardReportState result = {};
    result.usages[0] = a;
    result.usages[1] = b;
    result.usages[2] = c;
    result.usages[3] = d;
    result.usages[4] = e;
    result.usages[5] = f;
    return result;
}

static void test_real_input_manager_publication()
{
    const uint16_t usbDevice = 0x1200u;
    input::init(1024u, 768u);
    expect(input::keyboard_source() == input::InputSource::USB_HID,
           "input manager selects USB HID over an available PS/2 keyboard");

    const input::KeyboardReportState aDown = state(0x04u);
    expect(submit(input::InputSource::USB_HID, usbDevice, 0u, aDown),
           "input manager accepts an available USB report");
    input::KeyboardEvent event = {};
    const bool gotDown = next_event(&event);
    expect(gotDown && event.source == input::InputSource::USB_HID &&
           event.deviceId == usbDevice && event.usage == 0x04u &&
           event.keyCode == static_cast<uint32_t>('a') &&
           event.action == input::KeyAction::Down,
           "USB A down enters the manager queue with source and device identity");
    expect(submit(input::InputSource::USB_HID, usbDevice, 0u, aDown) &&
           !next_event(&event),
           "identical USB reports do not publish repeated key-down events");

    input::KeyboardReportState shiftA = aDown;
    shiftA.modifiers = input::ModifierLeftShift;
    expect(submit(input::InputSource::USB_HID, usbDevice,
                  shiftA.modifiers, shiftA),
           "manager accepts a modifier update for the same USB device");
    const bool shiftFirst = next_event(&event) && event.usage == 0xE1u &&
        event.action == input::KeyAction::Down &&
        event.modifiers == input::ModifierLeftShift;
    expect(shiftFirst && input::keyboard_modifiers() == input::ModifierLeftShift,
           "manager propagates Shift state before subsequent key events");
    expect(submit(input::InputSource::USB_HID, usbDevice, 0u, state()),
           "manager accepts the release report");
    const bool aUp = next_event(&event) && event.usage == 0x04u &&
        event.action == input::KeyAction::Up;
    const bool shiftUp = next_event(&event) && event.usage == 0xE1u &&
        event.action == input::KeyAction::Up;
    expect(aUp && shiftUp, "manager publishes A and Shift key-up transitions");

    const input::KeyboardReportState bDown = state(0x05u);
    expect(submit(input::InputSource::USB_HID, usbDevice, 0u, bDown) &&
           next_event(&event) && event.action == input::KeyAction::Down,
           "USB B press is published before device cleanup");
    input::release_keyboard_device(input::InputSource::USB_HID, usbDevice);
    expect(next_event(&event) && event.deviceId == usbDevice &&
           event.usage == 0x05u && event.action == input::KeyAction::Up,
           "device removal publishes key-up for its held key");

    const input::KeyboardReportState inactivePs2 = state(0x04u);
    expect(submit(input::InputSource::PS2, 0x0001u, 0u, inactivePs2) &&
           next_event(&event) && event.source == input::InputSource::PS2 &&
           event.action == input::KeyAction::Down,
           "non-selected PS/2 source still publishes its own key transition");
    expect(submit(input::InputSource::PS2, 0x0001u, 0u, state()) &&
           next_event(&event) && event.source == input::InputSource::PS2 &&
           event.action == input::KeyAction::Up,
           "non-selected PS/2 release remains paired with its own press");
    expect(submit(input::InputSource::USB_HID, usbDevice, 0u, aDown) &&
           next_event(&event) && event.source == input::InputSource::USB_HID &&
           event.action == input::KeyAction::Down,
           "USB device state remains independent of the PS/2 device");
    expect(submit(input::InputSource::USB_HID, usbDevice, 0u, state()) &&
           next_event(&event) && event.action == input::KeyAction::Up,
           "USB A release remains paired with the USB-owned press");

    for (uint32_t cycle = 0u; cycle < 5u; ++cycle) {
        expect(submit(input::InputSource::USB_HID, usbDevice, 0u,
                      state(4u, 5u, 6u, 7u, 8u, 9u)) &&
               submit(input::InputSource::USB_HID, usbDevice, 0u, state()),
               "bounded multi-key reports fill the manager queue in batches");
    }
    modern_input_diagnostics::Snapshot beforeOverflow = {};
    modern_input_diagnostics::copy_snapshot(&beforeOverflow);
    const input::KeyboardReportState overflowState =
        state(4u, 5u, 6u, 7u, 8u, 9u);
    const input::KeyboardSubmitResult overflowResult =
        input::submit_keyboard_report(input::InputSource::USB_HID,
            usbDevice, 0u, overflowState.usages);
    modern_input_diagnostics::Snapshot afterOverflow = {};
    modern_input_diagnostics::copy_snapshot(&afterOverflow);
    expect(overflowResult == input::KeyboardSubmitResult::Retry &&
           drain_events() == 60u &&
           afterOverflow.keyboardRouting.queueOverflows ==
               beforeOverflow.keyboardRouting.queueOverflows + 1u,
           "queue overflow preserves the previous report and leaves queued events intact");
    expect(submit(input::InputSource::USB_HID, usbDevice, 0u,
                  state(4u, 5u, 6u, 7u, 8u, 9u)) && drain_events() == 6u,
           "unchanged report retries after the bounded queue has space");

    s_usbKeyboardPresent = false;
    input::init(1024u, 768u);
    expect(input::keyboard_source() == input::InputSource::PS2,
           "PS/2 remains the active fallback when no USB keyboard is present");
    expect(!submit(input::InputSource::USB_HID, usbDevice, 0u, aDown) &&
           !next_event(&event),
           "unavailable USB source cannot create phantom keyboard events");
    expect(submit(input::InputSource::PS2, 0x0001u, 0u, aDown) &&
           next_event(&event) && event.source == input::InputSource::PS2 &&
           event.action == input::KeyAction::Down,
           "PS/2 source still publishes its own manager transitions");

    modern_input_diagnostics::Snapshot snapshot = {};
    modern_input_diagnostics::copy_snapshot(&snapshot);
    expect(snapshot.keyboardRouting.inputQueuePublished >= 1u &&
           snapshot.keyboardRouting.inputQueueConsumed >= 1u,
           "manager diagnostics count queue publication and consumption");
}

int main()
{
    test_real_input_manager_publication();
    std::printf("Input manager keyboard tests: %u passed, %u failed\n",
                s_passed, s_failed);
    return s_failed == 0u ? EXIT_SUCCESS : EXIT_FAILURE;
}
