// AMD64 UHCI Host Controller Interface — Implementation
//
// Provides the platform-specific USB HCI backend for amd64 (64-bit).
// Implements the kernel::usb::hci namespace functions declared in usb.h.
//
// Structurally identical to the x86 UHCI driver but uses 64-bit
// addressing for PCI configuration and physical pointers.
//
// Copyright (c) 2026 guideXOS Server
//

#include "include/arch/usb_hci.h"
#include "include/arch/amd64.h"
#include "include/arch/uhci_transfer_logic.h"
#include <kernel/usb.h>
#include <kernel/usb_bot_diagnostics.h>
#include <kernel/usb_pci_diagnostics.h>
#include <kernel/vtd_route.h>
#include "../../core/vtd_dmar_internal.h"
#include "../../core/pci_xhci_service.h"
#include <kernel/serial_debug.h>
#include <kernel/pit.h>
#include <stddef.h>

namespace kernel {
namespace usb {
namespace hci {

namespace {

// ================================================================
// UHCI register offsets
// ================================================================

static const uint16_t UHCI_USBCMD    = 0x00;
static const uint16_t UHCI_USBSTS    = 0x02;
static const uint16_t UHCI_USBINTR   = 0x04;
static const uint16_t UHCI_FRNUM     = 0x06;
static const uint16_t UHCI_FRBASEADD = 0x08;
static const uint16_t UHCI_SOFMOD    = 0x0C;
static const uint16_t UHCI_PORTSC1   = 0x10;
static const uint16_t UHCI_PORTSC2   = 0x12;
static const uint16_t UHCI_STS_HOST_SYSTEM_ERROR = 1u << 3;
static const uint16_t UHCI_STS_HOST_PROCESS_ERROR = 1u << 4;
static const uint16_t UHCI_STS_HALTED = 1u << 5;

static const uint16_t UHCI_CMD_RUN         = 0x0001;
static const uint16_t UHCI_CMD_HCRESET     = 0x0002;
static const uint16_t UHCI_CMD_MAXP        = 0x0080;

static const uint16_t UHCI_PORT_CONNECTED  = 0x0001;
static const uint16_t UHCI_PORT_CONNECT_CHG = 0x0002;
static const uint16_t UHCI_PORT_ENABLED    = 0x0004;
static const uint16_t UHCI_PORT_ENABLE_CHG = 0x0008;
static const uint16_t UHCI_PORT_LOWSPEED   = 0x0100;
static const uint16_t UHCI_PORT_RESET      = 0x0200;

// ================================================================
// PCI configuration space access (port I/O method)
// ================================================================

static const uint16_t PCI_CONFIG_ADDR = 0x0CF8;
static const uint16_t PCI_CONFIG_DATA = 0x0CFC;

static uint32_t pci_read32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset)
{
    uint32_t addr = 0x80000000u |
                    (static_cast<uint32_t>(bus)  << 16) |
                    (static_cast<uint32_t>(dev)  << 11) |
                    (static_cast<uint32_t>(func) << 8)  |
                    (offset & 0xFC);
    arch::amd64::outl(PCI_CONFIG_ADDR, addr);
    return arch::amd64::inl(PCI_CONFIG_DATA);
}

static void pci_write16(uint8_t bus, uint8_t dev, uint8_t func,
                        uint8_t offset, uint16_t value)
{
    uint32_t addr = 0x80000000u |
                    (static_cast<uint32_t>(bus)  << 16) |
                    (static_cast<uint32_t>(dev)  << 11) |
                    (static_cast<uint32_t>(func) << 8)  |
                    (offset & 0xFC);
    arch::amd64::outl(PCI_CONFIG_ADDR, addr);
    arch::amd64::outw(static_cast<uint16_t>(PCI_CONFIG_DATA + (offset & 0x02)), value);
}

// ================================================================
// Internal state
// ================================================================

static bool     s_available = false;
static uint16_t s_ioBase    = 0;
static uint8_t  s_controllerBus = 0;
static uint8_t  s_controllerDevice = 0;
static uint8_t  s_controllerFunction = 0;
static uint64_t s_kernelPhysicalBase = 0x100000ULL;

struct SerialDiagnosticScope {
    uint64_t savedFlags;
    SerialDiagnosticScope() : savedFlags(0)
    {
        asm volatile("pushfq; popq %0; cli" : "=r"(savedFlags) :: "memory");
    }
    ~SerialDiagnosticScope()
    {
        if (savedFlags & (1ULL << 9)) asm volatile("sti" ::: "memory");
    }
};

typedef arch::amd64::uhci::TransferDescriptor UHCI_TD;
typedef arch::amd64::uhci::QueueHead UHCI_QH;

#if defined(GXOS_DM20_USB_DIAGNOSTICS) && \
    defined(GXOS_DM20_LAYOUT_PAD_BYTES) && \
    GXOS_DM20_LAYOUT_PAD_BYTES > 0
#if (GXOS_DM20_LAYOUT_PAD_BYTES % 4096) != 0
#error "DM20 frame-list layout padding must preserve 4 KiB alignment."
#endif
struct Dm20FrameListStorage {
    uint8_t padding[GXOS_DM20_LAYOUT_PAD_BYTES];
    volatile uint32_t frameList[1024];
};
alignas(4096) static Dm20FrameListStorage s_dm20FrameListStorage
    __attribute__((used));
static inline volatile uint32_t* frame_list()
{
    return s_dm20FrameListStorage.frameList;
}
#else
// Frame list — must be in the low 4 GB for UHCI (32-bit DMA).
// Using alignas for C++14 compatibility.
alignas(4096) static volatile uint32_t s_frameList[1024];
static inline volatile uint32_t* frame_list() { return s_frameList; }
#endif

static const uint8_t kBulkTdCount = 64u;

#if defined(GXOS_DM20_USB_DIAGNOSTICS) && \
    defined(GXOS_DM20_LAYOUT_DESCRIPTOR_PAD_BYTES) && \
    GXOS_DM20_LAYOUT_DESCRIPTOR_PAD_BYTES > 0
#if GXOS_DM20_LAYOUT_DESCRIPTOR_PAD_BYTES > 4080 || \
    (GXOS_DM20_LAYOUT_DESCRIPTOR_PAD_BYTES % 16) != 0
#error "DM20 descriptor padding must be a 16-byte multiple no greater than 4080."
#endif
struct Dm20DescriptorPool {
    uint8_t padding[GXOS_DM20_LAYOUT_DESCRIPTOR_PAD_BYTES];
    alignas(16) volatile UHCI_TD tds[kBulkTdCount];
    alignas(16) volatile UHCI_QH qh;
};
alignas(4096) static Dm20DescriptorPool s_dm20DescriptorPool
    __attribute__((used));
#define s_tds (s_dm20DescriptorPool.tds)
#define s_qh (s_dm20DescriptorPool.qh)
#else
alignas(16) static volatile UHCI_TD s_tds[kBulkTdCount];
alignas(16) static volatile UHCI_QH s_qh;
#endif
alignas(16) static usb::SetupPacket s_dmaSetup;
alignas(16) static volatile uint8_t s_controlPackets[13][64];
#if defined(GXOS_DM20_USB_DIAGNOSTICS) && \
    defined(GXOS_DM20_LAYOUT_BUFFER_OFFSET_BYTES) && \
    GXOS_DM20_LAYOUT_BUFFER_OFFSET_BYTES > 0
#if GXOS_DM20_LAYOUT_BUFFER_OFFSET_BYTES > 65535
#error "DM20 UHCI layout buffer offset must be at most 65535 bytes."
#endif
static const uint8_t kDm20BulkBufferCount = 13u;
// Preserve the oversized DM20 boundary-test backing for its original first
// thirteen DMA buffers. Additional pipelined TDs need only one max-packet
// buffer each; expanding this proof-only pool by 64 KiB per TD is unnecessary.
alignas(4096) static volatile uint8_t
    s_bulkPackets[kDm20BulkBufferCount][65536 + 64];
alignas(16) static volatile uint8_t
    s_extraBulkPackets[kBulkTdCount - kDm20BulkBufferCount][64];
#else
alignas(16) static volatile uint8_t s_bulkPackets[kBulkTdCount][64];
#endif
static uint8_t s_dataToggle[128][usb::MAX_ENDPOINTS * 2];
static uint64_t s_transferGeneration = 1;
#if defined(GXOS_DM20_USB_DIAGNOSTICS)
static usb::BotDiagnosticRing s_botDiagnosticRing = {};
static usb::BulkTransferDiagnostic s_lastBulkTransferDiagnostic = {};
#endif
#if defined(GXOS_DM14_QEMU_USB_HOTPLUG_PROOF)
static bool s_testBulkOutDisconnectGate = false;
#endif

static inline void dma_compiler_barrier()
{
    // UHCI owns descriptors in coherent WB memory. MFENCE publishes descriptor
    // stores before the controller can fetch them and orders CPU reads after
    // controller writes; the memory clobber also prevents compiler motion.
    asm volatile("mfence" ::: "memory");
}

static void yield_to_controller()
{
    uint64_t flags = 0;
    asm volatile("pushfq; popq %0" : "=r"(flags));
    if (flags & (1ULL << 9)) {
        // Let timer and host-async completions run while waiting. UHCI frames
        // and QEMU block I/O completion are event driven; a guest busy loop can
        // keep the vCPU running without giving either event a chance to fire.
        asm volatile("sti; hlt" ::: "memory");
    } else {
        asm volatile("pause" ::: "memory");
    }
}

// ================================================================
// Helper: UHCI register access
// ================================================================

static uint16_t uhci_read16(uint16_t reg)
{
    return arch::amd64::inw(static_cast<uint16_t>(s_ioBase + reg));
}

static void uhci_write16(uint16_t reg, uint16_t val)
{
    arch::amd64::outw(static_cast<uint16_t>(s_ioBase + reg), val);
}

static uint32_t uhci_read32(uint16_t reg)
{
    return arch::amd64::inl(static_cast<uint16_t>(s_ioBase + reg));
}

static void uhci_write32(uint16_t reg, uint32_t val)
{
    arch::amd64::outl(static_cast<uint16_t>(s_ioBase + reg), val);
}

static void delay_ms(uint32_t ms)
{
    for (volatile uint32_t i = 0; i < ms * 10000; ++i) {}
}

// ================================================================
// PCI bus scan for UHCI (class 0C/03/00)
// ================================================================

static bool find_uhci_controller()
{
    for (uint16_t bus = 0; bus < 256; ++bus) {
        for (uint8_t dev = 0; dev < 32; ++dev) {
            for (uint8_t func = 0; func < 8; ++func) {
                const uint32_t id = pci_read32(static_cast<uint8_t>(bus), dev, func, 0);
                if (id == 0xFFFFFFFFu) continue;

                const uint32_t classReg = pci_read32(static_cast<uint8_t>(bus), dev, func, 0x08);
                const uint8_t baseClass = static_cast<uint8_t>(classReg >> 24);
                const uint8_t subClass  = static_cast<uint8_t>(classReg >> 16);
                const uint8_t progIf    = static_cast<uint8_t>(classReg >> 8);
                if (baseClass != 0x0C || subClass != 0x03 || progIf != 0x00) continue;

                const uint32_t bar4 = pci_read32(static_cast<uint8_t>(bus), dev, func, 0x20);
                if ((bar4 & 0x01u) == 0) continue;
                s_ioBase = static_cast<uint16_t>(bar4 & 0xFFE0u);
                s_controllerBus = static_cast<uint8_t>(bus);
                s_controllerDevice = dev;
                s_controllerFunction = func;
                uint16_t command = static_cast<uint16_t>(
                    pci_read32(static_cast<uint8_t>(bus), dev, func, 0x04));
                command = static_cast<uint16_t>(command | 0x0005u); // I/O decode + bus master.
                pci_write16(static_cast<uint8_t>(bus), dev, func, 0x04, command);
                const uint16_t enabledCommand = static_cast<uint16_t>(
                    pci_read32(static_cast<uint8_t>(bus), dev, func, 0x04));
                serial::puts("[USB-UHCI] controller-found pci=");
                serial::put_hex8(static_cast<uint8_t>(bus));
                serial::putc(':');
                serial::put_hex8(dev);
                serial::putc('.');
                serial::put_hex8(func);
                serial::puts(" io-base=");
                serial::put_hex16(s_ioBase);
                serial::puts(" command=");
                serial::put_hex16(enabledCommand);
                serial::putc('\n');
                return (enabledCommand & 0x0005u) == 0x0005u;
            }
        }
    }
    return false;
}

// ================================================================
// Token builder and PID constants
// ================================================================

static const uint8_t PID_SETUP = 0x2D;
static const uint8_t PID_IN    = 0x69;
static const uint8_t PID_OUT   = 0xE1;

static uint32_t make_token(uint8_t pid, uint8_t addr, uint8_t ep,
                           uint8_t toggle, uint16_t maxLen)
{
    return arch::amd64::uhci::make_token(pid, addr, ep, toggle, maxLen);
}

static const uint32_t UHCI_TD_STATUS_ACTIVE = arch::amd64::uhci::TD_ACTIVE;
static const uint32_t UHCI_FRAME_MASK = arch::amd64::uhci::FRAME_NUMBER_MASK;
static const uint32_t UHCI_CONTROL_TIMEOUT_FRAMES = 250u;
#if defined(GXOS_DM20_USB_DIAGNOSTICS) && \
    defined(GXOS_DM20_UHCI_BULK_TIMEOUT_FRAMES)
static const uint32_t UHCI_BULK_TIMEOUT_FRAMES =
    GXOS_DM20_UHCI_BULK_TIMEOUT_FRAMES;
#else
static const uint32_t UHCI_BULK_TIMEOUT_FRAMES = 1000u;
#endif

struct WaitHistory {
    uint16_t submitFrame;
    uint16_t timeoutFrame;
    uint16_t deadlineFrame;
    uint16_t diagnosticEndFrame;
    uint32_t diagnosticExtendedFrames;
    uint32_t diagnosticFinalTdStatus;
    uint32_t deadlineTdStatus;
    uint32_t deadlineQhElement;
    uint32_t deadlineTdLink;
    uint32_t deadlineTdToken;
    uint16_t deadlineUsbStatus;
    uint16_t deadlineUsbCommand;
    uint16_t deadlinePort0;
    uint16_t deadlinePort1;
    uint8_t deadlineBuffer[13];
    bool diagnosticExtendedWindow;
    bool diagnosticLateCompletion;
    arch::amd64::uhci::SampleHistory qhElements;
    arch::amd64::uhci::SampleHistory tdStatuses;
};

static const char* csw_buffer_class_name(
    arch::amd64::uhci::CswBufferClassification classification)
{
    using namespace arch::amd64::uhci;
    switch (classification) {
        case CSW_BUFFER_UNTOUCHED_SENTINEL: return "UNTOUCHED_SENTINEL";
        case CSW_BUFFER_PARTIALLY_CHANGED: return "PARTIALLY_CHANGED";
        case CSW_BUFFER_COMPLETE_EXPECTED_CSW: return "COMPLETE_EXPECTED_CSW";
        default: return "UNRELATED_BYTES";
    }
}

static uint32_t ptr32(const volatile void* p);

static inline volatile uint8_t* bulk_packet_buffer(uint8_t packet)
{
#if defined(GXOS_DM20_USB_DIAGNOSTICS) && \
    defined(GXOS_DM20_LAYOUT_BUFFER_OFFSET_BYTES) && \
    GXOS_DM20_LAYOUT_BUFFER_OFFSET_BYTES > 0
    if (packet >= kDm20BulkBufferCount)
        return s_extraBulkPackets[packet - kDm20BulkBufferCount];
    const uint32_t bufferAddress = ptr32(s_bulkPackets[packet]);
    const uint32_t currentOffset = bufferAddress & 0xFFFFu;
    const uint32_t requestedOffset =
        GXOS_DM20_LAYOUT_BUFFER_OFFSET_BYTES & 0xFFFFu;
    const uint32_t adjustment =
        (requestedOffset - currentOffset) & 0xFFFFu;
    return &s_bulkPackets[packet][adjustment];
#else
    return s_bulkPackets[packet];
#endif
}

static const char* guest_timeout_classification(
    uint32_t tdStatus, uint32_t qhElement, uint32_t tdAddress,
    uint32_t tdLink, uint16_t controllerStatus)
{
    using namespace arch::amd64::uhci;
    const Observation observation = observe(tdStatus, qhElement, tdAddress,
                                             tdLink, controllerStatus);
    if (observation == OBSERVATION_CONTROLLER_ERROR ||
        (tdStatus & (TD_STALLED | TD_DATA_BUFFER_ERROR | TD_BABBLE |
                     TD_CRC_TIMEOUT | TD_BITSTUFF)) != 0)
        return "CONTROLLER_ERROR";
    if (observation == OBSERVATION_QH_ADVANCED_ACTIVE)
        return "QH_PROGRESSION_MISMATCH";
    return "UNCLASSIFIED";
}

static const char* qh_element_classification(uint32_t qhElement,
                                              uint32_t tdAddress,
                                              uint32_t tdLink)
{
    if ((qhElement & ~0x0Fu) == (tdAddress & ~0x0Fu))
        return "QH_POINTS_AT_EXPECTED_TD";
    if (qhElement & 1u) return "QH_TERMINATED";
    if ((tdLink & 1u) == 0 &&
        (qhElement & ~0x0Fu) == (tdLink & ~0x0Fu))
        return "QH_MOVED_TO_NEXT_TD";
    return "QH_POINTS_UNEXPECTEDLY";
}

static void initialize_td(volatile UHCI_TD* td, uint32_t link,
                          uint32_t token, uint32_t buffer,
                          bool shortPacketDetect = false)
{
    // The caller owns this TD and the schedule does not reference it yet.
    // Keep the controller-owned status inactive while replacing its payload,
    // then set ACTIVE as the final descriptor store.
    arch::amd64::uhci::prepare_descriptor(td, link, token, buffer);
    dma_compiler_barrier();
    td->status = arch::amd64::uhci::initial_active_status(shortPacketDetect);
}

// Pointer cast helper — truncates 64-bit pointer to 32-bit for UHCI DMA
static uint32_t ptr32(const volatile void* p)
{
    const uint64_t virt = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(p));
    uint32_t physical = 0;
    return arch::amd64::uhci::virtual_to_dma(
        s_kernelPhysicalBase, virt, physical) ? physical : 0;
}

#if defined(GXOS_DM20_USB_DIAGNOSTICS)
static const char* bot_phase_name(uint8_t phase)
{
    switch (phase) {
        case usb::BOT_DIAG_PHASE_CBW: return "CBW";
        case usb::BOT_DIAG_PHASE_DATA: return "DATA";
        case usb::BOT_DIAG_PHASE_CSW: return "CSW";
        case usb::BOT_DIAG_PHASE_VALIDATE: return "VALIDATE";
        case usb::BOT_DIAG_PHASE_COMPLETE: return "COMPLETE";
        case usb::BOT_DIAG_PHASE_RECOVERY: return "RECOVERY";
        default: return "NONE";
    }
}

static void record_bot_transition(const usb::BotDiagnosticContext* context,
                                  uint8_t endpoint, uint8_t direction,
                                  uint32_t transferLength, uint8_t toggle,
                                  volatile UHCI_TD* td)
{
    if (!context) return;
    usb::BotDiagnosticRecord record = {};
    record.commandSequence = context->commandSequence;
    record.incarnation = context->deviceIncarnation;
    record.lba = context->lba;
    record.cbwTag = context->cbwTag;
    record.blockCount = context->blockCount;
    record.transferLength = transferLength;
    record.qhPhysical = ptr32(&s_qh);
    record.qhElement = s_qh.elementLink;
    record.tdPhysical = td ? ptr32(td) : 0;
    record.tdStatus = td ? td->status : 0;
    record.tdToken = td ? td->token : 0;
    record.tdLink = td ? td->link : 0;
    record.tdBufferPhysical = td ? td->buffer : 0;
    record.frameNumber = static_cast<uint16_t>(
        uhci_read16(UHCI_FRNUM) & UHCI_FRAME_MASK);
    record.opcode = context->opcode;
    record.phase = static_cast<uint8_t>(context->phase);
    record.endpoint = endpoint;
    record.direction = direction;
    record.toggle = toggle;
    (void)usb::record_bot_diagnostic(s_botDiagnosticRing, record);
}

static void emit_bot_diagnostic_ring()
{
    SerialDiagnosticScope diagnosticLine;
    serial::puts("[USB-BOT-DIAG-RING] count=");
    serial::put_hex8(s_botDiagnosticRing.count);
    serial::putc('\n');
    for (uint8_t i = 0; i < s_botDiagnosticRing.count; ++i) {
        const usb::BotDiagnosticRecord& record =
            usb::bot_diagnostic_at(s_botDiagnosticRing, i);
        serial::puts("[USB-BOT-DIAG-RING] seq=");
        serial::put_hex64(record.diagnosticSequence);
        serial::puts(" command=BOT#");
        serial::put_hex64(record.commandSequence);
        serial::puts(" incarnation=0x");
        serial::put_hex64(record.incarnation);
        serial::puts(" opcode=0x");
        serial::put_hex8(record.opcode);
        serial::puts(" tag=0x");
        serial::put_hex32(record.cbwTag);
        serial::puts(" phase=0x");
        serial::put_hex8(record.phase);
        serial::puts(" phase-name=");
        serial::puts(bot_phase_name(record.phase));
        serial::puts(" endpoint=0x");
        serial::put_hex8(record.endpoint);
        serial::puts(" direction=0x");
        serial::put_hex8(record.direction);
        serial::puts(" bytes=0x");
        serial::put_hex32(record.transferLength);
        serial::puts(" toggle=0x");
        serial::put_hex8(record.toggle);
        serial::puts(" qh-pa=0x");
        serial::put_hex32(record.qhPhysical);
        serial::puts(" qh-element=0x");
        serial::put_hex32(record.qhElement);
        serial::puts(" td-pa=0x");
        serial::put_hex32(record.tdPhysical);
        serial::puts(" td-status=0x");
        serial::put_hex32(record.tdStatus);
        serial::puts(" td-token=0x");
        serial::put_hex32(record.tdToken);
        serial::puts(" td-link=0x");
        serial::put_hex32(record.tdLink);
        serial::puts(" td-buffer-pa=0x");
        serial::put_hex32(record.tdBufferPhysical);
        serial::puts(" frnum=0x");
        serial::put_hex16(record.frameNumber);
        serial::putc('\n');
    }
}
#endif

// ================================================================
// Wait for TD completion
// ================================================================

static TransferStatus decode_td_status(uint32_t status)
{
    using namespace arch::amd64::uhci;
    const Observation result = observe(status, 0, 0, 0, 0);
    switch (result) {
        case OBSERVATION_STALL: return XFER_STALL;
        case OBSERVATION_DATA_BUFFER_ERROR: return XFER_DATA_OVERRUN;
        case OBSERVATION_BABBLE:
        case OBSERVATION_BITSTUFF: return XFER_ERROR;
        case OBSERVATION_CRC_TIMEOUT: return XFER_TIMEOUT;
        case OBSERVATION_NAK: return XFER_NAK;
        default: return XFER_SUCCESS;
    }
}

static TransferStatus wait_td(volatile UHCI_TD* td, uint32_t timeoutFrames,
                              uint8_t monitoredAddress = 0xFFu,
                              WaitHistory* history = nullptr,
                              const volatile uint8_t* diagnosticBuffer = nullptr)
{
    const uint16_t startFrame = static_cast<uint16_t>(
        uhci_read16(UHCI_FRNUM) & UHCI_FRAME_MASK);
#if defined(GXOS_DM20_USB_DIAGNOSTICS)
    uint16_t lastObservedFrame = startFrame;
    uint32_t observedFrameProgress = 0;
#endif
    if (history) {
        history->submitFrame = startFrame;
        history->timeoutFrame = startFrame;
        arch::amd64::uhci::clear_history(history->qhElements);
        arch::amd64::uhci::clear_history(history->tdStatuses);
    }
    const uint32_t tdPhysical = ptr32(td);
    const uint32_t maxPollsWithoutFrameProgress = 5000000u;
    const uint32_t controllerPollInterval = 0x100u;

    // FRNUM reads sample controller progress. Periodically yielding through
    // HLT also gives the timer and asynchronous device I/O completions time to
    // run; a memory or port-I/O busy loop alone can starve those events.
    for (uint32_t poll = 0; poll < maxPollsWithoutFrameProgress; ++poll) {
        dma_compiler_barrier();
        const uint32_t status = td->status;
        if ((status & UHCI_TD_STATUS_ACTIVE) == 0) {
            const TransferStatus decoded = decode_td_status(status);
            if (decoded != XFER_SUCCESS) {
                serial::puts("[USB-UHCI] td-completion-error status=0x");
                serial::put_hex32(status);
                serial::puts(" decoded=");
                serial::put_hex8(static_cast<uint8_t>(decoded));
                serial::putc('\n');
            }
            return decoded;
        }

        if ((poll & (controllerPollInterval - 1u)) == 0) {
            if (monitoredAddress != 0xFFu &&
                !kernel::usb::device_online(monitoredAddress))
                return XFER_CANCELLED;
            const uint16_t controllerStatus = uhci_read16(UHCI_USBSTS);
            if (controllerStatus & (UHCI_STS_HOST_SYSTEM_ERROR |
                                    UHCI_STS_HOST_PROCESS_ERROR |
                                    UHCI_STS_HALTED)) {
                serial::puts("[USB-UHCI] controller-error status=0x");
                serial::put_hex16(controllerStatus);
                serial::puts(" io-base=0x");
                serial::put_hex16(s_ioBase);
                serial::puts(" command=0x");
                serial::put_hex16(uhci_read16(UHCI_USBCMD));
                serial::puts(" pci-id=0x");
                serial::put_hex32(pci_read32(0, 3, 0, 0));
                serial::puts(" pci-command=0x");
                serial::put_hex16(static_cast<uint16_t>(
                    pci_read32(0, 3, 0, 0x04)));
                serial::puts(" pci-bar4=0x");
                serial::put_hex32(pci_read32(0, 3, 0, 0x20));
                serial::puts(" interrupt-enable=0x");
                serial::put_hex16(uhci_read16(UHCI_USBINTR));
                serial::puts(" frnum=0x");
                serial::put_hex16(uhci_read16(UHCI_FRNUM));
                serial::puts(" frame-base=0x");
                serial::put_hex32(uhci_read32(UHCI_FRBASEADD));
                serial::puts(" sof-mod=0x");
                serial::put_hex16(uhci_read16(UHCI_SOFMOD));
                serial::puts(" port0=0x");
                serial::put_hex16(uhci_read16(UHCI_PORTSC1));
                serial::puts(" port1=0x");
                serial::put_hex16(uhci_read16(UHCI_PORTSC2));
                serial::puts(" qh-element=0x");
                serial::put_hex32(s_qh.elementLink);
                serial::puts(" td-token=0x");
                serial::put_hex32(td->token);
                serial::putc('\n');
                return XFER_ERROR;
            }

            const uint16_t currentFrame = static_cast<uint16_t>(
                uhci_read16(UHCI_FRNUM) & UHCI_FRAME_MASK);
#if defined(GXOS_DM20_USB_DIAGNOSTICS)
            observedFrameProgress += arch::amd64::uhci::elapsed_frames(
                lastObservedFrame, currentFrame);
            lastObservedFrame = currentFrame;
#endif
            if (history) {
                history->timeoutFrame = currentFrame;
                arch::amd64::uhci::record_distinct(
                    history->qhElements, s_qh.elementLink);
                arch::amd64::uhci::record_distinct(
                    history->tdStatuses, status);
            }
#if defined(GXOS_DM20_USB_DIAGNOSTICS)
            const bool deadlineExpired = timeoutFrames > UHCI_FRAME_MASK
                ? observedFrameProgress >= timeoutFrames
                : arch::amd64::uhci::frame_deadline_expired(
                    startFrame, currentFrame,
                    static_cast<uint16_t>(timeoutFrames));
#else
            const bool deadlineExpired = arch::amd64::uhci::frame_deadline_expired(
                startFrame, currentFrame,
                static_cast<uint16_t>(timeoutFrames));
#endif
            if (deadlineExpired) {
#if defined(GXOS_DM20_USB_DIAGNOSTICS)
                if (history) {
                    history->deadlineFrame = currentFrame;
                    history->deadlineTdStatus = td->status;
                    history->deadlineQhElement = s_qh.elementLink;
                    history->deadlineTdLink = td->link;
                    history->deadlineTdToken = td->token;
                    history->deadlineUsbStatus = uhci_read16(UHCI_USBSTS);
                    history->deadlineUsbCommand = uhci_read16(UHCI_USBCMD);
                    history->deadlinePort0 = uhci_read16(UHCI_PORTSC1);
                    history->deadlinePort1 = uhci_read16(UHCI_PORTSC2);
                    if (diagnosticBuffer) {
                        for (uint8_t i = 0; i <
                             sizeof(history->deadlineBuffer); ++i)
                            history->deadlineBuffer[i] = diagnosticBuffer[i];
                    }
                }
                if (history && timeoutFrames == 1000u) {
                    history->diagnosticExtendedWindow = true;
                    uint16_t diagnosticLastFrame = currentFrame;
                    uint32_t diagnosticPolls = 0;
                    const uint32_t diagnosticPollLimit = 25000000u;
                    while (history->diagnosticExtendedFrames < 4000u &&
                           diagnosticPolls < diagnosticPollLimit) {
                        ++diagnosticPolls;
                        dma_compiler_barrier();
                        const uint32_t diagnosticStatus = td->status;
                        if ((diagnosticStatus & UHCI_TD_STATUS_ACTIVE) == 0) {
                            history->diagnosticLateCompletion = true;
                            history->diagnosticFinalTdStatus = diagnosticStatus;
                            break;
                        }
                        if ((diagnosticPolls &
                             (controllerPollInterval - 1u)) == 0) {
                            if (monitoredAddress != 0xFFu &&
                                !kernel::usb::device_online(monitoredAddress))
                                break;
                            const uint16_t diagnosticFrame = static_cast<uint16_t>(
                                uhci_read16(UHCI_FRNUM) & UHCI_FRAME_MASK);
                            history->diagnosticExtendedFrames +=
                                arch::amd64::uhci::elapsed_frames(
                                    diagnosticLastFrame, diagnosticFrame);
                            diagnosticLastFrame = diagnosticFrame;
                            history->diagnosticEndFrame = diagnosticFrame;
                            arch::amd64::uhci::record_distinct(
                                history->qhElements, s_qh.elementLink);
                            arch::amd64::uhci::record_distinct(
                                history->tdStatuses, diagnosticStatus);
                            const uint16_t diagnosticControllerStatus =
                                uhci_read16(UHCI_USBSTS);
                            if (diagnosticControllerStatus &
                                (UHCI_STS_HOST_SYSTEM_ERROR |
                                 UHCI_STS_HOST_PROCESS_ERROR |
                                 UHCI_STS_HALTED))
                                break;
                            yield_to_controller();
                        }
                    }
                    history->diagnosticFinalTdStatus = td->status;
                    history->diagnosticEndFrame = static_cast<uint16_t>(
                        uhci_read16(UHCI_FRNUM) & UHCI_FRAME_MASK);
                    if ((history->diagnosticFinalTdStatus &
                         UHCI_TD_STATUS_ACTIVE) == 0)
                        history->diagnosticLateCompletion = true;
                }
#endif
                serial::puts("[USB-UHCI] td-frame-timeout start=");
                serial::put_hex16(startFrame);
                serial::puts(" current=");
                serial::put_hex16(currentFrame);
#if defined(GXOS_DM20_USB_DIAGNOSTICS)
                serial::puts(" elapsed-frames=0x");
                serial::put_hex32(observedFrameProgress);
#endif
                serial::puts(" qh-element=0x");
                serial::put_hex32(s_qh.elementLink);
                serial::puts(" td-status=0x");
                serial::put_hex32(status);
                serial::puts(" td-link=0x");
                serial::put_hex32(td->link);
#if defined(GXOS_DM20_USB_DIAGNOSTICS)
                if (history && history->diagnosticExtendedWindow) {
                    serial::puts(" diagnostic-window-frames=0x");
                    serial::put_hex32(history->diagnosticExtendedFrames);
                    serial::puts(" diagnostic-end-frame=0x");
                    serial::put_hex16(history->diagnosticEndFrame);
                    serial::puts(" diagnostic-final-td-status=0x");
                    serial::put_hex32(history->diagnosticFinalTdStatus);
                    serial::puts(" diagnostic-late-completion=");
                    serial::puts(history->diagnosticLateCompletion
                        ? "yes" : "no");
                }
#endif
                serial::putc('\n');
                return XFER_TIMEOUT;
            }

            const uint32_t queueElement = s_qh.elementLink;
            const arch::amd64::uhci::Observation result =
                arch::amd64::uhci::observe(status, queueElement,
                    tdPhysical, td->link, controllerStatus);
            if (result == arch::amd64::uhci::OBSERVATION_CONTROLLER_ERROR) {
                serial::puts("[USB-UHCI] controller-error status=0x");
                serial::put_hex16(controllerStatus);
                serial::puts(" td-status=0x");
                serial::put_hex32(status);
                serial::putc('\n');
                return XFER_ERROR;
            }
            if (result == arch::amd64::uhci::OBSERVATION_QH_ADVANCED_ACTIVE) {
                serial::puts("[USB-UHCI] qh-advanced-active qh=0x");
                serial::put_hex32(queueElement);
                serial::puts(" td=0x");
                serial::put_hex32(tdPhysical);
                serial::puts(" link=0x");
                serial::put_hex32(td->link);
                serial::putc('\n');
                return XFER_ERROR;
            }
            yield_to_controller();
        }

        asm volatile("pause" ::: "memory");
    }
    serial::puts("[USB-UHCI] td-poll-limit start=");
    serial::put_hex16(startFrame);
    serial::puts(" current=");
    serial::put_hex16(static_cast<uint16_t>(
        uhci_read16(UHCI_FRNUM) & UHCI_FRAME_MASK));
    serial::puts(" qh-element=0x");
    serial::put_hex32(s_qh.elementLink);
    serial::puts(" td-status=0x");
    serial::put_hex32(td->status);
    serial::puts(" td-link=0x");
    serial::put_hex32(td->link);
    serial::putc('\n');
    return XFER_TIMEOUT;
}

} // anonymous namespace

// ================================================================
// HCI interface implementation
// ================================================================

void print_pci_boot_census()
{
    dma_authority::PciXhciOwner::Function bootXhci{};
    const auto summary = usb_pci_diagnostics::scan(
        [](uint8_t bus, uint8_t device, uint8_t function, uint8_t offset) {
            return pci_read32(bus, device, function, offset);
        },
        [&](const usb_pci_diagnostics::Record& record) {
            serial::puts("[USB-PCI] type=");
            serial::puts(usb_pci_diagnostics::name(record.type));
            serial::puts(" bdf=0000:");
            serial::put_hex8(record.bus);
            serial::putc(':');
            serial::put_hex8(record.device);
            serial::putc('.');
            serial::put_hex8(record.function);
            serial::puts(" vendor=");
            serial::put_hex16(record.vendor);
            serial::puts(" device=");
            serial::put_hex16(record.deviceId);
            serial::puts(" interface=");
            serial::put_hex8(record.programmingInterface);
            serial::puts(" command=");
            serial::put_hex16(record.command);
            serial::puts((record.command & 4u) ? " bus-master=on\n" : " bus-master=off\n");
            if (record.type==usb_pci_diagnostics::Controller::Xhci) {
                bootXhci={0,record.bus,record.device,record.function,record.vendor,
                          record.deviceId,0x0c0330,1};
                // Boot census runs before driver startup. Only direct root-bus
                // endpoints have a proven path here. This snapshot grants no DMA.
                const auto* table=dma_authority::vtd_dmar();
                intel_dmar::PciPath path{};
                path.valid=record.bus==0; path.count=1;
                path.entries[0]={record.bus,record.device,record.function};
                vtd::RouteEvidence route{};
                const bool resolved=table && vtd::resolve(*table,path,1,
                    [](void*,uint8_t b,uint8_t d,uint8_t f,uint8_t o,uint32_t& value) {
                        value=pci_read32(b,d,f,o); return true;
                    },nullptr,route);
                serial::puts("[VT-D-ROUTE] boot-snapshot bdf=0000:");
                serial::put_hex8(record.bus); serial::putc(':');
                serial::put_hex8(record.device); serial::putc('.');
                serial::put_hex8(record.function);
                if (resolved) {
                    serial::puts(" drhd=0x"); serial::put_hex64(route.route.registerBase);
                    serial::puts(" resolved; authority=unassigned\n");
                } else serial::puts(" unresolved; dma=blocked\n");
            }
        });
    // Publish only a unique boot function. This grants no ownership and does
    // not change PCI command or access MMIO. Runtime re-enumeration requires
    // explicit invalidation before another publication.
    if (summary.xhci==1 && summary.reported==summary.controllers)
        dma_authority::publish_boot_xhci(bootXhci);
    serial::puts("[USB-PCI] controllers=0x");
    serial::put_hex32(summary.controllers);
    serial::puts(" xhci=0x");
    serial::put_hex32(summary.xhci);
    serial::puts(" reported=0x");
    serial::put_hex32(summary.reported);
    serial::puts(" ownership=unknown dma=blocked init=not-attempted ports=not-examined"
                 " hid=not-enumerated reports=0 keyboard-events=0 mouse-events=0"
                 " storage=quarantined\n");
}

void set_kernel_physical_base(uint64_t physicalBase)
{
    if (physicalBase != 0) s_kernelPhysicalBase = physicalBase;
    serial::puts("[USB-UHCI] dma-base=");
    serial::put_hex64(s_kernelPhysicalBase);
    serial::putc('\n');
}

bool init()
{
    s_available = false;
    s_transferGeneration = 1;
#if defined(GXOS_DM20_USB_DIAGNOSTICS)
    usb::clear_bot_diagnostic_ring(s_botDiagnosticRing);
    s_lastBulkTransferDiagnostic = {};
#endif
    for (uint8_t addr = 0; addr < 128; ++addr)
        for (uint8_t ep = 0; ep < usb::MAX_ENDPOINTS * 2; ++ep)
            s_dataToggle[addr][ep] = 0;

    if (!find_uhci_controller()) return false;

    uhci_write16(UHCI_USBCMD, UHCI_CMD_HCRESET);
    delay_ms(50);

    for (int i = 0; i < 100; ++i) {
        if (!(uhci_read16(UHCI_USBCMD) & UHCI_CMD_HCRESET)) break;
        delay_ms(1);
    }

    uhci_write16(UHCI_USBSTS, 0xFFFF);

    for (int i = 0; i < 1024; ++i) {
        frame_list()[i] = arch::amd64::uhci::frame_list_qh_link(ptr32(&s_qh));
    }
    dma_compiler_barrier();
    s_qh.headLink    = 0x01;
    s_qh.elementLink = 0x01;
    uhci_write32(UHCI_FRBASEADD, ptr32(frame_list()));
    uhci_write16(UHCI_FRNUM, 0);
    dma_compiler_barrier();
    uhci_write16(UHCI_USBCMD, UHCI_CMD_RUN | UHCI_CMD_MAXP);

    for (uint16_t p = 0; p < 2; ++p) {
        uint16_t portReg = static_cast<uint16_t>(UHCI_PORTSC1 + p * 2);
        uhci_write16(portReg, uhci_read16(portReg) | UHCI_PORT_ENABLED);
    }

    s_available = true;
    serial::puts("[USB-UHCI] schedule command=");
    serial::put_hex16(uhci_read16(UHCI_USBCMD));
    serial::puts(" status=");
    serial::put_hex16(uhci_read16(UHCI_USBSTS));
    serial::puts(" frame-base=");
    serial::put_hex32(uhci_read32(UHCI_FRBASEADD));
    serial::puts(" expected=");
    serial::put_hex32(ptr32(frame_list()));
    serial::puts(" frame-virt=");
    serial::put_hex64(reinterpret_cast<uint64_t>(frame_list()));
    serial::puts(" frame-entry=");
    serial::put_hex32(frame_list()[0]);
    serial::puts(" qh-phys=");
    serial::put_hex32(ptr32(&s_qh));
#if defined(GXOS_DM20_USB_DIAGNOSTICS)
    {
    SerialDiagnosticScope diagnosticLine;
    serial::puts("\n[USB-UHCI] dm20-layout td-va=0x");
    serial::put_hex64(reinterpret_cast<uint64_t>(&s_tds[0]));
    serial::puts(" td-pa=0x");
    serial::put_hex32(ptr32(&s_tds[0]));
    serial::puts(" bulk-buffer-va=0x");
    serial::put_hex64(reinterpret_cast<uint64_t>(bulk_packet_buffer(0)));
    serial::puts(" bulk-buffer-pa=0x");
    serial::put_hex32(ptr32(bulk_packet_buffer(0)));
#if defined(GXOS_DM20_LAYOUT_BUFFER_OFFSET_BYTES) && \
    GXOS_DM20_LAYOUT_BUFFER_OFFSET_BYTES > 0
    serial::puts(" buffer-layout-offset=0x");
    serial::put_hex32(GXOS_DM20_LAYOUT_BUFFER_OFFSET_BYTES);
#else
    serial::puts(" buffer-layout-offset=0x0");
#endif
#if defined(GXOS_DM20_LAYOUT_PAD_BYTES) && GXOS_DM20_LAYOUT_PAD_BYTES > 0
    serial::puts(" pad-va=0x");
    serial::put_hex64(reinterpret_cast<uint64_t>(
        s_dm20FrameListStorage.padding));
    serial::puts(" pad-bytes=0x");
    serial::put_hex32(sizeof(s_dm20FrameListStorage.padding));
#else
    serial::puts(" pad-bytes=0x0");
#endif
    serial::putc('\n');
    }
#endif
    serial::puts(" port0=");
    serial::put_hex16(uhci_read16(UHCI_PORTSC1));
    serial::puts(" port1=");
    serial::put_hex16(uhci_read16(UHCI_PORTSC2));
    serial::putc('\n');
    return true;
}

bool is_available()
{
    return s_available;
}

bool get_controller_pci_location(uint32_t* segment, uint8_t* bus,
                                 uint8_t* device, uint8_t* function)
{
    if (!s_available || !segment || !bus || !device || !function)
        return false;
    *segment = 0;
    *bus = s_controllerBus;
    *device = s_controllerDevice;
    *function = s_controllerFunction;
    return true;
}

DeviceSpeed port_reset(uint8_t port)
{
    if (port >= 2) return SPEED_LOW;

    uint16_t portReg = static_cast<uint16_t>(UHCI_PORTSC1 + port * 2);

    uhci_write16(portReg, UHCI_PORT_RESET);
    delay_ms(50);
    uhci_write16(portReg, 0);
    delay_ms(10);

    uint16_t st = uhci_read16(portReg);
    uhci_write16(portReg, st | UHCI_PORT_ENABLED | UHCI_PORT_CONNECT_CHG | UHCI_PORT_ENABLE_CHG);
    delay_ms(10);
    st = uhci_read16(portReg);

    serial::puts("[USB-UHCI] port-reset port=");
    serial::put_hex8(port);
    serial::puts(" status=");
    serial::put_hex16(st);
    serial::putc('\n');
    return (st & UHCI_PORT_LOWSPEED) ? SPEED_LOW : SPEED_FULL;
}

uint8_t port_count()
{
    return 2;
}

bool port_connected(uint8_t port)
{
    if (port >= 2) return false;
    uint16_t portReg = static_cast<uint16_t>(UHCI_PORTSC1 + port * 2);
    return (uhci_read16(portReg) & UHCI_PORT_CONNECTED) != 0;
}

bool port_connection_changed(uint8_t port)
{
    if (port >= 2) return false;
    const uint16_t portReg = static_cast<uint16_t>(UHCI_PORTSC1 + port * 2);
    const uint16_t status = uhci_read16(portReg);
    if ((status & UHCI_PORT_CONNECT_CHG) == 0) return false;
    // UHCI change bits are write-one-to-clear; preserve the current enable bit.
    uhci_write16(portReg, static_cast<uint16_t>(
        (status & UHCI_PORT_ENABLED) | UHCI_PORT_CONNECT_CHG));
    return true;
}

bool port_connection_change_pending(uint8_t port)
{
    if (port >= 2) return false;
    const uint16_t portReg = static_cast<uint16_t>(UHCI_PORTSC1 + port * 2);
    return (uhci_read16(portReg) & UHCI_PORT_CONNECT_CHG) != 0;
}

#if defined(GXOS_DM14_QEMU_USB_HOTPLUG_PROOF)
void test_arm_bulk_out_disconnect_gate()
{
    s_testBulkOutDisconnectGate = true;
}

bool test_wait_for_disconnect(uint8_t deviceAddr, const char* marker)
{
    serial::puts("[DM14-QEMU] wait=");
    serial::puts(marker ? marker : "disconnect");
    serial::putc('\n');
    const uint64_t deadline = kernel::pit::ticks() + 1000u;
    while (kernel::usb::device_online(deviceAddr) &&
           kernel::pit::ticks() < deadline)
        yield_to_controller();
    return !kernel::usb::device_online(deviceAddr);
}
#endif

TransferStatus control_transfer(uint8_t deviceAddr,
                                const SetupPacket* setup,
                                void* data,
                                uint16_t dataLen)
{
    if (!s_available) return XFER_NOT_SUPPORTED;
    if (!setup || (dataLen != 0 && !data) || dataLen > sizeof(s_controlPackets))
        return XFER_BUFFER_ERROR;

    const uint8_t* setupSource = reinterpret_cast<const uint8_t*>(setup);
    volatile uint8_t* setupDestination = reinterpret_cast<volatile uint8_t*>(&s_dmaSetup);
    for (uint8_t i = 0; i < sizeof(s_dmaSetup); ++i)
        setupDestination[i] = setupSource[i];
    volatile UHCI_TD* setupTd = &s_tds[0];
    const uint32_t setupLink = arch::amd64::uhci::td_depth_link(
        ptr32(&s_tds[1]));
    const uint32_t setupBuffer = ptr32(&s_dmaSetup);
    if (setupLink == 0x04 || setupBuffer == 0) return XFER_BUFFER_ERROR;
    initialize_td(setupTd, setupLink,
        make_token(PID_SETUP, deviceAddr, 0, 0, 8), setupBuffer);

    uint8_t tdIdx = 1;
    uint8_t packetCount = 0;
    uint16_t packetLengths[13] = {};
    uint16_t remaining = dataLen;
    uint16_t offset = 0;
    bool dirIn = (setup->bmRequestType & 0x80) != 0;
    uint8_t toggle = 1;
    const uint8_t* source = static_cast<const uint8_t*>(data);

    while (remaining > 0 && tdIdx < 14 && packetCount < 13) {
        const uint16_t chunk = remaining > 64 ? 64 : remaining;
        for (uint16_t i = 0; i < chunk; ++i)
            s_controlPackets[packetCount][i] = dirIn ? 0 : source[offset + i];
        volatile UHCI_TD* td = &s_tds[tdIdx];
        const uint32_t nextLink = arch::amd64::uhci::td_depth_link(
            ptr32(&s_tds[tdIdx + 1]));
        const uint32_t packetBuffer = ptr32(s_controlPackets[packetCount]);
        if (nextLink == 0x04 || packetBuffer == 0) return XFER_BUFFER_ERROR;
        initialize_td(td, nextLink,
            make_token(dirIn ? PID_IN : PID_OUT,
                       deviceAddr, 0, toggle, chunk), packetBuffer, dirIn);
        packetLengths[packetCount] = chunk;
        toggle ^= 1;
        offset = static_cast<uint16_t>(offset + chunk);
        remaining = static_cast<uint16_t>(remaining - chunk);
        ++packetCount;
        ++tdIdx;
    }
    if (remaining != 0) return XFER_BUFFER_ERROR;

    volatile UHCI_TD* statusTd = &s_tds[tdIdx++];
    initialize_td(statusTd, 0x01,
        make_token(dirIn ? PID_OUT : PID_IN, deviceAddr, 0, 1, 0), 0);

    const uint32_t firstTdPhysical = ptr32(&s_tds[0]);
    if (firstTdPhysical == 0 || (firstTdPhysical & 0x0Fu) != 0)
        return XFER_BUFFER_ERROR;
    dma_compiler_barrier();
    s_qh.elementLink = firstTdPhysical;
    dma_compiler_barrier();
    for (uint8_t i = 0; i < tdIdx; ++i) {
        const TransferStatus status = wait_td(
            &s_tds[i], UHCI_CONTROL_TIMEOUT_FRAMES,
            deviceAddr != 0 && kernel::usb::get_device(deviceAddr)
                ? deviceAddr : 0xFFu);
        if (status != XFER_SUCCESS) {
            s_qh.elementLink = 0x01;
            serial::puts("[USB-UHCI] control-transfer-failed td=");
            serial::put_hex8(i);
            serial::puts(" status=");
            serial::put_hex8(static_cast<uint8_t>(status));
            serial::puts(" hw=");
            serial::put_hex32(s_tds[i].status);
            serial::puts(" qh-element=");
            serial::put_hex32(s_qh.elementLink);
            serial::puts(" frame-num=");
            serial::put_hex16(uhci_read16(UHCI_FRNUM));
            serial::putc('\n');
            return status;
        }
    }
    dma_compiler_barrier();
    s_qh.elementLink = 0x01;
    dma_compiler_barrier();

    if (dirIn && data) {
        uint8_t* destination = static_cast<uint8_t*>(data);
        uint16_t destinationOffset = 0;
        for (uint8_t packet = 0; packet < packetCount; ++packet) {
            const uint16_t actual = static_cast<uint16_t>(
                (s_tds[packet + 1].status + 1u) & 0x7FFu);
            if (actual > packetLengths[packet]) return XFER_DATA_OVERRUN;
            for (uint16_t i = 0; i < actual; ++i)
                destination[destinationOffset + i] = s_controlPackets[packet][i];
            destinationOffset = static_cast<uint16_t>(destinationOffset + actual);
            if (actual < packetLengths[packet]) break;
        }
    }

    if (setup->bRequest == REQ_SET_ADDRESS && deviceAddr == 0 &&
        setup->wValue < 128) {
        for (uint8_t ep = 0; ep < usb::MAX_ENDPOINTS * 2; ++ep)
            s_dataToggle[setup->wValue][ep] = 0;
    } else if (setup->bRequest == REQ_CLEAR_FEATURE &&
               (setup->bmRequestType & 0x1Fu) == 0x02u &&
               setup->wValue == 0 && setup->wIndex < 256) {
        const uint8_t epAddr = static_cast<uint8_t>(setup->wIndex);
        const uint8_t slot = static_cast<uint8_t>(((epAddr & 0x0Fu) * 2u) +
            ((epAddr & 0x80u) ? 1u : 0u));
        s_dataToggle[deviceAddr][slot] = 0;
    }
    return XFER_SUCCESS;
}
TransferStatus bulk_transfer(uint8_t deviceAddr,
                             uint8_t endpointAddr,
                             void* data,
                             uint16_t dataLen,
                             uint16_t* bytesTransferred)
{
    if (bytesTransferred) *bytesTransferred = 0;
    if (!s_available) return XFER_NOT_SUPPORTED;
    const uint8_t ep = endpointAddr & 0x0F;
    const bool dirIn = (endpointAddr & 0x80) != 0;
    const uint8_t pid = dirIn ? PID_IN : PID_OUT;
    if (deviceAddr >= 128 || ep >= usb::MAX_ENDPOINTS ||
        (dataLen != 0 && data == nullptr)) return XFER_BUFFER_ERROR;
    if (dataLen == 0) return XFER_SUCCESS;

    usb::BotDiagnosticContext botContext = {};
    const bool hasBotContext =
        usb::get_bot_diagnostic_context(&botContext);
    const bool isCsw = hasBotContext &&
        botContext.phase == usb::BOT_DIAG_PHASE_CSW;

    uint8_t* p = static_cast<uint8_t*>(data);
    uint16_t remaining = dataLen;
    uint16_t transferred = 0;
    const uint8_t slot = static_cast<uint8_t>(ep * 2u + (dirIn ? 1u : 0u));
    uint8_t toggle = s_dataToggle[deviceAddr][slot];
    const uint8_t initialToggle = toggle;
#if defined(GXOS_DM20_USB_DIAGNOSTICS)
    s_lastBulkTransferDiagnostic = {};
    s_lastBulkTransferDiagnostic.requestedBytes = dataLen;
    s_lastBulkTransferDiagnostic.maxPacketSize = 0;
    s_lastBulkTransferDiagnostic.endpointAddress = endpointAddr;
    s_lastBulkTransferDiagnostic.startToggle = toggle;
    s_lastBulkTransferDiagnostic.finalToggle = toggle;
    s_lastBulkTransferDiagnostic.startFrame = static_cast<uint16_t>(
        uhci_read16(UHCI_FRNUM) & UHCI_FRAME_MASK);
    s_lastBulkTransferDiagnostic.completeFrame =
        s_lastBulkTransferDiagnostic.startFrame;
    uint32_t finalCswTdStatus = 0;
    uint32_t finalCswTdPhysical = 0;
    uint32_t finalCswBufferPhysical = 0;
    uint64_t finalCswGeneration = 0;
    uint16_t finalCswTdLength = 0;
#endif
    uint16_t maxPacket = 64;
    const usb::Device* descriptor = kernel::usb::get_device(deviceAddr);
    if (descriptor) {
        for (uint8_t i = 0; i < usb::MAX_ENDPOINTS * 2; ++i)
            if (descriptor->endpoints[i].active &&
                descriptor->endpoints[i].address == endpointAddr &&
                descriptor->endpoints[i].maxPacketSize != 0) {
                maxPacket = descriptor->endpoints[i].maxPacketSize;
                break;
            }
    }
    if (maxPacket > 64u) return XFER_BUFFER_ERROR;
#if defined(GXOS_DM20_USB_DIAGNOSTICS)
    s_lastBulkTransferDiagnostic.maxPacketSize =
        static_cast<uint8_t>(maxPacket);
#endif

    while (remaining > 0) {
        uint16_t batchLengths[kBulkTdCount] = {};
        uint64_t batchGenerations[kBulkTdCount] = {};
        uint8_t batchCount = 0;
        uint16_t batchBytes = 0;
        uint8_t batchToggle = toggle;

        // Queue a bounded packet chain. Keeping every TD and packet buffer
        // distinct lets UHCI advance through a multi-packet BOT phase without
        // the CPU having to recycle one descriptor between adjacent frames.
        while (batchBytes < remaining && batchCount < kBulkTdCount) {
            const uint16_t left = static_cast<uint16_t>(remaining - batchBytes);
            const uint16_t chunk = left > maxPacket ? maxPacket : left;
            volatile UHCI_TD* td = &s_tds[batchCount];
            const uint32_t tdPhysical = ptr32(td);
            const uint32_t tdBuffer = ptr32(bulk_packet_buffer(batchCount));
            if (tdPhysical == 0 || tdBuffer == 0 ||
                (tdPhysical & 0x0Fu) != 0) return XFER_BUFFER_ERROR;

            if (!dirIn) {
                for (uint16_t i = 0; i < chunk; ++i)
                    bulk_packet_buffer(batchCount)[i] =
                        p[transferred + batchBytes + i];
            } else {
                for (uint16_t i = 0; i < 64u; ++i)
                    bulk_packet_buffer(batchCount)[i] =
                        arch::amd64::uhci::CSW_DMA_SENTINEL;
            }
            const bool hasNext = batchCount + 1u < kBulkTdCount &&
                batchBytes + chunk < remaining;
            const uint32_t nextLink = hasNext
                ? arch::amd64::uhci::td_depth_link(ptr32(&s_tds[batchCount + 1u]))
                : 0x01u;
            initialize_td(td, nextLink,
                make_token(pid, deviceAddr, ep, batchToggle, chunk), tdBuffer,
                dirIn);
            batchLengths[batchCount] = chunk;
            batchGenerations[batchCount] = s_transferGeneration;
            if (s_transferGeneration != UINT64_MAX) ++s_transferGeneration;
            batchBytes = static_cast<uint16_t>(batchBytes + chunk);
            batchToggle ^= 1u;
            ++batchCount;
        }

        dma_compiler_barrier();
        const uint32_t firstTdPhysical = ptr32(&s_tds[0]);
        if (firstTdPhysical == 0) return XFER_BUFFER_ERROR;
        const uint16_t batchSubmitFrame = static_cast<uint16_t>(
            uhci_read16(UHCI_FRNUM) & UHCI_FRAME_MASK);
#if defined(GXOS_DM20_USB_DIAGNOSTICS)
        if (isCsw) {
            // Preserve the descriptor and sentinel baseline before publishing
            // the QH element pointer to UHCI.
            SerialDiagnosticScope diagnosticLine;
            serial::puts("[USB-UHCI] csw-before-schedule sequence=BOT#");
            serial::put_hex64(botContext.commandSequence);
            serial::puts(" expected-tag=0x");
            serial::put_hex32(botContext.expectedCswTag);
            serial::puts(" endpoint=0x");
            serial::put_hex8(endpointAddr);
            serial::puts(" expected-length=0x");
            serial::put_hex16(dataLen);
            serial::puts(" toggle=0x");
            serial::put_hex8(toggle);
            serial::puts(" buffer-va=0x");
            serial::put_hex64(reinterpret_cast<uint64_t>(
                bulk_packet_buffer(0)));
            serial::puts(" buffer-pa=0x");
            serial::put_hex32(ptr32(bulk_packet_buffer(0)));
            serial::puts(" sentinel=");
            for (uint8_t i = 0; i < 13u; ++i)
                serial::put_hex8(bulk_packet_buffer(0)[i]);
            serial::puts(" qh-va=0x");
            serial::put_hex64(reinterpret_cast<uint64_t>(&s_qh));
            serial::puts(" qh-pa=0x");
            serial::put_hex32(ptr32(&s_qh));
            serial::puts(" qh-head=0x");
            serial::put_hex32(s_qh.headLink);
            serial::puts(" qh-element=0x");
            serial::put_hex32(s_qh.elementLink);
            serial::puts(" td-va=0x");
            serial::put_hex64(reinterpret_cast<uint64_t>(&s_tds[0]));
            serial::puts(" td-pa=0x");
            serial::put_hex32(ptr32(&s_tds[0]));
            serial::puts(" td-token=0x");
            serial::put_hex32(s_tds[0].token);
            serial::puts(" td-status=0x");
            serial::put_hex32(s_tds[0].status);
            serial::puts(" td-link=0x");
            serial::put_hex32(s_tds[0].link);
            serial::puts(" td-buffer-pa=0x");
            serial::put_hex32(s_tds[0].buffer);
            serial::puts(" frame=0x");
            serial::put_hex16(batchSubmitFrame);
            serial::putc('\n');
        }
#endif
        s_qh.elementLink = firstTdPhysical;
        dma_compiler_barrier();
#if defined(GXOS_DM20_USB_DIAGNOSTICS)
        for (uint8_t packet = 0; packet < batchCount; ++packet) {
            volatile UHCI_TD* td = &s_tds[packet];
            if (s_lastBulkTransferDiagnostic.tdCount == 0) {
                s_lastBulkTransferDiagnostic.firstTdPhysical = ptr32(td);
                s_lastBulkTransferDiagnostic.firstBufferPhysical = td->buffer;
            }
            ++s_lastBulkTransferDiagnostic.tdCount;
            s_lastBulkTransferDiagnostic.lastTdPhysical = ptr32(td);
            s_lastBulkTransferDiagnostic.lastBufferPhysical = td->buffer;
            if (hasBotContext)
                record_bot_transition(&botContext, endpointAddr,
                    dirIn ? 0x80u : 0x00u, batchLengths[packet],
                    static_cast<uint8_t>((td->token &
                        arch::amd64::uhci::TD_DATA_TOGGLE) != 0), td);
        }
        if (isCsw) {
            botContext.expectedCswToggle = toggle;
            botContext.cswTdPhysical = firstTdPhysical;
            botContext.cswSubmitFrame = batchSubmitFrame;
            usb::set_bot_diagnostic_context(&botContext);
            SerialDiagnosticScope diagnosticLine;
            serial::puts("[USB-UHCI] csw-submit sequence=BOT#");
            serial::put_hex64(botContext.commandSequence);
            serial::puts(" opcode=0x");
            serial::put_hex8(botContext.opcode);
            serial::puts(" cbw-tag=0x");
            serial::put_hex32(botContext.cbwTag);
            serial::puts(" expected-csw-tag=0x");
            serial::put_hex32(botContext.expectedCswTag);
            serial::puts(" incarnation=0x");
            serial::put_hex64(botContext.deviceIncarnation);
            serial::puts(" address=0x");
            serial::put_hex8(deviceAddr);
            serial::puts(" endpoint=0x");
            serial::put_hex8(endpointAddr);
            serial::puts(" cdb-len=0x");
            serial::put_hex8(botContext.cdbLength);
            serial::puts(" lba=0x");
            serial::put_hex64(botContext.lba);
            serial::puts(" blocks=0x");
            serial::put_hex32(botContext.blockCount);
            serial::puts(" logical-block-size=0x");
            serial::put_hex32(botContext.logicalBlockSize);
            serial::puts(" command-data-bytes=0x");
            serial::put_hex32(botContext.requestedBytes);
            serial::puts(" data-out-expected=0x");
            serial::put_hex32(botContext.dataOutExpectedBytes);
            serial::puts(" data-out-actual=0x");
            serial::put_hex32(botContext.dataOutActualBytes);
            serial::puts(" data-out-td-count=0x");
            serial::put_hex32(botContext.dataOutTdCount);
            serial::puts(" data-out-first-td=0x");
            serial::put_hex32(botContext.firstDataOutTdPhysical);
            serial::puts(" data-out-last-td=0x");
            serial::put_hex32(botContext.lastDataOutTdPhysical);
            serial::puts(" out-toggle-start=0x");
            serial::put_hex8(botContext.dataOutStartToggle);
            serial::puts(" out-toggle-final=0x");
            serial::put_hex8(botContext.dataOutFinalToggle);
            serial::puts(" direction=0x");
            serial::put_hex8(botContext.direction);
            serial::puts(" csw-expected-length=0x");
            serial::put_hex16(dataLen);
            serial::puts(" expected-toggle=0x");
            serial::put_hex8(toggle);
            serial::puts(" csw-expected-toggle=0x");
            serial::put_hex8(toggle);
            serial::puts(" td-toggle=0x");
            serial::put_hex8(static_cast<uint8_t>(
                (s_tds[0].token & arch::amd64::uhci::TD_DATA_TOGGLE) != 0));
            serial::puts(" software-toggle=0x");
            serial::put_hex8(s_dataToggle[deviceAddr][slot]);
            serial::puts(" td-max-encoded=0x");
            serial::put_hex16(static_cast<uint16_t>(
                (s_tds[0].token >> 21) & 0x7FFu));
            serial::puts(" td-max-decoded=0x");
            serial::put_hex16(arch::amd64::uhci::decode_max_length(
                s_tds[0].token));
            serial::puts(" max-packet=0x");
            serial::put_hex16(maxPacket);
            serial::puts(" buffer-length=0x");
            serial::put_hex16(batchLengths[0]);
            serial::puts(" generation=0x");
            serial::put_hex64(batchGenerations[0]);
            serial::puts(" qh-pa=0x");
            serial::put_hex32(ptr32(&s_qh));
            serial::puts(" qh-va=0x");
            serial::put_hex64(reinterpret_cast<uint64_t>(&s_qh));
            serial::puts(" qh-head=0x");
            serial::put_hex32(s_qh.headLink);
            serial::puts(" qh-element=0x");
            serial::put_hex32(s_qh.elementLink);
            serial::puts(" td-pa=0x");
            serial::put_hex32(ptr32(&s_tds[0]));
            serial::puts(" td-va=0x");
            serial::put_hex64(reinterpret_cast<uint64_t>(&s_tds[0]));
            serial::puts(" td-link=0x");
            serial::put_hex32(s_tds[0].link);
            serial::puts(" td-token=0x");
            serial::put_hex32(s_tds[0].token);
            serial::puts(" td-status=0x");
            serial::put_hex32(s_tds[0].status);
            serial::puts(" buffer-pa=0x");
            serial::put_hex32(ptr32(bulk_packet_buffer(0)));
            serial::puts(" buffer-va=0x");
            serial::put_hex64(reinterpret_cast<uint64_t>(
                bulk_packet_buffer(0)));
            serial::puts(" buffer-sentinel=");
            for (uint8_t i = 0; i < 13u; ++i)
                serial::put_hex8(bulk_packet_buffer(0)[i]);
            serial::puts(" block-registration=0x");
            serial::put_hex64(botContext.blockRegistrationId);
            serial::puts(" buffer-page-offset=0x");
            serial::put_hex16(static_cast<uint16_t>(
                ptr32(bulk_packet_buffer(0)) & 0x0FFFu));
            serial::puts(" buffer-crosses-4k=");
            serial::puts(((ptr32(bulk_packet_buffer(0)) & 0x0FFFu) +
                batchLengths[0] >
                4096u) ? "yes" : "no");
            serial::puts(" buffer-64k-offset=0x");
            serial::put_hex16(static_cast<uint16_t>(
                ptr32(bulk_packet_buffer(0)) & 0xFFFFu));
            serial::puts(" buffer-crosses-64k=");
            serial::puts(((ptr32(bulk_packet_buffer(0)) & 0xFFFFu) +
                batchLengths[0] > 65536u) ? "yes" : "no");
            serial::puts(" qh-page-offset=0x");
            serial::put_hex16(static_cast<uint16_t>(ptr32(&s_qh) & 0x0FFFu));
            serial::puts(" td-page-offset=0x");
            serial::put_hex16(static_cast<uint16_t>(
                ptr32(&s_tds[0]) & 0x0FFFu));
            serial::puts(" qh-td-same-page=");
            serial::puts(((ptr32(&s_qh) >> 12) ==
                (ptr32(&s_tds[0]) >> 12)) ? "yes" : "no");
            serial::puts(" td-crosses-4k=");
            serial::puts(((ptr32(&s_tds[0]) & 0x0FFFu) + sizeof(UHCI_TD) >
                4096u) ? "yes" : "no");
            serial::puts(" frnum-submit=0x");
            serial::put_hex16(batchSubmitFrame);
            serial::putc('\n');
        }
#endif
#if defined(GXOS_DM14_QEMU_USB_HOTPLUG_PROOF)
        if (!dirIn && s_testBulkOutDisconnectGate) {
            s_testBulkOutDisconnectGate = false;
            serial::puts("[DM14-QEMU] wait=data-out-active\n");
        }
#endif

        bool shortPacket = false;
        uint8_t completedPacketCount = 0;
        for (uint8_t packet = 0; packet < batchCount; ++packet) {
            volatile UHCI_TD* td = &s_tds[packet];
            WaitHistory waitHistory = {};
            const TransferStatus status = wait_td(
                td, UHCI_BULK_TIMEOUT_FRAMES, deviceAddr,
                isCsw ? &waitHistory : nullptr,
                isCsw ? bulk_packet_buffer(packet) : nullptr);
            if (status != XFER_SUCCESS) {
                const uint32_t failedQhElement = s_qh.elementLink;
                const uint32_t failedTdPhysical = ptr32(td);
                const uint32_t failedTdStatus = td->status;
                const uint32_t failedTdToken = td->token;
                const uint32_t failedTdLink = td->link;
                const uint32_t failedTdBuffer = td->buffer;
                const uint16_t failedFrame = uhci_read16(UHCI_FRNUM);
                const uint16_t failedControllerStatus =
                    uhci_read16(UHCI_USBSTS);
                const uint16_t failedControllerCommand =
                    uhci_read16(UHCI_USBCMD);
#if defined(GXOS_DM20_USB_DIAGNOSTICS)
                const uint16_t failedInterruptEnable =
                    uhci_read16(UHCI_USBINTR);
                const uint32_t failedFrameBase =
                    uhci_read32(UHCI_FRBASEADD);
#endif
                const uint16_t failedPort0 = uhci_read16(UHCI_PORTSC1);
                const uint16_t failedPort1 = uhci_read16(UHCI_PORTSC2);
                uint8_t failedBufferPrefix[13] = {};
                for (uint8_t i = 0; i < sizeof(failedBufferPrefix); ++i)
                    failedBufferPrefix[i] = bulk_packet_buffer(packet)[i];
#if defined(GXOS_DM20_USB_DIAGNOSTICS)
                s_lastBulkTransferDiagnostic.actualBytes = transferred;
                s_lastBulkTransferDiagnostic.finalToggle = toggle;
                s_lastBulkTransferDiagnostic.completeFrame = static_cast<uint16_t>(
                    uhci_read16(UHCI_FRNUM) & UHCI_FRAME_MASK);
                if (hasBotContext)
                    record_bot_transition(&botContext, endpointAddr,
                        dirIn ? 0x80u : 0x00u, batchLengths[packet],
                        static_cast<uint8_t>((failedTdToken &
                            arch::amd64::uhci::TD_DATA_TOGGLE) != 0), td);
                if (isCsw && status == XFER_TIMEOUT) {
                    SerialDiagnosticScope diagnosticLine;
                    serial::puts("[USB-FAULT] signature=USB_CSW_TIMEOUT_OBSERVED");
                    serial::puts(" sequence=BOT#");
                    serial::put_hex64(botContext.commandSequence);
                    serial::puts(" opcode=0x");
                    serial::put_hex8(botContext.opcode);
                    serial::puts(" cbw-tag=0x");
                    serial::put_hex32(botContext.cbwTag);
                    serial::puts(" expected-csw-tag=0x");
                    serial::put_hex32(botContext.expectedCswTag);
                    serial::puts(" block-registration=0x");
                    serial::put_hex64(botContext.blockRegistrationId);
                    serial::puts(" incarnation=0x");
                    serial::put_hex64(botContext.deviceIncarnation);
                    serial::puts(" lba=0x");
                    serial::put_hex64(botContext.lba);
                    serial::puts(" block-count=0x");
                    serial::put_hex32(botContext.blockCount);
                    serial::puts(" logical-block-size=0x");
                    serial::put_hex32(botContext.logicalBlockSize);
                    serial::puts(" data-out-expected=0x");
                    serial::put_hex32(botContext.dataOutExpectedBytes);
                    serial::puts(" data-out-actual=0x");
                    serial::put_hex32(botContext.dataOutActualBytes);
                    serial::puts(" data-out-td-count=0x");
                    serial::put_hex32(botContext.dataOutTdCount);
                    serial::puts(" data-out-first-td=0x");
                    serial::put_hex32(botContext.firstDataOutTdPhysical);
                    serial::puts(" data-out-last-td=0x");
                    serial::put_hex32(botContext.lastDataOutTdPhysical);
                    serial::puts(" data-out-toggle-start=0x");
                    serial::put_hex8(botContext.dataOutStartToggle);
                    serial::puts(" data-out-toggle-final=0x");
                    serial::put_hex8(botContext.dataOutFinalToggle);
                    serial::puts(" address=0x");
                    serial::put_hex8(deviceAddr);
                    serial::puts(" endpoint=0x");
                    serial::put_hex8(endpointAddr);
                    serial::puts(" cdb-len=0x");
                    serial::put_hex8(botContext.cdbLength);
                    serial::puts(" direction=0x");
                    serial::put_hex8(botContext.direction);
                    serial::puts(" bot-phase=CSW");
                    serial::puts(" requested=0x");
                    serial::put_hex16(dataLen);
                    serial::puts(" actual-received=0x");
                    serial::put_hex16(transferred);
                    serial::puts(" generation=0x");
                    serial::put_hex64(batchGenerations[packet]);
                    serial::puts(" qh-va=0x");
                    serial::put_hex64(reinterpret_cast<uint64_t>(&s_qh));
                    serial::puts(" qh-pa=0x");
                    serial::put_hex32(ptr32(&s_qh));
                    serial::puts(" td-va=0x");
                    serial::put_hex64(reinterpret_cast<uint64_t>(td));
                    serial::puts(" td-pa=0x");
                    serial::put_hex32(failedTdPhysical);
                    serial::puts(" qh-element=0x");
                    serial::put_hex32(failedQhElement);
                    serial::puts(" qh-state=");
                    serial::puts(qh_element_classification(failedQhElement,
                        failedTdPhysical, failedTdLink));
                    serial::puts(" qh-head=0x");
                    serial::put_hex32(s_qh.headLink);
                    serial::puts(" td-link=0x");
                    serial::put_hex32(failedTdLink);
                    serial::puts(" td-token=0x");
                    serial::put_hex32(failedTdToken);
                    serial::puts(" td-status=0x");
                    serial::put_hex32(failedTdStatus);
                    serial::puts(" td-active-at-deadline=");
                    serial::puts((waitHistory.deadlineTdStatus &
                        UHCI_TD_STATUS_ACTIVE) != 0 ? "yes" : "no");
                    serial::puts(" td-active-after-diagnostic=");
                    serial::puts((failedTdStatus & UHCI_TD_STATUS_ACTIVE) != 0
                        ? "yes" : "no");
                    serial::puts(" td-buffer-pa=0x");
                    serial::put_hex32(failedTdBuffer);
                    serial::puts(" buffer-page-offset=0x");
                    serial::put_hex16(static_cast<uint16_t>(
                        failedTdBuffer & 0x0FFFu));
                    serial::puts(" buffer-crosses-4k=");
                    serial::puts(((failedTdBuffer & 0x0FFFu) +
                        batchLengths[packet] >
                        4096u) ? "yes" : "no");
                    serial::puts(" buffer-64k-offset=0x");
                    serial::put_hex16(static_cast<uint16_t>(
                        failedTdBuffer & 0xFFFFu));
                    serial::puts(" buffer-crosses-64k=");
                    serial::puts(((failedTdBuffer & 0xFFFFu) +
                        batchLengths[packet] > 65536u) ? "yes" : "no");
                    serial::puts(" dma-buffer-va=0x");
                    serial::put_hex64(reinterpret_cast<uint64_t>(
                        bulk_packet_buffer(packet)));
                    serial::puts(" dma-buffer-pa=0x");
                    serial::put_hex32(ptr32(bulk_packet_buffer(packet)));
                    serial::puts(" td-max-encoded=0x");
                    serial::put_hex16(static_cast<uint16_t>(
                        (failedTdToken >> 21) & 0x7FFu));
                    serial::puts(" td-max-decoded=0x");
                    serial::put_hex16(arch::amd64::uhci::decode_max_length(
                        failedTdToken));
                    serial::puts(" actual-raw=0x");
                    serial::put_hex16(static_cast<uint16_t>(
                        failedTdStatus & arch::amd64::uhci::TD_ACTUAL_LENGTH_MASK));
                    serial::puts(" actual-decoded=0x");
                    serial::put_hex16(arch::amd64::uhci::decode_actual_length(
                        failedTdStatus));
                    serial::puts(" short-packet-detect=");
                    serial::puts((failedTdStatus &
                        arch::amd64::uhci::TD_SHORT_PACKET_DETECT) != 0
                            ? "yes" : "no");
                    serial::puts(" expected-toggle=0x");
                    serial::put_hex8(initialToggle);
                    serial::puts(" expected-csw-toggle=0x");
                    serial::put_hex8(botContext.expectedCswToggle);
                    serial::puts(" td-toggle=0x");
                    serial::put_hex8(static_cast<uint8_t>(
                        (failedTdToken & arch::amd64::uhci::TD_DATA_TOGGLE) != 0));
                    serial::puts(" software-toggle=0x");
                    serial::put_hex8(s_dataToggle[deviceAddr][slot]);
                    serial::puts(" software-toggle-advanced=");
                    serial::puts(s_dataToggle[deviceAddr][slot] != initialToggle
                        ? "yes" : "no");
                    serial::puts(" frnum-submit=0x");
                    serial::put_hex16(batchSubmitFrame);
                    serial::puts(" frnum-wait-start=0x");
                    serial::put_hex16(waitHistory.submitFrame);
                    serial::puts(" frnum-timeout=0x");
                    serial::put_hex16(waitHistory.timeoutFrame);
                    serial::puts(" csw-submit-frame=0x");
                    serial::put_hex16(botContext.cswSubmitFrame);
                    serial::puts(" deadline-frnum=0x");
                    serial::put_hex16(waitHistory.deadlineFrame);
                    serial::puts(" deadline-qh-element=0x");
                    serial::put_hex32(waitHistory.deadlineQhElement);
                    serial::puts(" deadline-td-status=0x");
                    serial::put_hex32(waitHistory.deadlineTdStatus);
                    serial::puts(" deadline-td-link=0x");
                    serial::put_hex32(waitHistory.deadlineTdLink);
                    serial::puts(" deadline-td-token=0x");
                    serial::put_hex32(waitHistory.deadlineTdToken);
                    serial::puts(" deadline-qh-state=");
                    serial::puts(qh_element_classification(
                        waitHistory.deadlineQhElement, failedTdPhysical,
                        waitHistory.deadlineTdLink));
                    serial::puts(" deadline-usbsts=0x");
                    serial::put_hex16(waitHistory.deadlineUsbStatus);
                    serial::puts(" deadline-usbcmd=0x");
                    serial::put_hex16(waitHistory.deadlineUsbCommand);
                    serial::puts(" deadline-port0=0x");
                    serial::put_hex16(waitHistory.deadlinePort0);
                    serial::puts(" deadline-port1=0x");
                    serial::put_hex16(waitHistory.deadlinePort1);
                    serial::puts(" frnum-diagnostic-end=0x");
                    serial::put_hex16(waitHistory.diagnosticEndFrame);
                    serial::puts(" diagnostic-extension-frames=0x");
                    serial::put_hex32(
                        waitHistory.diagnosticExtendedFrames);
                    serial::puts(" diagnostic-late-completion=");
                    serial::puts(waitHistory.diagnosticLateCompletion
                        ? "yes" : "no");
                    serial::puts(" diagnostic-final-td-status=0x");
                    serial::put_hex32(waitHistory.diagnosticFinalTdStatus);
                    serial::puts(" csw-expected-length=0x");
                    serial::put_hex16(dataLen);
                    serial::puts(" frame-progress=0x");
                    serial::put_hex16(arch::amd64::uhci::elapsed_frames(
                        waitHistory.submitFrame, waitHistory.timeoutFrame));
                    serial::puts(" timeout-frames=0x");
                    serial::put_hex32(UHCI_BULK_TIMEOUT_FRAMES);
                    serial::puts(" usbsts=0x");
                    serial::put_hex16(failedControllerStatus);
                    serial::puts(" controller-halted=");
                    serial::puts((failedControllerStatus & UHCI_STS_HALTED)
                        != 0 ? "yes" : "no");
                    serial::puts(" controller-error=");
                    serial::puts((failedControllerStatus &
                        (UHCI_STS_HOST_SYSTEM_ERROR |
                         UHCI_STS_HOST_PROCESS_ERROR)) != 0 ? "yes" : "no");
                    serial::puts(" usbcmd=0x");
                    serial::put_hex16(failedControllerCommand);
                    serial::puts(" usbintr=0x");
                    serial::put_hex16(failedInterruptEnable);
                    serial::puts(" sofmod=0x");
                    serial::put_hex16(uhci_read16(UHCI_SOFMOD));
                    serial::puts(" frbaseadd=0x");
                    serial::put_hex32(failedFrameBase);
                    serial::puts(" io-base=0x");
                    serial::put_hex16(s_ioBase);
                    serial::puts(" pci-bdf=0x");
                    serial::put_hex32((static_cast<uint32_t>(s_controllerBus) << 16) |
                        (static_cast<uint32_t>(s_controllerDevice) << 8) |
                        s_controllerFunction);
                    serial::puts(" pci-command-status=0x");
                    serial::put_hex32(pci_read32(s_controllerBus,
                        s_controllerDevice, s_controllerFunction, 0x04));
                    serial::puts(" pci-bar4=0x");
                    serial::put_hex32(pci_read32(s_controllerBus,
                        s_controllerDevice, s_controllerFunction, 0x20));
                    serial::puts(" qh-page-offset=0x");
                    serial::put_hex16(static_cast<uint16_t>(
                        ptr32(&s_qh) & 0x0FFFu));
                    serial::puts(" td-page-offset=0x");
                    serial::put_hex16(static_cast<uint16_t>(
                        failedTdPhysical & 0x0FFFu));
                    serial::puts(" qh-td-same-page=");
                    serial::puts(((ptr32(&s_qh) >> 12) ==
                        (failedTdPhysical >> 12)) ? "yes" : "no");
                    serial::puts(" td-crosses-4k=");
                    serial::puts(((failedTdPhysical & 0x0FFFu) +
                        sizeof(UHCI_TD) > 4096u) ? "yes" : "no");
                    serial::puts(" port0=0x");
                    serial::put_hex16(failedPort0);
                    serial::puts(" port0-connected=");
                    serial::puts((failedPort0 & UHCI_PORT_CONNECTED) != 0
                        ? "yes" : "no");
                    serial::puts(" port0-change-latch=");
                    serial::puts((failedPort0 & UHCI_PORT_CONNECT_CHG) != 0
                        ? "yes" : "no");
                    serial::puts(" port1=0x");
                    serial::put_hex16(failedPort1);
                    serial::puts(" port1-connected=");
                    serial::puts((failedPort1 & UHCI_PORT_CONNECTED) != 0
                        ? "yes" : "no");
                    serial::puts(" port1-change-latch=");
                    serial::puts((failedPort1 & UHCI_PORT_CONNECT_CHG) != 0
                        ? "yes" : "no");
                    serial::puts(" qh-ring=");
                    for (uint8_t i = 0; i < waitHistory.qhElements.count; ++i) {
                        if (i) serial::putc(',');
                        serial::put_hex32(arch::amd64::uhci::history_value(
                            waitHistory.qhElements, i));
                    }
                    serial::puts(" td-status-ring=");
                    for (uint8_t i = 0; i < waitHistory.tdStatuses.count; ++i) {
                        if (i) serial::putc(',');
                        serial::put_hex32(arch::amd64::uhci::history_value(
                            waitHistory.tdStatuses, i));
                    }
                    serial::puts(" dma-buffer-class=");
                    serial::puts(csw_buffer_class_name(
                        arch::amd64::uhci::classify_csw_buffer(
                            failedBufferPrefix, 13u,
                            arch::amd64::uhci::decode_actual_length(
                                failedTdStatus),
                            arch::amd64::uhci::CSW_DMA_SENTINEL,
                            botContext.expectedCswTag)));
                    serial::puts(" caller-buffer-class=");
                    serial::puts(csw_buffer_class_name(
                        arch::amd64::uhci::classify_csw_buffer(
                            p, 13u, transferred,
                            arch::amd64::uhci::CSW_DMA_SENTINEL,
                            botContext.expectedCswTag)));
                    serial::puts(" dma-csw=");
                    for (uint8_t i = 0; i < sizeof(failedBufferPrefix); ++i)
                        serial::put_hex8(failedBufferPrefix[i]);
                    serial::puts(" deadline-csw=");
                    for (uint8_t i = 0; i <
                         sizeof(waitHistory.deadlineBuffer); ++i)
                        serial::put_hex8(waitHistory.deadlineBuffer[i]);
                    serial::puts(" guest-classification=");
                    serial::puts(waitHistory.diagnosticLateCompletion
                        ? "LATE_COMPLETION_AFTER_DEADLINE"
                        : guest_timeout_classification(
                            failedTdStatus, failedQhElement,
                            failedTdPhysical, failedTdLink,
                            failedControllerStatus));
                    serial::puts(" trace-td-physical=0x");
                    serial::put_hex32(failedTdPhysical);
                    serial::putc('\n');
                }
#endif
                s_qh.elementLink = 0x01;
                dma_compiler_barrier();
                if (bytesTransferred) *bytesTransferred = transferred;
                serial::puts("[USB-UHCI] bulk-transfer-failed addr=");
                serial::put_hex8(deviceAddr);
                serial::puts(" endpoint=");
                serial::put_hex8(endpointAddr);
                serial::puts(" status=");
                serial::put_hex8(static_cast<uint8_t>(status));
                serial::puts(" requested=");
                serial::put_hex16(dataLen);
                serial::puts(" transferred=");
                serial::put_hex16(transferred);
                serial::puts(" batch-packet=");
                serial::put_hex8(packet);
                serial::puts(" toggle-start=");
                serial::put_hex8(initialToggle);
                serial::puts(" toggle-next=");
                serial::put_hex8(toggle);
                serial::puts(" hw=");
                serial::put_hex32(failedTdStatus);
                serial::puts(" qh-va=0x");
                serial::put_hex64(reinterpret_cast<uint64_t>(&s_qh));
                serial::puts(" qh-pa=0x");
                serial::put_hex32(ptr32(&s_qh));
                serial::puts(" qh-head=0x");
                serial::put_hex32(s_qh.headLink);
                serial::puts(" qh-element=0x");
                serial::put_hex32(failedQhElement);
                serial::puts(" td-va=0x");
                serial::put_hex64(reinterpret_cast<uint64_t>(td));
                serial::puts(" td-pa=0x");
                serial::put_hex32(failedTdPhysical);
                serial::puts(" td-token=0x");
                serial::put_hex32(failedTdToken);
                serial::puts(" td-buffer-pa=0x");
                serial::put_hex32(failedTdBuffer);
                serial::puts(" dma-buffer-va=0x");
                serial::put_hex64(reinterpret_cast<uint64_t>(
                    bulk_packet_buffer(packet)));
                serial::puts(" dma-buffer-pa=0x");
                serial::put_hex32(ptr32(bulk_packet_buffer(packet)));
                serial::puts(" max-packet=0x");
                serial::put_hex16(maxPacket);
                serial::puts(" actual=0x");
                serial::put_hex16(arch::amd64::uhci::decode_actual_length(
                    failedTdStatus));
                serial::puts(" timeout-frames=0x");
                serial::put_hex32(UHCI_BULK_TIMEOUT_FRAMES);
                serial::puts(" frnum=0x");
                serial::put_hex16(failedFrame);
                serial::puts(" usbsts=0x");
                serial::put_hex16(failedControllerStatus);
                serial::puts(" usbcmd=0x");
                serial::put_hex16(failedControllerCommand);
                serial::puts(" port0=0x");
                serial::put_hex16(failedPort0);
                serial::puts(" port1=0x");
                serial::put_hex16(failedPort1);
                serial::puts(" dma-first13=");
                for (uint8_t i = 0; i < 13; ++i)
                    serial::put_hex8(failedBufferPrefix[i]);
                serial::putc('\n');
                return status;
            }
            dma_compiler_barrier();

            const uint16_t actual =
                arch::amd64::uhci::decode_actual_length(td->status);
            uint32_t accumulatedBytes = 0;
            if (!usb::accumulate_completed_packet_bytes(transferred,
                    batchLengths[packet], actual, accumulatedBytes)) {
                s_qh.elementLink = 0x01;
                if (bytesTransferred) *bytesTransferred = transferred;
                return XFER_DATA_OVERRUN;
            }
            if (dirIn) {
                for (uint16_t i = 0; i < actual; ++i)
                    p[transferred + i] = bulk_packet_buffer(packet)[i];
            }
            transferred = static_cast<uint16_t>(accumulatedBytes);
            remaining = static_cast<uint16_t>(remaining - actual);
            toggle = usb::toggle_after_completed_packets(toggle, 1u);
            s_dataToggle[deviceAddr][slot] = toggle;
#if defined(GXOS_DM20_USB_DIAGNOSTICS)
            s_lastBulkTransferDiagnostic.actualBytes = transferred;
            s_lastBulkTransferDiagnostic.finalToggle = toggle;
            s_lastBulkTransferDiagnostic.completeFrame = static_cast<uint16_t>(
                uhci_read16(UHCI_FRNUM) & UHCI_FRAME_MASK);
            if (hasBotContext)
                record_bot_transition(&botContext, endpointAddr,
                    dirIn ? 0x80u : 0x00u, batchLengths[packet],
                    static_cast<uint8_t>((td->token &
                        arch::amd64::uhci::TD_DATA_TOGGLE) != 0), td);
#endif
            if (actual < batchLengths[packet]) {
                shortPacket = true;
#if defined(GXOS_DM20_USB_DIAGNOSTICS)
                s_lastBulkTransferDiagnostic.shortPacket = true;
#endif
                completedPacketCount = static_cast<uint8_t>(packet + 1u);
                break;
            }
            completedPacketCount = static_cast<uint8_t>(packet + 1u);
        }

#if defined(GXOS_DM20_USB_DIAGNOSTICS)
        if (isCsw && completedPacketCount != 0) {
            const uint8_t finalPacket = static_cast<uint8_t>(
                completedPacketCount - 1u);
            finalCswTdStatus = s_tds[finalPacket].status;
            finalCswTdPhysical = ptr32(&s_tds[finalPacket]);
            finalCswBufferPhysical = ptr32(bulk_packet_buffer(finalPacket));
            finalCswGeneration = batchGenerations[finalPacket];
            finalCswTdLength = batchLengths[finalPacket];
        }
#endif
        dma_compiler_barrier();
        s_qh.elementLink = 0x01;
        dma_compiler_barrier();
        if (shortPacket) break;
    }

#if defined(GXOS_DM20_USB_DIAGNOSTICS)
    if (isCsw && finalCswTdPhysical != 0) {
        SerialDiagnosticScope diagnosticLine;
        serial::puts("[USB-UHCI] csw-complete sequence=BOT#");
        serial::put_hex64(botContext.commandSequence);
        serial::puts(" opcode=0x");
        serial::put_hex8(botContext.opcode);
        serial::puts(" cbw-tag=0x");
        serial::put_hex32(botContext.cbwTag);
        serial::puts(" expected-csw-tag=0x");
        serial::put_hex32(botContext.expectedCswTag);
        serial::puts(" incarnation=0x");
        serial::put_hex64(botContext.deviceIncarnation);
        serial::puts(" cdb-len=0x");
        serial::put_hex8(botContext.cdbLength);
        serial::puts(" direction=0x");
        serial::put_hex8(botContext.direction);
        serial::puts(" requested=0x");
        serial::put_hex16(dataLen);
        serial::puts(" generation=0x");
        serial::put_hex64(finalCswGeneration);
        serial::puts(" qh-pa=0x");
        serial::put_hex32(ptr32(&s_qh));
        serial::puts(" td-pa=0x");
        serial::put_hex32(finalCswTdPhysical);
        serial::puts(" buffer-pa=0x");
        serial::put_hex32(finalCswBufferPhysical);
        serial::puts(" buffer-page-offset=0x");
        serial::put_hex16(static_cast<uint16_t>(
            finalCswBufferPhysical & 0x0FFFu));
        serial::puts(" buffer-crosses-4k=");
        serial::puts(((finalCswBufferPhysical & 0x0FFFu) +
            finalCswTdLength > 4096u) ? "yes" : "no");
        serial::puts(" buffer-64k-offset=0x");
        serial::put_hex16(static_cast<uint16_t>(
            finalCswBufferPhysical & 0xFFFFu));
        serial::puts(" buffer-crosses-64k=");
        serial::puts(((finalCswBufferPhysical & 0xFFFFu) +
            finalCswTdLength > 65536u) ? "yes" : "no");
        serial::puts(" qh-page-offset=0x");
        serial::put_hex16(static_cast<uint16_t>(ptr32(&s_qh) & 0x0FFFu));
        serial::puts(" td-page-offset=0x");
        serial::put_hex16(static_cast<uint16_t>(finalCswTdPhysical & 0x0FFFu));
        serial::puts(" qh-td-same-page=");
        serial::puts(((ptr32(&s_qh) >> 12) ==
            (finalCswTdPhysical >> 12)) ? "yes" : "no");
        serial::puts(" td-crosses-4k=");
        serial::puts(((finalCswTdPhysical & 0x0FFFu) + sizeof(UHCI_TD) >
            4096u) ? "yes" : "no");
        serial::puts(" td-status=0x");
        serial::put_hex32(finalCswTdStatus);
        serial::puts(" frnum-submit=0x");
        serial::put_hex16(s_lastBulkTransferDiagnostic.startFrame);
        serial::puts(" frnum-complete=0x");
        serial::put_hex16(s_lastBulkTransferDiagnostic.completeFrame);
        serial::puts(" elapsed-frames=0x");
        serial::put_hex16(arch::amd64::uhci::elapsed_frames(
            s_lastBulkTransferDiagnostic.startFrame,
            s_lastBulkTransferDiagnostic.completeFrame));
        serial::puts(" actual-received=0x");
        serial::put_hex16(transferred);
        serial::puts(" actual-last-td=0x");
        serial::put_hex16(arch::amd64::uhci::decode_actual_length(
            finalCswTdStatus));
        serial::puts(" short-packet=");
        serial::puts(arch::amd64::uhci::short_packet(
            finalCswTdStatus, transferred, dataLen) ? "yes" : "no");
        serial::puts(" toggle-start=0x");
        serial::put_hex8(initialToggle);
        serial::puts(" toggle-final=0x");
        serial::put_hex8(toggle);
        serial::puts(" software-toggle-final=0x");
        serial::put_hex8(s_dataToggle[deviceAddr][slot]);
        serial::puts(" caller-csw=");
        for (uint8_t i = 0; i < 13u; ++i)
            serial::put_hex8(p[i]);
        serial::puts(" class=");
        serial::puts(csw_buffer_class_name(
            arch::amd64::uhci::classify_csw_buffer(
                p, 13u, transferred,
                arch::amd64::uhci::CSW_DMA_SENTINEL,
                botContext.expectedCswTag)));
        serial::putc('\n');
    }
#endif

    if (bytesTransferred) *bytesTransferred = transferred;
    return XFER_SUCCESS;
}

bool get_last_bulk_transfer_diagnostic(
    BulkTransferDiagnostic* diagnostic)
{
    if (!diagnostic) return false;
#if defined(GXOS_DM20_USB_DIAGNOSTICS)
    *diagnostic = s_lastBulkTransferDiagnostic;
    return true;
#else
    return false;
#endif
}

bool get_bulk_endpoint_toggle(uint8_t deviceAddr, uint8_t endpointAddr,
                              uint8_t* toggle)
{
    const uint8_t endpoint = endpointAddr & 0x0Fu;
    if (!toggle || deviceAddr >= 128u || endpoint >= usb::MAX_ENDPOINTS)
        return false;
    const uint8_t slot = static_cast<uint8_t>(endpoint * 2u +
        ((endpointAddr & 0x80u) ? 1u : 0u));
    *toggle = s_dataToggle[deviceAddr][slot];
    return true;
}

void dump_bot_diagnostic_ring()
{
#if defined(GXOS_DM20_USB_DIAGNOSTICS)
    emit_bot_diagnostic_ring();
#endif
}

TransferStatus interrupt_transfer(uint8_t deviceAddr,
                                  uint8_t endpointAddr,
                                  void* data,
                                  uint16_t dataLen,
                                  uint16_t* bytesTransferred)
{
    return bulk_transfer(deviceAddr, endpointAddr, data,
                         dataLen, bytesTransferred);
}

} // namespace hci
} // namespace usb
} // namespace kernel

namespace kernel {
namespace arch {
namespace amd64 {
namespace usb_hci {

bool init()         { return kernel::usb::hci::init(); }
bool is_available() { return kernel::usb::hci::is_available(); }

} // namespace usb_hci
} // namespace amd64
} // namespace arch
} // namespace kernel
