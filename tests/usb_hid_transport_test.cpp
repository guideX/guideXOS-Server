// Hosted tests for the bounded xHCI USB HID boot-keyboard descriptor path.
#include <cstdio>
#include <cstdlib>

#include "kernel/usb_hid_transport.h"

using namespace kernel::usb_hid;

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

static void make_configuration(uint8_t* bytes)
{
    const uint8_t fixture[] = {
        9, 0x02, 34, 0, 1, 1, 0, 0x80, 50,
        9, 0x04, 0, 0, 1, 0x03, 0x01, 0x01, 0,
        9, 0x21, 0x11, 0x01, 0, 1, 0x22, 7, 0,
        7, 0x05, 0x81, 0x03, 8, 0, 10,
    };
    for (uint32_t i = 0u; i < sizeof(fixture); ++i) bytes[i] = fixture[i];
}

static void test_configuration_parser()
{
    uint8_t configBytes[34] = {};
    make_configuration(configBytes);
    BootKeyboardConfiguration config = {};
    expect(parse_boot_keyboard_configuration(configBytes, sizeof(configBytes),
                                              &config),
           "complete boot-keyboard configuration is selected");
    expect(config.valid && config.totalLength == 34u &&
           config.interfaceCount == 1u && config.configurationValue == 1u &&
           config.interfaceNumber == 0u && config.interfaceSubClass == 1u &&
           config.interfaceProtocol == 1u,
           "configuration and boot interface fields are retained");
    expect(config.endpointAddress == 0x81u && config.endpointNumber == 1u &&
           config.maxPacketSize == 8u && config.interval == 10u &&
           config.reportDescriptorLength == 7u,
           "interrupt-IN and HID report descriptor fields are retained");

    expect(!parse_boot_keyboard_configuration(configBytes, 33u, &config),
           "truncated configuration is rejected");
    expect(!parse_boot_keyboard_configuration(configBytes,
                                               sizeof(configBytes), nullptr),
           "null configuration output is rejected");

    make_configuration(configBytes);
    configBytes[7] = 0u;
    expect(!parse_boot_keyboard_configuration(configBytes, sizeof(configBytes),
                                               &config),
           "configuration lacking mandatory bus-power bit is rejected");

    make_configuration(configBytes);
    configBytes[16] = 0u;
    expect(!parse_boot_keyboard_configuration(configBytes, sizeof(configBytes),
                                               &config),
           "non-boot HID interface is not selected");

    make_configuration(configBytes);
    configBytes[29] = 0x01u;
    expect(!parse_boot_keyboard_configuration(configBytes, sizeof(configBytes),
                                               &config),
           "interrupt OUT endpoint cannot satisfy the keyboard transport");

    make_configuration(configBytes);
    configBytes[33] = 0u;
    expect(!parse_boot_keyboard_configuration(configBytes, sizeof(configBytes),
                                               &config),
           "zero endpoint polling interval is rejected");

    make_configuration(configBytes);
    configBytes[29] = 0x91u;
    expect(!parse_boot_keyboard_configuration(configBytes, sizeof(configBytes),
                                               &config),
           "reserved endpoint address bits are rejected");

    make_configuration(configBytes);
    configBytes[9] = 0u;
    expect(!parse_boot_keyboard_configuration(configBytes, sizeof(configBytes),
                                               &config),
           "zero-length interface descriptor is rejected");

    make_configuration(configBytes);
    configBytes[10] = 0u;
    expect(!parse_boot_keyboard_configuration(configBytes, sizeof(configBytes),
                                               &config),
           "truncated interface descriptor is rejected");

    make_configuration(configBytes);
    configBytes[31] = 65u;
    expect(!parse_boot_keyboard_configuration(configBytes, sizeof(configBytes),
                                               &config),
           "oversized interrupt packet length is rejected");
}

static void test_report_descriptor_validation()
{
    const uint8_t descriptor[] = {
        0x05, 0x01,       // Usage Page (Generic Desktop)
        0x09, 0x06,       // Usage (Keyboard)
        0xA1, 0x01,       // Collection (Application)
        0xC0,             // End Collection
    };
    expect(validate_keyboard_report_descriptor(
               descriptor, sizeof(descriptor), sizeof(descriptor)),
           "top-level Generic Desktop Keyboard collection is accepted");
    expect(!validate_keyboard_report_descriptor(
               descriptor, sizeof(descriptor) - 1u, sizeof(descriptor)),
           "short HID report descriptor is rejected");

    const uint8_t mouseDescriptor[] = {
        0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0xC0,
    };
    expect(!validate_keyboard_report_descriptor(
               mouseDescriptor, sizeof(mouseDescriptor),
               sizeof(mouseDescriptor)),
           "mouse application collection is rejected as a keyboard");

    const uint8_t truncatedLongItem[] = {0xFE, 0x04, 0x55, 0x66};
    expect(!validate_keyboard_report_descriptor(
               truncatedLongItem, sizeof(truncatedLongItem),
               sizeof(truncatedLongItem)),
           "truncated HID long item is rejected");

    const uint8_t unclosedCollection[] = {
        0x05, 0x01, 0x09, 0x06, 0xA1, 0x01,
    };
    expect(!validate_keyboard_report_descriptor(
               unclosedCollection, sizeof(unclosedCollection),
               sizeof(unclosedCollection)),
           "unbalanced HID collection is rejected");

    const uint8_t nestedKeyboardCollection[] = {
        0x05, 0x01, 0x09, 0x02, 0xA1, 0x01,
        0x09, 0x06, 0xA1, 0x01, 0xC0, 0xC0,
    };
    expect(!validate_keyboard_report_descriptor(
               nestedKeyboardCollection, sizeof(nestedKeyboardCollection),
               sizeof(nestedKeyboardCollection)),
           "nested keyboard collection cannot masquerade as top-level keyboard");

    const uint8_t truncatedShortItem[] = {0x05};
    expect(!validate_keyboard_report_descriptor(
               truncatedShortItem, sizeof(truncatedShortItem),
               sizeof(truncatedShortItem)),
           "truncated HID short item is rejected");
}

static void test_boot_keyboard_report_decoder()
{
    const uint8_t pressed[] = {0x02, 0, 0x04, 0, 0, 0, 0, 0};
    KeyboardState state = {};
    expect(decode_boot_keyboard_report(pressed, sizeof(pressed), &state) ==
               BootKeyboardReportStatus::Valid &&
           state.modifiers == 0x02u && state.keys[0] == 0x04u,
           "eight-byte boot report decodes modifiers and key usage");

    const uint8_t rollover[] = {0, 0, 1, 0, 0, 0, 0, 0};
    expect(decode_boot_keyboard_report(rollover, sizeof(rollover), &state) ==
               BootKeyboardReportStatus::Rollover && state.modifiers == 0x02u &&
               state.keys[0] == 0x04u,
           "keyboard rollover is ignored without changing the prior state");

    const uint8_t postFailure[] = {0, 0, 2, 0, 0, 0, 0, 0};
    expect(decode_boot_keyboard_report(postFailure, sizeof(postFailure), &state) ==
               BootKeyboardReportStatus::ErrorUsage && state.modifiers == 0x02u &&
               state.keys[0] == 0x04u,
           "POST-failure usage is ignored without changing the prior state");

    const uint8_t errorUndefined[] = {0, 0, 3, 0, 0, 0, 0, 0};
    expect(decode_boot_keyboard_report(errorUndefined, sizeof(errorUndefined), &state) ==
               BootKeyboardReportStatus::ErrorUsage,
           "error-undefined usage is rejected without changing state");

    const uint8_t invalidUsage[] = {0, 0, 0xE8, 0, 0, 0, 0, 0};
    expect(decode_boot_keyboard_report(invalidUsage, sizeof(invalidUsage),
                                       &state) ==
               BootKeyboardReportStatus::InvalidUsage,
           "out-of-range HID usage is rejected");
    expect(decode_boot_keyboard_report(pressed, 7u, &state) ==
               BootKeyboardReportStatus::InvalidLength,
           "short boot report is rejected");
    expect(decode_boot_keyboard_report(nullptr, 8u, &state) ==
               BootKeyboardReportStatus::NullBuffer,
           "null boot report buffer is rejected");
}

int main()
{
    test_configuration_parser();
    test_report_descriptor_validation();
    test_boot_keyboard_report_decoder();
    std::printf("USB HID transport tests: %u passed, %u failed\n",
                s_passed, s_failed);
    return s_failed == 0u ? EXIT_SUCCESS : EXIT_FAILURE;
}
