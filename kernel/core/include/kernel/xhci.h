//
// xHCI Controller Bring-up — Types, Constants, and Pure Logic
//
// Architecture-independent xHCI (eXtensible Host Controller Interface) types
// and helpers for bounded controller bring-up.  This header contains only
// pure logic (no port I/O and no MMIO) so every layer can be exercised by
// deterministic hosted tests.
//
// Standards reference:
//   - eXtensible Host Controller Interface for USB (xHCI) specification,
//     revision 1.1 (May 2011), sections:
//       5.3  Capability Registers
//       5.4  Operational Registers
//       5.5  Runtime Registers
//       5.6  Doorbell Registers
//       6.1  Device Context Base Address Array
//       6.2.5 Command Ring
//       6.2.6 Event Ring
//       7.2  USB Legacy Support (extended capability)
//       7.4  USB Supported Protocol (extended capability)
//
// Copyright (c) 2026 guideXOS Server
//

#pragma once

#include "kernel/types.h"
#include "kernel/usb.h"
#include "kernel/usb_controller.h"

namespace kernel {
namespace usb {
namespace xhci {

// ================================================================
// TRB (Transfer Request Block) types
// ================================================================

enum TrbType : uint8_t {
    TRB_TYPE_NORMAL          = 1,
    TRB_TYPE_SETUP_STAGE     = 2,
    TRB_TYPE_DATA_STAGE      = 3,
    TRB_TYPE_STATUS_STAGE    = 4,
    TRB_TYPE_ISOCH           = 5,
    TRB_TYPE_LINK            = 6,
    TRB_TYPE_EVENT_DATA      = 7,
    TRB_TYPE_NO_OP           = 8,
    TRB_TYPE_ENABLE_SLOT     = 9,
    TRB_TYPE_DISABLE_SLOT    = 10,
    TRB_TYPE_ADDRESS_DEVICE  = 11,
    TRB_TYPE_CONFIGURE_EP    = 12,
    TRB_TYPE_EVAL_CONTEXT    = 13,
    TRB_TYPE_RESET_ENDPOINT  = 14,
    TRB_TYPE_STOP_ENDPOINT   = 15,
    TRB_TYPE_SET_TR_DEQUEUE  = 16,
    TRB_TYPE_RESET_DEVICE    = 17,
    TRB_TYPE_FORCE_EVENT     = 18,
    TRB_TYPE_NEGOTIATE_BW    = 19,
    TRB_TYPE_SET_LATENCY     = 20,
    TRB_TYPE_GET_PORT_BW     = 21,
    TRB_TYPE_FORCE_HEADER    = 22,
    TRB_TYPE_NO_OP_CMD      = 23,
    TRB_TYPE_GET_EXT_PROPERTY = 24,
    TRB_TYPE_SET_EXT_PROPERTY = 25,
    // Event TRBs (32..63)
    TRB_TYPE_TRANSFER_EVENT  = 32,
    TRB_TYPE_COMMAND_COMP    = 33,
    TRB_TYPE_PORT_STATUS_CHANGE = 34,
    TRB_TYPE_HOST_CONTROLLER  = 37,
    TRB_TYPE_DEVICE_NOTIFICATION = 38,
    TRB_TYPE_MFINDEX_WRAP    = 39,
};

// ================================================================
// TRB completion codes
// ================================================================

enum TrbCompletionCode : uint8_t {
    CC_SUCCESS              = 1,
    CC_DATA_BUFFER_ERROR    = 2,
    CC_BABBLE_DETECTED      = 3,
    CC_USB_TRANSACTION_ERROR = 4,
    CC_TRB_ERROR            = 5,
    CC_STALL_ERROR          = 6,
    CC_RESOURCE_ERROR       = 7,
    CC_BANDWIDTH_ERROR      = 8,
    CC_NO_SLOTS_ERROR       = 9,
    CC_INVALID_STREAM_TYPE  = 10,
    CC_SLOT_NOT_ENABLED     = 11,
    CC_ENDPOINT_NOT_ENABLED = 12,
    CC_SHORT_PACKET         = 13,
    CC_RING_UNDERRUN        = 14,
    CC_RING_OVERRUN         = 15,
    CC_VF_EVENT_RING_FULL   = 16,
    CC_PARAMETER_ERROR      = 17,
    CC_BANDWIDTH_OVERRUN    = 18,
    CC_CONTEXT_STATE_ERROR  = 19,
    CC_NO_PING_RESPONSE     = 20,
    CC_EVENT_RING_FULL      = 21,
    CC_INCOMPATIBLE_DEVICE  = 22,
    CC_MISSED_SERVICE_ERROR = 23,
    CC_COMMAND_RING_STOPPED = 24,
    CC_COMMAND_ABORTED      = 25,
    CC_STOPPED              = 26,
    CC_STOPPED_LENGTH_INVALID = 27,
    CC_STOPPED_SHORT_PACKET = 28,
    CC_MAX_EXIT_LATENCY_ERROR = 29,
    CC_ISOCH_BUFFER_OVERRUN = 31,
    CC_EVENT_LOST_ERROR     = 32,
    CC_UNDEFINED_ERROR      = 33,
    CC_INVALID_STREAM_ID    = 34,
    CC_SECONDARY_BANDWIDTH  = 35,
    CC_SPLIT_TRANSACTION_ERROR = 36,
};

// ================================================================
// TRB structures (16 bytes each, packed)
// ================================================================

#if defined(__GNUC__) || defined(__clang__)
#define XHCI_PACKED __attribute__((packed))
#else
#pragma pack(push, 1)
#define XHCI_PACKED
#endif

struct XhciTrb {
    uint64_t parameter;
    uint32_t status;
    uint32_t control;
} XHCI_PACKED;

struct XhciEventTrb {
    uint64_t eventData;
    uint32_t status;
    uint32_t control;
} XHCI_PACKED;

struct XhciLinkTrb {
    uint64_t ringSegmentPtr;
    uint32_t status;
    uint32_t control;
} XHCI_PACKED;

struct XhciCommandCompletionEvent {
    uint64_t commandTrbPtr;
    uint32_t completionCode : 8;
    uint32_t reserved : 24;
    uint32_t control;
} XHCI_PACKED;

struct XhciPortStatusChangeEvent {
    uint32_t portId : 8;
    uint32_t reserved : 24;
    uint32_t reserved2;
    uint32_t completionCode : 8;
    uint32_t reserved3 : 24;
    uint32_t control;
} XHCI_PACKED;

struct XhciTransferEvent {
    uint64_t trbPtr;
    uint32_t transferLength : 24;
    uint32_t completionCode : 8;
    uint32_t control;
} XHCI_PACKED;

#if !defined(__GNUC__) && !defined(__clang__)
#pragma pack(pop)
#endif

// ================================================================
// Operational register offsets (from opBase)
// ================================================================

static const uint32_t XHCI_OP_USBCMD      = 0x00;
static const uint32_t XHCI_OP_USBSTS      = 0x04;
static const uint32_t XHCI_OP_PAGESIZE    = 0x08;
static const uint32_t XHCI_OP_DNCTRL      = 0x14;
static const uint32_t XHCI_OP_CRCR        = 0x18;
static const uint32_t XHCI_OP_DCBAAP     = 0x30;
static const uint32_t XHCI_OP_CONFIG      = 0x38;

// USBCMD bits
static const uint32_t XHCI_USBCMD_RUN_STOP = 0x00000001;
static const uint32_t XHCI_USBCMD_HCRST    = 0x00000002;
static const uint32_t XHCI_USBCMD_INTE     = 0x00000004;
static const uint32_t XHCI_USBCMD_HSEE     = 0x00000008;

// USBSTS bits
static const uint32_t XHCI_USBSTS_HCHALTED = 0x00000001;
static const uint32_t XHCI_USBSTS_HSE      = 0x00000004;
static const uint32_t XHCI_USBSTS_EINT     = 0x00000008;
static const uint32_t XHCI_USBSTS_PCD      = 0x00000010;
static const uint32_t XHCI_USBSTS_CNR      = 0x00000800;

// CONFIG bits
static const uint32_t XHCI_CONFIG_MAXSLOTS = 0x000000FF;

// CRCR bits
static const uint64_t XHCI_CRCR_RCS       = 0x00000001;
static const uint64_t XHCI_CRCR_CS        = 0x00000002;
static const uint64_t XHCI_CRCR_CA        = 0x00000004;
static const uint64_t XHCI_CRCR_CRR       = 0x00000008;

// DCBAAP bits
static const uint64_t XHCI_DCBAAP_PTR_MASK = 0xFFFFFFFFFFFFFFC0ULL;

// ================================================================
// Runtime register offsets (from rtBase)
// ================================================================

static const uint32_t XHCI_RT_MFINDEX     = 0x00;
static const uint32_t XHCI_RT_IMAN        = 0x20;
static const uint32_t XHCI_RT_IMOD        = 0x24;
static const uint32_t XHCI_RT_ERSTSZ      = 0x28;
static const uint32_t XHCI_RT_ERSTBA      = 0x30;
static const uint32_t XHCI_RT_ERDP        = 0x38;

// IMAN bits
static const uint32_t XHCI_IMAN_IP       = 0x00000001;
static const uint32_t XHCI_IMAN_IE       = 0x00000002;

// ERSTBA bits
static const uint64_t XHCI_ERSTBA_PTR_MASK = 0xFFFFFFFFFFFFFFC0ULL;

// ERDP bits
static const uint64_t XHCI_ERDP_PTR_MASK   = 0xFFFFFFFFFFFFFFF0ULL;
static const uint64_t XHCI_ERDP_EHB        = 0x00000008;

inline bool xhci_encode_erdp(uint64_t eventAddress, uint64_t* valueOut)
{
    if (valueOut == nullptr || eventAddress == 0u ||
        (eventAddress & 0x0Fu) != 0u) {
        return false;
    }
    *valueOut = (eventAddress & XHCI_ERDP_PTR_MASK) | XHCI_ERDP_EHB;
    return true;
}

// ================================================================
// Port register offsets (from opBase + 0x400 + (portIndex-1)*0x10)
// ================================================================

static const uint32_t XHCI_PORT_SC       = 0x00; // Port Status and Control
static const uint32_t XHCI_PORT_PM_SC     = 0x04; // Port Power Management Status and Control
static const uint32_t XHCI_PORT_LI       = 0x08; // Port Link Info
static const uint32_t XHCI_PORT_HLPMC    = 0x0C; // Port Hardware LPM Control

// PORTSC bits
static const uint32_t XHCI_PORTSC_CCS    = 0x00000001; // Current Connect Status
static const uint32_t XHCI_PORTSC_PED    = 0x00000002; // Port Enabled/Disabled
static const uint32_t XHCI_PORTSC_OCA    = 0x00000008; // Over-current Active
static const uint32_t XHCI_PORTSC_PR     = 0x00000010; // Port Reset
static const uint32_t XHCI_PORTSC_PLS    = 0x000001E0; // Port Link State (bits 5:8)
static const uint32_t XHCI_PORTSC_PP     = 0x00000200; // Port Power
static const uint32_t XHCI_PORTSC_SPEED  = 0x00003C00; // Port Speed (bits 10:13)
static const uint32_t XHCI_PORTSC_PIC    = 0x0000C000; // Port Indicator Control (bits 14:15)
static const uint32_t XHCI_PORTSC_LWS    = 0x00010000; // Port Link State Write Strobe
static const uint32_t XHCI_PORTSC_CSC    = 0x00020000; // Connect Status Change
static const uint32_t XHCI_PORTSC_PEC    = 0x00040000; // Port Enabled/Disabled Change
static const uint32_t XHCI_PORTSC_WRC    = 0x00080000; // Warm Port Reset Change
static const uint32_t XHCI_PORTSC_OCC    = 0x00100000; // Over-current Change
static const uint32_t XHCI_PORTSC_PRC    = 0x00200000; // Port Reset Change
static const uint32_t XHCI_PORTSC_PLC    = 0x00400000; // Port Link State Change
static const uint32_t XHCI_PORTSC_CEC    = 0x00800000; // Port Config Error Change
static const uint32_t XHCI_PORTSC_CAS    = 0x01000000; // Cold Attach Status
static const uint32_t XHCI_PORTSC_WCE    = 0x02000000; // Wake on Connect Enable
static const uint32_t XHCI_PORTSC_WDE    = 0x04000000; // Wake on Disconnect Enable
static const uint32_t XHCI_PORTSC_WOE    = 0x08000000; // Wake on Over-current Enable
static const uint32_t XHCI_PORTSC_DR     = 0x40000000; // Device Removable
static const uint32_t XHCI_PORTSC_WPR    = 0x80000000; // Warm Port Reset

// Port Link State values
static const uint32_t XHCI_PLS_U0        = 0x0;
static const uint32_t XHCI_PLS_U1        = 0x1;
static const uint32_t XHCI_PLS_U2        = 0x2;
static const uint32_t XHCI_PLS_U3        = 0x3;
static const uint32_t XHCI_PLS_DISABLED  = 0x4;
static const uint32_t XHCI_PLS_RX_DETECT = 0x5;
static const uint32_t XHCI_PLS_INACTIVE  = 0x6;
static const uint32_t XHCI_PLS_POLLING   = 0x7;
static const uint32_t XHCI_PLS_RECOVERY  = 0x8;
static const uint32_t XHCI_PLS_HOT_RESET = 0x9;
static const uint32_t XHCI_PLS_COMPLIANCE = 0xA;
static const uint32_t XHCI_PLS_TEST_MODE = 0xB;
static const uint32_t XHCI_PLS_RESUME    = 0xF;

// Port Speed values (PORTSC bits 10:13)
static const uint32_t XHCI_SPEED_FULL    = 1;  // 12 Mbps
static const uint32_t XHCI_SPEED_LOW     = 2;  // 1.5 Mbps
static const uint32_t XHCI_SPEED_HIGH    = 3;  // 480 Mbps
static const uint32_t XHCI_SPEED_SUPER  = 4;  // 5 Gbps
static const uint32_t XHCI_SPEED_SUPER_PLUS = 5; // 10 Gbps

// ================================================================
// Event Ring Segment Table entry (16 bytes)
// ================================================================

struct XhciErstEntry {
    uint64_t ringSegmentBaseAddr;
    uint32_t ringSegmentSize;
    uint32_t reserved;
} XHCI_PACKED;

#undef XHCI_PACKED

// ================================================================
// USB Legacy Support extended capability
// ================================================================

static const uint32_t XHCI_USBLEGSUP_CAPID = 0x01;
static const uint32_t XHCI_USBLEGSUP_HC_BIOS_OWNED_SEM = 0x00010000u;
static const uint32_t XHCI_USBLEGSUP_HC_OS_OWNED_SEM   = 0x01000000u;
static const uint32_t XHCI_USBLEGCTLSTS_SMI_ENABLE_MASK =
    (1u << 0) | (1u << 4) | (1u << 13) | (1u << 14) | (1u << 15);
static const uint32_t XHCI_USBLEGCTLSTS_RESERVED_P_MASK = 0x000E1FEEu;
static const uint32_t XHCI_USBLEGCTLSTS_RW1C_MASK =
    (1u << 29) | (1u << 30) | (1u << 31);

// ================================================================
// Controller state machine
// ================================================================

enum class XhciControllerState : uint8_t {
    Idle = 0,
    Halted,
    Reset,
    Ready,
    Running,
    Error,
};

// ================================================================
// Ownership state
// ================================================================

enum class XhciOwnershipState : uint8_t {
    Unknown = 0,
    NoCapability,
    Unowned,
    BiosOwned,
    OsOwned,
    Conflict,
    SmiDisableFailure,
    HandoffTimeout,
};

// ================================================================
// Port status snapshot
// ================================================================

struct XhciPortStatus {
    uint8_t  portIndex;       // 1-based
    uint32_t rawStatus;       // PORTSC value observed from MMIO
    bool     connected;       // CCS
    bool     enabled;         // PED
    bool     powered;         // PP
    uint8_t  speed;           // PORTSC speed field
    uint8_t  linkState;       // PLS
    bool     connectChange;   // CSC
    bool     resetChange;     // PRC
    bool     linkStateChange; // PLC
    bool     configError;     // CEC
    bool     overCurrent;     // OCA
    bool     warmReset;       // WPR
    bool     deviceRemovable; // DR
};

// ================================================================
// Pure logic helpers
// ================================================================

inline uint32_t trb_type(const XhciTrb& trb)
{
    return (trb.control >> 10) & 0x3F;
}

inline uint32_t trb_cycle_bit(const XhciTrb& trb)
{
    return trb.control & 0x01;
}

inline uint32_t trb_completion_code(const XhciEventTrb& trb)
{
    return (trb.status >> 24) & 0xFF;
}

inline uint32_t trb_event_data(const XhciEventTrb& trb)
{
    return (uint32_t)(trb.eventData & 0xFFFFFFFF);
}

inline bool trb_is_port_status_change(const XhciEventTrb& trb)
{
    return trb_type(reinterpret_cast<const XhciTrb&>(trb)) == TRB_TYPE_PORT_STATUS_CHANGE;
}

inline uint8_t trb_port_id(const XhciPortStatusChangeEvent& evt)
{
    return (uint8_t)(evt.portId & 0xFF);
}

inline uint32_t portsc_get_pls(uint32_t portsc)
{
    return (portsc & XHCI_PORTSC_PLS) >> 5;
}

inline uint32_t portsc_get_speed(uint32_t portsc)
{
    return (portsc & XHCI_PORTSC_SPEED) >> 10;
}

inline bool portsc_is_connected(uint32_t portsc)
{
    return (portsc & XHCI_PORTSC_CCS) != 0;
}

inline bool portsc_is_enabled(uint32_t portsc)
{
    return (portsc & XHCI_PORTSC_PED) != 0;
}

inline bool portsc_is_powered(uint32_t portsc)
{
    return (portsc & XHCI_PORTSC_PP) != 0;
}

inline bool portsc_is_connect_change(uint32_t portsc)
{
    return (portsc & XHCI_PORTSC_CSC) != 0;
}

inline bool portsc_is_reset_change(uint32_t portsc)
{
    return (portsc & XHCI_PORTSC_PRC) != 0;
}

inline bool portsc_is_link_change(uint32_t portsc)
{
    return (portsc & XHCI_PORTSC_PLC) != 0;
}

inline bool portsc_is_config_error(uint32_t portsc)
{
    return (portsc & XHCI_PORTSC_CEC) != 0;
}

inline bool portsc_is_over_current(uint32_t portsc)
{
    return (portsc & XHCI_PORTSC_OCA) != 0;
}

inline bool portsc_is_warm_reset(uint32_t portsc)
{
    return (portsc & XHCI_PORTSC_WPR) != 0;
}

inline bool portsc_is_removable(uint32_t portsc)
{
    return (portsc & XHCI_PORTSC_DR) != 0;
}

inline XhciPortStatus decode_port_status(uint8_t portIndex, uint32_t portsc)
{
    XhciPortStatus ps;
    ps.portIndex       = portIndex;
    ps.rawStatus       = portsc;
    ps.connected       = portsc_is_connected(portsc);
    ps.enabled         = portsc_is_enabled(portsc);
    ps.powered         = portsc_is_powered(portsc);
    ps.speed           = (uint8_t)portsc_get_speed(portsc);
    ps.linkState       = (uint8_t)portsc_get_pls(portsc);
    ps.connectChange   = portsc_is_connect_change(portsc);
    ps.resetChange     = portsc_is_reset_change(portsc);
    ps.linkStateChange = portsc_is_link_change(portsc);
    ps.configError     = portsc_is_config_error(portsc);
    ps.overCurrent     = portsc_is_over_current(portsc);
    ps.warmReset       = portsc_is_warm_reset(portsc);
    ps.deviceRemovable = portsc_is_removable(portsc);
    return ps;
}

// ================================================================
// Ring helpers
// ================================================================

static const uint32_t XHCI_RING_MAX_SIZE = 256;
static const uint32_t XHCI_RING_ALIGNMENT = 64;
static const uint32_t XHCI_TRB_SIZE = 16;

inline bool ring_size_valid(uint32_t size)
{
    return size >= 2 && size <= XHCI_RING_MAX_SIZE;
}

inline uint32_t ring_index(uint32_t index, uint32_t size)
{
    return index & (size - 1);
}

inline bool ring_is_power_of_two(uint32_t size)
{
    return size != 0 && (size & (size - 1)) == 0;
}

inline bool xhci_command_ring_advance(uint32_t ringSize,
                                     uint32_t* index,
                                     uint32_t* cycle,
                                     bool* wrapped)
{
    if (wrapped != nullptr) *wrapped = false;
    if (index == nullptr || cycle == nullptr || wrapped == nullptr ||
        !ring_is_power_of_two(ringSize) || ringSize < 4u ||
        *index >= ringSize - 1u || *cycle > 1u) {
        return false;
    }
    ++(*index);
    if (*index == ringSize - 1u) {
        *index = 0u;
        *cycle ^= 1u;
        *wrapped = true;
    }
    return true;
}

inline bool xhci_event_ring_advance(uint32_t ringSize,
                                    uint32_t* index,
                                    uint32_t* cycle)
{
    if (index == nullptr || cycle == nullptr ||
        !ring_is_power_of_two(ringSize) || ringSize < 2u ||
        *index >= ringSize || *cycle > 1u) {
        return false;
    }
    ++(*index);
    if (*index == ringSize) {
        *index = 0u;
        *cycle ^= 1u;
    }
    return true;
}

// ================================================================
// ERST helpers
// ================================================================

static const uint32_t XHCI_ERST_MAX_ENTRIES = 256;
static const uint32_t XHCI_ERST_ALIGNMENT = 64;

inline bool erst_size_valid(uint32_t size)
{
    return size >= 1 && size <= XHCI_ERST_MAX_ENTRIES;
}

enum class XhciErstRegisterWrite : uint8_t {
    Size = 0,
    DequeuePointer,
    BaseAddress
};

inline uint32_t xhci_erst_register_write_order(
    XhciErstRegisterWrite* output, uint32_t capacity)
{
    if (output == nullptr || capacity < 3u) return 0u;
    output[0] = XhciErstRegisterWrite::Size;
    output[1] = XhciErstRegisterWrite::DequeuePointer;
    output[2] = XhciErstRegisterWrite::BaseAddress;
    return 3u;
}

enum class XhciSplitRegisterWrite : uint8_t {
    Low = 0,
    High
};

inline uint32_t xhci_split_register_write_order(
    XhciSplitRegisterWrite* output, uint32_t capacity)
{
    if (output == nullptr || capacity < 2u) return 0u;
    // High-dword writes latch split address registers such as CRCR and ERSTBA.
    output[0] = XhciSplitRegisterWrite::Low;
    output[1] = XhciSplitRegisterWrite::High;
    return 2u;
}

inline uint64_t erst_encode_base(uint64_t base)
{
    return base & XHCI_ERSTBA_PTR_MASK;
}

// ================================================================
// PCI BAR validation
// ================================================================

struct XhciBarInfo {
    bool     valid;
    bool     is64;
    bool     prefetchable;
    bool     ioSpace;
    uint8_t  type;
    uint64_t base;
    uint64_t minSize; // minimum MMIO span required
    const char* reason;
};

inline XhciBarInfo validate_mmio_bar(uint32_t bar0, uint32_t bar1,
                                      uint64_t minSize)
{
    XhciBarInfo info = {};
    info.minSize = minSize;

    if (bar0 == 0 || bar0 == 0xFFFFFFFF) {
        info.reason = "BAR0 is unassigned or all ones";
        return info;
    }

    if (bar0 & 0x01) {
        info.ioSpace = true;
        info.reason = "BAR0 selects I/O space; xHCI requires memory space";
        return info;
    }

    info.type = static_cast<uint8_t>((bar0 >> 1) & 0x03u);
    info.prefetchable = (bar0 & 0x08u) != 0u;
    if (info.type == 0x02u) {
        info.is64 = true;
        // BAR1 is the high address dword. Zero is valid when the assigned
        // 64-bit MMIO resource lies below 4 GiB; it is not an absence marker.
        info.base = ((uint64_t)bar1 << 32) | (bar0 & 0xFFFFFFF0);
    } else if (info.type == 0x00u) {
        info.base = bar0 & 0xFFFFFFF0;
    } else if (info.type == 0x01u) {
        // PCI defines type 01 as a below-1-MiB memory BAR. Bits 31:20 are
        // reserved in this encoding and the complete register span must
        // remain in the 20-bit address window.
        if ((bar0 & 0xFFF00000u) != 0u) {
            info.reason = "below-1-MiB BAR has reserved address bits set";
            return info;
        }
        info.base = bar0 & 0x000FFFF0u;
        if (minSize == 0u || info.base >= 0x100000u ||
            minSize - 1u > (0xFFFFFu - info.base)) {
            info.reason = "required MMIO span crosses the below-1-MiB BAR address window";
            return info;
        }
    } else {
        info.reason = "BAR0 uses reserved memory BAR type 11b";
        return info;
    }

    if (info.base == 0) {
        info.reason = "decoded BAR base is zero";
        return info;
    }
    if (minSize == 0) {
        info.reason = "required MMIO span is zero";
        return info;
    }
    if (minSize - 1u > (~static_cast<uint64_t>(0) - info.base)) {
        info.reason = "BAR base plus required MMIO span overflows 64-bit address space";
        return info;
    }

    info.valid = true;
    info.reason = "BAR decoded and required span is representable";
    return info;
}

enum class XhciMmioAccessFailure : uint8_t {
    None = 0,
    InvalidBar,
    MemorySpaceDisabled,
    MappingUnavailable,
    MappingPhysicalMismatch,
    MappingTooShort,
    MappingVirtualOverflow
};

struct XhciMmioAccess {
    bool valid;
    XhciMmioAccessFailure failure;
};

// Pure gate used after the architecture mapper reports its result. It keeps
// every xHCI register dereference behind BAR, PCI command, translation, and
// complete-span checks and is deterministic in hosted tests.
inline XhciMmioAccess validate_mmio_access(const XhciBarInfo& bar,
                                           bool memorySpaceEnabled,
                                           uint64_t requiredSpan,
                                           bool mappingSucceeded,
                                           uint64_t mappedPhysicalBase,
                                           uint64_t mappedVirtualBase,
                                           uint64_t mappedLength)
{
    XhciMmioAccess access = {};
    if (!bar.valid) {
        access.failure = XhciMmioAccessFailure::InvalidBar;
    } else if (!memorySpaceEnabled) {
        access.failure = XhciMmioAccessFailure::MemorySpaceDisabled;
    } else if (requiredSpan == 0u ||
               requiredSpan - 1u > (~static_cast<uint64_t>(0) - bar.base)) {
        access.failure = XhciMmioAccessFailure::InvalidBar;
    } else if (!mappingSucceeded || mappedVirtualBase == 0u) {
        access.failure = XhciMmioAccessFailure::MappingUnavailable;
    } else if (mappedPhysicalBase != bar.base) {
        access.failure = XhciMmioAccessFailure::MappingPhysicalMismatch;
    } else if (mappedLength < requiredSpan) {
        access.failure = XhciMmioAccessFailure::MappingTooShort;
    } else if (requiredSpan - 1u > (~static_cast<uint64_t>(0) - mappedVirtualBase)) {
        access.failure = XhciMmioAccessFailure::MappingVirtualOverflow;
    } else {
        access.valid = true;
        access.failure = XhciMmioAccessFailure::None;
    }
    return access;
}

inline const char* xhci_mmio_access_failure_name(XhciMmioAccessFailure failure)
{
    switch (failure) {
        case XhciMmioAccessFailure::InvalidBar: return "BAR/span validation failed";
        case XhciMmioAccessFailure::MemorySpaceDisabled: return "PCI memory-space decoding is disabled";
        case XhciMmioAccessFailure::MappingUnavailable: return "physical-to-virtual MMIO mapping unavailable";
        case XhciMmioAccessFailure::MappingPhysicalMismatch: return "mapper returned a different physical range";
        case XhciMmioAccessFailure::MappingTooShort: return "mapped range is shorter than the required MMIO span";
        case XhciMmioAccessFailure::MappingVirtualOverflow: return "mapped virtual range overflows 64-bit address space";
        default: return "none";
    }
}

// Return the exclusive byte span needed by this bounded xHCI driver. Includes
// the capability block, a bounded 64-DWORD xECP walk, operational/port
// registers, interrupter zero, and doorbells through MaxSlots.
inline bool xhci_required_mmio_span(const XhciCapabilities& caps,
                                    uint64_t* spanOut)
{
    if (spanOut == nullptr || !caps.valid || caps.maxPorts == 0u ||
        caps.maxSlots == 0u) {
        return false;
    }
    const uint64_t capSpan = XHCI_CAP_DWORD_COUNT * 4u;
    const uint64_t xecpSpan = caps.xecp == 0u
        ? 0u : static_cast<uint64_t>(caps.xecpBase) +
              static_cast<uint64_t>(XHCI_EXT_CAP_MAX_DWORDS) * 4u;
    const uint64_t opSpan = static_cast<uint64_t>(caps.opBase) + 0x400u +
        static_cast<uint64_t>(caps.maxPorts) * 0x10u;
    const uint64_t runtimeSpan = static_cast<uint64_t>(caps.rtBase) + 0x40u;
    const uint64_t doorbellSpan = static_cast<uint64_t>(caps.dbBase) +
        (static_cast<uint64_t>(caps.maxSlots) + 1u) * 4u;
    uint64_t span = capSpan;
    if (xecpSpan > span) span = xecpSpan;
    if (opSpan > span) span = opSpan;
    if (runtimeSpan > span) span = runtimeSpan;
    if (doorbellSpan > span) span = doorbellSpan;
    if (span == 0u || span > (~static_cast<uint64_t>(0) - 0xFFFu)) {
        return false;
    }
    *spanOut = span;
    return true;
}

// Translate a statically linked kernel address into a controller-visible
// physical address. The current AMD64 image links at 1 MiB; firmware may load
// it at another physical base. Validate the complete span, alignment,
// arithmetic bounds, and the controller's advertised address width.
inline bool translate_kernel_dma_address(uint64_t virtualAddress,
                                        uint64_t kernelVirtualStart,
                                        uint64_t kernelVirtualEnd,
                                        uint64_t kernelPhysicalBase,
                                        uint32_t size, uint32_t alignment,
                                        bool ac64, uint64_t* physicalOut)
{
    if (physicalOut == nullptr || kernelPhysicalBase == 0u || size == 0u ||
        kernelVirtualStart < 0x100000ULL || kernelVirtualEnd <= kernelVirtualStart ||
        virtualAddress < kernelVirtualStart || virtualAddress >= kernelVirtualEnd ||
        static_cast<uint64_t>(size) > kernelVirtualEnd - virtualAddress ||
        alignment == 0u || (alignment & (alignment - 1u)) != 0u ||
        (virtualAddress & (static_cast<uint64_t>(alignment) - 1u)) != 0u) {
        return false;
    }
    const uint64_t offset = virtualAddress - kernelVirtualStart;
    if (offset > (~static_cast<uint64_t>(0) - kernelPhysicalBase)) return false;
    const uint64_t physicalAddress = kernelPhysicalBase + offset;
    if ((physicalAddress & (static_cast<uint64_t>(alignment) - 1u)) != 0u) return false;
    const uint64_t lastByteOffset = static_cast<uint64_t>(size - 1u);
    if (lastByteOffset > (~static_cast<uint64_t>(0) - physicalAddress)) return false;
    if (!ac64 && physicalAddress + lastByteOffset > 0xFFFFFFFFULL) return false;
    *physicalOut = physicalAddress;
    return true;
}

// INPUT3D-R7 reserves a bounded static pool for the verified 34-buffer
// physical target. The architectural field can encode 1023; larger requests
// remain blocked until the kernel has a verified page allocator for DMA.
static const uint32_t XHCI_MAX_DMA_SCRATCHPAD_BUFFERS = 34u;
static const uint32_t XHCI_MAX_DMA_SCRATCHPAD_PAGE_SIZE = 64u * 1024u;
static const uint32_t XHCI_DMA_SCRATCHPAD_STORAGE_SIZE =
    (XHCI_MAX_DMA_SCRATCHPAD_BUFFERS + 1u) * XHCI_MAX_DMA_SCRATCHPAD_PAGE_SIZE;

// xHCI requires the controller to enter HCHalted within 16 ms after software
// clears Run/Stop. The 100 Hz kernel PIT rounds this deadline up to two ticks.
static const uint32_t XHCI_HALT_TIMEOUT_MS = 16u;

enum class XhciDeviceDmaTranslationEvidence : uint8_t {
    Unknown = 0,
    NoAcpiRemappingTable,
    AcpiRemappingTablePresent
};

inline bool xhci_device_dma_translation_verified(
    XhciDeviceDmaTranslationEvidence evidence)
{
    return evidence == XhciDeviceDmaTranslationEvidence::NoAcpiRemappingTable;
}

inline bool xhci_controller_state_change_allowed(bool dmaVerified,
                                                  bool ownershipResolved,
                                                  bool workspaceExclusive,
                                                  bool selectedController)
{
    // Halting and reset are quiescence steps required to make DMA safe. They
    // are allowed after exclusive ownership is resolved, before workspace DMA
    // authorization. This avoids the BME-on-entry admission deadlock.
    (void)dmaVerified;
    return ownershipResolved && workspaceExclusive && selectedController;
}

inline bool xhci_dma_authorization_allowed(bool ownershipResolved,
                                            bool controllerHalted,
                                            bool resetCompleted,
                                            bool workspaceQualified,
                                            bool protectionQualified,
                                            bool busMasterDisabled)
{
    return ownershipResolved && controllerHalted && resetCompleted &&
           workspaceQualified && protectionQualified && busMasterDisabled;
}

inline bool xhci_ownership_acquired(uint32_t legsup)
{
    return (legsup & 0x01000000u) != 0u &&
           (legsup & 0x00010000u) == 0u;
}

enum class XhciOwnershipHandoffResult : uint8_t {
    Wait = 0,
    Acquired,
    Timeout
};

inline XhciOwnershipHandoffResult xhci_ownership_handoff_result(
    uint32_t legsup, bool timeoutExpired)
{
    if (xhci_ownership_acquired(legsup)) {
        return XhciOwnershipHandoffResult::Acquired;
    }
    return timeoutExpired ? XhciOwnershipHandoffResult::Timeout
                          : XhciOwnershipHandoffResult::Wait;
}

inline uint32_t xhci_usb_legacy_smi_disable_value(uint32_t ctlsts)
{
    // The caller writes only Reserved-P readback values; all SMI enables,
    // RO status bits, and RW1C status bits are written as zero.
    return ctlsts & XHCI_USBLEGCTLSTS_RESERVED_P_MASK;
}

inline uint64_t xhci_timeout_ticks(uint32_t timeoutMs, uint32_t tickRateHz)
{
    if (timeoutMs == 0u || tickRateHz == 0u) return 0u;
    const uint64_t scaled = static_cast<uint64_t>(timeoutMs) * tickRateHz;
    return (scaled + 999u) / 1000u;
}

// A snapshot of the periodic PIT counter can begin anywhere within a tick.
// Add one tick beyond the rounded conversion so a requested minimum delay is
// not shortened by the counter's phase. This may add at most one tick.
inline uint64_t xhci_timeout_ticks_with_phase_guard(uint32_t timeoutMs,
                                                    uint32_t tickRateHz)
{
    const uint64_t ticks = xhci_timeout_ticks(timeoutMs, tickRateHz);
    return ticks == 0u ? 0u : ticks + 1u;
}

inline uint32_t xhci_link_cycle_before_toggle(uint32_t producerCycleAfterToggle)
{
    return (producerCycleAfterToggle ^ 1u) & 1u;
}

inline bool xhci_controller_dma_enable_allowed(bool dmaAuthorized,
                                                bool busMasterReadback)
{
    return dmaAuthorized && busMasterReadback;
}

inline bool xhci_range_within_boundary(uint64_t base, uint64_t length,
                                       uint32_t boundaryBytes)
{
    if (length == 0u || boundaryBytes == 0u ||
        (boundaryBytes & (boundaryBytes - 1u)) != 0u ||
        length > boundaryBytes ||
        length - 1u > (~static_cast<uint64_t>(0) - base)) {
        return false;
    }
    return (base / boundaryBytes) ==
           ((base + length - 1u) / boundaryBytes);
}

struct XhciTransferRingState {
    uint32_t ringSize;
    uint32_t producerIndex;
    uint32_t producerCycle;
    uint32_t outstandingTrbs;
    bool poisoned;
};

inline bool xhci_transfer_ring_initialize(XhciTransferRingState* state,
                                           uint32_t ringSize,
                                           uint32_t initialCycle)
{
    if (state == nullptr || !ring_is_power_of_two(ringSize) ||
        ringSize < 4u || ringSize > XHCI_RING_MAX_SIZE || initialCycle > 1u) {
        return false;
    }
    state->ringSize = ringSize;
    state->producerIndex = 0u;
    state->producerCycle = initialCycle;
    state->outstandingTrbs = 0u;
    state->poisoned = false;
    return true;
}

// Reserve a complete TD on a single-segment transfer ring. The final entry
// is always the Link TRB. When the reservation crosses it, linkCycleOut is
// the producer cycle that belongs on that Link TRB before TC toggles the xHC.
inline bool xhci_transfer_ring_reserve(XhciTransferRingState* state,
                                       uint32_t trbCount,
                                       uint32_t* indices,
                                       uint8_t* cycles,
                                       uint32_t outputCapacity,
                                       bool* crossedLink,
                                       uint8_t* linkCycleOut)
{
    if (crossedLink != nullptr) *crossedLink = false;
    if (linkCycleOut != nullptr) *linkCycleOut = 0u;
    if (state == nullptr || indices == nullptr || cycles == nullptr ||
        crossedLink == nullptr || linkCycleOut == nullptr ||
        state->poisoned || trbCount == 0u || trbCount > outputCapacity ||
        !ring_is_power_of_two(state->ringSize) || state->ringSize < 4u ||
        state->producerIndex >= state->ringSize - 1u ||
        state->producerCycle > 1u ||
        state->outstandingTrbs > state->ringSize - 1u ||
        trbCount > (state->ringSize - 1u - state->outstandingTrbs)) {
        return false;
    }

    for (uint32_t i = 0u; i < trbCount; ++i) {
        indices[i] = state->producerIndex;
        cycles[i] = static_cast<uint8_t>(state->producerCycle);
        ++state->producerIndex;
        if (state->producerIndex == state->ringSize - 1u) {
            *crossedLink = true;
            *linkCycleOut = static_cast<uint8_t>(state->producerCycle);
            state->producerIndex = 0u;
            state->producerCycle ^= 1u;
        }
    }
    state->outstandingTrbs += trbCount;
    return true;
}

inline bool xhci_transfer_ring_complete(XhciTransferRingState* state,
                                        uint32_t trbCount)
{
    if (state == nullptr || trbCount == 0u ||
        trbCount > state->outstandingTrbs) return false;
    state->outstandingTrbs -= trbCount;
    return true;
}

inline void xhci_transfer_ring_poison(XhciTransferRingState* state)
{
    if (state != nullptr) state->poisoned = true;
}

inline bool xhci_transfer_event_matches(uint64_t eventTrbPointer,
                                         uint64_t ringBase,
                                         const uint32_t* trbIndices,
                                         uint32_t trbCount)
{
    if (trbIndices == nullptr || trbCount == 0u ||
        ringBase > UINT64_MAX - (static_cast<uint64_t>(XHCI_RING_MAX_SIZE) - 1u) *
                                  XHCI_TRB_SIZE) return false;
    for (uint32_t i = 0u; i < trbCount; ++i) {
        if (trbIndices[i] >= XHCI_RING_MAX_SIZE) return false;
        const uint64_t expected = ringBase +
            static_cast<uint64_t>(trbIndices[i]) * XHCI_TRB_SIZE;
        if (eventTrbPointer == expected) return true;
    }
    return false;
}

inline bool xhci_command_completion_matches(uint64_t eventTrbPointer,
                                             uint64_t expectedTrbPointer)
{
    return expectedTrbPointer != 0u && eventTrbPointer == expectedTrbPointer;
}

// PCI bus mastering may be cleared after a failed Run transition only when
// the controller's halt state is positively observed and Run/Stop is clear.
inline bool xhci_pci_bus_master_disable_allowed(bool haltObservedWithinBound,
                                                bool halted,
                                                bool runStopClear)
{
    return haltObservedWithinBound && halted && runStopClear;
}

inline bool xhci_controller_reset_allowed(bool haltObservedWithinBound,
                                          bool runStopClear,
                                          bool halted,
                                          bool busMasterDisabled)
{
    return haltObservedWithinBound && runStopClear && halted &&
           busMasterDisabled;
}

enum class XhciScratchpadPlanError : uint8_t {
    None = 0,
    CountExceedsCapacity,
    NoSupportedPageSize,
    PageSizeExceedsCapacity,
    StorageInsufficient,
    InvalidOutput
};

struct XhciScratchpadPlan {
    uint32_t count;
    uint32_t pageSize;
    uint32_t storageBytes;
    XhciScratchpadPlanError error;
};

inline bool xhci_scratchpad_array_bytes(uint32_t count,
                                       uint32_t capacity,
                                       uint32_t* bytesOut)
{
    if (bytesOut == nullptr) return false;
    *bytesOut = 0u;
    if (count > capacity || count > UINT32_MAX / sizeof(uint64_t)) return false;
    *bytesOut = count * static_cast<uint32_t>(sizeof(uint64_t));
    return true;
}

// DCBAA[0] is published only when a fully validated, aligned scratchpad
// array exists. A zero-buffer controller must leave this entry clear.
inline bool xhci_scratchpad_dcbaa_entry(uint32_t count,
                                        uint32_t capacity,
                                        uint64_t arrayPhysical,
                                        bool ac64,
                                        uint64_t* entryOut)
{
    if (entryOut == nullptr) return false;
    *entryOut = 0u;
    if (count > capacity) return false;
    if (count == 0u) return arrayPhysical == 0u;
    if (arrayPhysical == 0u || (arrayPhysical & 0x3Fu) != 0u ||
        (!ac64 && arrayPhysical > 0xFFFFFFFFULL)) {
        return false;
    }
    *entryOut = arrayPhysical;
    return true;
}

// PAGESIZE bit 0 describes 4 KiB; each following bit doubles the size.
// Select the smallest advertised page that fits the statically reserved pool.
inline bool make_xhci_scratchpad_plan(uint32_t count,
                                      uint32_t pageSizeBitmap,
                                      uint32_t bufferCapacity,
                                      uint32_t maxPageSize,
                                      uint32_t storageCapacity,
                                      XhciScratchpadPlan* out)
{
    if (out == nullptr) return false;
    *out = {};
    out->error = XhciScratchpadPlanError::InvalidOutput;

    if (count == 0u) {
        out->error = XhciScratchpadPlanError::None;
        return true;
    }
    if (count > bufferCapacity) {
        out->error = XhciScratchpadPlanError::CountExceedsCapacity;
        return false;
    }

    bool anyPageSize = false;
    uint32_t selectedPageSize = 0u;
    for (uint32_t bit = 0u; bit < 16u; ++bit) {
        if ((pageSizeBitmap & (1u << bit)) == 0u) continue;
        anyPageSize = true;
        const uint32_t candidate = 4096u << bit;
        if (candidate <= maxPageSize) {
            selectedPageSize = candidate;
            break;
        }
    }
    if (!anyPageSize) {
        out->error = XhciScratchpadPlanError::NoSupportedPageSize;
        return false;
    }
    if (selectedPageSize == 0u) {
        out->error = XhciScratchpadPlanError::PageSizeExceedsCapacity;
        return false;
    }
    if (count > storageCapacity / selectedPageSize) {
        out->error = XhciScratchpadPlanError::StorageInsufficient;
        return false;
    }

    out->count = count;
    out->pageSize = selectedPageSize;
    out->storageBytes = count * selectedPageSize;
    out->error = XhciScratchpadPlanError::None;
    return true;
}

// Construct the Scratchpad Buffer Array only after every entry passes range,
// page alignment, address-width, and non-overlap checks. On failure the output
// is cleared so no partially valid array can be published to the controller.
inline bool build_xhci_scratchpad_array(uint32_t count,
                                       uint32_t pageSize,
                                       const uint64_t* bufferAddresses,
                                       uint32_t bufferCapacity,
                                       bool ac64,
                                       uint64_t* arrayOut,
                                       uint32_t arrayCapacity)
{
    if (arrayOut == nullptr || arrayCapacity == 0u) return false;
    for (uint32_t i = 0u; i < arrayCapacity; ++i) arrayOut[i] = 0u;
    if (count == 0u) return true;
    if (count > bufferCapacity || count > arrayCapacity ||
        bufferAddresses == nullptr || pageSize < 4096u ||
        (pageSize & (pageSize - 1u)) != 0u) {
        return false;
    }

    const uint64_t lastByteOffset = static_cast<uint64_t>(pageSize) - 1u;
    for (uint32_t i = 0u; i < count; ++i) {
        const uint64_t address = bufferAddresses[i];
        if (address == 0u || (address & (pageSize - 1u)) != 0u ||
            lastByteOffset > (~static_cast<uint64_t>(0) - address)) {
            return false;
        }
        const uint64_t lastByte = address + lastByteOffset;
        if (!ac64 && lastByte > 0xFFFFFFFFULL) return false;
        for (uint32_t prior = 0u; prior < i; ++prior) {
            const uint64_t priorAddress = bufferAddresses[prior];
            const uint64_t priorLast = priorAddress + lastByteOffset;
            if (address <= priorLast && priorAddress <= lastByte) return false;
        }
    }

    for (uint32_t i = 0u; i < count; ++i) arrayOut[i] = bufferAddresses[i];
    return true;
}

// ================================================================
// Ownership detection
// ================================================================

inline XhciOwnershipState detect_ownership(uint32_t legsup)
{
    const bool biosOwned =
        (legsup & XHCI_USBLEGSUP_HC_BIOS_OWNED_SEM) != 0u;
    const bool osOwned =
        (legsup & XHCI_USBLEGSUP_HC_OS_OWNED_SEM) != 0u;
    if (biosOwned && osOwned) {
        return XhciOwnershipState::Conflict;
    }
    if (biosOwned) {
        return XhciOwnershipState::BiosOwned;
    }
    if (osOwned) {
        return XhciOwnershipState::OsOwned;
    }
    return XhciOwnershipState::Unowned;
}

// ================================================================
// Link state name
// ================================================================

inline const char* link_state_name(uint8_t pls)
{
    switch (pls) {
        case XHCI_PLS_U0:         return "U0";
        case XHCI_PLS_U1:         return "U1";
        case XHCI_PLS_U2:         return "U2";
        case XHCI_PLS_U3:         return "U3";
        case XHCI_PLS_DISABLED:   return "Disabled";
        case XHCI_PLS_RX_DETECT:  return "RxDetect";
        case XHCI_PLS_INACTIVE:   return "Inactive";
        case XHCI_PLS_POLLING:    return "Polling";
        case XHCI_PLS_RECOVERY:   return "Recovery";
        case XHCI_PLS_HOT_RESET:  return "HotReset";
        case XHCI_PLS_COMPLIANCE: return "Compliance";
        case XHCI_PLS_TEST_MODE:  return "TestMode";
        case XHCI_PLS_RESUME:     return "Resume";
        default:                  return "Unknown";
    }
}

// ================================================================
// Speed name
// ================================================================

inline const char* speed_name(uint8_t speed)
{
    switch (speed) {
        case XHCI_SPEED_FULL:       return "Full";
        case XHCI_SPEED_LOW:        return "Low";
        case XHCI_SPEED_HIGH:       return "High";
        case XHCI_SPEED_SUPER:     return "Super";
        case XHCI_SPEED_SUPER_PLUS: return "SuperPlus";
        default:                    return "Unknown";
    }
}

// ================================================================
// Completion code name
// ================================================================

inline const char* completion_code_name(uint8_t cc)
{
    switch (cc) {
        case CC_SUCCESS:              return "Success";
        case CC_DATA_BUFFER_ERROR:    return "DataBufferError";
        case CC_BABBLE_DETECTED:      return "BabbleDetected";
        case CC_USB_TRANSACTION_ERROR: return "UsbTransactionError";
        case CC_TRB_ERROR:            return "TrbError";
        case CC_STALL_ERROR:          return "StallError";
        case CC_RESOURCE_ERROR:       return "ResourceError";
        case CC_BANDWIDTH_ERROR:      return "BandwidthError";
        case CC_NO_SLOTS_ERROR:       return "NoSlotsError";
        case CC_INVALID_STREAM_TYPE:  return "InvalidStreamType";
        case CC_SLOT_NOT_ENABLED:     return "SlotNotEnabled";
        case CC_ENDPOINT_NOT_ENABLED: return "EndpointNotEnabled";
        case CC_SHORT_PACKET:         return "ShortPacket";
        case CC_RING_UNDERRUN:        return "RingUnderrun";
        case CC_RING_OVERRUN:         return "RingOverrun";
        case CC_VF_EVENT_RING_FULL:   return "VfEventRingFull";
        case CC_PARAMETER_ERROR:      return "ParameterError";
        case CC_BANDWIDTH_OVERRUN:    return "BandwidthOverrun";
        case CC_CONTEXT_STATE_ERROR:  return "ContextStateError";
        case CC_NO_PING_RESPONSE:     return "NoPingResponse";
        case CC_EVENT_RING_FULL:      return "EventRingFull";
        case CC_INCOMPATIBLE_DEVICE:  return "IncompatibleDevice";
        case CC_MISSED_SERVICE_ERROR: return "MissedServiceError";
        case CC_COMMAND_RING_STOPPED: return "CommandRingStopped";
        case CC_COMMAND_ABORTED:      return "CommandAborted";
        case CC_STOPPED:              return "Stopped";
        case CC_STOPPED_LENGTH_INVALID: return "StoppedLengthInvalid";
        case CC_STOPPED_SHORT_PACKET: return "StoppedShortPacket";
        case CC_MAX_EXIT_LATENCY_ERROR: return "MaxExitLatencyError";
        case CC_ISOCH_BUFFER_OVERRUN: return "IsochBufferOverrun";
        case CC_EVENT_LOST_ERROR:     return "EventLostError";
        case CC_UNDEFINED_ERROR:      return "UndefinedError";
        case CC_INVALID_STREAM_ID:    return "InvalidStreamId";
        case CC_SECONDARY_BANDWIDTH:  return "SecondaryBandwidth";
        case CC_SPLIT_TRANSACTION_ERROR: return "SplitTransactionError";
        default:                      return "Unknown";
    }
}

// ================================================================
// TRB type name
// ================================================================

inline const char* trb_type_name(uint8_t type)
{
    switch (type) {
        case TRB_TYPE_NORMAL:          return "Normal";
        case TRB_TYPE_SETUP_STAGE:     return "SetupStage";
        case TRB_TYPE_DATA_STAGE:      return "DataStage";
        case TRB_TYPE_STATUS_STAGE:    return "StatusStage";
        case TRB_TYPE_ISOCH:           return "Isoch";
        case TRB_TYPE_LINK:            return "Link";
        case TRB_TYPE_EVENT_DATA:      return "EventData";
        case TRB_TYPE_NO_OP:           return "NoOp";
        case TRB_TYPE_ENABLE_SLOT:     return "EnableSlot";
        case TRB_TYPE_DISABLE_SLOT:    return "DisableSlot";
        case TRB_TYPE_ADDRESS_DEVICE:  return "AddressDevice";
        case TRB_TYPE_CONFIGURE_EP:    return "ConfigureEp";
        case TRB_TYPE_EVAL_CONTEXT:    return "EvalContext";
        case TRB_TYPE_RESET_ENDPOINT:  return "ResetEndpoint";
        case TRB_TYPE_STOP_ENDPOINT:   return "StopEndpoint";
        case TRB_TYPE_SET_TR_DEQUEUE:  return "SetTrDequeue";
        case TRB_TYPE_RESET_DEVICE:    return "ResetDevice";
        case TRB_TYPE_FORCE_EVENT:     return "ForceEvent";
        case TRB_TYPE_NEGOTIATE_BW:    return "NegotiateBw";
        case TRB_TYPE_SET_LATENCY:     return "SetLatency";
        case TRB_TYPE_GET_PORT_BW:     return "GetPortBw";
        case TRB_TYPE_FORCE_HEADER:    return "ForceHeader";
        case TRB_TYPE_NO_OP_CMD:      return "NoOpCmd";
        case TRB_TYPE_GET_EXT_PROPERTY: return "GetExtProperty";
        case TRB_TYPE_SET_EXT_PROPERTY: return "SetExtProperty";
        case TRB_TYPE_TRANSFER_EVENT:  return "TransferEvent";
        case TRB_TYPE_COMMAND_COMP:    return "CommandCompletion";
        case TRB_TYPE_PORT_STATUS_CHANGE: return "PortStatusChange";
        case TRB_TYPE_HOST_CONTROLLER:  return "HostController";
        case TRB_TYPE_DEVICE_NOTIFICATION: return "DeviceNotification";
        case TRB_TYPE_MFINDEX_WRAP:    return "MfindexWrap";
        default:                       return "Unknown";
    }
}

// ================================================================
// USB standard requests (USB 2.0 spec 9.4)
// ================================================================

enum UsbStandardRequest : uint8_t {
    USB_REQ_GET_STATUS        = 0,
    USB_REQ_CLEAR_FEATURE     = 1,
    USB_REQ_SET_FEATURE       = 3,
    USB_REQ_SET_ADDRESS       = 5,
    USB_REQ_GET_DESCRIPTOR    = 6,
    USB_REQ_SET_DESCRIPTOR    = 7,
    USB_REQ_GET_CONFIGURATION = 8,
    USB_REQ_SET_CONFIGURATION = 9,
    USB_REQ_GET_INTERFACE     = 10,
    USB_REQ_SET_INTERFACE     = 11,
    USB_REQ_SYNCH_FRAME       = 12,
};

// bmRequestType direction / type / recipient bits
static const uint8_t USB_REQ_DIR_DEVICE_TO_HOST = 0x80;
static const uint8_t USB_REQ_DIR_HOST_TO_DEVICE = 0x00;
static const uint8_t USB_REQ_TYPE_STANDARD      = 0x00;
static const uint8_t USB_REQ_TYPE_CLASS         = 0x20;
static const uint8_t USB_REQ_TYPE_VENDOR        = 0x40;
static const uint8_t USB_REQ_RECIPIENT_DEVICE   = 0x00;
static const uint8_t USB_REQ_RECIPIENT_INTERFACE = 0x01;
static const uint8_t USB_REQ_RECIPIENT_ENDPOINT  = 0x02;

// GET_DESCRIPTOR wValue high-byte descriptor types
static const uint8_t USB_DESC_TYPE_DEVICE        = 0x01;
static const uint8_t USB_DESC_TYPE_CONFIGURATION = 0x02;
static const uint8_t USB_DESC_TYPE_STRING        = 0x03;
static const uint8_t USB_DESC_TYPE_INTERFACE     = 0x04;
static const uint8_t USB_DESC_TYPE_ENDPOINT      = 0x05;

// ================================================================
// xHCI context sizes and field helpers
// ================================================================

static const uint32_t XHCI_CONTEXT_SIZE_32 = 32;
static const uint32_t XHCI_CONTEXT_SIZE_64 = 64;
static const uint32_t XHCI_CONTEXT_ALIGNMENT = 64;

inline uint32_t xhci_input_context_bytes(bool csz64)
{
    // One Input Control Context plus Slot and all 31 Endpoint Contexts.
    return 33u * (csz64 ? XHCI_CONTEXT_SIZE_64 : XHCI_CONTEXT_SIZE_32);
}

inline uint32_t xhci_device_context_bytes(bool csz64)
{
    // One Slot Context plus all 31 Endpoint Contexts.
    return 32u * (csz64 ? XHCI_CONTEXT_SIZE_64 : XHCI_CONTEXT_SIZE_32);
}

inline bool xhci_ep0_mps_from_descriptor(uint8_t speed,
                                         uint8_t descriptorMps,
                                         uint32_t* mpsOut)
{
    if (mpsOut == nullptr) return false;
    if (speed == XHCI_SPEED_SUPER || speed == XHCI_SPEED_SUPER_PLUS) {
        if (descriptorMps != 9u) return false;
        *mpsOut = 512u;
        return true;
    }
    if (descriptorMps != 8u && descriptorMps != 16u &&
        descriptorMps != 32u && descriptorMps != 64u) return false;
    if (speed == XHCI_SPEED_LOW && descriptorMps != 8u) return false;
    if (speed == XHCI_SPEED_HIGH && descriptorMps != 64u) return false;
    if (speed != XHCI_SPEED_LOW && speed != XHCI_SPEED_FULL &&
        speed != XHCI_SPEED_HIGH) return false;
    *mpsOut = descriptorMps;
    return true;
}

// Endpoint state (Endpoint Context DWORD 0 bits 0-2)
enum XhciEpState : uint8_t {
    XHCI_EP_STATE_DISABLED = 0,
    XHCI_EP_STATE_RUNNING  = 1,
    XHCI_EP_STATE_HALTED   = 2,
    XHCI_EP_STATE_STOPPED  = 3,
    XHCI_EP_STATE_ERROR    = 4,
};

// Endpoint type (Endpoint Context DWORD 1 bits 2-4)
enum XhciEpType : uint8_t {
    XHCI_EP_TYPE_NOT_VALID  = 0,
    XHCI_EP_TYPE_ISOCH_OUT  = 1,
    XHCI_EP_TYPE_BULK_OUT   = 2,
    XHCI_EP_TYPE_INT_OUT    = 3,
    XHCI_EP_TYPE_CONTROL    = 4,
    XHCI_EP_TYPE_ISOCH_IN   = 5,
    XHCI_EP_TYPE_BULK_IN    = 6,
    XHCI_EP_TYPE_INT_IN     = 7,
};

// Input Control Context Add/Drop context flags
static const uint32_t XHCI_ADD_CONTEXT_FLAG_SLOT     = 0x00000001u;
static const uint32_t XHCI_ADD_CONTEXT_FLAG_EP0      = 0x00000002u;
static const uint32_t XHCI_ADD_CONTEXT_FLAG_ALL = 0x00000003u;

// ---- Slot Context field helpers (dword-indexed) ----
// DWORD 0: Route String [0:19], Speed [20:23], MTT [24], Hub [25], Context Entries [26:30]
inline uint32_t slot_ctx_route_string(uint32_t dw0) { return dw0 & 0x000FFFFFu; }
inline uint32_t slot_ctx_speed(uint32_t dw0)       { return (dw0 >> 20) & 0x0Fu; }
inline uint32_t slot_ctx_context_entries(uint32_t dw0) { return (dw0 >> 26) & 0x1Fu; }
inline uint32_t slot_ctx_max_exit_latency(uint32_t dw1) { return dw1 & 0x0000FFFFu; }
inline uint32_t slot_ctx_root_port(uint32_t dw1)    { return (dw1 >> 16) & 0x00FFu; }
inline uint32_t slot_ctx_interrupter_target(uint32_t dw2) { return (dw2 >> 22) & 0x000003FFu; }
inline uint32_t slot_ctx_usb_address(uint32_t dw3) { return dw3 & 0x000000FFu; }

inline uint32_t slot_ctx_set_route_string(uint32_t dw0, uint32_t route) {
    return (dw0 & ~0x000FFFFFu) | (route & 0x000FFFFFu);
}
inline uint32_t slot_ctx_set_speed(uint32_t dw0, uint32_t speed) {
    return (dw0 & ~(0x0Fu << 20)) | ((speed & 0x0Fu) << 20);
}
inline uint32_t slot_ctx_set_context_entries(uint32_t dw0, uint32_t entries) {
    return (dw0 & ~(0x1Fu << 26)) | ((entries & 0x1Fu) << 26);
}
inline uint32_t slot_ctx_set_root_port(uint32_t dw1, uint32_t port) {
    return (dw1 & ~0x00FF0000u) | ((port & 0x00FFu) << 16);
}
inline uint32_t slot_ctx_set_interrupter_target(uint32_t dw2, uint32_t target) {
    return (dw2 & ~(0x000003FFu << 22)) | ((target & 0x000003FFu) << 22);
}
inline uint32_t slot_ctx_set_usb_address(uint32_t dw3, uint32_t addr) {
    return (dw3 & ~0x000000FFu) | (addr & 0x000000FFu);
}

// ---- Endpoint Context field helpers (dword-indexed) ----
// DWORD 0: EP State [0:2], Mult [8:9], MaxPStreams [10:14], LSA [15],
//          Interval [16:19], Max ESIT Payload High [24:31]
// DWORD 1: CErr [0:1], EP Type [3:5], HID [7], Max Burst Size [8:15],
//          Max Packet Size [16:31]
// DWORD 2-3: Dequeue Pointer (64-bit)
// DWORD 4: Average TRB Length [0:15], Max ESIT Payload Low [16:31]
inline uint32_t ep_ctx_state(uint32_t dw0) { return dw0 & 0x07u; }
inline uint32_t ep_ctx_interval(uint32_t dw0) { return (dw0 >> 16) & 0x0Fu; }
inline uint32_t ep_ctx_mult(uint32_t dw0) { return (dw0 >> 8) & 0x03u; }
inline uint32_t ep_ctx_max_packet_size(uint32_t dw1) { return (dw1 >> 16) & 0xFFFFu; }
inline uint32_t ep_ctx_cerr(uint32_t dw1) { return dw1 & 0x03u; }
inline uint32_t ep_ctx_type(uint32_t dw1) { return (dw1 >> 3) & 0x07u; }
inline uint32_t ep_ctx_max_burst(uint32_t dw1) { return (dw1 >> 8) & 0xFFu; }
inline uint64_t ep_ctx_dequeue_ptr(uint32_t dw2, uint32_t dw3) {
    return (static_cast<uint64_t>(dw3) << 32) | dw2;
}
inline uint32_t ep_ctx_avg_trb_length(uint32_t dw4) { return dw4 & 0x0000FFFFu; }
inline uint32_t ep_ctx_max_esit_payload_low(uint32_t dw4) { return dw4 >> 16; }

inline uint32_t ep_ctx_set_interval(uint32_t dw0, uint32_t interval);
inline uint32_t ep_ctx_set_max_packet_size(uint32_t dw1, uint32_t mps);
inline uint32_t ep_ctx_set_cerr(uint32_t dw1, uint32_t cerr);
inline uint32_t ep_ctx_set_type(uint32_t dw1, uint32_t type);
inline uint32_t ep_ctx_set_max_burst(uint32_t dw1, uint32_t burst);
inline uint32_t ep_ctx_set_avg_trb_length(uint32_t dw4, uint32_t len);
inline uint64_t ep_ctx_set_dequeue_cycle(uint64_t dequeuePointer,
                                         uint32_t cycle);

// Convert USB periodic endpoint bInterval to the xHCI Interval exponent.
// High/SuperSpeed intervals are encoded directly as 2^(bInterval-1)
// microframes. Low/FullSpeed intervals are frame counts; xHCI uses the
// largest power-of-two microframe period not greater than the descriptor.
inline bool xhci_interrupt_interval(uint8_t speed, uint8_t bInterval,
                                    uint8_t* intervalOut)
{
    if (intervalOut == nullptr || bInterval == 0u) return false;
    if (speed == XHCI_SPEED_HIGH || speed == XHCI_SPEED_SUPER ||
        speed == XHCI_SPEED_SUPER_PLUS) {
        if (bInterval > 16u) return false;
        *intervalOut = static_cast<uint8_t>(bInterval - 1u);
        return true;
    }
    if (speed != XHCI_SPEED_FULL && speed != XHCI_SPEED_LOW) return false;
    uint32_t microframes = static_cast<uint32_t>(bInterval) * 8u;
    uint8_t exponent = 0u;
    while (microframes > 1u) {
        microframes >>= 1;
        ++exponent;
    }
    if (exponent > 15u) return false;
    *intervalOut = exponent;
    return true;
}

inline bool xhci_interrupt_in_endpoint_id(uint8_t endpointAddress,
                                          uint8_t* endpointIdOut)
{
    if (endpointIdOut == nullptr || (endpointAddress & 0x70u) != 0u ||
        (endpointAddress & 0x80u) == 0u) {
        return false;
    }
    const uint8_t endpointNumber = endpointAddress & 0x0Fu;
    if (endpointNumber == 0u || endpointNumber > 15u) return false;
    *endpointIdOut = static_cast<uint8_t>(endpointNumber * 2u + 1u);
    return true;
}

inline bool xhci_build_interrupt_in_endpoint_context(
    uint8_t speed, uint8_t endpointAddress, uint16_t maxPacketSize,
    uint8_t bInterval, uint16_t averageTrbLength,
    uint64_t transferRingPhys, uint8_t dequeueCycle,
    uint32_t* contextDwords, uint32_t dwordCount, uint8_t* endpointIdOut)
{
    uint8_t endpointId = 0u;
    uint8_t interval = 0u;
    if (contextDwords == nullptr || dwordCount < 8u ||
        (transferRingPhys & 0x0Fu) != 0u || transferRingPhys == 0u ||
        dequeueCycle > 1u || maxPacketSize == 0u || maxPacketSize > 1024u ||
        averageTrbLength == 0u || averageTrbLength > maxPacketSize ||
        !xhci_interrupt_in_endpoint_id(endpointAddress, &endpointId) ||
        !xhci_interrupt_interval(speed, bInterval, &interval)) {
        return false;
    }
    if ((speed == XHCI_SPEED_LOW && maxPacketSize > 8u) ||
        (speed == XHCI_SPEED_FULL && maxPacketSize > 64u)) {
        return false;
    }
    for (uint32_t i = 0u; i < dwordCount; ++i) contextDwords[i] = 0u;
    contextDwords[0] = ep_ctx_set_interval(0u, interval);
    contextDwords[1] = ep_ctx_set_type(0u, XHCI_EP_TYPE_INT_IN) |
                       ep_ctx_set_cerr(0u, 3u) |
                       ep_ctx_set_max_burst(0u, 0u) |
                       ep_ctx_set_max_packet_size(0u, maxPacketSize);
    const uint64_t dequeue = ep_ctx_set_dequeue_cycle(transferRingPhys,
                                                       dequeueCycle);
    contextDwords[2] = static_cast<uint32_t>(dequeue & 0xFFFFFFFFu);
    contextDwords[3] = static_cast<uint32_t>(dequeue >> 32);
    contextDwords[4] = ep_ctx_set_avg_trb_length(
        maxPacketSize << 16, averageTrbLength);
    if (endpointIdOut != nullptr) *endpointIdOut = endpointId;
    return true;
}

inline uint32_t ep_ctx_set_state(uint32_t dw0, uint32_t state) {
    return (dw0 & ~0x07u) | (state & 0x07u);
}
inline uint32_t ep_ctx_set_interval(uint32_t dw0, uint32_t interval) {
    return (dw0 & ~(0x0Fu << 16)) | ((interval & 0x0Fu) << 16);
}
inline uint32_t ep_ctx_set_mult(uint32_t dw0, uint32_t mult) {
    return (dw0 & ~(0x03u << 8)) | ((mult & 0x03u) << 8);
}
inline uint32_t ep_ctx_set_max_packet_size(uint32_t dw1, uint32_t mps) {
    return (dw1 & ~0xFFFF0000u) | ((mps & 0xFFFFu) << 16);
}
inline uint32_t ep_ctx_set_cerr(uint32_t dw1, uint32_t cerr) {
    return (dw1 & ~0x03u) | (cerr & 0x03u);
}
inline uint32_t ep_ctx_set_type(uint32_t dw1, uint32_t type) {
    return (dw1 & ~(0x07u << 3)) | ((type & 0x07u) << 3);
}
inline uint32_t ep_ctx_set_max_burst(uint32_t dw1, uint32_t burst) {
    return (dw1 & ~(0xFFu << 8)) | ((burst & 0xFFu) << 8);
}
inline uint32_t ep_ctx_set_avg_trb_length(uint32_t dw4, uint32_t len) {
    return (dw4 & ~0x0000FFFFu) | (len & 0x0000FFFFu);
}

inline uint64_t ep_ctx_set_dequeue_cycle(uint64_t dequeuePointer,
                                         uint32_t cycle)
{
    return (dequeuePointer & ~1ULL) | (cycle & 1u);
}

// ================================================================
// TRB builders (pure; produce XhciTrb values for the command/transfer rings)
// ================================================================

// Enable Slot command TRB.  slotType 0 = device.
inline XhciTrb trb_enable_slot(uint8_t slotType)
{
    XhciTrb trb{};
    trb.parameter = 0;
    trb.status = 0;
    trb.control = (static_cast<uint32_t>(TRB_TYPE_ENABLE_SLOT) << 10) |
                  ((slotType & 0x1Fu) << 16);
    return trb;
}

inline XhciTrb trb_configure_endpoint(uint64_t inputCtxPhys, uint8_t slotId)
{
    XhciTrb trb{};
    trb.parameter = inputCtxPhys;
    trb.control = (static_cast<uint32_t>(TRB_TYPE_CONFIGURE_EP) << 10) |
                  (static_cast<uint32_t>(slotId) << 24);
    return trb;
}

inline XhciTrb trb_normal(uint64_t bufferPhys, uint32_t length,
                          bool interruptOnCompletion,
                          bool interruptOnShortPacket)
{
    XhciTrb trb{};
    trb.parameter = bufferPhys;
    trb.status = length & 0x0001FFFFu;
    trb.control = (static_cast<uint32_t>(TRB_TYPE_NORMAL) << 10) |
                  (interruptOnShortPacket ? (1u << 2) : 0u) |
                  (interruptOnCompletion ? (1u << 5) : 0u);
    return trb;
}

// Address Device command TRB.  BSR=0 sets the device address; BSR=1 blocks it.
inline XhciTrb trb_address_device(uint64_t inputCtxPhys, bool blockSetAddr, uint8_t slotId)
{
    XhciTrb trb{};
    trb.parameter = inputCtxPhys;
    trb.status = 0;
    trb.control = (static_cast<uint32_t>(TRB_TYPE_ADDRESS_DEVICE) << 10) |
                  (blockSetAddr ? (1u << 9) : 0u) |
                  ((slotId & 0xFFu) << 24);
    return trb;
}

inline XhciTrb trb_evaluate_context(uint64_t inputCtxPhys, uint8_t slotId)
{
    XhciTrb trb{};
    trb.parameter = inputCtxPhys;
    trb.status = 0u;
    trb.control = (static_cast<uint32_t>(TRB_TYPE_EVAL_CONTEXT) << 10) |
                  ((static_cast<uint32_t>(slotId) & 0xFFu) << 24);
    return trb;
}

// Setup Stage TRB for an 8-byte USB setup packet.
inline XhciTrb trb_setup_stage(const usb::SetupPacket& setup, uint8_t trt, bool ioc)
{
    XhciTrb trb{};
    uint64_t p = 0;
    p |= static_cast<uint64_t>(setup.bmRequestType);
    p |= static_cast<uint64_t>(setup.bRequest) << 8;
    p |= static_cast<uint64_t>(setup.wValue) << 16;
    p |= static_cast<uint64_t>(setup.wIndex) << 32;
    p |= static_cast<uint64_t>(setup.wLength) << 48;
    trb.parameter = p;
    trb.status = (8u & 0x00FFFFFFu) | ((trt & 0x03u) << 16);
    trb.control = (static_cast<uint32_t>(TRB_TYPE_SETUP_STAGE) << 10) |
                  (1u << 6) | // IDT: setup data is in this TRB
                  (1u << 4) | // CH: status or data stage follows
                  (ioc ? (1u << 5) : 0u);
    return trb;
}

// Data Stage TRB.  direction: 0 = OUT, 1 = IN.
inline XhciTrb trb_data_stage(uint64_t bufferPhys, uint32_t length, bool in, bool ioc, bool chain)
{
    XhciTrb trb{};
    trb.parameter = bufferPhys;
    trb.status = length & 0x0001FFFFu;
    trb.control = (static_cast<uint32_t>(TRB_TYPE_DATA_STAGE) << 10) |
                  (in ? (1u << 16) : 0u) |
                  (chain ? (1u << 1) : 0u) |
                  (ioc ? (1u << 5) : 0u);
    return trb;
}

// Status Stage TRB.  direction: 0 = OUT, 1 = IN (opposite of data stage).
inline XhciTrb trb_status_stage(bool in, bool ioc)
{
    XhciTrb trb{};
    trb.parameter = 0;
    trb.status = 0u;
    trb.control = (static_cast<uint32_t>(TRB_TYPE_STATUS_STAGE) << 10) |
                  (in ? (1u << 16) : 0u) |
                  (ioc ? (1u << 5) : 0u);
    return trb;
}

// ================================================================
// Event field accessors
// ================================================================

// Command Completion Event: slot ID is control bits [24:31].
inline uint8_t event_cmd_comp_slot_id(const XhciEventTrb& evt)
{
    return static_cast<uint8_t>((evt.control >> 24) & 0xFFu);
}
// Command Completion Event: command TRB pointer is event_data.
inline uint64_t event_cmd_comp_trb_ptr(const XhciEventTrb& evt)
{
    return evt.eventData;
}

// Transfer Event: slot ID is control bits [24:31], endpoint ID is control bits [16:20].
inline uint8_t event_transfer_slot_id(const XhciEventTrb& evt)
{
    return static_cast<uint8_t>((evt.control >> 24) & 0xFFu);
}
inline uint8_t event_transfer_ep_id(const XhciEventTrb& evt)
{
    return static_cast<uint8_t>((evt.control >> 16) & 0x1Fu);
}
// Transfer Event: residual transfer length is status bits [0:23].
inline uint32_t event_transfer_length(const XhciEventTrb& evt)
{
    return (evt.status & 0x00FFFFFFu);
}
// Transfer Event: TRB pointer is event_data.
inline uint64_t event_transfer_trb_ptr(const XhciEventTrb& evt)
{
    return evt.eventData;
}

// ================================================================
// USB descriptor validation (pure)
// ================================================================

struct UsbDeviceDescriptorInfo {
    bool     valid;
    uint16_t bcdUSB;
    uint8_t  deviceClass;
    uint8_t  deviceSubClass;
    uint8_t  deviceProtocol;
    uint8_t  maxPacketSize0;
    uint16_t idVendor;
    uint16_t idProduct;
    uint16_t bcdDevice;
    uint8_t  numConfigurations;
};

// Validate a Device Descriptor from raw wire bytes.  `len` is the number of
// bytes actually transferred.  Returns false (with valid=false) on any
// malformed input; never reads past `len`.
inline bool validate_usb_device_descriptor_prefix(const uint8_t* data, uint32_t len,
                                                  uint8_t speed = 0u)
{
    if (data == nullptr || len < 8u || data[0] < 18u ||
        data[1] != USB_DESC_TYPE_DEVICE) {
        return false;
    }
    const uint8_t packetSize0 = data[7];
    if (speed == XHCI_SPEED_SUPER || speed == XHCI_SPEED_SUPER_PLUS) {
        return packetSize0 == 9u;
    }
    return packetSize0 == 8u || packetSize0 == 16u ||
           packetSize0 == 32u || packetSize0 == 64u;
}

inline UsbDeviceDescriptorInfo validate_usb_device_descriptor(const uint8_t* data,
                                                               uint32_t len,
                                                               uint8_t speed = 0u)
{
    UsbDeviceDescriptorInfo info{};
    info.valid = false;

    if (data == nullptr || len < 18u) {
        return info;
    }
    if (!validate_usb_device_descriptor_prefix(data, len, speed)) return info;

    info.bcdUSB            = static_cast<uint16_t>(data[2] | (data[3] << 8));
    info.deviceClass       = data[4];
    info.deviceSubClass    = data[5];
    info.deviceProtocol    = data[6];
    info.maxPacketSize0    = data[7];
    info.idVendor          = static_cast<uint16_t>(data[8] | (data[9] << 8));
    info.idProduct         = static_cast<uint16_t>(data[10] | (data[11] << 8));
    info.bcdDevice         = static_cast<uint16_t>(data[12] | (data[13] << 8));
    info.numConfigurations = data[17];

    // EP0 max packet size must be a valid USB 2.0 control-endpoint value.
    info.valid = true;
    return info;
}

// ================================================================
// Control transfer request descriptor (reusable for standard requests)
// ================================================================

struct UsbControlRequest {
    uint8_t  bmRequestType;
    uint8_t  bRequest;
    uint16_t wValue;
    uint16_t wIndex;
    uint16_t wLength;
    bool     dataIn;      // true = device-to-host (IN data stage)
    uint32_t timeoutMs;   // bounded completion wait
};

// Build a GET_DESCRIPTOR(Device) request.
inline UsbControlRequest usb_get_device_descriptor_request(uint16_t length)
{
    UsbControlRequest req{};
    req.bmRequestType = USB_REQ_DIR_DEVICE_TO_HOST | USB_REQ_TYPE_STANDARD | USB_REQ_RECIPIENT_DEVICE;
    req.bRequest      = USB_REQ_GET_DESCRIPTOR;
    req.wValue        = static_cast<uint16_t>(USB_DESC_TYPE_DEVICE << 8);
    req.wIndex        = 0;
    req.wLength       = length;
    req.dataIn        = true;
    req.timeoutMs     = 1000u;
    return req;
}

// ================================================================
// Enumerated device result (Section 5)
// ================================================================

struct EnumeratedDevice {
    bool                    valid;
    uint8_t                 slotId;
    uint8_t                 usbAddress;
    uint8_t                 port;
    uint8_t                 speed;
    UsbDeviceDescriptorInfo descriptor;
};

// ================================================================
// Controller bring-up interface (implemented in xhci.cpp)
// ================================================================

namespace controller {

// Initialize the xHCI controller: validate BAR, acquire ownership, reset,
// configure rings, start the controller.  Returns true on success.
bool init();

// Return true if the controller is running.
bool is_running();

// Poll the event ring for new events.  Returns the number of events processed.
uint32_t poll_events();

// Get the current controller state.
XhciControllerState get_state();

// Get the ownership state.
XhciOwnershipState get_ownership_state();

// Get the number of root ports.
uint8_t port_count();

// Read the status of a specific root port (1-based).
bool port_status(uint8_t portIndex, XhciPortStatus* out);

// Get the MMIO base address (for diagnostics).
uint64_t mmio_base();

// Get the validated capability registers.
const XhciCapabilities* capabilities();

// Set the kernel physical base for DMA address translation (Section 12).
// Must be called before enumerate_device() on UEFI boot.
void set_kernel_physical_base(uint64_t physicalBase);

// Pass the bootloader's checksum-validated ACPI DMAR/IVRS scan result. DMA
// addresses remain blocked when discovery is unknown or a remapping table is
// present because no IOMMU domain/mapping implementation exists yet.
void set_acpi_dma_remapping_state(bool scanValid, bool remappingTablePresent);

// Pass the UEFI memory map captured immediately before ExitBootServices.
// Direct DMA qualification uses its descriptor ownership to validate each
// kernel-backed DMA region and preserve all DMAR RMRRs.
void set_uefi_memory_map(const uint8_t* bytes, uint64_t entryCount,
                         uint64_t descriptorSize);

// Enumerate the first connected USB device (Section 5).
bool enumerate_device(EnumeratedDevice* out);

// Start the already configured boot-keyboard interrupt-IN ring after the
// generic HID class driver has initialized. No-op when R11 found no keyboard.
bool start_hid_keyboard_reports();


} // namespace controller

} // namespace xhci
} // namespace usb
} // namespace kernel
