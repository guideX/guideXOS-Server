#include <cstdio>
#include <cstdlib>

#include "kernel/keyboard_input.h"

using namespace kernel::input;

static uint32_t s_passed = 0u;
static uint32_t s_failed = 0u;

static void expect(bool condition, const char* name)
{
    if (condition) {
        ++s_passed;
        std::printf("PASS: %s\n", name);
    } else {
        ++s_failed;
        std::printf("FAIL: %s\n", name);
    }
}

static KeyboardReportState state(uint8_t modifiers, uint8_t first = 0u,
                                 uint8_t second = 0u, uint8_t third = 0u)
{
    KeyboardReportState result = {};
    result.modifiers = modifiers;
    result.usages[0] = first;
    result.usages[1] = second;
    result.usages[2] = third;
    return result;
}

static uint32_t transitions(InputSource source, uint16_t deviceId,
                            const KeyboardReportState& before,
                            const KeyboardReportState& after,
                            KeyboardEvent* events)
{
    uint32_t count = 0u;
    const bool valid = build_keyboard_transitions(source, deviceId, before,
        after, events, kKeyboardMaxReportTransitions, &count);
    expect(valid, "valid boot-keyboard state produces a bounded transition batch");
    return valid ? count : 0u;
}

static void test_key_transitions()
{
    KeyboardEvent events[kKeyboardMaxReportTransitions] = {};
    KeyboardReportState empty = {};
    KeyboardReportState a = state(0u, 0x04u);
    uint32_t count = transitions(InputSource::USB_HID, 0x0100u, empty, a, events);
    expect(count == 1u && events[0].usage == 0x04u &&
           events[0].keyCode == static_cast<uint32_t>('a') &&
           events[0].text == 'a' && events[0].action == KeyAction::Down,
           "A press maps to one physical A key-down with lowercase text");

    count = transitions(InputSource::USB_HID, 0x0100u, a, a, events);
    expect(count == 0u, "an identical report does not repeat a key-down");

    count = transitions(InputSource::USB_HID, 0x0100u, a, empty, events);
    expect(count == 1u && events[0].usage == 0x04u &&
           events[0].action == KeyAction::Up,
           "zero report produces A key-up");

    KeyboardReportState b = state(0u, 0x05u);
    count = transitions(InputSource::USB_HID, 0x0100u, empty, b, events);
    expect(count == 1u && events[0].keyCode == static_cast<uint32_t>('b') &&
           events[0].action == KeyAction::Down,
           "B press maps to a distinct B key-down");
    count = transitions(InputSource::USB_HID, 0x0100u, b, empty, events);
    expect(count == 1u && events[0].usage == 0x05u &&
           events[0].action == KeyAction::Up,
           "B release produces B key-up");
}

static void test_simultaneous_and_order()
{
    KeyboardEvent events[kKeyboardMaxReportTransitions] = {};
    const KeyboardReportState empty = {};
    const KeyboardReportState ab = state(0u, 0x04u, 0x05u);
    const KeyboardReportState ba = state(0u, 0x05u, 0x04u);
    uint32_t count = transitions(InputSource::USB_HID, 0x0200u,
                                 empty, ab, events);
    expect(count == 2u, "two simultaneous keys produce two key-down events");
    count = transitions(InputSource::USB_HID, 0x0200u, ab, ba, events);
    expect(count == 0u, "key-order changes do not create false transitions");

    const KeyboardReportState onlyB = state(0u, 0x05u);
    count = transitions(InputSource::USB_HID, 0x0200u, ba, onlyB, events);
    expect(count == 1u && events[0].usage == 0x04u &&
           events[0].action == KeyAction::Up,
           "partial release emits only the released key-up");

    const KeyboardReportState duplicateA = state(0u, 0x04u, 0x04u);
    count = transitions(InputSource::USB_HID, 0x0200u, empty,
                         duplicateA, events);
    expect(count == 1u, "duplicate usages publish one key-down");
    const KeyboardReportState duplicateThenB = state(0u, 0x04u, 0x05u);
    count = transitions(InputSource::USB_HID, 0x0200u, duplicateA,
                         duplicateThenB, events);
    expect(count == 1u && events[0].usage == 0x05u &&
           events[0].action == KeyAction::Down,
           "one duplicate changing to B preserves A and presses B once");
}

static void test_modifiers_and_mapping()
{
    KeyboardEvent events[kKeyboardMaxReportTransitions] = {};
    const KeyboardReportState empty = {};
    const KeyboardReportState shiftA = state(ModifierLeftShift, 0x04u);
    uint32_t count = transitions(InputSource::USB_HID, 0x0300u,
                                 empty, shiftA, events);
    expect(count == 2u && events[0].usage == 0xE1u &&
           events[0].action == KeyAction::Down &&
           events[1].usage == 0x04u && events[1].text == 'A' &&
           events[1].modifiers == ModifierLeftShift,
           "Shift+A publishes Shift first and uppercase text separately");

    count = transitions(InputSource::USB_HID, 0x0300u, shiftA, empty, events);
    expect(count == 2u && events[0].usage == 0x04u &&
           events[0].action == KeyAction::Up &&
           events[0].modifiers == ModifierLeftShift &&
           events[1].usage == 0xE1u && events[1].action == KeyAction::Up,
           "A releases before Shift and keeps the old modifier state");

    const KeyboardReportState controlAltA = state(
        ModifierLeftCtrl | ModifierRightAlt, 0x04u);
    count = transitions(InputSource::USB_HID, 0x0300u, empty,
                         controlAltA, events);
    expect(count == 3u && events[0].usage == 0xE0u &&
           events[1].usage == 0xE6u && events[2].usage == 0x04u &&
           events[2].text == 0 && events[2].modifiers ==
               (ModifierLeftCtrl | ModifierRightAlt),
           "Ctrl and right Alt propagate without inventing text");

    uint32_t keyCode = 0u;
    char text = 0;
    expect(map_hid_keyboard_usage(0x1Eu, &keyCode, &text) && keyCode == '1' &&
           keyboard_text_for_usage(0x1Eu, ModifierLeftShift) == '!',
           "number usage preserves physical identity and shifted text");
    expect(map_hid_keyboard_usage(0x28u, &keyCode, &text) && keyCode == '\n',
           "Enter usage maps to the existing desktop key code");
    expect(map_hid_keyboard_usage(0x29u, &keyCode, &text) && keyCode == 27u,
           "Escape usage maps to the existing desktop key code");
    expect(map_hid_keyboard_usage(0x2Au, &keyCode, &text) && keyCode == '\b',
           "Backspace usage maps to the existing desktop key code");
    expect(map_hid_keyboard_usage(0x2Bu, &keyCode, &text) && keyCode == '\t',
           "Tab usage maps to the existing desktop key code");
    expect(map_hid_keyboard_usage(0x2Cu, &keyCode, &text) && keyCode == ' ',
           "Space usage maps to the existing desktop key code");
    expect(map_hid_keyboard_usage(0x44u, &keyCode, &text) && keyCode == 0x11Au,
           "F11 maps to the nonconflicting Modern Input diagnostics shortcut identity");
    expect(map_hid_keyboard_usage(0xE0u, &keyCode, &text) && keyCode == 17u,
           "left Ctrl keeps a physical usage and common logical identity");
    expect(map_hid_keyboard_usage(0xE4u, &keyCode, &text) && keyCode == 17u,
           "right Ctrl remains distinguishable by physical usage");
    expect(map_hid_keyboard_usage(0xE1u, &keyCode, &text) && keyCode == 16u,
           "left Shift maps to the existing logical Shift identity");
    expect(map_hid_keyboard_usage(0xE5u, &keyCode, &text) && keyCode == 16u,
           "right Shift maps to the existing logical Shift identity");
    expect(map_hid_keyboard_usage(0xE2u, &keyCode, &text) && keyCode == 18u,
           "left Alt maps to the existing logical Alt identity");
    expect(map_hid_keyboard_usage(0xE6u, &keyCode, &text) && keyCode == 18u,
           "right Alt maps to the existing logical Alt identity");
    expect(map_hid_keyboard_usage(0x4Fu, &keyCode, &text) && keyCode == 0x103u,
           "Right arrow maps to the existing shell key code");
    expect(map_hid_keyboard_usage(0x50u, &keyCode, &text) && keyCode == 0x102u,
           "Left arrow maps to the existing shell key code");
    expect(map_hid_keyboard_usage(0x51u, &keyCode, &text) && keyCode == 0x101u,
           "Down arrow maps to the existing shell key code");
    expect(map_hid_keyboard_usage(0x52u, &keyCode, &text) && keyCode == 0x100u,
           "Up arrow maps to the existing shell key code");
}

static void test_validation_and_device_release()
{
    KeyboardReportState bad = state(0u, 1u);
    expect(!validate_keyboard_report_state(bad),
           "rollover/error usages are rejected by the state pipeline");
    bad = state(0u, 2u);
    expect(!validate_keyboard_report_state(bad),
           "POST-failure usage cannot create a transition");
    bad = state(0u, 0xE0u);
    expect(!validate_keyboard_report_state(bad),
           "modifier usages in the key array are rejected");
    bad = state(0u, 0x04u);
    KeyboardEvent events[kKeyboardMaxReportTransitions] = {};
    const uint16_t deviceId = 0x4A02u;
    const KeyboardReportState empty = {};
    uint32_t count = transitions(InputSource::USB_HID, deviceId,
                                 bad, empty, events);
    expect(count == 1u && events[0].deviceId == deviceId &&
           events[0].action == KeyAction::Up,
           "device-specific release emits an up event owned by that device");
}

struct FocusedConsumer {
    uint32_t id;
    uint32_t downs;
    uint32_t ups;
    uint32_t lastKey;
    char lastText;
    InputSource lastSource;
};

static bool consume_focused_window(const KeyboardEvent& event,
                                  FocusedConsumer* consumer)
{
    if (consumer == nullptr || consumer->id == 0u) return false;
    if (event.action == KeyAction::Down) ++consumer->downs;
    else ++consumer->ups;
    consumer->lastKey = event.keyCode;
    consumer->lastText = event.text;
    consumer->lastSource = event.source;
    return true;
}

static void test_source_policy_queue_and_focus()
{
    const uint8_t usbAndPs2 = static_cast<uint8_t>(
        (1u << static_cast<uint8_t>(InputSource::USB_HID)) |
        (1u << static_cast<uint8_t>(InputSource::PS2)));
    expect(choose_keyboard_source(usbAndPs2, InputSource::None) ==
               InputSource::USB_HID,
           "USB is the preferred source for the manager's legacy snapshot");
    expect(choose_keyboard_source(usbAndPs2, InputSource::PS2) ==
               InputSource::PS2,
           "an explicit available PS/2 preference is honored");
    const uint8_t ps2AndVirtio = static_cast<uint8_t>(
        (1u << static_cast<uint8_t>(InputSource::PS2)) |
        (1u << static_cast<uint8_t>(InputSource::VirtIO)));
    expect(choose_keyboard_source(ps2AndVirtio, InputSource::None) ==
               InputSource::PS2,
           "PS/2 fallback retains priority over VirtIO");
    expect(choose_keyboard_source(
               static_cast<uint8_t>(1u << static_cast<uint8_t>(InputSource::VirtIO)),
               InputSource::None) == InputSource::VirtIO,
           "VirtIO remains selectable when it is the only keyboard source");

    KeyboardEventQueue queue;
    KeyboardEvent press = {InputSource::USB_HID, 0x0100u, 0x04u,
        static_cast<uint32_t>('a'), 0u, 'a', KeyAction::Down};
    KeyboardEvent release = press;
    release.action = KeyAction::Up;
    release.text = 0;
    KeyboardEvent pair[] = {press, release};
    expect(queue.push_batch(pair, 2u),
           "USB down/up batch publishes atomically to the common queue");
    FocusedConsumer target = {42u, 0u, 0u, 0u, 0, InputSource::None};
    KeyboardEvent event = {};
    uint32_t delivered = 0u;
    while (queue.pop(&event)) {
        if (consume_focused_window(event, &target)) ++delivered;
    }
    expect(delivered == 2u && target.id == 42u && target.downs == 1u &&
           target.ups == 1u && target.lastSource == InputSource::USB_HID,
           "queued USB down/up reach the focused window consumer with provenance");

    KeyboardEvent fill[kKeyboardEventQueueCapacity] = {};
    for (uint32_t i = 0u; i < kKeyboardEventQueueCapacity; ++i) fill[i] = press;
    expect(queue.push_batch(fill, kKeyboardEventQueueCapacity),
           "bounded event queue accepts exactly its capacity");
    expect(!queue.push_batch(pair, 2u) &&
           queue.size() == kKeyboardEventQueueCapacity,
           "overflow rejects a complete transition batch without ring corruption");
}

int main()
{
    test_key_transitions();
    test_simultaneous_and_order();
    test_modifiers_and_mapping();
    test_validation_and_device_release();
    test_source_policy_queue_and_focus();
    std::printf("Keyboard input pipeline tests: %u passed, %u failed\n",
                s_passed, s_failed);
    return s_failed == 0u ? EXIT_SUCCESS : EXIT_FAILURE;
}
