// Bounded USB HID boot-keyboard descriptor and report helpers.
#pragma once

#include "kernel/usb.h"
#include "kernel/usb_hid.h"

namespace kernel {
namespace usb_hid {

static const uint16_t USB_HID_CONFIGURATION_MAX_BYTES = 256u;
static const uint16_t USB_HID_REPORT_DESCRIPTOR_MAX_BYTES = 256u;

struct BootKeyboardConfiguration {
    bool valid;
    uint16_t totalLength;
    uint8_t interfaceCount;
    uint8_t configurationValue;
    uint8_t attributes;
    uint8_t maxPower;
    uint8_t interfaceNumber;
    uint8_t alternateSetting;
    uint8_t interfaceClass;
    uint8_t interfaceSubClass;
    uint8_t interfaceProtocol;
    uint8_t interfaceEndpointCount;
    uint16_t hidVersion;
    uint16_t reportDescriptorLength;
    uint8_t endpointAddress;
    uint8_t endpointNumber;
    uint16_t maxPacketSize;
    uint8_t interval;
};

inline uint16_t usb_hid_read_le16(const uint8_t* bytes)
{
    return static_cast<uint16_t>(bytes[0] |
        (static_cast<uint16_t>(bytes[1]) << 8));
}

namespace detail {

struct BootKeyboardCandidate {
    bool candidate;
    bool hidDescriptorSeen;
    bool reportDescriptorSeen;
    bool interruptInSeen;
    uint8_t expectedEndpoints;
    uint8_t actualEndpoints;
    uint8_t interruptInCount;
    BootKeyboardConfiguration info;
};

inline bool finish_boot_keyboard_candidate(
    const BootKeyboardCandidate& candidate,
    BootKeyboardConfiguration* selected)
{
    if (!candidate.candidate) return true;
    if (selected == nullptr || candidate.actualEndpoints != candidate.expectedEndpoints ||
        !candidate.hidDescriptorSeen || !candidate.reportDescriptorSeen ||
        !candidate.interruptInSeen || candidate.interruptInCount != 1u) {
        return false;
    }
    const uint16_t totalLength = selected->totalLength;
    const uint8_t interfaceCount = selected->interfaceCount;
    const uint8_t configurationValue = selected->configurationValue;
    const uint8_t attributes = selected->attributes;
    const uint8_t maxPower = selected->maxPower;
    *selected = candidate.info;
    selected->valid = true;
    selected->totalLength = totalLength;
    selected->interfaceCount = interfaceCount;
    selected->configurationValue = configurationValue;
    selected->attributes = attributes;
    selected->maxPower = maxPower;
    return true;
}

} // namespace detail

// Parse a complete Configuration Descriptor set and select exactly one
// alternate-setting-zero boot keyboard with one interrupt-IN endpoint.
// The caller must pass the exact byte count returned by the control transfer.
inline bool parse_boot_keyboard_configuration(
    const uint8_t* bytes, uint32_t length,
    BootKeyboardConfiguration* out)
{
    if (out == nullptr) return false;
    *out = {};
    if (bytes == nullptr || length < 9u ||
        length > USB_HID_CONFIGURATION_MAX_BYTES ||
        bytes[0] != 9u || bytes[1] != usb::DESC_CONFIGURATION ||
        usb_hid_read_le16(bytes + 2u) != length ||
        bytes[4] == 0u || bytes[5] == 0u || (bytes[7] & 0x80u) == 0u) {
        return false;
    }

    out->totalLength = static_cast<uint16_t>(length);
    out->interfaceCount = bytes[4];
    out->configurationValue = bytes[5];
    out->attributes = bytes[7];
    out->maxPower = bytes[8];

    bool seenInterfaces[256] = {};
    uint16_t uniqueInterfaceCount = 0u;
    uint16_t offset = 0u;
    uint8_t bootKeyboardCount = 0u;
    detail::BootKeyboardCandidate current = {};

    while (offset < length) {
        if (length - offset < 2u) return false;
        const uint8_t descriptorLength = bytes[offset];
        const uint8_t descriptorType = bytes[offset + 1u];
        if (descriptorLength < 2u || descriptorLength > length - offset) {
            return false;
        }

        if (descriptorType == usb::DESC_INTERFACE) {
            if (current.candidate) {
                if (!detail::finish_boot_keyboard_candidate(current, out)) return false;
            }
            current = {};
            if (descriptorLength < 9u) return false;
            const uint8_t interfaceNumber = bytes[offset + 2u];
            const uint8_t alternateSetting = bytes[offset + 3u];
            if (!seenInterfaces[interfaceNumber]) {
                seenInterfaces[interfaceNumber] = true;
                ++uniqueInterfaceCount;
            }
            if (alternateSetting == 0u &&
                bytes[offset + 5u] == usb::CLASS_HID &&
                bytes[offset + 6u] == 1u && bytes[offset + 7u] == 1u) {
                if (bootKeyboardCount != 0u) return false;
                ++bootKeyboardCount;
                current.candidate = true;
                current.expectedEndpoints = bytes[offset + 4u];
                current.info.interfaceNumber = interfaceNumber;
                current.info.alternateSetting = alternateSetting;
                current.info.interfaceClass = bytes[offset + 5u];
                current.info.interfaceSubClass = bytes[offset + 6u];
                current.info.interfaceProtocol = bytes[offset + 7u];
                current.info.interfaceEndpointCount = bytes[offset + 4u];
            }
        } else if (descriptorType == usb::DESC_HID && current.candidate) {
            if (descriptorLength < 6u || current.hidDescriptorSeen) return false;
            const uint8_t subordinateCount = bytes[offset + 5u];
            if (descriptorLength != static_cast<uint8_t>(6u + 3u * subordinateCount)) {
                return false;
            }
            current.hidDescriptorSeen = true;
            current.info.hidVersion = usb_hid_read_le16(bytes + offset + 2u);
            for (uint8_t i = 0u; i < subordinateCount; ++i) {
                const uint16_t entry = static_cast<uint16_t>(offset + 6u + 3u * i);
                if (bytes[entry] == usb::DESC_HID_REPORT) {
                    if (current.reportDescriptorSeen) return false;
                    current.reportDescriptorSeen = true;
                    current.info.reportDescriptorLength =
                        usb_hid_read_le16(bytes + entry + 1u);
                }
            }
        } else if (descriptorType == usb::DESC_ENDPOINT && current.candidate) {
            if (descriptorLength < 7u) return false;
            ++current.actualEndpoints;
            const uint8_t endpointAddress = bytes[offset + 2u];
            const uint8_t attributes = bytes[offset + 3u];
            const uint16_t rawPacketSize = usb_hid_read_le16(bytes + offset + 4u);
            const uint16_t packetSize = rawPacketSize & 0x07FFu;
            const uint8_t endpointNumber = endpointAddress & 0x0Fu;
            if ((endpointAddress & 0x70u) != 0u || endpointNumber == 0u ||
                (attributes & 0x03u) != 0x03u || (attributes & 0xFCu) != 0u ||
                (rawPacketSize & 0xF800u) != 0u || packetSize < 8u ||
                packetSize > 64u || bytes[offset + 6u] == 0u) {
                return false;
            }
            if ((endpointAddress & 0x80u) != 0u) {
                ++current.interruptInCount;
                if (current.interruptInCount > 1u) return false;
                current.interruptInSeen = true;
                current.info.endpointAddress = endpointAddress;
                current.info.endpointNumber = endpointNumber;
                current.info.maxPacketSize = packetSize;
                current.info.interval = bytes[offset + 6u];
            }
        }

        offset = static_cast<uint16_t>(offset + descriptorLength);
    }

    if (current.candidate && !detail::finish_boot_keyboard_candidate(current, out)) {
        *out = {};
        return false;
    }
    if (uniqueInterfaceCount != out->interfaceCount || bootKeyboardCount != 1u ||
        !out->valid || out->reportDescriptorLength == 0u ||
        out->reportDescriptorLength > USB_HID_REPORT_DESCRIPTOR_MAX_BYTES) {
        *out = {};
        return false;
    }
    return true;
}

// Validate item bounds and confirm a top-level Generic Desktop / Keyboard
// Application collection. This deliberately does not interpret report fields.
inline bool validate_keyboard_report_descriptor(const uint8_t* bytes,
                                                uint16_t length,
                                                uint16_t advertisedLength)
{
    if (bytes == nullptr || length == 0u || length != advertisedLength ||
        length > USB_HID_REPORT_DESCRIPTOR_MAX_BYTES) {
        return false;
    }

    uint32_t usagePage = 0u;
    uint32_t localUsage = 0u;
    uint16_t offset = 0u;
    uint8_t collectionDepth = 0u;
    bool keyboardApplicationSeen = false;

    while (offset < length) {
        const uint8_t prefix = bytes[offset];
        if (prefix == 0xFEu) {
            if (static_cast<uint32_t>(length - offset) < 3u) return false;
            const uint8_t longLength = bytes[offset + 1u];
            const uint16_t itemBytes = static_cast<uint16_t>(3u + longLength);
            if (itemBytes > length - offset) return false;
            offset = static_cast<uint16_t>(offset + itemBytes);
            continue;
        }

        uint8_t dataLength = prefix & 0x03u;
        if (dataLength == 3u) dataLength = 4u;
        const uint16_t itemBytes = static_cast<uint16_t>(1u + dataLength);
        if (itemBytes > length - offset) return false;
        const uint8_t itemType = (prefix >> 2) & 0x03u;
        const uint8_t itemTag = (prefix >> 4) & 0x0Fu;
        uint32_t value = 0u;
        for (uint8_t i = 0u; i < dataLength; ++i) {
            value |= static_cast<uint32_t>(bytes[offset + 1u + i]) << (8u * i);
        }

        if (itemType == 1u && itemTag == 0u) {
            usagePage = value;
        } else if (itemType == 2u && itemTag == 0u) {
            localUsage = value;
        } else if (itemType == 0u && itemTag == 10u) {
            const uint32_t usagePageForItem = dataLength == 4u
                ? (localUsage >> 16) : usagePage;
            const uint32_t usageForItem = localUsage & 0xFFFFu;
            if (collectionDepth == 0u && (value & 0xFFu) == 1u &&
                usagePageForItem == 0x01u &&
                usageForItem == 0x06u) {
                keyboardApplicationSeen = true;
            }
            if (collectionDepth == 16u) return false;
            ++collectionDepth;
            localUsage = 0u;
        } else if (itemType == 0u && itemTag == 12u) {
            if (dataLength != 0u || collectionDepth == 0u) return false;
            --collectionDepth;
            localUsage = 0u;
        } else if (itemType == 0u) {
            localUsage = 0u;
        }
        offset = static_cast<uint16_t>(offset + itemBytes);
    }

    return collectionDepth == 0u && keyboardApplicationSeen;
}

enum class BootKeyboardReportStatus : uint8_t {
    Valid = 0,
    InvalidLength,
    NullBuffer,
    Rollover,
    ErrorUsage,
    InvalidUsage,
};

inline BootKeyboardReportStatus decode_boot_keyboard_report(
    const uint8_t* bytes, uint16_t length, KeyboardState* out)
{
    if (bytes == nullptr || out == nullptr) {
        return BootKeyboardReportStatus::NullBuffer;
    }
    if (length != 8u) return BootKeyboardReportStatus::InvalidLength;
    KeyboardState decoded{};
    decoded.modifiers = bytes[0];
    decoded.reserved = bytes[1];
    for (uint8_t i = 0u; i < 6u; ++i) {
        const uint8_t usage = bytes[2u + i];
        if (usage == 1u) return BootKeyboardReportStatus::Rollover;
        if (usage == 2u || usage == 3u) return BootKeyboardReportStatus::ErrorUsage;
        if (usage > 0xDFu) return BootKeyboardReportStatus::InvalidUsage;
        decoded.keys[i] = usage;
    }
    *out = decoded;
    return BootKeyboardReportStatus::Valid;
}

} // namespace usb_hid
} // namespace kernel
