#ifndef KERNEL_KEYBOARD_INPUT_H
#define KERNEL_KEYBOARD_INPUT_H

#include <stdint.h>

namespace kernel {
namespace input {

// Source IDs are shared by pointer and keyboard diagnostics. Keyboard
// ownership is selected independently from the pointer source.
enum class InputSource : uint8_t {
    None = 0,
    USB_HID = 1,
    PS2 = 2,
    VirtIO = 3,
    Platform = 4,
};

inline InputSource choose_keyboard_source(uint8_t availableMask,
                                          InputSource preferred)
{
    const uint8_t preferredBit = static_cast<uint8_t>(
        1u << static_cast<uint8_t>(preferred));
    if (preferred != InputSource::None && (availableMask & preferredBit) != 0u)
        return preferred;
    const InputSource candidates[] = {
        InputSource::USB_HID,
        InputSource::PS2,
        InputSource::VirtIO,
        InputSource::Platform,
    };
    for (uint32_t i = 0u; i < sizeof(candidates) / sizeof(candidates[0]); ++i) {
        const uint8_t bit = static_cast<uint8_t>(
            1u << static_cast<uint8_t>(candidates[i]));
        if ((availableMask & bit) != 0u) return candidates[i];
    }
    return InputSource::None;
}

enum class KeyAction : uint8_t {
    Up = 0,
    Down = 1,
};

enum KeyboardModifier : uint8_t {
    ModifierLeftCtrl = 0x01,
    ModifierLeftShift = 0x02,
    ModifierLeftAlt = 0x04,
    ModifierLeftGui = 0x08,
    ModifierRightCtrl = 0x10,
    ModifierRightShift = 0x20,
    ModifierRightAlt = 0x40,
    ModifierRightGui = 0x80,
};

struct KeyboardReportState {
    uint8_t modifiers;
    uint8_t usages[6];
};

struct KeyboardEvent {
    InputSource source;
    uint16_t deviceId;
    uint8_t usage;
    uint32_t keyCode;
    uint8_t modifiers;
    char text;
    KeyAction action;
};

static const uint32_t kKeyboardEventQueueCapacity = 64u;
static const uint32_t kKeyboardMaxReportTransitions = 20u;

inline bool keyboard_state_has_usage(const KeyboardReportState& state,
                                     uint8_t usage)
{
    if (usage < 0xE0u || usage > 0xE7u) {
        for (uint32_t i = 0u; i < 6u; ++i) {
            if (state.usages[i] == usage) return true;
        }
        return false;
    }
    return (state.modifiers & static_cast<uint8_t>(1u << (usage - 0xE0u))) != 0u;
}

inline bool valid_keyboard_usage(uint8_t usage)
{
    return usage == 0u || (usage >= 4u && usage <= 0xDFu);
}

inline bool validate_keyboard_report_state(const KeyboardReportState& state)
{
    for (uint32_t i = 0u; i < 6u; ++i) {
        if (!valid_keyboard_usage(state.usages[i])) return false;
    }
    return true;
}

// Maps physical HID usages to the key identities already understood by the
// kernel desktop. Text is separate and uses the current boot protocol's
// minimal US-QWERTY translation; layout changes remain outside this helper.
inline bool map_hid_keyboard_usage(uint8_t usage, uint32_t* keyCode,
                                  char* text)
{
    if (keyCode == nullptr || text == nullptr) return false;
    *keyCode = 0u;
    *text = 0;

    if (usage >= 0x04u && usage <= 0x1Du) {
        *keyCode = static_cast<uint32_t>('a' + usage - 0x04u);
        return true;
    }
    if (usage >= 0x1Eu && usage <= 0x27u) {
        static const char digits[10] = {'1','2','3','4','5','6','7','8','9','0'};
        *keyCode = static_cast<uint32_t>(digits[usage - 0x1Eu]);
        return true;
    }

    switch (usage) {
        case 0x28u: *keyCode = '\n'; return true;
        case 0x29u: *keyCode = 27u; return true;
        case 0x2Au: *keyCode = '\b'; return true;
        case 0x2Bu: *keyCode = '\t'; return true;
        case 0x2Cu: *keyCode = ' '; *text = ' '; return true;
        case 0x2Du: *keyCode = '-'; return true;
        case 0x2Eu: *keyCode = '='; return true;
        case 0x2Fu: *keyCode = '['; return true;
        case 0x30u: *keyCode = ']'; return true;
        case 0x31u: *keyCode = '\\'; return true;
        case 0x33u: *keyCode = ';'; return true;
        case 0x34u: *keyCode = '\''; return true;
        case 0x35u: *keyCode = '`'; return true;
        case 0x36u: *keyCode = ','; return true;
        case 0x37u: *keyCode = '.'; return true;
        case 0x38u: *keyCode = '/'; return true;
        case 0x3Au: *keyCode = 0x110u; return true; // F1
        case 0x44u: *keyCode = 0x11Au; return true; // F11
        case 0x3Du: *keyCode = 0x113u; return true; // F4
        case 0x43u: *keyCode = 0x119u; return true; // F10
        case 0x45u: *keyCode = 0x11Bu; return true; // F12
        case 0x4Fu: *keyCode = 0x103u; return true; // Right
        case 0x50u: *keyCode = 0x102u; return true; // Left
        case 0x51u: *keyCode = 0x101u; return true; // Down
        case 0x52u: *keyCode = 0x100u; return true; // Up
        case 0xE0u: case 0xE4u: *keyCode = 17u; return true;
        case 0xE1u: case 0xE5u: *keyCode = 16u; return true;
        case 0xE2u: case 0xE6u: *keyCode = 18u; return true;
        case 0xE3u: case 0xE7u: *keyCode = 0x11Cu; return true;
        default: return false;
    }
}

inline char keyboard_text_for_usage(uint8_t usage, uint8_t modifiers)
{
    const bool shift = (modifiers & (ModifierLeftShift | ModifierRightShift)) != 0u;
    const bool controlOrAlt = (modifiers & (ModifierLeftCtrl | ModifierRightCtrl |
                                           ModifierLeftAlt | ModifierRightAlt)) != 0u;
    if (controlOrAlt) return 0;

    if (usage >= 0x04u && usage <= 0x1Du) {
        const char lower = static_cast<char>('a' + usage - 0x04u);
        return shift ? static_cast<char>(lower - 'a' + 'A') : lower;
    }
    if (usage >= 0x1Eu && usage <= 0x27u) {
        static const char digits[10] = {'1','2','3','4','5','6','7','8','9','0'};
        static const char shifted[10] = {'!','@','#','$','%','^','&','*','(',')'};
        return shift ? shifted[usage - 0x1Eu] : digits[usage - 0x1Eu];
    }

    if (usage == 0x2Cu) return ' ';
    if (usage >= 0x2Du && usage <= 0x38u) {
        static const char plain[12] = {'-','=','[',']','\\',0,';', '\'', '`',',','.','/'};
        static const char shifted[12] = {'_','+','{','}','|',0,':','"','~','<','>','?'};
        const uint8_t index = static_cast<uint8_t>(usage - 0x2Du);
        return shift ? shifted[index] : plain[index];
    }
    return 0;
}

inline bool build_keyboard_transitions(InputSource source, uint16_t deviceId,
                                       const KeyboardReportState& previous,
                                       const KeyboardReportState& next,
                                       KeyboardEvent* outEvents,
                                       uint32_t capacity,
                                       uint32_t* outCount)
{
    if (outCount == nullptr || (capacity != 0u && outEvents == nullptr) ||
        !validate_keyboard_report_state(previous) ||
        !validate_keyboard_report_state(next)) return false;
    *outCount = 0u;

    // Releases precede modifier changes; modifier presses precede ordinary
    // key presses. This preserves Shift+A ordering and avoids false releases
    // when report positions change.
    for (uint8_t usage = 4u; usage <= 0xE7u; ++usage) {
        if (usage >= 0xE0u) break;
        if (keyboard_state_has_usage(previous, usage) &&
            !keyboard_state_has_usage(next, usage)) {
            uint32_t keyCode = 0u; char text = 0;
            if (map_hid_keyboard_usage(usage, &keyCode, &text)) {
                if (*outCount >= capacity) return false;
                outEvents[*outCount] = {source, deviceId, usage, keyCode,
                    previous.modifiers, 0, KeyAction::Up};
                ++(*outCount);
            }
        }
    }

    for (uint8_t bit = 0u; bit < 8u; ++bit) {
        const uint8_t mask = static_cast<uint8_t>(1u << bit);
        if ((previous.modifiers & mask) != 0u && (next.modifiers & mask) == 0u) {
            const uint8_t usage = static_cast<uint8_t>(0xE0u + bit);
            uint32_t keyCode = 0u; char text = 0;
            if (!map_hid_keyboard_usage(usage, &keyCode, &text)) continue;
            if (*outCount >= capacity) return false;
            outEvents[*outCount] = {source, deviceId, usage, keyCode,
                next.modifiers, 0, KeyAction::Up};
            ++(*outCount);
        }
    }

    for (uint8_t bit = 0u; bit < 8u; ++bit) {
        const uint8_t mask = static_cast<uint8_t>(1u << bit);
        if ((previous.modifiers & mask) == 0u && (next.modifiers & mask) != 0u) {
            const uint8_t usage = static_cast<uint8_t>(0xE0u + bit);
            uint32_t keyCode = 0u; char text = 0;
            if (!map_hid_keyboard_usage(usage, &keyCode, &text)) continue;
            if (*outCount >= capacity) return false;
            outEvents[*outCount] = {source, deviceId, usage, keyCode,
                next.modifiers, 0, KeyAction::Down};
            ++(*outCount);
        }
    }

    for (uint8_t usage = 4u; usage < 0xE0u; ++usage) {
        if (!keyboard_state_has_usage(next, usage) ||
            keyboard_state_has_usage(previous, usage)) continue;
        uint32_t keyCode = 0u; char text = 0;
        if (!map_hid_keyboard_usage(usage, &keyCode, &text)) continue;
        if (*outCount >= capacity) return false;
        text = keyboard_text_for_usage(usage, next.modifiers);
        outEvents[*outCount] = {source, deviceId, usage, keyCode,
            next.modifiers, text, KeyAction::Down};
        ++(*outCount);
    }
    return true;
}

class KeyboardEventQueue {
public:
    // Producers and the desktop consumer run serially on the kernel main loop;
    // IRQ handlers never write this queue.
    KeyboardEventQueue() : m_head(0u), m_tail(0u) {}

    void reset() { m_head = 0u; m_tail = 0u; }

    uint32_t size() const { return m_head - m_tail; }

    bool push_batch(const KeyboardEvent* events, uint32_t count)
    {
        if ((count != 0u && events == nullptr) || count > kKeyboardEventQueueCapacity ||
            size() + count > kKeyboardEventQueueCapacity) return false;
        for (uint32_t i = 0u; i < count; ++i) {
            m_events[(m_head + i) % kKeyboardEventQueueCapacity] = events[i];
        }
        m_head += count;
        return true;
    }

    bool pop(KeyboardEvent* outEvent)
    {
        if (outEvent == nullptr || m_tail == m_head) return false;
        *outEvent = m_events[m_tail % kKeyboardEventQueueCapacity];
        ++m_tail;
        return true;
    }

private:
    KeyboardEvent m_events[kKeyboardEventQueueCapacity];
    uint32_t m_head;
    uint32_t m_tail;
};

} // namespace input
} // namespace kernel

#endif // KERNEL_KEYBOARD_INPUT_H
