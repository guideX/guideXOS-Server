//
// xHCI Controller Bring-up — Implementation
//
// Bounded xHCI controller bring-up following the xHCI specification
// revision 1.1.  This implementation covers:
//   - PCI/BAR validation
//   - BIOS/OS ownership handoff
//   - Safe halt/reset/start state machine
//   - DMA/controller structures (DCBAA, command ring, event ring)
//   - Command ring foundation
//   - Event ring/interrupter (polling mode)
//   - Root port enumeration/status
//   - Port status change events
//
// INPUT2 does NOT implement full USB enumeration, device addressing,
// endpoint configuration, or HID report delivery.
//
// Copyright (c) 2026 guideXOS Server
//

#include "include/kernel/xhci.h"
#include "include/kernel/arch.h"
#include "include/kernel/modern_input_diagnostics.h"
#include "include/kernel/usb_hid_transport.h"
#include "include/kernel/mmio.h"
#include "include/kernel/serial_debug.h"
#include "include/kernel/dma_memory.h"
#include "include/kernel/intel_vtd.h"
#include "include/kernel/pit.h"

namespace kernel {
namespace usb {
namespace xhci {
namespace controller {

extern "C" char __kernel_start[];
extern "C" char __kernel_end[];

namespace {

#if ARCH_HAS_PORT_IO

// ================================================================
// PCI configuration space access
// ================================================================

static const uint16_t PCI_CONFIG_ADDR = 0x0CF8;
static const uint16_t PCI_CONFIG_DATA = 0x0CFC;

static uint32_t pci_read32(uint8_t bus, uint8_t dev, uint8_t func,
                           uint8_t offset)
{
    const uint32_t address = 0x80000000u |
                             (static_cast<uint32_t>(bus)  << 16) |
                             (static_cast<uint32_t>(dev)  << 11) |
                             (static_cast<uint32_t>(func) << 8)  |
                             (offset & 0xFCu);
    kernel::arch::outl(PCI_CONFIG_ADDR, address);
    return kernel::arch::inl(PCI_CONFIG_DATA);
}

static uint16_t pci_read16(uint8_t bus, uint8_t dev, uint8_t func,
                           uint8_t offset)
{
    const uint32_t address = 0x80000000u |
                             (static_cast<uint32_t>(bus)  << 16) |
                             (static_cast<uint32_t>(dev)  << 11) |
                             (static_cast<uint32_t>(func) << 8)  |
                             (offset & 0xFCu);
    kernel::arch::outl(PCI_CONFIG_ADDR, address);
    return kernel::arch::inw(static_cast<uint16_t>(PCI_CONFIG_DATA + (offset & 0x02u)));
}

static void pci_write32(uint8_t bus, uint8_t dev, uint8_t func,
                        uint8_t offset, uint32_t value)
{
    const uint32_t address = 0x80000000u |
                             (static_cast<uint32_t>(bus)  << 16) |
                             (static_cast<uint32_t>(dev)  << 11) |
                             (static_cast<uint32_t>(func) << 8)  |
                             (offset & 0xFCu);
    kernel::arch::outl(PCI_CONFIG_ADDR, address);
    kernel::arch::outl(PCI_CONFIG_DATA, value);
}

static void pci_write16(uint8_t bus, uint8_t dev, uint8_t func,
                        uint8_t offset, uint16_t value)
{
    const uint32_t address = 0x80000000u |
                             (static_cast<uint32_t>(bus)  << 16) |
                             (static_cast<uint32_t>(dev)  << 11) |
                             (static_cast<uint32_t>(func) << 8)  |
                             (offset & 0xFCu);
    kernel::arch::outl(PCI_CONFIG_ADDR, address);
    kernel::arch::outw(static_cast<uint16_t>(PCI_CONFIG_DATA + (offset & 0x02u)), value);
}

// ================================================================
// Serial helpers
// ================================================================

static void serial_u32_dec(uint32_t value)
{
    char tmp[10];
    uint32_t n = 0u;
    if (value == 0u) {
        kernel::serial::putc('0');
        return;
    }
    while (value > 0u) {
        tmp[n++] = static_cast<char>('0' + (value % 10u));
        value /= 10u;
    }
    while (n > 0u) {
        kernel::serial::putc(tmp[--n]);
    }
}

static void serial_hex_n(uint32_t value, uint32_t digits)
{
    const char* hex = "0123456789abcdef";
    for (uint32_t i = 0u; i < digits; ++i) {
        const uint32_t shift = (digits - 1u - i) * 4u;
        kernel::serial::putc(hex[(value >> shift) & 0xFu]);
    }
}

static void serial_puts(const char* s)
{
    kernel::serial::puts(s);
}

// ================================================================
// Internal state
// ================================================================

static bool s_initialized = false;
static bool s_initializationAttempted = false;
static bool s_running = false;
static XhciControllerState s_state = XhciControllerState::Idle;
static XhciOwnershipState s_ownership = XhciOwnershipState::Unknown;
static uint64_t s_mmioPhysicalBase = 0;
static uint64_t s_mmioBase = 0; // Verified kernel virtual mapping.
static uint64_t s_mmioMappedSpan = 0u;
static uint32_t s_pciBar0 = 0u;
static uint32_t s_pciBar1 = 0u;
static uint16_t s_pciCommand = 0u;
static uint8_t s_bus = 0;
static uint8_t s_dev = 0;
static uint8_t s_func = 0;
static int32_t s_diagnosticControllerIndex = -1;
static bool s_dmaReady = false;
static bool s_dmaAuthorized = false;
static bool s_dmaWorkspaceQualified = false;
static bool s_dmaProtectionQualified = false;
static bool s_dmaWorkspaceExclusive = false;
static bool s_bmeEnabledOnEntry = false;
static bool s_haltObservedWithinBound = false;
static bool s_controllerResetCompleted = false;
static uint8_t s_selectedPort = 0u;
static XhciCapabilities s_caps = {};
static uint8_t s_portCount = 0;
static bool s_acpiDmaRemappingScanValid = false;
static bool s_acpiDmaRemappingTablePresent = false;
static dma_memory::MemoryMapView s_uefiMemoryMap = {};

// DMA structures (statically allocated for INPUT2)
static const uint32_t COMMAND_RING_SIZE = 64;
static const uint32_t EVENT_RING_SIZE = 64;
static const uint32_t ERST_ENTRIES = 1;

alignas(64) static XhciTrb s_commandRing[COMMAND_RING_SIZE];
alignas(64) static XhciEventTrb s_eventRing[EVENT_RING_SIZE];
alignas(64) static XhciErstEntry s_erst[ERST_ENTRIES];
alignas(64) static uint64_t s_dcbaa[256];

static const uint32_t MAX_CONTEXT_SIZE   = 64;
static const uint32_t INPUT_CTX_SIZE     = 33 * MAX_CONTEXT_SIZE;
static const uint32_t DEVICE_CTX_SIZE    = 32 * MAX_CONTEXT_SIZE;
static const uint32_t EP0_RING_SIZE      = 8;
static const uint32_t CONTROL_BUF_SIZE   = 256;
static const uint32_t HID_RING_SIZE      = 8;
static const uint32_t HID_REPORT_BUF_SIZE = 64;

alignas(64) static uint8_t  s_inputCtx[INPUT_CTX_SIZE];
alignas(64) static uint8_t  s_deviceCtx[DEVICE_CTX_SIZE];
alignas(64) static XhciTrb  s_ep0Ring[EP0_RING_SIZE];
alignas(64) static uint8_t  s_controlBuf[CONTROL_BUF_SIZE];
alignas(64) static XhciTrb  s_hidRing[HID_RING_SIZE];
alignas(64) static uint8_t  s_hidReportBuf[HID_REPORT_BUF_SIZE];

struct XhciDmaAddresses {
    uint64_t commandRing;
    uint64_t eventRing;
    uint64_t erst;
    uint64_t dcbaa;
    uint64_t inputCtx;
    uint64_t deviceCtx;
    uint64_t ep0Ring;
    uint64_t controlBuf;
    uint64_t hidRing;
    uint64_t hidReportBuf;
    uint64_t scratchpadArray;
    uint64_t dcbaaScratchpadEntry;
};

static XhciDmaAddresses s_dmaAddresses = {};
static uint32_t s_scratchpadPageSize = 0u;
static uint32_t s_scratchpadCount = 0u;
static uint64_t s_scratchpadBufferAddresses[XHCI_MAX_DMA_SCRATCHPAD_BUFFERS] = {};
alignas(64) static uint64_t s_scratchpadArray[XHCI_MAX_DMA_SCRATCHPAD_BUFFERS] = {};
// Physical alignment is derived from the verified DMA base at runtime; the
// extra page of capacity supplies the maximum alignment padding.
static uint8_t s_scratchpadStorage[XHCI_DMA_SCRATCHPAD_STORAGE_SIZE] = {};

static uint32_t s_commandRingIndex = 0;
static uint32_t s_commandRingCycle = 1;
static bool s_commandRingPoisoned = false;
static uint32_t s_eventRingIndex = 0;
static uint32_t s_eventRingCycle = 1;
static XhciTransferRingState s_hidRingState = {};
static bool s_hidEndpointConfigured = false;
static bool s_hidKeyboardReady = false;
static bool s_hidReportsStarted = false;
static bool s_hidReportOutstanding = false;
static bool s_hidReportRearmDeferred = false;
static bool s_hidTransportFailed = false;
static uint8_t s_hidInvalidReportStreak = 0u;
static uint8_t s_hidSlotId = 0u;
static uint8_t s_hidUsbAddress = 0u;
static uint8_t s_hidInterfaceNumber = 0u;
static uint8_t s_hidEndpointId = 0u;
static uint8_t s_hidEndpointAddress = 0u;
static uint8_t s_hidLastReport[8] = {};
static bool s_hidLastReportValid = false;
static uint32_t s_hidReportCount = 0u;
static uint32_t s_hidPressCount = 0u;
static uint32_t s_hidReleaseCount = 0u;
static uint32_t s_hidOutstandingIndex = 0u;
static uint16_t s_hidMaxPacketSize = 0u;
static uint8_t s_hidInterval = 0u;

// ================================================================
// MMIO access helpers
// ================================================================

static volatile uint32_t* mmio_op(uint32_t offset)
{
    return reinterpret_cast<volatile uint32_t*>(
        static_cast<uintptr_t>(s_mmioBase + s_caps.opBase + offset));
}

static volatile uint32_t* mmio_rt(uint32_t offset)
{
    return reinterpret_cast<volatile uint32_t*>(
        static_cast<uintptr_t>(s_mmioBase + s_caps.rtBase + offset));
}

static volatile uint32_t* mmio_port(uint32_t portIndex, uint32_t offset)
{
    return reinterpret_cast<volatile uint32_t*>(
        static_cast<uintptr_t>(s_mmioBase + s_caps.opBase + 0x400 +
                               (portIndex - 1) * 0x10 + offset));
}

static uint32_t op_read32(uint32_t offset)
{
    return *mmio_op(offset);
}

static void op_write32(uint32_t offset, uint32_t value)
{
    *mmio_op(offset) = value;
}

static uint32_t rt_read32(uint32_t offset)
{
    return *mmio_rt(offset);
}

static void rt_write32(uint32_t offset, uint32_t value)
{
    *mmio_rt(offset) = value;
}

static uint32_t port_read32(uint32_t portIndex, uint32_t offset)
{
    return *mmio_port(portIndex, offset);
}

static void port_write32(uint32_t portIndex, uint32_t offset, uint32_t value)
{
    *mmio_port(portIndex, offset) = value;
}

static void dma_write_barrier()
{
    asm volatile("sfence" ::: "memory");
}

static void mmio_write_barrier()
{
    // Serialize the split DWORD writes and ensure prior DMA-memory stores are
    // visible before a register write publishes their physical addresses.
    asm volatile("mfence" ::: "memory");
}

static void dma_read_barrier()
{
    asm volatile("lfence" ::: "memory");
}

static bool append_dma_range(dma_memory::PhysicalRange* ranges,
                             uint32_t capacity, uint32_t* count,
                             uint64_t base, uint64_t length)
{
    if (ranges == nullptr || count == nullptr || *count >= capacity ||
        length == 0u || base > UINT64_MAX - length) return false;
    ranges[*count].base = base;
    ranges[*count].length = length;
    ++(*count);
    return true;
}

// ================================================================
// DMA address translation (Section 12)
//
// The kernel links at 0x100000 but the bootloader may load it at an
// arbitrary physical base (BootInfo.KernelPhysicalBase).  Device-visible
// DMA addresses are base + (virt - 0x100000).  On Multiboot the load base
// equals the link base, so the identity default (0x100000) is correct.
// ================================================================

static uint64_t s_kernelPhysicalBase = 0x100000ULL;
static bool s_kernelPhysicalBaseValid = true; // Multiboot loads this image at its link base.

static bool dma_region_address(const void* pointer, uint32_t size,
                               uint32_t alignment, uint64_t* physicalOut)
{
    if (!s_kernelPhysicalBaseValid || pointer == nullptr) return false;
    return translate_kernel_dma_address(
        static_cast<uint64_t>(reinterpret_cast<uintptr_t>(pointer)),
        static_cast<uint64_t>(reinterpret_cast<uintptr_t>(__kernel_start)),
        static_cast<uint64_t>(reinterpret_cast<uintptr_t>(__kernel_end)),
        s_kernelPhysicalBase, size, alignment, s_caps.ac64, physicalOut);
}

static bool dma_region_physical_alignment(const void* pointer, uint32_t size,
                                          uint32_t physicalAlignment,
                                          uint64_t* physicalOut)
{
    if (!dma_region_address(pointer, size, 1u, physicalOut) ||
        physicalAlignment == 0u ||
        (physicalAlignment & (physicalAlignment - 1u)) != 0u ||
        (*physicalOut & (static_cast<uint64_t>(physicalAlignment) - 1u)) != 0u) {
        return false;
    }
    return true;
}

static void diagnostic_stage(modern_input_diagnostics::Stage stage,
                             modern_input_diagnostics::Status status,
                             uint32_t errorCode = 0u,
                             bool hasErrorCode = false,
                             uint32_t controllerStatus = 0u,
                             bool hasControllerStatus = false,
                             uint8_t slotId = 0u, uint8_t portId = 0u,
                             uint8_t endpointId = 0u,
                             uint8_t completionCode = 0u,
                             bool hasCompletionCode = false,
                             const char* detail = nullptr)
{
    modern_input_diagnostics::record_stage(
        s_diagnosticControllerIndex, stage, status, errorCode, hasErrorCode,
        controllerStatus, hasControllerStatus, slotId, portId, endpointId,
        completionCode, hasCompletionCode, detail);
    if (stage == modern_input_diagnostics::Stage::DmaPrerequisites) {
        const bool directDmaVerified = status == modern_input_diagnostics::Status::Pass;
        modern_input_diagnostics::record_dma_safety(
            directDmaVerified
                ? (detail != nullptr && detail[0] != '\0'
                    ? detail : "DMA_VERIFIED_DIRECT_PHYSICAL")
                : (detail != nullptr && detail[0] != '\0'
                    ? detail : "DEVICE_DMA_MAPPING_NOT_ESTABLISHED"),
            directDmaVerified);
    }
}

static const char* dma_translation_block_reason()
{
    if (!s_acpiDmaRemappingScanValid) return "ACPI_REMAP_SCAN_UNKNOWN";
    if (!s_acpiDmaRemappingTablePresent) return "DEVICE_ADDRESS_TRANSLATION_UNVERIFIED";
    modern_input_diagnostics::Snapshot snapshot = {};
    modern_input_diagnostics::copy_snapshot(&snapshot);
    if (s_diagnosticControllerIndex < 0 ||
        static_cast<uint32_t>(s_diagnosticControllerIndex) >= snapshot.storedControllerCount) {
        return "DEVICE_ROUTING_UNRESOLVED";
    }
    const modern_input_diagnostics::ControllerSnapshot& controller =
        snapshot.controllers[static_cast<uint32_t>(s_diagnosticControllerIndex)];
    if (modern_input_diagnostics::intel_dmar_applies_to_platform(
            snapshot.platform, snapshot.dmarTablePresent,
            snapshot.ivrsTableCount != 0u)) {
        if (!snapshot.dmarScanValid) return "ACPI_DMAR_SCAN_UNKNOWN";
        if (snapshot.dmarTableCount == 0u) return "ACPI_DMAR_NOT_PRESENT";
        if (snapshot.dmarStatus == intel_dmar::ParseStatus::Malformed ||
            snapshot.dmarStatus == intel_dmar::ParseStatus::CapacityExceeded ||
            snapshot.dmarStatus == intel_dmar::ParseStatus::UnsupportedRevision ||
            snapshot.dmarStatus == intel_dmar::ParseStatus::AmbiguousTables) {
            return "DMAR_PRESENT_UNPARSED";
        }
        if (snapshot.dmarStatus == intel_dmar::ParseStatus::ValidWithUnsupported) {
            return "DMAR_TOPOLOGY_UNSUPPORTED";
        }
        if (controller.vtdRouteStatus == intel_dmar::RouteStatus::Ambiguous) {
            return "DEVICE_ROUTING_AMBIGUOUS";
        }
        if (controller.vtdRouteStatus == intel_dmar::RouteStatus::Unsupported) {
            return "DEVICE_ROUTING_UNSUPPORTED";
        }
        if (controller.vtdRouteStatus == intel_dmar::RouteStatus::NotCovered) {
            return "DEVICE_ROUTING_NOT_COVERED";
        }
        if (controller.vtdRouteStatus != intel_dmar::RouteStatus::Resolved) {
            return "DEVICE_ROUTING_UNKNOWN";
        }
        if (controller.vtdRegisterStatus != intel_dmar::RegisterStatus::Readable) {
            return "VTD_REGISTERS_NOT_READABLE";
        }
        if (controller.vtdTranslationState == intel_dmar::TranslationState::DisabledObserved) {
            return "VTD_TRANSLATION_DISABLED_MAPPING_UNAVAILABLE";
        }
        if (controller.vtdTranslationState != intel_dmar::TranslationState::EnabledObserved) {
            return "VTD_TRANSLATION_STATE_UNKNOWN";
        }
        if (controller.vtdRootTableState != intel_dmar::RootTableState::Configured) {
            return "VTD_ROOT_TABLE_NOT_VERIFIED";
        }
        if (controller.vtdRmrrRequired) {
            return "RMRR_MAPPING_REQUIREMENTS_UNSATISFIED";
        }
        return "DEVICE_DMA_MAPPING_NOT_ESTABLISHED";
    }
    if (controller.iommuRouteStatus == amd_ivrs::RouteStatus::Ambiguous) {
        return "DEVICE_ROUTING_AMBIGUOUS";
    }
    if (controller.iommuRouteStatus == amd_ivrs::RouteStatus::Unsupported) {
        return "DEVICE_ROUTING_UNSUPPORTED";
    }
    if (controller.iommuRouteStatus == amd_ivrs::RouteStatus::Unmatched) {
        return "DEVICE_ROUTING_UNRESOLVED";
    }
    if (controller.iommuInspectionStatus != amd_ivrs::InspectionStatus::Readable ||
        controller.iommuTranslationState == amd_ivrs::TranslationState::Unknown) {
        return "IOMMU_STATE_UNKNOWN";
    }
    return "DEVICE_DMA_MAPPING_NOT_ESTABLISHED";
}

static bool authorize_controller_dma_after_qualification()
{
    const bool ownershipResolved =
        s_ownership == XhciOwnershipState::NoCapability ||
        s_ownership == XhciOwnershipState::OsOwned;
    const bool halted = s_haltObservedWithinBound &&
        (op_read32(XHCI_OP_USBCMD) & XHCI_USBCMD_RUN_STOP) == 0u &&
        (op_read32(XHCI_OP_USBSTS) & XHCI_USBSTS_HCHALTED) != 0u;
    const bool bmeDisabled =
        (pci_read16(s_bus, s_dev, s_func, 0x04u) & 0x0004u) == 0u;
    s_dmaAuthorized = xhci_dma_authorization_allowed(
        ownershipResolved, halted, s_controllerResetCompleted,
        s_dmaWorkspaceQualified, s_dmaProtectionQualified, bmeDisabled);
    if (!s_dmaAuthorized) {
        diagnostic_stage(modern_input_diagnostics::Stage::DmaPrerequisites,
                         modern_input_diagnostics::Status::Blocked,
                         pci_read16(s_bus, s_dev, s_func, 0x04u), true,
                         op_read32(XHCI_OP_USBSTS), true,
                         0u, 0u, 0u, 0u, false,
                         "DMA_AUTHORIZATION_STATE_MACHINE_PRECONDITION_FAILED");
    }
    return s_dmaAuthorized;
}

static bool validate_dma_prerequisites()
{
    s_dmaReady = false;
    s_dmaAuthorized = false;
    s_dmaWorkspaceQualified = false;
    s_dmaProtectionQualified = false;
    if (s_state != XhciControllerState::Reset || !s_controllerResetCompleted ||
        !s_haltObservedWithinBound ||
        (pci_read16(s_bus, s_dev, s_func, 0x04u) & 0x0004u) != 0u) {
        diagnostic_stage(modern_input_diagnostics::Stage::DmaPrerequisites,
                         modern_input_diagnostics::Status::Blocked,
                         pci_read16(s_bus, s_dev, s_func, 0x04u), true,
                         op_read32(XHCI_OP_USBSTS), true,
                         0u, 0u, 0u, 0u, false,
                         "DMA_QUALIFICATION_REQUIRES_RESET_AND_BME_DISABLED");
        return false;
    }
    s_dmaAddresses = {};
    s_scratchpadPageSize = 0u;
    s_scratchpadCount = 0u;
    s_dcbaa[0] = 0u;
    for (uint32_t i = 0u; i < XHCI_MAX_DMA_SCRATCHPAD_BUFFERS; ++i) {
        s_scratchpadBufferAddresses[i] = 0u;
        s_scratchpadArray[i] = 0u;
    }
    uint64_t scratchpadStoragePhysical = 0u;
    uint32_t scratchpadStorageBytes = 0u;
    uint32_t scratchpadArrayBytes = 0u;

    const uint32_t pageSizeBitmap = op_read32(XHCI_OP_PAGESIZE);
    XhciScratchpadPlan scratchpadPlan = {};
    if (!make_xhci_scratchpad_plan(
            s_caps.maxScratchpadBufs, pageSizeBitmap,
            XHCI_MAX_DMA_SCRATCHPAD_BUFFERS,
            XHCI_MAX_DMA_SCRATCHPAD_PAGE_SIZE,
            XHCI_DMA_SCRATCHPAD_STORAGE_SIZE, &scratchpadPlan)) {
        const bool unsupported =
            scratchpadPlan.error == XhciScratchpadPlanError::CountExceedsCapacity ||
            scratchpadPlan.error == XhciScratchpadPlanError::NoSupportedPageSize ||
            scratchpadPlan.error == XhciScratchpadPlanError::PageSizeExceedsCapacity ||
            scratchpadPlan.error == XhciScratchpadPlanError::StorageInsufficient;
        const char* reason = "SCRATCHPAD_PLAN_INVALID";
        switch (scratchpadPlan.error) {
            case XhciScratchpadPlanError::CountExceedsCapacity:
                reason = "SCRATCHPAD_COUNT_EXCEEDED_STATIC_CAPACITY";
                break;
            case XhciScratchpadPlanError::NoSupportedPageSize:
                reason = "CONTROLLER_ADVERTISED_NO_PAGE_SIZE";
                break;
            case XhciScratchpadPlanError::PageSizeExceedsCapacity:
                reason = "SCRATCHPAD_PAGE_SIZE_EXCEEDS_STATIC_CAPACITY";
                break;
            case XhciScratchpadPlanError::StorageInsufficient:
                reason = "SCRATCHPAD_BACKING_CAPACITY_INSUFFICIENT";
                break;
            default:
                break;
        }
        diagnostic_stage(modern_input_diagnostics::Stage::DmaPrerequisites,
                         unsupported ? modern_input_diagnostics::Status::Unsupported
                                      : modern_input_diagnostics::Status::Blocked,
                         s_caps.maxScratchpadBufs, true, 0u, false,
                         0u, 0u, 0u, 0u, false, reason);
        modern_input_diagnostics::record_scratchpad_allocation(
            s_diagnosticControllerIndex, XHCI_MAX_DMA_SCRATCHPAD_BUFFERS,
            unsupported ? modern_input_diagnostics::Status::Unsupported
                        : modern_input_diagnostics::Status::Blocked,
            reason);
        serial_puts("[XHCI] DMA blocked: ");
        serial_puts(reason);
        serial_puts("\n");
        return false;
    }
    s_scratchpadCount = scratchpadPlan.count;
    s_scratchpadPageSize = scratchpadPlan.pageSize;
    if (s_scratchpadCount == 0u) {
        modern_input_diagnostics::record_scratchpad_allocation(
            s_diagnosticControllerIndex, XHCI_MAX_DMA_SCRATCHPAD_BUFFERS,
            modern_input_diagnostics::Status::Pass, "ZERO_SCRATCHPADS_REQUIRED");
    }

    if (!dma_region_address(s_commandRing, sizeof(s_commandRing), 64u,
                            &s_dmaAddresses.commandRing) ||
        !dma_region_address(s_eventRing, sizeof(s_eventRing), 64u,
                            &s_dmaAddresses.eventRing) ||
        !dma_region_address(s_erst, sizeof(s_erst), 64u,
                            &s_dmaAddresses.erst) ||
        !dma_region_address(s_dcbaa, sizeof(s_dcbaa), 64u,
                            &s_dmaAddresses.dcbaa) ||
        !dma_region_address(s_inputCtx, sizeof(s_inputCtx), 64u,
                            &s_dmaAddresses.inputCtx) ||
        !dma_region_address(s_deviceCtx, sizeof(s_deviceCtx), 64u,
                            &s_dmaAddresses.deviceCtx) ||
        !dma_region_address(s_ep0Ring, sizeof(s_ep0Ring), 64u,
                            &s_dmaAddresses.ep0Ring) ||
        !dma_region_address(s_controlBuf, sizeof(s_controlBuf), 64u,
                            &s_dmaAddresses.controlBuf) ||
        !dma_region_address(s_hidRing, sizeof(s_hidRing), 64u,
                            &s_dmaAddresses.hidRing) ||
        !dma_region_address(s_hidReportBuf, sizeof(s_hidReportBuf), 64u,
                            &s_dmaAddresses.hidReportBuf)) {
        const char* reason = s_kernelPhysicalBaseValid
            ? "STATIC_DMA_REGION_TRANSLATION_ALIGNMENT_OR_AC64_INVALID"
            : "KERNEL_PHYSICAL_BASE_UNAVAILABLE";
        diagnostic_stage(modern_input_diagnostics::Stage::DmaPrerequisites,
                         modern_input_diagnostics::Status::Blocked,
                         s_kernelPhysicalBaseValid ? 2u : 1u, true,
                         0u, false, 0u, 0u, 0u, 0u, false, reason);
        serial_puts("[XHCI] DMA blocked: ");
        serial_puts(reason);
        serial_puts("\n");
        return false;
    }

    if (s_scratchpadCount != 0u) {
        uint64_t storageStart = 0u;
        if (!dma_region_address(s_scratchpadStorage, 1u, 1u, &storageStart)) {
            modern_input_diagnostics::record_scratchpad_allocation(
                s_diagnosticControllerIndex, XHCI_MAX_DMA_SCRATCHPAD_BUFFERS,
                modern_input_diagnostics::Status::Blocked,
                "SCRATCHPAD_STORAGE_TRANSLATION_UNAVAILABLE");
            diagnostic_stage(modern_input_diagnostics::Stage::DmaPrerequisites,
                             modern_input_diagnostics::Status::Blocked,
                             0u, false, 0u, false, 0u, 0u, 0u, 0u, false,
                             "SCRATCHPAD_STORAGE_TRANSLATION_UNAVAILABLE");
            return false;
        }
        const uint64_t mask = static_cast<uint64_t>(s_scratchpadPageSize) - 1u;
        const uint32_t storageOffset = static_cast<uint32_t>((0u - storageStart) & mask);
        if (storageOffset > XHCI_DMA_SCRATCHPAD_STORAGE_SIZE ||
            scratchpadPlan.storageBytes >
                XHCI_DMA_SCRATCHPAD_STORAGE_SIZE - storageOffset) {
            modern_input_diagnostics::record_scratchpad_allocation(
                s_diagnosticControllerIndex, XHCI_MAX_DMA_SCRATCHPAD_BUFFERS,
                modern_input_diagnostics::Status::Blocked,
                "SCRATCHPAD_ALIGNMENT_PADDING_EXCEEDS_STATIC_CAPACITY");
            diagnostic_stage(modern_input_diagnostics::Stage::DmaPrerequisites,
                             modern_input_diagnostics::Status::Unsupported,
                             scratchpadPlan.storageBytes, true,
                             0u, false, 0u, 0u, 0u, 0u, false,
                             "SCRATCHPAD_ALIGNMENT_PADDING_EXCEEDS_STATIC_CAPACITY");
            return false;
        }
        uint8_t* storage = s_scratchpadStorage + storageOffset;
        if (!dma_region_physical_alignment(storage,
                                           scratchpadPlan.storageBytes,
                                           s_scratchpadPageSize,
                                           &scratchpadStoragePhysical)) {
            modern_input_diagnostics::record_scratchpad_allocation(
                s_diagnosticControllerIndex, XHCI_MAX_DMA_SCRATCHPAD_BUFFERS,
                modern_input_diagnostics::Status::Blocked,
                "SCRATCHPAD_BACKING_NOT_CONTIGUOUS_ALIGNED_OR_ADDRESSABLE");
            diagnostic_stage(modern_input_diagnostics::Stage::DmaPrerequisites,
                             modern_input_diagnostics::Status::Blocked,
                             0u, false, 0u, false, 0u, 0u, 0u, 0u, false,
                             "SCRATCHPAD_BACKING_NOT_CONTIGUOUS_ALIGNED_OR_ADDRESSABLE");
            return false;
        }
        scratchpadStorageBytes = scratchpadPlan.storageBytes;
        for (uint32_t byte = 0u; byte < scratchpadPlan.storageBytes; ++byte) {
            storage[byte] = 0u;
        }
        for (uint32_t i = 0u; i < s_scratchpadCount; ++i) {
            s_scratchpadBufferAddresses[i] = scratchpadStoragePhysical +
                static_cast<uint64_t>(i) * s_scratchpadPageSize;
        }
        if (!build_xhci_scratchpad_array(
                s_scratchpadCount, s_scratchpadPageSize,
                s_scratchpadBufferAddresses, XHCI_MAX_DMA_SCRATCHPAD_BUFFERS,
                s_caps.ac64, s_scratchpadArray,
                XHCI_MAX_DMA_SCRATCHPAD_BUFFERS) ||
            !xhci_scratchpad_array_bytes(
                s_scratchpadCount, XHCI_MAX_DMA_SCRATCHPAD_BUFFERS,
                &scratchpadArrayBytes) ||
            !dma_region_address(s_scratchpadArray,
                                scratchpadArrayBytes, 64u,
                                &s_dmaAddresses.scratchpadArray)) {
            for (uint32_t i = 0u; i < XHCI_MAX_DMA_SCRATCHPAD_BUFFERS; ++i) {
                s_scratchpadArray[i] = 0u;
            }
            modern_input_diagnostics::record_scratchpad_allocation(
                s_diagnosticControllerIndex, XHCI_MAX_DMA_SCRATCHPAD_BUFFERS,
                modern_input_diagnostics::Status::Blocked,
                "SCRATCHPAD_ARRAY_ADDRESS_OR_CONTENT_INVALID");
            diagnostic_stage(modern_input_diagnostics::Stage::DmaPrerequisites,
                             modern_input_diagnostics::Status::Blocked,
                             s_scratchpadCount, true, 0u, false,
                             0u, 0u, 0u, 0u, false,
                             "SCRATCHPAD_ARRAY_ADDRESS_OR_CONTENT_INVALID");
            return false;
        }
        modern_input_diagnostics::record_scratchpad_allocation(
            s_diagnosticControllerIndex, XHCI_MAX_DMA_SCRATCHPAD_BUFFERS,
            modern_input_diagnostics::Status::Pass, "VERIFIED_PHYSICAL_BACKING");
    }

    if (!xhci_scratchpad_dcbaa_entry(
            s_scratchpadCount, XHCI_MAX_DMA_SCRATCHPAD_BUFFERS,
            s_dmaAddresses.scratchpadArray, s_caps.ac64,
            &s_dmaAddresses.dcbaaScratchpadEntry)) {
        modern_input_diagnostics::record_scratchpad_allocation(
            s_diagnosticControllerIndex, XHCI_MAX_DMA_SCRATCHPAD_BUFFERS,
            modern_input_diagnostics::Status::Blocked,
            "DCBAA_SCRATCHPAD_ENTRY_INVALID");
        diagnostic_stage(modern_input_diagnostics::Stage::DmaPrerequisites,
                         modern_input_diagnostics::Status::Blocked,
                         s_scratchpadCount, true, 0u, false,
                         0u, 0u, 0u, 0u, false,
                         "DCBAA_SCRATCHPAD_ENTRY_INVALID");
        return false;
    }

    dma_memory::PhysicalRange workspace[12] = {};
    uint32_t workspaceCount = 0u;
    bool workspaceRangesValid =
        append_dma_range(workspace, 12u, &workspaceCount,
                         s_dmaAddresses.commandRing, sizeof(s_commandRing)) &&
        append_dma_range(workspace, 12u, &workspaceCount,
                         s_dmaAddresses.eventRing, sizeof(s_eventRing)) &&
        append_dma_range(workspace, 12u, &workspaceCount,
                         s_dmaAddresses.erst, sizeof(s_erst)) &&
        append_dma_range(workspace, 12u, &workspaceCount,
                         s_dmaAddresses.dcbaa, sizeof(s_dcbaa)) &&
        append_dma_range(workspace, 12u, &workspaceCount,
                         s_dmaAddresses.inputCtx, sizeof(s_inputCtx)) &&
        append_dma_range(workspace, 12u, &workspaceCount,
                         s_dmaAddresses.deviceCtx, sizeof(s_deviceCtx)) &&
        append_dma_range(workspace, 12u, &workspaceCount,
                         s_dmaAddresses.ep0Ring, sizeof(s_ep0Ring)) &&
        append_dma_range(workspace, 12u, &workspaceCount,
                         s_dmaAddresses.controlBuf, sizeof(s_controlBuf)) &&
        append_dma_range(workspace, 12u, &workspaceCount,
                         s_dmaAddresses.hidRing, sizeof(s_hidRing)) &&
        append_dma_range(workspace, 12u, &workspaceCount,
                         s_dmaAddresses.hidReportBuf, sizeof(s_hidReportBuf));
    if (workspaceRangesValid && s_scratchpadCount != 0u) {
        workspaceRangesValid =
            append_dma_range(workspace, 12u, &workspaceCount,
                             scratchpadStoragePhysical, scratchpadStorageBytes) &&
            append_dma_range(workspace, 12u, &workspaceCount,
                             s_dmaAddresses.scratchpadArray, scratchpadArrayBytes);
    }
    if (!workspaceRangesValid) {
        diagnostic_stage(modern_input_diagnostics::Stage::DmaPrerequisites,
                         modern_input_diagnostics::Status::Blocked,
                         workspaceCount, true, 0u, false,
                         0u, 0u, 0u, 0u, false,
                         "DMA_WORKSPACE_RANGE_INVALID");
        return false;
    }

    // xHCI TRB rings and data buffers may not cross a 64 KiB boundary.
    // Check the controller-visible physical addresses after translation; a
    // virtual alignment guarantee alone is not sufficient for DMA.
    if (!xhci_range_within_boundary(s_dmaAddresses.commandRing,
                                    sizeof(s_commandRing), 0x10000u) ||
        !xhci_range_within_boundary(s_dmaAddresses.eventRing,
                                    sizeof(s_eventRing), 0x10000u) ||
        !xhci_range_within_boundary(s_dmaAddresses.ep0Ring,
                                    sizeof(s_ep0Ring), 0x10000u) ||
        !xhci_range_within_boundary(s_dmaAddresses.controlBuf,
                                    sizeof(s_controlBuf), 0x10000u) ||
        !xhci_range_within_boundary(s_dmaAddresses.hidRing,
                                    sizeof(s_hidRing), 0x10000u) ||
        !xhci_range_within_boundary(s_dmaAddresses.hidReportBuf,
                                    sizeof(s_hidReportBuf), 0x10000u)) {
        diagnostic_stage(modern_input_diagnostics::Stage::DmaPrerequisites,
                         modern_input_diagnostics::Status::Blocked,
                         workspaceCount, true, 0u, false,
                         0u, 0u, 0u, 0u, false,
                         "XHCI_DMA_RING_OR_BUFFER_CROSSES_64K_BOUNDARY");
        return false;
    }

    // A prior firmware or boot stage may have left PCI bus mastering enabled.
    // Qualification requires observing it disabled before any OS-owned DMA
    // structures are handed to the controller.
    s_pciCommand = pci_read16(s_bus, s_dev, s_func, 0x04u);
    if ((s_pciCommand & 0x0004u) != 0u) {
        diagnostic_stage(modern_input_diagnostics::Stage::DmaPrerequisites,
                         modern_input_diagnostics::Status::Blocked,
                         s_pciCommand, true, 0u, false,
                         0u, 0u, 0u, 0u, false,
                         "PCI_BUS_MASTER_ALREADY_ENABLED_BEFORE_DMA_QUALIFICATION");
        serial_puts("[XHCI] DMA blocked: PCI bus mastering was already enabled\n");
        return false;
    }

    modern_input_diagnostics::Snapshot snapshot = {};
    modern_input_diagnostics::copy_snapshot(&snapshot);
    const bool intelDmarDirectCandidate =
        snapshot.platform == modern_input_diagnostics::Platform::Intel &&
        snapshot.dmarTablePresent;
    if (intelDmarDirectCandidate) {
        const bool mapBackingValid = dma_memory::valid_view(s_uefiMemoryMap) &&
            workspaceCount != 0u;
        bool allKernelOwned = mapBackingValid;
        for (uint32_t i = 0u; allKernelOwned && i < workspaceCount; ++i) {
            allKernelOwned = dma_memory::range_has_ownership(
                s_uefiMemoryMap, workspace[i].base, workspace[i].length, false,
                64u) ==
                    dma_memory::MemoryMapCheck::Valid;
        }
        intel_dmar::RmrrMemorySummary rmrrSummary = {};
        // Re-read immediately before admission; the Intel qualifier also
        // verifies the live command register while checking requester identity.
        s_pciCommand = pci_read16(s_bus, s_dev, s_func, 0x04u);
        const bool busMasterDisabled = (s_pciCommand & 0x0004u) == 0u;
        const bool workspaceExclusive = s_dmaWorkspaceExclusive &&
            s_diagnosticControllerIndex == snapshot.selectedControllerIndex;
        const intel_dmar::DirectDmaDecision decision =
            intel_vtd::qualify_direct_physical_dma(
                s_diagnosticControllerIndex, s_uefiMemoryMap,
                workspace, workspaceCount, busMasterDisabled,
                true, workspaceExclusive, &rmrrSummary);
        modern_input_diagnostics::record_dma_memory_validation(
            s_diagnosticControllerIndex,
            allKernelOwned ? modern_input_diagnostics::Status::Pass
                           : modern_input_diagnostics::Status::Blocked,
            rmrrSummary.status == intel_dmar::RmrrMemoryStatus::Valid
                ? modern_input_diagnostics::Status::Pass
                : modern_input_diagnostics::Status::Blocked);
        if (decision != intel_dmar::DirectDmaDecision::Verified) {
            const char* reason = intel_dmar::direct_dma_decision_name(decision);
            diagnostic_stage(modern_input_diagnostics::Stage::DmaPrerequisites,
                             modern_input_diagnostics::Status::Blocked,
                             s_pciCommand, true, 0u, false,
                             0u, 0u, 0u, 0u, false, reason);
            serial_puts("[XHCI] DMA blocked: ");
            serial_puts(reason);
            serial_puts("\n");
            return false;
        }
        s_dmaWorkspaceQualified = true;
        s_dmaProtectionQualified = true;
        diagnostic_stage(modern_input_diagnostics::Stage::DmaPrerequisites,
                         modern_input_diagnostics::Status::Pass, 0u, false,
                         0u, false, 0u, 0u, 0u, 0u, false,
                         "DMA_VERIFIED_DIRECT_PHYSICAL");
        s_dmaReady = true;
        if (!authorize_controller_dma_after_qualification()) return false;
        serial_puts("[XHCI] DMA verified: Intel direct physical contract passed\n");
        return true;
    }

    const XhciDeviceDmaTranslationEvidence translationEvidence =
        !s_acpiDmaRemappingScanValid
            ? XhciDeviceDmaTranslationEvidence::Unknown
            : (s_acpiDmaRemappingTablePresent
                ? XhciDeviceDmaTranslationEvidence::AcpiRemappingTablePresent
                : XhciDeviceDmaTranslationEvidence::NoAcpiRemappingTable);
    if (!xhci_device_dma_translation_verified(translationEvidence)) {
        const char* reason = dma_translation_block_reason();
        diagnostic_stage(modern_input_diagnostics::Stage::DmaPrerequisites,
                         modern_input_diagnostics::Status::Blocked,
                         0u, false, 0u, false, 0u, 0u, 0u, 0u, false,
                         reason);
        serial_puts("[XHCI] DMA blocked: ");
        serial_puts(reason);
        serial_puts("\n");
        return false;
    }

    s_dmaWorkspaceQualified = true;
    s_dmaProtectionQualified = true;
    diagnostic_stage(modern_input_diagnostics::Stage::DmaPrerequisites,
                     modern_input_diagnostics::Status::Pass, 0u, false,
                     0u, false, 0u, 0u, 0u, 0u, false,
                     "DMA_VERIFIED_DIRECT_PHYSICAL_NO_REMAP_TABLE");
    s_dmaReady = true;
    if (!authorize_controller_dma_after_qualification()) return false;
    serial_puts("[XHCI] DMA regions and scratchpads validated; direct physical DMA selected\n");
    return true;
}

static void op_write64(uint32_t offset, uint64_t value)
{
    XhciSplitRegisterWrite order[2] = {};
    const uint32_t orderCount = xhci_split_register_write_order(order, 2u);
    for (uint32_t i = 0u; i < orderCount; ++i) {
        if (order[i] == XhciSplitRegisterWrite::Low) {
            op_write32(offset, static_cast<uint32_t>(value & 0xFFFFFFFFu));
        } else {
            mmio_write_barrier();
            op_write32(offset + 4u, static_cast<uint32_t>(value >> 32));
        }
    }
    mmio_write_barrier();
}

static void rt_write64(uint32_t offset, uint64_t value)
{
    XhciSplitRegisterWrite order[2] = {};
    const uint32_t orderCount = xhci_split_register_write_order(order, 2u);
    for (uint32_t i = 0u; i < orderCount; ++i) {
        if (order[i] == XhciSplitRegisterWrite::Low) {
            rt_write32(offset, static_cast<uint32_t>(value & 0xFFFFFFFFu));
        } else {
            mmio_write_barrier();
            rt_write32(offset + 4u, static_cast<uint32_t>(value >> 32));
        }
    }
    mmio_write_barrier();
}

// ================================================================
// Doorbell access
// ================================================================

static void ring_doorbell(uint32_t doorbell, uint32_t value)
{
    volatile uint32_t* db = reinterpret_cast<volatile uint32_t*>(
        static_cast<uintptr_t>(s_mmioBase + s_caps.dbBase + doorbell * 4u));
    dma_write_barrier();
    *db = value;
}

// ================================================================
// Calibrated PIT timing and bounded polling
// ================================================================

static uint64_t timeout_ticks(uint32_t timeoutMs)
{
    const uint32_t rate = kernel::pit::ticks_per_second();
    return xhci_timeout_ticks_with_phase_guard(timeoutMs, rate);
}

static bool timeout_elapsed(uint64_t startTick, uint32_t timeoutMs)
{
    const uint64_t limit = timeout_ticks(timeoutMs);
    return limit == 0u || kernel::pit::ticks() - startTick >= limit;
}

static void wait_for_timer_progress()
{
    // xHCI init runs after the PIT IRQ path is installed. HLT wakes on the
    // next calibrated timer tick; before the first tick use PAUSE until the
    // same hardware-backed counter advances.
    if (kernel::pit::heartbeat_seen()) {
        kernel::arch::halt();
    } else {
        asm volatile("pause" ::: "memory");
    }
}

static void delay_ms(uint32_t ms)
{
    const uint64_t start = kernel::pit::ticks();
    const uint64_t limit = timeout_ticks(ms);
    if (limit == 0u) return;
    while (kernel::pit::ticks() - start < limit) {
        wait_for_timer_progress();
    }
}

// ================================================================
// Wait helpers with bounded timeout
// ================================================================

static bool wait_for_halted(uint32_t timeoutMs)
{
    const uint64_t start = kernel::pit::ticks();
    do {
        if (op_read32(XHCI_OP_USBSTS) & XHCI_USBSTS_HCHALTED) {
            return true;
        }
        if (timeout_elapsed(start, timeoutMs)) return false;
        wait_for_timer_progress();
    } while (true);
}

static bool wait_for_reset_complete(uint32_t timeoutMs)
{
    const uint64_t start = kernel::pit::ticks();
    do {
        if (!(op_read32(XHCI_OP_USBCMD) & XHCI_USBCMD_HCRST)) {
            return true;
        }
        if (timeout_elapsed(start, timeoutMs)) return false;
        wait_for_timer_progress();
    } while (true);
}

static bool wait_for_cnr_clear(uint32_t timeoutMs)
{
    const uint64_t start = kernel::pit::ticks();
    do {
        if (!(op_read32(XHCI_OP_USBSTS) & XHCI_USBSTS_CNR)) {
            return true;
        }
        if (timeout_elapsed(start, timeoutMs)) return false;
        wait_for_timer_progress();
    } while (true);
}

static bool wait_for_running(uint32_t timeoutMs)
{
    const uint64_t start = kernel::pit::ticks();
    do {
        if (!(op_read32(XHCI_OP_USBSTS) & XHCI_USBSTS_HCHALTED)) {
            return true;
        }
        if (timeout_elapsed(start, timeoutMs)) return false;
        wait_for_timer_progress();
    } while (true);
}

// ================================================================
// PCI discovery
// ================================================================

static bool find_xhci_controller()
{
    for (uint16_t bus = 0u; bus < 256u; ++bus) {
        for (uint8_t dev = 0u; dev < 32u; ++dev) {
            for (uint8_t func = 0u; func < 8u; ++func) {
                const uint32_t id = pci_read32(static_cast<uint8_t>(bus),
                                               dev, func, 0x00u);
                if (id == 0xFFFFFFFFu || id == 0u) {
                    continue;
                }

                const uint32_t classReg = pci_read32(
                    static_cast<uint8_t>(bus), dev, func, 0x08u);
                const uint8_t baseClass = static_cast<uint8_t>((classReg >> 24) & 0xFFu);
                const uint8_t subClass  = static_cast<uint8_t>((classReg >> 16) & 0xFFu);
                const uint8_t progIf    = static_cast<uint8_t>((classReg >> 8) & 0xFFu);

                if (baseClass == 0x0Cu && subClass == 0x03u && progIf == 0x30u) {
                    s_bus = static_cast<uint8_t>(bus);
                    s_dev = dev;
                    s_func = func;
                    s_diagnosticControllerIndex =
                        modern_input_diagnostics::find_controller(s_bus, s_dev, s_func);
                    if (s_diagnosticControllerIndex < 0) {
                        modern_input_diagnostics::record_stage(
                            -1, modern_input_diagnostics::Stage::PciDiscovery,
                            modern_input_diagnostics::Status::Blocked,
                            modern_input_diagnostics::MAX_CONTROLLERS, true,
                            0u, false, 0u, 0u, 0u, 0u, false);
                        serial_puts("[XHCI] diagnostic snapshot full; refusing untracked controller initialization\n");
                        return false;
                    }
                    modern_input_diagnostics::select_controller(s_diagnosticControllerIndex);
                    return true;
                }
            }
        }
    }
    return false;
}

// ================================================================
// BAR validation
// ================================================================

static bool validate_bar()
{
    uint64_t requiredSpan = 0u;
    if (!xhci_required_mmio_span(s_caps, &requiredSpan)) {
        static const char* reason = "capability offsets do not produce a representable xHCI MMIO span";
        modern_input_diagnostics::record_mmio_mapping(
            s_diagnosticControllerIndex, "xHCI register-span calculation",
            0u, false, 0u, 0u, reason);
        diagnostic_stage(modern_input_diagnostics::Stage::BarMmio,
                         modern_input_diagnostics::Status::Fail, 0u, false,
                         0u, false, 0u, 0u, 0u, 0u, false, reason);
        return false;
    }

    const XhciBarInfo bar = validate_mmio_bar(s_pciBar0, s_pciBar1, requiredSpan);
    if (!bar.valid) {
        modern_input_diagnostics::record_mmio_base(s_diagnosticControllerIndex,
                                                   bar.base);
        modern_input_diagnostics::record_mmio_mapping(
            s_diagnosticControllerIndex, "PCI BAR decode and span validation",
            requiredSpan, false, 0u, 0u, bar.reason);
        serial_puts("[XHCI] MMIO BAR/span validation failed: ");
        serial_puts(bar.reason);
        serial_puts("\n");
        diagnostic_stage(modern_input_diagnostics::Stage::BarMmio,
                         modern_input_diagnostics::Status::Fail,
                         0u, false, 0u, false, 0u, 0u, 0u, 0u, false,
                         bar.reason);
        return false;
    }

    const uint16_t command = pci_read16(s_bus, s_dev, s_func, 0x04u);
    s_pciCommand = command;
    if ((command & 0x0002u) == 0u) {
        modern_input_diagnostics::record_mmio_configuration(
            s_diagnosticControllerIndex, s_pciBar0, s_pciBar1, command,
            bar.type, bar.ioSpace, bar.is64, bar.prefetchable);
        modern_input_diagnostics::record_mmio_mapping(
            s_diagnosticControllerIndex, "PCI command memory-enable readback",
            requiredSpan, false, 0u, 0u,
            "PCI memory-space decoding is disabled after enable attempt");
        diagnostic_stage(modern_input_diagnostics::Stage::BarMmio,
                         modern_input_diagnostics::Status::Fail,
                         0u, false, 0u, false, 0u, 0u, 0u, 0u, false,
                         "PCI memory-space decoding is disabled");
        return false;
    }

    uint64_t mappedVirtual = 0u;
    kernel::mmio::MappingReport mapping = {};
    const uint32_t mapFlags = kernel::mmio::MAP_FLAG_NON_USER |
                              kernel::mmio::MAP_FLAG_NO_EXEC |
                              kernel::mmio::MAP_FLAG_UNCACHED;
    const bool mappingSucceeded = kernel::mmio::mapForDevice(
        bar.base, requiredSpan, &mappedVirtual, &mapping, mapFlags);
    const XhciMmioAccess access = validate_mmio_access(
        bar, (command & 0x0002u) != 0u, requiredSpan,
        mappingSucceeded && mapping.success, mapping.physicalBase,
        mappedVirtual, mapping.length);
    const char* reason = access.valid ? mapping.reason :
        (!mappingSucceeded && mapping.reason != nullptr
            ? mapping.reason : xhci_mmio_access_failure_name(access.failure));
    modern_input_diagnostics::record_mmio_mapping(
        s_diagnosticControllerIndex, "full xHCI physical-to-virtual mapping",
        requiredSpan, access.valid,
        access.valid ? mappedVirtual : 0u, mapping.length, reason);
    if (!access.valid) {
        serial_puts("[XHCI] MMIO mapping blocked: ");
        serial_puts(reason);
        serial_puts("\n");
        diagnostic_stage(modern_input_diagnostics::Stage::BarMmio,
                         modern_input_diagnostics::Status::Fail,
                         0u, false, 0u, false, 0u, 0u, 0u, 0u, false,
                         reason);
        return false;
    }

    s_mmioPhysicalBase = bar.base;
    s_mmioBase = mappedVirtual;
    s_mmioMappedSpan = requiredSpan;
    modern_input_diagnostics::record_mmio_base(s_diagnosticControllerIndex, bar.base);
    diagnostic_stage(modern_input_diagnostics::Stage::BarMmio,
                     modern_input_diagnostics::Status::Pass);
    serial_puts("[XHCI] MMIO mapped physical=0x");
    kernel::serial::put_hex64(s_mmioPhysicalBase);
    serial_puts(" virtual=0x");
    kernel::serial::put_hex64(s_mmioBase);
    serial_puts(bar.is64 ? " (64-bit)\n" : " (32-bit)\n");
    return true;
}

static bool enable_pci_memory_space(const XhciBarInfo& bar)
{
    uint16_t command = pci_read16(s_bus, s_dev, s_func, 0x04u);
    if ((command & 0x0002u) == 0u) {
        // Use a 16-bit PCI config write so the adjacent status register's
        // write-one-to-clear bits are never echoed back from a dword read.
        pci_write16(s_bus, s_dev, s_func, 0x04u,
                    static_cast<uint16_t>(command | 0x0002u));
        command = pci_read16(s_bus, s_dev, s_func, 0x04u);
    }
    s_pciCommand = command;
    modern_input_diagnostics::record_mmio_configuration(
        s_diagnosticControllerIndex, s_pciBar0, s_pciBar1, command,
        bar.type, bar.ioSpace, bar.is64, bar.prefetchable);
    return (command & 0x0002u) != 0u;
}

static bool enable_pci_bus_master()
{
    if (!s_dmaReady || !s_dmaAuthorized || !s_dmaWorkspaceExclusive ||
        (s_ownership != XhciOwnershipState::NoCapability &&
         s_ownership != XhciOwnershipState::OsOwned) ||
        s_state != XhciControllerState::Reset) {
        return false;
    }
    uint16_t command = pci_read16(s_bus, s_dev, s_func, 0x04u);
    if ((command & 0x0004u) != 0u) return false;
    if ((command & 0x0004u) == 0u) {
        pci_write16(s_bus, s_dev, s_func, 0x04u,
                    static_cast<uint16_t>(command | 0x0004u));
        command = pci_read16(s_bus, s_dev, s_func, 0x04u);
    }
    s_pciCommand = command;
    return xhci_controller_dma_enable_allowed(
        s_dmaAuthorized, (command & 0x0004u) != 0u);
}

static bool disable_pci_bus_master_after_halt()
{
    uint16_t command = pci_read16(s_bus, s_dev, s_func, 0x04u);
    if ((command & 0x0004u) == 0u) {
        s_pciCommand = command;
        return true;
    }

    const bool halted =
        (op_read32(XHCI_OP_USBSTS) & XHCI_USBSTS_HCHALTED) != 0u;
    const bool runStopClear =
        (op_read32(XHCI_OP_USBCMD) & XHCI_USBCMD_RUN_STOP) == 0u;
    if (!xhci_pci_bus_master_disable_allowed(
            s_haltObservedWithinBound, halted, runStopClear)) {
        return false;
    }

    pci_write16(s_bus, s_dev, s_func, 0x04u,
                static_cast<uint16_t>(command & ~0x0004u));
    command = pci_read16(s_bus, s_dev, s_func, 0x04u);
    s_pciCommand = command;
    return (command & 0x0004u) == 0u;
}

static bool map_initial_capabilities(const XhciBarInfo& bar)
{
    static const uint64_t kInitialCapabilitySpan =
        static_cast<uint64_t>(XHCI_CAP_DWORD_COUNT) * sizeof(uint32_t);
    uint64_t mappedVirtual = 0u;
    kernel::mmio::MappingReport mapping = {};
    const uint32_t mapFlags = kernel::mmio::MAP_FLAG_NON_USER |
                              kernel::mmio::MAP_FLAG_NO_EXEC |
                              kernel::mmio::MAP_FLAG_UNCACHED;
    const bool mappingSucceeded = kernel::mmio::mapForDevice(
        bar.base, kInitialCapabilitySpan, &mappedVirtual, &mapping, mapFlags);
    const XhciMmioAccess access = validate_mmio_access(
        bar, (s_pciCommand & 0x0002u) != 0u, kInitialCapabilitySpan,
        mappingSucceeded && mapping.success, mapping.physicalBase,
        mappedVirtual, mapping.length);
    const char* reason = access.valid ? mapping.reason :
        (!mappingSucceeded && mapping.reason != nullptr
            ? mapping.reason : xhci_mmio_access_failure_name(access.failure));
    modern_input_diagnostics::record_mmio_mapping(
        s_diagnosticControllerIndex, "initial capability-register mapping",
        kInitialCapabilitySpan, access.valid,
        access.valid ? mappedVirtual : 0u, mapping.length, reason);
    if (!access.valid) {
        diagnostic_stage(modern_input_diagnostics::Stage::BarMmio,
                         modern_input_diagnostics::Status::Fail,
                         0u, false, 0u, false, 0u, 0u, 0u, 0u, false,
                         reason);
        serial_puts("[XHCI] initial capability mapping blocked: ");
        serial_puts(reason);
        serial_puts("\n");
        return false;
    }

    s_mmioPhysicalBase = bar.base;
    s_mmioBase = mappedVirtual;
    s_mmioMappedSpan = kInitialCapabilitySpan;
    modern_input_diagnostics::record_mmio_base(s_diagnosticControllerIndex, bar.base);
    diagnostic_stage(modern_input_diagnostics::Stage::BarMmio,
                     modern_input_diagnostics::Status::Pass);
    return true;
}

// ================================================================
// Capability parsing
// ================================================================

static bool parse_capabilities()
{
    volatile const uint32_t* mmio =
        reinterpret_cast<volatile const uint32_t*>(
            static_cast<uintptr_t>(s_mmioBase));

    uint32_t capWords[XHCI_CAP_DWORD_COUNT];
    for (uint32_t i = 0u; i < XHCI_CAP_DWORD_COUNT; ++i) {
        capWords[i] = mmio[i];
    }

    s_caps = parse_xhci_capabilities(capWords, XHCI_CAP_DWORD_COUNT);
    if (!s_caps.valid) {
        serial_puts("[XHCI] capability registers invalid\n");
        diagnostic_stage(modern_input_diagnostics::Stage::Capabilities,
                         modern_input_diagnostics::Status::Fail,
                         capWords[0], true);
        return false;
    }

    modern_input_diagnostics::record_capabilities(
        s_diagnosticControllerIndex, s_caps.caplength, s_caps.hciVersion,
        s_caps.maxSlots, s_caps.maxPorts, s_caps.csz ? 64u : 32u,
        s_caps.ac64, 0u, s_caps.maxScratchpadBufs,
        !s_acpiDmaRemappingScanValid
            ? modern_input_diagnostics::IommuStatus::Unknown
            : (s_acpiDmaRemappingTablePresent
                ? modern_input_diagnostics::IommuStatus::AcpiRemappingTablePresent
                : modern_input_diagnostics::IommuStatus::NoAcpiRemappingTable),
        s_caps.hcsParams2, s_caps.scratchpadHigh, s_caps.scratchpadLow);
    diagnostic_stage(modern_input_diagnostics::Stage::Capabilities,
                     modern_input_diagnostics::Status::Pass);

    s_portCount = s_caps.maxPorts;

    serial_puts("[XHCI] capability registers valid\n");
    serial_puts("[XHCI]   caplen=0x");
    serial_hex_n(s_caps.caplength, 2u);
    serial_puts(" hciver=0x");
    serial_hex_n(s_caps.hciVersion, 4u);
    serial_puts(" slots=");
    serial_u32_dec(s_caps.maxSlots);
    serial_puts(" ports=");
    serial_u32_dec(s_caps.maxPorts);
    serial_puts(" HCSPARAMS2=0x");
    serial_hex_n(s_caps.hcsParams2, 8u);
    serial_puts(" scratchpad-hi=");
    serial_u32_dec(s_caps.scratchpadHigh);
    serial_puts(" scratchpad-lo=");
    serial_u32_dec(s_caps.scratchpadLow);
    serial_puts(" scratchpad-count=");
    serial_u32_dec(s_caps.maxScratchpadBufs);
    serial_puts(" dboff=0x");
    serial_hex_n(s_caps.dboff, 4u);
    serial_puts(" rtsoff=0x");
    serial_hex_n(s_caps.rtsoff, 4u);
    serial_puts(" xecp=0x");
    serial_hex_n(s_caps.xecp, 4u);
    serial_puts("\n");

    return true;
}

// ================================================================
// Ownership handoff
// ================================================================

static bool acquire_ownership()
{
    if (!s_dmaWorkspaceExclusive || s_diagnosticControllerIndex < 0) {
        diagnostic_stage(modern_input_diagnostics::Stage::BiosOwnership,
                         modern_input_diagnostics::Status::Blocked,
                         0u, false, 0u, false, 0u, 0u, 0u, 0u, false,
                         "EXCLUSIVE_CONTROLLER_REQUIRED_BEFORE_OWNERSHIP");
        return false;
    }
    if (s_caps.xecp == 0u) {
        s_ownership = XhciOwnershipState::NoCapability;
        modern_input_diagnostics::record_ownership_status(
            s_diagnosticControllerIndex,
            modern_input_diagnostics::OwnershipStatus::NotRequired);
        serial_puts("[XHCI] ownership not required (no xECP)\n");
        diagnostic_stage(modern_input_diagnostics::Stage::BiosOwnership,
                         modern_input_diagnostics::Status::Pass);
        return true;
    }

    volatile const uint32_t* mmio = reinterpret_cast<volatile const uint32_t*>(
        static_cast<uintptr_t>(s_mmioBase));
    const XhciExtCapWalkResult walk = walk_xhci_extended_capabilities(
        mmio, static_cast<uint32_t>(s_mmioMappedSpan / sizeof(uint32_t)),
        s_caps.xecpBase / sizeof(uint32_t));
    if (walk.status != XhciExtCapWalkStatus::Complete) {
        s_ownership = XhciOwnershipState::Conflict;
        const uint32_t rawHeader = mmio[s_caps.xecpBase / sizeof(uint32_t)];
        serial_puts("[XHCI] malformed extended-capability chain status=");
        serial_u32_dec(static_cast<uint32_t>(walk.status));
        serial_puts(" first=0x");
        serial_hex_n(rawHeader, 8u);
        serial_puts("\n");
        diagnostic_stage(modern_input_diagnostics::Stage::BiosOwnership,
                         modern_input_diagnostics::Status::Blocked,
                         rawHeader, true, static_cast<uint32_t>(walk.status), true,
                         0u, 0u, 0u, 0u, false,
                         "XHCI_EXTENDED_CAPABILITY_CHAIN_MALFORMED_OR_AMBIGUOUS");
        return false;
    }

    if (!walk.legacyFound) {
        s_ownership = XhciOwnershipState::NoCapability;
        modern_input_diagnostics::record_ownership_status(
            s_diagnosticControllerIndex,
            modern_input_diagnostics::OwnershipStatus::NotRequired);
        serial_puts("[XHCI] ownership not required (capability chain has no USBLEGSUP)\n");
        diagnostic_stage(modern_input_diagnostics::Stage::BiosOwnership,
                         modern_input_diagnostics::Status::Pass);
        return true;
    }

    const uint32_t legacyIndex = walk.legacyOffsetDword;
    volatile const uint32_t* legsupPtr = &mmio[legacyIndex];
    volatile uint32_t* ctlstsPtr = const_cast<volatile uint32_t*>(
        &mmio[legacyIndex + 1u]);
    const uint32_t legsup = *legsupPtr;
    const XhciOwnershipState initial = detect_ownership(legsup);

    if (initial == XhciOwnershipState::OsOwned) {
        // The hardware has already established OS=1 and BIOS=0.
    } else {
        // BIOS-owned (or initially unowned): request ownership by modifying
        // only byte 3, whose bit 0 is HC OS Owned (USB xHCI 7.1.1).
        if ((legsup & XHCI_USBLEGSUP_HC_OS_OWNED_SEM) == 0u) {
            volatile uint8_t* semByte = reinterpret_cast<volatile uint8_t*>(
                const_cast<volatile uint32_t*>(legsupPtr)) + 3u;
            const uint8_t semValue = *semByte;
            *semByte = static_cast<uint8_t>(semValue | 0x01u);
            mmio_write_barrier();
        }

        const uint64_t handoffStart = kernel::pit::ticks();
        uint32_t finalLegsup = legsup;
        do {
            finalLegsup = *legsupPtr;
            const XhciOwnershipHandoffResult handoff =
                xhci_ownership_handoff_result(
                    finalLegsup, timeout_elapsed(handoffStart, 1000u));
            if (handoff == XhciOwnershipHandoffResult::Acquired) break;
            if (handoff == XhciOwnershipHandoffResult::Timeout) {
                s_ownership = XhciOwnershipState::HandoffTimeout;
                modern_input_diagnostics::record_ownership_status(
                    s_diagnosticControllerIndex,
                    modern_input_diagnostics::OwnershipStatus::HandoffTimeout);
                serial_puts("[XHCI] ownership timeout USBLEGSUP=0x");
                serial_hex_n(finalLegsup, 8u);
                serial_puts(" USBLEGCTLSTS=0x");
                serial_hex_n(*ctlstsPtr, 8u);
                serial_puts("\n");
                diagnostic_stage(modern_input_diagnostics::Stage::BiosOwnership,
                                 modern_input_diagnostics::Status::Timeout,
                                 legsup, true, finalLegsup, true,
                                 0u, 0u, 0u, 0u, false,
                                 "BIOS_OWNERSHIP_NOT_RELEASED_WITHIN_1_SECOND");
                return false;
            }
            wait_for_timer_progress();
        } while (true);
    }

    const uint32_t acquiredLegsup = *legsupPtr;
    if (!xhci_ownership_acquired(acquiredLegsup)) {
        s_ownership = XhciOwnershipState::Conflict;
        diagnostic_stage(modern_input_diagnostics::Stage::BiosOwnership,
                         modern_input_diagnostics::Status::Fail,
                         acquiredLegsup, true, *ctlstsPtr, true,
                         0u, 0u, 0u, 0u, false,
                         "USBLEGSUP_SEMAPHORE_READBACK_DID_NOT_ESTABLISH_OS_OWNERSHIP");
        return false;
    }

    // USBLEGCTLSTS includes RW SMI enables, RO status shadows, RsvdP,
    // RsvdZ, and RW1C status. Write back only RsvdP bits, with all enables and
    // RW1C bits zero, so we disable legacy SMIs without acknowledging status.
    const uint32_t ctlstsBefore = *ctlstsPtr;
    const uint32_t ctlstsWrite =
        xhci_usb_legacy_smi_disable_value(ctlstsBefore);
    *ctlstsPtr = ctlstsWrite;
    mmio_write_barrier();
    const uint32_t ctlstsAfter = *ctlstsPtr;
    if ((ctlstsAfter & XHCI_USBLEGCTLSTS_SMI_ENABLE_MASK) != 0u) {
        s_ownership = XhciOwnershipState::SmiDisableFailure;
        serial_puts("[XHCI] USBLEGCTLSTS SMI disable failed USBLEGSUP=0x");
        serial_hex_n(acquiredLegsup, 8u);
        serial_puts(" before=0x");
        serial_hex_n(ctlstsBefore, 8u);
        serial_puts(" after=0x");
        serial_hex_n(ctlstsAfter, 8u);
        serial_puts("\n");
        diagnostic_stage(modern_input_diagnostics::Stage::BiosOwnership,
                         modern_input_diagnostics::Status::Fail,
                         ctlstsBefore, true, ctlstsAfter, true,
                         0u, 0u, 0u, 0u, false,
                         "USBLEGCTLSTS_SMI_ENABLE_BITS_REMAIN_SET");
        return false;
    }

    s_ownership = XhciOwnershipState::OsOwned;
    modern_input_diagnostics::record_ownership_status(
        s_diagnosticControllerIndex,
        modern_input_diagnostics::OwnershipStatus::OsOwned);
    serial_puts("[XHCI] ownership acquired USBLEGSUP=0x");
    serial_hex_n(acquiredLegsup, 8u);
    serial_puts(" USBLEGCTLSTS=0x");
    serial_hex_n(ctlstsAfter, 8u);
    serial_puts("\n");
    diagnostic_stage(modern_input_diagnostics::Stage::BiosOwnership,
                     modern_input_diagnostics::Status::Pass,
                     acquiredLegsup, true, ctlstsAfter, true);
    return true;
}

// ================================================================
// Controller halt
// ================================================================

static bool controller_mutation_preconditions()
{
    const bool ownershipResolved =
        s_ownership == XhciOwnershipState::NoCapability ||
        s_ownership == XhciOwnershipState::OsOwned;
    return xhci_controller_state_change_allowed(
        false, ownershipResolved, s_dmaWorkspaceExclusive,
        s_diagnosticControllerIndex >= 0);
}

static bool halt_controller()
{
    if (!controller_mutation_preconditions()) {
        diagnostic_stage(modern_input_diagnostics::Stage::ControllerHalt,
                         modern_input_diagnostics::Status::Blocked,
                         0u, false, 0u, false, 0u, 0u, 0u, 0u, false,
                         "DMA_OWNERSHIP_OR_WORKSPACE_PRECONDITION_FAILED");
        return false;
    }
    uint32_t usbcmd = op_read32(XHCI_OP_USBCMD);
    if (!(usbcmd & XHCI_USBCMD_RUN_STOP)) {
        s_haltObservedWithinBound = wait_for_halted(XHCI_HALT_TIMEOUT_MS);
        if (!s_haltObservedWithinBound) {
            s_state = XhciControllerState::Error;
            diagnostic_stage(modern_input_diagnostics::Stage::ControllerHalt,
                             modern_input_diagnostics::Status::Timeout,
                             op_read32(XHCI_OP_USBCMD), true,
                             op_read32(XHCI_OP_USBSTS), true,
                             0u, 0u, 0u, 0u, false,
                             "RUN_STOP_CLEAR_WITHOUT_HCHALTED_READBACK");
            return false;
        }
        s_state = XhciControllerState::Halted;
        serial_puts("[XHCI] controller already halted\n");
        diagnostic_stage(modern_input_diagnostics::Stage::ControllerHalt,
                         modern_input_diagnostics::Status::Pass,
                         usbcmd, true, op_read32(XHCI_OP_USBSTS), true);
        return true;
    }

    // Clear Run/Stop
    op_write32(XHCI_OP_USBCMD, usbcmd & ~XHCI_USBCMD_RUN_STOP);

    s_haltObservedWithinBound = wait_for_halted(XHCI_HALT_TIMEOUT_MS);
    if (!s_haltObservedWithinBound) {
        s_state = XhciControllerState::Error;
        serial_puts("[XHCI] halt timeout\n");
        diagnostic_stage(modern_input_diagnostics::Stage::ControllerHalt,
                         modern_input_diagnostics::Status::Timeout,
                         op_read32(XHCI_OP_USBCMD), true,
                         op_read32(XHCI_OP_USBSTS), true);
        return false;
    }

    s_state = XhciControllerState::Halted;
    serial_puts("[XHCI] controller halted\n");
    diagnostic_stage(modern_input_diagnostics::Stage::ControllerHalt,
                     modern_input_diagnostics::Status::Pass,
                     op_read32(XHCI_OP_USBCMD), true,
                     op_read32(XHCI_OP_USBSTS), true);
    return true;
}

// ================================================================
// Controller reset
// ================================================================

static bool reset_controller()
{
    if (!controller_mutation_preconditions()) {
        diagnostic_stage(modern_input_diagnostics::Stage::ControllerReset,
                         modern_input_diagnostics::Status::Blocked,
                         0u, false, 0u, false, 0u, 0u, 0u, 0u, false,
                         "DMA_OWNERSHIP_OR_WORKSPACE_PRECONDITION_FAILED");
        return false;
    }
    // Reset only after Run/Stop is clear and HCHalted is positively observed.
    if (s_state != XhciControllerState::Halted) {
        if (!halt_controller()) {
            return false;
        }
    }
    if (!xhci_controller_reset_allowed(
            s_haltObservedWithinBound,
            (op_read32(XHCI_OP_USBCMD) & XHCI_USBCMD_RUN_STOP) == 0u,
            (op_read32(XHCI_OP_USBSTS) & XHCI_USBSTS_HCHALTED) != 0u,
            (pci_read16(s_bus, s_dev, s_func, 0x04u) & 0x0004u) == 0u)) {
        diagnostic_stage(modern_input_diagnostics::Stage::ControllerReset,
                         modern_input_diagnostics::Status::Blocked,
                         pci_read16(s_bus, s_dev, s_func, 0x04u), true,
                         op_read32(XHCI_OP_USBSTS), true,
                         0u, 0u, 0u, 0u, false,
                         "RESET_REQUIRES_HALTED_CONTROLLER_WITH_BME_DISABLED");
        return false;
    }

    // Set HCRST
    op_write32(XHCI_OP_USBCMD, op_read32(XHCI_OP_USBCMD) | XHCI_USBCMD_HCRST);
    // Intel xHCI Requirements Specification 1.2 cites a 1 ms post-HCRST
    // delay for affected implementations; one calibrated PIT tick is >=1 ms.
    delay_ms(1u);

    if (!wait_for_reset_complete(1000u)) {
        s_state = XhciControllerState::Error;
        serial_puts("[XHCI] reset timeout\n");
        diagnostic_stage(modern_input_diagnostics::Stage::ControllerReset,
                         modern_input_diagnostics::Status::Timeout,
                         op_read32(XHCI_OP_USBCMD), true,
                         op_read32(XHCI_OP_USBSTS), true);
        return false;
    }
    diagnostic_stage(modern_input_diagnostics::Stage::ControllerReset,
                     modern_input_diagnostics::Status::Pass,
                     op_read32(XHCI_OP_USBCMD), true,
                     op_read32(XHCI_OP_USBSTS), true);

    // Wait for CNR to clear
    if (!wait_for_cnr_clear(1000u)) {
        s_state = XhciControllerState::Error;
        serial_puts("[XHCI] CNR timeout\n");
        diagnostic_stage(modern_input_diagnostics::Stage::ControllerNotReady,
                         modern_input_diagnostics::Status::Timeout,
                         op_read32(XHCI_OP_USBCMD), true,
                         op_read32(XHCI_OP_USBSTS), true);
        return false;
    }

    diagnostic_stage(modern_input_diagnostics::Stage::ControllerNotReady,
                     modern_input_diagnostics::Status::Pass,
                     op_read32(XHCI_OP_USBCMD), true,
                     op_read32(XHCI_OP_USBSTS), true);

    s_state = XhciControllerState::Reset;
    s_controllerResetCompleted = true;
    serial_puts("[XHCI] controller reset complete\n");
    return true;
}

// ================================================================
// Ring initialization
// ================================================================

static void init_command_ring()
{
    for (uint32_t i = 0u; i < COMMAND_RING_SIZE; ++i) {
        s_commandRing[i].parameter = 0;
        s_commandRing[i].status = 0;
        s_commandRing[i].control = 0;
    }

    // Link TRB at the end to wrap the ring
    const uint64_t ringBase = s_dmaAddresses.commandRing;
    s_commandRing[COMMAND_RING_SIZE - 1].parameter = ringBase;
    s_commandRing[COMMAND_RING_SIZE - 1].status = 0;
    s_commandRing[COMMAND_RING_SIZE - 1].control =
        (TRB_TYPE_LINK << 10) | (1u << 1) | s_commandRingCycle;

    s_commandRingIndex = 0;
    s_commandRingCycle = 1;
    s_commandRingPoisoned = false;

    // Program CRCR
    const uint64_t crcr = ringBase | XHCI_CRCR_RCS;
    dma_write_barrier();
    op_write64(XHCI_OP_CRCR, crcr);

    serial_puts("[XHCI] command ring configured\n");
}

static void init_event_ring()
{
    for (uint32_t i = 0u; i < EVENT_RING_SIZE; ++i) {
        s_eventRing[i].eventData = 0;
        s_eventRing[i].status = 0;
        s_eventRing[i].control = 0;
    }

    // ERST
    const uint64_t eventRingBase = s_dmaAddresses.eventRing;
    s_erst[0].ringSegmentBaseAddr = eventRingBase;
    s_erst[0].ringSegmentSize = EVENT_RING_SIZE;
    s_erst[0].reserved = 0;

    s_eventRingIndex = 0;
    s_eventRingCycle = 1;

    serial_puts("[XHCI] event ring memory initialized\n");
}

static void program_event_ring()
{
    const uint64_t erdp = s_dmaAddresses.eventRing;
    const uint64_t erstba = s_dmaAddresses.erst;
    XhciErstRegisterWrite order[3] = {};
    const uint32_t orderCount =
        xhci_erst_register_write_order(order, 3u);
    for (uint32_t i = 0u; i < orderCount; ++i) {
        switch (order[i]) {
            case XhciErstRegisterWrite::Size:
                rt_write32(XHCI_RT_ERSTSZ, ERST_ENTRIES);
                break;
            case XhciErstRegisterWrite::DequeuePointer:
                dma_write_barrier();
                rt_write64(XHCI_RT_ERDP, erdp);
                break;
            case XhciErstRegisterWrite::BaseAddress:
                // ERSTBA is the final publication step after the table,
                // segment, size, and dequeue pointer are initialized.
                dma_write_barrier();
                rt_write64(XHCI_RT_ERSTBA, erstba);
                break;
        }
    }

    serial_puts("[XHCI] event ring configured\n");
}

// ================================================================
// DCBAA initialization
// ================================================================

static void init_dcbaa()
{
    for (uint32_t i = 0u; i < 256u; ++i) {
        s_dcbaa[i] = 0;
    }

    s_dcbaa[0] = s_dmaAddresses.dcbaaScratchpadEntry;

    // Program DCBAAP
    const uint64_t dcbaap = s_dmaAddresses.dcbaa & XHCI_DCBAAP_PTR_MASK;
    dma_write_barrier();
    op_write64(XHCI_OP_DCBAAP, dcbaap);

    serial_puts("[XHCI] DCBAA configured\n");
}

// ================================================================
// Interrupter configuration
// ================================================================

static void init_interrupter()
{
    // Clear IMAN
    rt_write32(XHCI_RT_IMAN, 0);

    // Set IMOD (interrupt moderation)
    rt_write32(XHCI_RT_IMOD, 0);

    serial_puts("[XHCI] interrupter/polling configured\n");
}

// ================================================================
// MaxSlots configuration
// ================================================================

static bool configure_max_slots()
{
    const uint8_t maxSlots = s_caps.maxSlots;
    if (maxSlots == 0u || maxSlots > 255u) {
        serial_puts("[XHCI] invalid MaxSlots\n");
        return false;
    }

    op_write32(XHCI_OP_CONFIG, maxSlots);
    serial_puts("[XHCI] MaxSlots configured: ");
    serial_u32_dec(maxSlots);
    serial_puts("\n");
    return true;
}

// If Run/Stop fails to reach Running, preserve the first failure while making
// one bounded attempt to halt before clearing PCI bus mastering. The xHCI spec
// requires Run/Stop=0 and HCHalted=1 before BME is cleared.
static void quiesce_after_start_failure()
{
    const uint32_t command = op_read32(XHCI_OP_USBCMD);
    op_write32(XHCI_OP_USBCMD, command & ~XHCI_USBCMD_RUN_STOP);
    const bool haltObservedWithinBound = wait_for_halted(XHCI_HALT_TIMEOUT_MS);
    const bool halted = (op_read32(XHCI_OP_USBSTS) & XHCI_USBSTS_HCHALTED) != 0u;
    const bool runStopClear =
        (op_read32(XHCI_OP_USBCMD) & XHCI_USBCMD_RUN_STOP) == 0u;
    if (!xhci_pci_bus_master_disable_allowed(
            haltObservedWithinBound, halted, runStopClear)) {
        serial_puts("[XHCI] post-start-failure quiesce=TIMEOUT bus-master=LEFT_ENABLED\n");
        return;
    }

    uint16_t pciCommand = pci_read16(s_bus, s_dev, s_func, 0x04u);
    if ((pciCommand & 0x0004u) != 0u) {
        pci_write16(s_bus, s_dev, s_func, 0x04u,
                    static_cast<uint16_t>(pciCommand & ~0x0004u));
        pciCommand = pci_read16(s_bus, s_dev, s_func, 0x04u);
    }
    s_pciCommand = pciCommand;
    serial_puts((pciCommand & 0x0004u) == 0u
        ? "[XHCI] post-start-failure quiesce=HALTED bus-master=DISABLED\n"
        : "[XHCI] post-start-failure quiesce=HALTED bus-master=ENABLE_FAILED\n");
}

// ================================================================
// Start controller
// ================================================================

static bool start_controller()
{
    if (!controller_mutation_preconditions() || !s_dmaReady ||
        !s_dmaAuthorized ||
        (pci_read16(s_bus, s_dev, s_func, 0x04u) & 0x0004u) == 0u) {
        diagnostic_stage(modern_input_diagnostics::Stage::ControllerRunning,
                         modern_input_diagnostics::Status::Blocked,
                         pci_read16(s_bus, s_dev, s_func, 0x04u), true,
                         0u, false, 0u, 0u, 0u, 0u, false,
                         "DMA_OWNERSHIP_OR_PCI_BUS_MASTER_PRECONDITION_FAILED");
        return false;
    }
    // Set Run/Stop
    op_write32(XHCI_OP_USBCMD, op_read32(XHCI_OP_USBCMD) | XHCI_USBCMD_RUN_STOP);

    if (!wait_for_running(1000u)) {
        s_state = XhciControllerState::Error;
        serial_puts("[XHCI] start timeout (HCHalted did not clear)\n");
        diagnostic_stage(modern_input_diagnostics::Stage::ControllerRunning,
                         modern_input_diagnostics::Status::Timeout,
                         op_read32(XHCI_OP_USBCMD), true,
                         op_read32(XHCI_OP_USBSTS), true);
        quiesce_after_start_failure();
        return false;
    }

    s_state = XhciControllerState::Running;
    s_running = true;
    serial_puts("[XHCI] controller running\n");
    diagnostic_stage(modern_input_diagnostics::Stage::ControllerRunning,
                     modern_input_diagnostics::Status::Pass,
                     op_read32(XHCI_OP_USBCMD), true,
                     op_read32(XHCI_OP_USBSTS), true);
    return true;
}

// ================================================================
// Event processing
// ================================================================

static bool process_one_event(XhciEventTrb* eventOut)
{
    if (eventOut == nullptr) {
        return false;
    }

    const XhciEventTrb& evt = s_eventRing[s_eventRingIndex];
    const uint32_t cycleBit = evt.control & 0x01u;

    if (cycleBit != s_eventRingCycle) {
        return false; // No more events
    }

    dma_read_barrier();

    *eventOut = evt;
    if (!xhci_event_ring_advance(EVENT_RING_SIZE, &s_eventRingIndex,
                                &s_eventRingCycle)) {
        diagnostic_stage(modern_input_diagnostics::Stage::RingInitialization,
                         modern_input_diagnostics::Status::Blocked,
                         s_eventRingIndex, true, 0u, false,
                         0u, 0u, 0u, 0u, false,
                         "EVENT_RING_CURSOR_INVALID");
        return false;
    }
    return true;
}

static void update_erdp()
{
    const uint64_t erdp = s_dmaAddresses.eventRing +
        static_cast<uint64_t>(s_eventRingIndex) * sizeof(XhciEventTrb);
    uint64_t erdpValue = 0u;
    if (!xhci_encode_erdp(erdp, &erdpValue)) {
        diagnostic_stage(modern_input_diagnostics::Stage::RingInitialization,
                         modern_input_diagnostics::Status::Blocked,
                         0u, false, 0u, false, 0u, 0u, 0u, 0u, false,
                         "EVENT_RING_DEQUEUE_ADDRESS_INVALID");
        return;
    }
    dma_write_barrier();
    rt_write64(XHCI_RT_ERDP, erdpValue);
}

static bool queue_hid_keyboard_report()
{
    if (!s_hidReportsStarted || s_hidTransportFailed ||
        !s_hidEndpointConfigured || s_hidReportOutstanding ||
        s_hidRingState.poisoned) {
        return false;
    }

    uint64_t reportPhysical = 0u;
    if (!dma_region_address(s_hidReportBuf, 8u, 1u, &reportPhysical) ||
        reportPhysical != s_dmaAddresses.hidReportBuf ||
        !xhci_range_within_boundary(reportPhysical, 8u, 0x10000u)) {
        s_hidTransportFailed = true;
        usb_hid::release(s_hidUsbAddress);
        xhci_transfer_ring_poison(&s_hidRingState);
        diagnostic_stage(modern_input_diagnostics::Stage::HidReportDelivery,
                         modern_input_diagnostics::Status::Blocked,
                         8u, true, 0u, false, s_hidSlotId, s_selectedPort,
                         s_hidEndpointId, 0u, false,
                         "HID_REPORT_BUFFER_DMA_VALIDATION_FAILED");
        return false;
    }

    uint32_t indices[1] = {};
    uint8_t cycles[1] = {};
    bool crossedLink = false;
    uint8_t linkCycle = 0u;
    if (!xhci_transfer_ring_reserve(&s_hidRingState, 1u, indices, cycles,
                                    1u, &crossedLink, &linkCycle)) {
        s_hidTransportFailed = true;
        usb_hid::release(s_hidUsbAddress);
        xhci_transfer_ring_poison(&s_hidRingState);
        diagnostic_stage(modern_input_diagnostics::Stage::HidReportDelivery,
                         modern_input_diagnostics::Status::Blocked,
                         s_hidRingState.outstandingTrbs, true, 0u, false,
                         s_hidSlotId, s_selectedPort, s_hidEndpointId,
                         0u, false, "HID_TRANSFER_RING_RESERVATION_FAILED");
        return false;
    }

    const uint32_t index = indices[0];
    s_hidRing[index] = trb_normal(reportPhysical, 8u, true, true);
    s_hidRing[index].control =
        (s_hidRing[index].control & ~0x01u) | cycles[0];
    if (crossedLink) {
        s_hidRing[HID_RING_SIZE - 1u].parameter = s_dmaAddresses.hidRing;
        s_hidRing[HID_RING_SIZE - 1u].status = 0u;
        s_hidRing[HID_RING_SIZE - 1u].control =
            (TRB_TYPE_LINK << 10) | (1u << 1) | linkCycle;
    }

    s_hidOutstandingIndex = index;
    s_hidReportOutstanding = true;
    dma_write_barrier();
    ring_doorbell(s_hidSlotId, s_hidEndpointId);
    return true;
}

static bool hid_report_has_usage(const uint8_t* report, uint8_t usage)
{
    if (report == nullptr || usage == 0u) return false;
    for (uint32_t i = 0u; i < 6u; ++i) {
        if (report[2u + i] == usage) return true;
    }
    return false;
}

static bool handle_hid_transfer_event(const XhciEventTrb& event)
{
    if (!s_hidReportsStarted || !s_hidReportOutstanding ||
        event_transfer_slot_id(event) != s_hidSlotId ||
        event_transfer_ep_id(event) != s_hidEndpointId) {
        return false;
    }

    const uint64_t expectedPointer = s_dmaAddresses.hidRing +
        static_cast<uint64_t>(s_hidOutstandingIndex) * sizeof(XhciTrb);
    if (event_transfer_trb_ptr(event) != expectedPointer) return false;

    const uint8_t completionCode =
        static_cast<uint8_t>(trb_completion_code(event));
    const uint32_t residual = event_transfer_length(event);
    if (residual > 8u ||
        !xhci_transfer_ring_complete(&s_hidRingState, 1u)) {
        s_hidTransportFailed = true;
        usb_hid::release(s_hidUsbAddress);
        s_hidReportOutstanding = false;
        xhci_transfer_ring_poison(&s_hidRingState);
        diagnostic_stage(modern_input_diagnostics::Stage::HidReportDelivery,
                         modern_input_diagnostics::Status::Fail,
                         residual, true, 0u, false, s_hidSlotId, s_selectedPort,
                         s_hidEndpointId, completionCode, true,
                         "HID_TRANSFER_EVENT_RESIDUAL_OR_RING_ACCOUNTING_INVALID");
        return true;
    }
    s_hidReportOutstanding = false;

    const uint32_t transferred = 8u - residual;
    if ((completionCode != CC_SUCCESS && completionCode != CC_SHORT_PACKET) ||
        transferred != 8u) {
        s_hidTransportFailed = true;
        usb_hid::release(s_hidUsbAddress);
        xhci_transfer_ring_poison(&s_hidRingState);
        diagnostic_stage(modern_input_diagnostics::Stage::HidReportDelivery,
                         modern_input_diagnostics::Status::Fail,
                         transferred, true, 0u, false, s_hidSlotId, s_selectedPort,
                         s_hidEndpointId, completionCode, true,
                         "HID_REPORT_COMPLETION_NOT_EXACTLY_EIGHT_BYTES");
        serial_puts("[USB-HID] report transfer failed cc=");
        serial_puts(completion_code_name(completionCode));
        serial_puts(" bytes=");
        serial_u32_dec(transferred);
        serial_puts("\n");
        return true;
    }

    dma_read_barrier();
    const usb_hid::KeyboardReportResult reportResult =
        usb_hid::receive_boot_keyboard_report(
            s_hidUsbAddress, s_hidInterfaceNumber, s_hidReportBuf,
            static_cast<uint16_t>(transferred));
    if (reportResult == usb_hid::KeyboardReportResult::Failed) {
        s_hidTransportFailed = true;
        usb_hid::release(s_hidUsbAddress);
        xhci_transfer_ring_poison(&s_hidRingState);
        diagnostic_stage(modern_input_diagnostics::Stage::HidReportDelivery,
                         modern_input_diagnostics::Status::Fail,
                         transferred, true, 0u, false, s_hidSlotId, s_selectedPort,
                         s_hidEndpointId, completionCode, true,
                         "HID_BOOT_KEYBOARD_REPORT_REJECTED_BY_CLASS_DECODER");
        return true;
    }
    if (reportResult == usb_hid::KeyboardReportResult::Ignored) {
        modern_input_diagnostics::record_keyboard_report(1u, true);
        if (s_hidInvalidReportStreak != 0xFFu) ++s_hidInvalidReportStreak;
        serial_puts("[USB-HID] invalid report ignored streak=");
        serial_u32_dec(s_hidInvalidReportStreak);
        serial_puts(" transitions=none\n");
        if (s_hidInvalidReportStreak >= 3u) {
            s_hidTransportFailed = true;
            usb_hid::release(s_hidUsbAddress);
            s_hidReportOutstanding = false;
            xhci_transfer_ring_poison(&s_hidRingState);
            diagnostic_stage(modern_input_diagnostics::Stage::HidReportDelivery,
                             modern_input_diagnostics::Status::Fail,
                             transferred, true, 0u, false, s_hidSlotId,
                             s_selectedPort, s_hidEndpointId, completionCode,
                             true, "HID_INVALID_REPORT_STREAK");
            return true;
        }
        for (uint32_t i = 0u; i < 8u; ++i) s_hidReportBuf[i] = 0u;
        if (!queue_hid_keyboard_report()) {
            s_hidTransportFailed = true;
            usb_hid::release(s_hidUsbAddress);
            xhci_transfer_ring_poison(&s_hidRingState);
            diagnostic_stage(modern_input_diagnostics::Stage::HidReportDelivery,
                             modern_input_diagnostics::Status::Blocked,
                             0u, false, 0u, false, s_hidSlotId, s_selectedPort,
                             s_hidEndpointId, 0u, false,
                             "HID_REPORT_REQUEUE_FAILED");
        }
        return true;
    }
    if (reportResult == usb_hid::KeyboardReportResult::Retry) {
        modern_input_diagnostics::record_keyboard_report(1u, true);
        s_hidReportRearmDeferred = true;
        for (uint32_t i = 0u; i < 8u; ++i) s_hidReportBuf[i] = 0u;
        serial_puts("[USB-HID] input queue full; report retained for bounded retry\n");
        return true;
    }
    s_hidInvalidReportStreak = 0u;

    bool changed = !s_hidLastReportValid;
    if (s_hidLastReportValid) {
        for (uint8_t bit = 0u; bit < 8u; ++bit) {
            const uint8_t mask = static_cast<uint8_t>(1u << bit);
            if (((s_hidLastReport[0] ^ s_hidReportBuf[0]) & mask) != 0u) {
                changed = true;
                if ((s_hidReportBuf[0] & mask) != 0u) ++s_hidPressCount;
                else ++s_hidReleaseCount;
            }
        }
        for (uint16_t usageValue = 1u; usageValue <= 0xE7u; ++usageValue) {
            const uint8_t usage = static_cast<uint8_t>(usageValue);
            const bool wasDown = hid_report_has_usage(s_hidLastReport, usage);
            const bool isDown = hid_report_has_usage(s_hidReportBuf, usage);
            if (wasDown == isDown) continue;
            changed = true;
            if (isDown) ++s_hidPressCount;
            else ++s_hidReleaseCount;
        }
    } else {
        s_hidLastReportValid = true;
    }
    for (uint32_t i = 0u; i < sizeof(s_hidLastReport); ++i) {
        s_hidLastReport[i] = s_hidReportBuf[i];
    }
    ++s_hidReportCount;
    if (changed || s_hidReportCount == 1u) {
        modern_input_diagnostics::record_hid_keyboard_report(
            s_diagnosticControllerIndex, s_hidReportBuf, s_hidReportCount,
            s_hidPressCount, s_hidReleaseCount, completionCode);
    }
    if (s_hidReportCount == 1u) {
        diagnostic_stage(modern_input_diagnostics::Stage::HidReportDelivery,
                         modern_input_diagnostics::Status::Pass,
                         s_hidReportCount, true, 0u, false, s_hidSlotId,
                         s_selectedPort, s_hidEndpointId,
                         completionCode, true);
    }

    if (changed) {
        serial_puts("[USB-HID] report=");
        for (uint32_t i = 0u; i < sizeof(s_hidReportBuf); ++i) {
            serial_hex_n(s_hidReportBuf[i], 2u);
        }
        serial_puts(" slot=");
        serial_u32_dec(s_hidSlotId);
        serial_puts(" ep=");
        serial_u32_dec(s_hidEndpointId);
        serial_puts(" cc=");
        serial_puts(completion_code_name(completionCode));
        serial_puts(" bytes=");
        serial_u32_dec(transferred);
        serial_puts(" trb=0x");
        kernel::serial::put_hex64(expectedPointer);
        serial_puts(" reports=");
        serial_u32_dec(s_hidReportCount);
        serial_puts(" pressed=");
        serial_u32_dec(s_hidPressCount);
        serial_puts(" released=");
        serial_u32_dec(s_hidReleaseCount);
        serial_puts("\n");
    }

    for (uint32_t i = 0u; i < 8u; ++i) s_hidReportBuf[i] = 0u;
    if (!queue_hid_keyboard_report()) {
        s_hidTransportFailed = true;
        usb_hid::release(s_hidUsbAddress);
        xhci_transfer_ring_poison(&s_hidRingState);
        diagnostic_stage(modern_input_diagnostics::Stage::HidReportDelivery,
                         modern_input_diagnostics::Status::Blocked,
                         0u, false, 0u, false, s_hidSlotId, s_selectedPort,
                         s_hidEndpointId, 0u, false,
                         "HID_REPORT_REQUEUE_FAILED");
    }
    return true;
}

static uint32_t process_events()
{
    uint32_t processed = 0u;
    XhciEventTrb evt;

    while (process_one_event(&evt)) {
        const uint32_t type = trb_type(reinterpret_cast<const XhciTrb&>(evt));
        const uint32_t cc = trb_completion_code(evt);

        if (type == TRB_TYPE_PORT_STATUS_CHANGE) {
            const XhciPortStatusChangeEvent& psc =
                reinterpret_cast<const XhciPortStatusChangeEvent&>(evt);
            const uint8_t portId = trb_port_id(psc);
            serial_puts("[XHCI] port status change port=");
            serial_u32_dec(portId);
            serial_puts(" cc=");
            serial_puts(completion_code_name((uint8_t)cc));
            serial_puts("\n");
        } else if (type == TRB_TYPE_COMMAND_COMP) {
            serial_puts("[XHCI] command completion slot=");
            serial_u32_dec(event_cmd_comp_slot_id(evt));
            serial_puts(" cc=");
            serial_puts(completion_code_name((uint8_t)cc));
            serial_puts("\n");
        } else if (type == TRB_TYPE_TRANSFER_EVENT &&
                   handle_hid_transfer_event(evt)) {
            // HID reports are logged only when decoded state changes.
        } else if (type == TRB_TYPE_TRANSFER_EVENT) {
            serial_puts("[XHCI] transfer event slot=");
            serial_u32_dec(event_transfer_slot_id(evt));
            serial_puts(" ep=");
            serial_u32_dec(event_transfer_ep_id(evt));
            serial_puts(" len=");
            serial_u32_dec(event_transfer_length(evt));
            serial_puts(" cc=");
            serial_puts(completion_code_name((uint8_t)cc));
            serial_puts("\n");
        } else {
            serial_puts("[XHCI] event type=");
            serial_u32_dec(type);
            serial_puts(" cc=");
            serial_puts(completion_code_name((uint8_t)cc));
            serial_puts("\n");
        }

        ++processed;
    }

    update_erdp();
    return processed;
}

// ================================================================
// Enumeration DMA structures (Section 12)
// ================================================================

static XhciTransferRingState s_ep0RingState = {};

static uint32_t context_size()
{
    return s_caps.csz ? XHCI_CONTEXT_SIZE_64 : XHCI_CONTEXT_SIZE_32;
}

// ================================================================
// Command submission and event waiting (Sections 6, 14)
// ================================================================

struct CommandResult {
    bool     valid;
    uint8_t  completionCode;
    uint8_t  slotId;
    uint64_t trbPtr;
};

static bool submit_command(const XhciTrb& cmd, CommandResult* result, uint32_t timeoutMs)
{
    if (result != nullptr) {
        result->valid = false;
        result->completionCode = 0;
        result->slotId = 0;
        result->trbPtr = 0;
    }

    if (s_commandRingPoisoned ||
        s_commandRingIndex >= COMMAND_RING_SIZE - 1u) return false;

    const uint32_t submittedIndex = s_commandRingIndex;
    const uint64_t expectedTrbPtr = s_dmaAddresses.commandRing +
        static_cast<uint64_t>(submittedIndex) * sizeof(XhciTrb);
    XhciTrb trb = cmd;
    trb.control &= ~0x01u;
    trb.control |= s_commandRingCycle;
    s_commandRing[s_commandRingIndex] = trb;

    bool ringWrapped = false;
    if (!xhci_command_ring_advance(COMMAND_RING_SIZE, &s_commandRingIndex,
                                   &s_commandRingCycle, &ringWrapped)) {
        diagnostic_stage(modern_input_diagnostics::Stage::RingInitialization,
                         modern_input_diagnostics::Status::Blocked,
                         s_commandRingIndex, true, 0u, false,
                         0u, 0u, 0u, 0u, false,
                         "COMMAND_RING_CURSOR_INVALID");
        return false;
    }

    // The Link TRB carries the producer cycle at the Link itself. Its TC bit
    // causes the controller to toggle after fetching it, so it gets the old
    // cycle even though software's cursor has already advanced to the next.
    if (ringWrapped) {
        uint32_t linkControl = s_commandRing[COMMAND_RING_SIZE - 1u].control;
        linkControl = (linkControl & ~0x01u) |
            xhci_link_cycle_before_toggle(s_commandRingCycle);
        s_commandRing[COMMAND_RING_SIZE - 1u].control = linkControl;
    }

    dma_write_barrier();
    ring_doorbell(0u, 0u);

    const uint64_t startTick = kernel::pit::ticks();
    do {
        XhciEventTrb evt;
        while (process_one_event(&evt)) {
            if (trb_type(reinterpret_cast<const XhciTrb&>(evt)) == TRB_TYPE_COMMAND_COMP) {
                const uint64_t completedTrbPtr = event_cmd_comp_trb_ptr(evt);
                if (!xhci_command_completion_matches(
                        completedTrbPtr, expectedTrbPtr)) {
                    update_erdp();
                    continue;
                }
                if (result != nullptr) {
                    result->valid = true;
                    result->completionCode = static_cast<uint8_t>(trb_completion_code(evt));
                    result->slotId = event_cmd_comp_slot_id(evt);
                    result->trbPtr = completedTrbPtr;
                }
                update_erdp();
                return true;
            }
        }
        if (timeout_elapsed(startTick, timeoutMs)) break;
        wait_for_timer_progress();
    } while (true);

    update_erdp();
    // A command may still complete after timeout. Quarantine this ring so a
    // later submission cannot overwrite a command that the xHC may still own.
    s_commandRingPoisoned = true;
    return false;
}

// ================================================================
// Enable Slot (Section 6)
// ================================================================

static bool enable_slot(uint8_t* slotIdOut)
{
    if (slotIdOut != nullptr) {
        *slotIdOut = 0;
    }

    CommandResult result;
    if (!submit_command(trb_enable_slot(0), &result, 1000u)) {
        serial_puts("[XHCI] Enable Slot timeout\n");
        diagnostic_stage(modern_input_diagnostics::Stage::EnableSlot,
                         modern_input_diagnostics::Status::Timeout,
                         1000u, true);
        return false;
    }

    if (result.completionCode != CC_SUCCESS) {
        serial_puts("[XHCI] Enable Slot failed cc=");
        serial_puts(completion_code_name(result.completionCode));
        serial_puts("\n");
        diagnostic_stage(modern_input_diagnostics::Stage::EnableSlot,
                         modern_input_diagnostics::Status::Fail,
                         result.completionCode, false, 0u, false,
                         0u, 0u, 0u, result.completionCode, true);
        return false;
    }

    if (result.slotId == 0u || result.slotId > s_caps.maxSlots) {
        serial_puts("[XHCI] Enable Slot invalid slot id=");
        serial_u32_dec(result.slotId);
        serial_puts("\n");
        diagnostic_stage(modern_input_diagnostics::Stage::EnableSlot,
                         modern_input_diagnostics::Status::Fail,
                         result.slotId, true, 0u, false,
                         result.slotId, 0u, 0u, result.completionCode,
                         result.completionCode != 0u);
        return false;
    }

    if (slotIdOut != nullptr) {
        *slotIdOut = result.slotId;
    }

    serial_puts("[XHCI] Enable Slot -> slot ");
    serial_u32_dec(result.slotId);
    serial_puts("\n");
    diagnostic_stage(modern_input_diagnostics::Stage::EnableSlot,
                     modern_input_diagnostics::Status::Pass,
                     0u, false, 0u, false, result.slotId, 0u,
                     0u, result.completionCode, true);
    return true;
}

// ================================================================
// Port debounce and reset (xHCI Section 4.19)
// ================================================================

static bool debounce_port_connection(uint8_t portIndex)
{
    const uint32_t stableTicks = timeout_ticks(100u);
    const uint64_t overallStart = kernel::pit::ticks();
    uint64_t connectedStart = 0u;
    bool trackingConnected = false;
    while (!timeout_elapsed(overallStart, 3000u)) {
        const uint32_t portsc = port_read32(portIndex, XHCI_PORT_SC);
        const bool connected = (portsc & XHCI_PORTSC_CCS) != 0u;
        const uint64_t now = kernel::pit::ticks();
        if (connected) {
            if (!trackingConnected) {
                connectedStart = now;
                trackingConnected = true;
            } else if (now - connectedStart >= stableTicks) {
                return true;
            }
        } else {
            trackingConnected = false;
        }
        wait_for_timer_progress();
    }
    return false;
}

static bool reset_port(uint8_t portIndex)
{
    uint32_t portsc = port_read32(portIndex, XHCI_PORT_SC);
    const uint8_t speed = portsc_get_speed(portsc);
    const bool warmReset = speed == XHCI_SPEED_SUPER ||
                           speed == XHCI_SPEED_SUPER_PLUS;
    // PORTSC change bits are write-one-to-clear. Preserve only Port Power
    // when requesting reset so this operation does not erase unrelated
    // connect/link change evidence collected by the diagnostic snapshot.
    const uint32_t resetRequest = (portsc & XHCI_PORTSC_PP) |
        (warmReset ? XHCI_PORTSC_WPR : XHCI_PORTSC_PR);
    port_write32(portIndex, XHCI_PORT_SC, resetRequest);

    const uint32_t completionBit =
        warmReset ? XHCI_PORTSC_WRC : XHCI_PORTSC_PRC;
    const uint32_t timeoutMs = warmReset ? 1000u : 500u;
    const uint64_t start = kernel::pit::ticks();
    do {
        portsc = port_read32(portIndex, XHCI_PORT_SC);
        if ((portsc & completionBit) != 0u) {
            delay_ms(10u);
            serial_puts("[XHCI] port reset complete port=");
            serial_u32_dec(portIndex);
            serial_puts("\n");
            diagnostic_stage(modern_input_diagnostics::Stage::PortReset,
                             modern_input_diagnostics::Status::Pass,
                             0u, false, portsc, true, 0u, portIndex);
            return true;
        }
        if (timeout_elapsed(start, timeoutMs)) break;
        wait_for_timer_progress();
    } while (true);

    serial_puts("[XHCI] port reset timeout port=");
    serial_u32_dec(portIndex);
    serial_puts("\n");
    diagnostic_stage(modern_input_diagnostics::Stage::PortReset,
                     modern_input_diagnostics::Status::Timeout,
                     0u, false, portsc, true, 0u, portIndex);
    return false;
}

// ================================================================
// Address Device (Section 8)
// ================================================================

static uint32_t initial_max_packet_size(uint8_t speed)
{
    switch (speed) {
        case XHCI_SPEED_LOW:
        case XHCI_SPEED_FULL:       return 8u;
        case XHCI_SPEED_HIGH:       return 64u;
        case XHCI_SPEED_SUPER:
        case XHCI_SPEED_SUPER_PLUS: return 512u;
        default:                    return 8u;
    }
}

static bool address_device(uint8_t slotId, uint8_t port, uint8_t speed)
{
    const uint32_t ctxSize = context_size();
    if (!xhci_transfer_ring_initialize(&s_ep0RingState,
                                        EP0_RING_SIZE, 1u)) return false;

    for (uint32_t i = 0u; i < INPUT_CTX_SIZE; ++i) {
        s_inputCtx[i] = 0;
    }

    uint32_t* icc = reinterpret_cast<uint32_t*>(s_inputCtx);
    icc[0] = 0u;
    icc[1] = XHCI_ADD_CONTEXT_FLAG_SLOT | XHCI_ADD_CONTEXT_FLAG_EP0;

    uint32_t* slotCtx = reinterpret_cast<uint32_t*>(s_inputCtx + ctxSize);
    slotCtx[0] = slot_ctx_set_speed(0u, speed) | slot_ctx_set_context_entries(0u, 1u);
    slotCtx[1] = slot_ctx_set_root_port(0u, port);
    slotCtx[2] = slot_ctx_set_interrupter_target(0u, 0u);

    uint32_t* ep0Ctx = reinterpret_cast<uint32_t*>(s_inputCtx + 2u * ctxSize);
    const uint32_t mps = initial_max_packet_size(speed);
    ep0Ctx[1] = ep_ctx_set_type(0u, XHCI_EP_TYPE_CONTROL) |
                ep_ctx_set_cerr(0u, 3u) |
                ep_ctx_set_max_packet_size(0u, mps);
    const uint64_t ep0RingPhys = s_dmaAddresses.ep0Ring;
    const uint64_t ep0Dequeue = ep_ctx_set_dequeue_cycle(
        ep0RingPhys, s_ep0RingState.producerCycle);
    ep0Ctx[2] = static_cast<uint32_t>(ep0Dequeue & 0xFFFFFFFFu);
    ep0Ctx[3] = static_cast<uint32_t>(ep0Dequeue >> 32);
    ep0Ctx[4] = ep_ctx_set_avg_trb_length(0u, 8u);

    for (uint32_t i = 0u; i < EP0_RING_SIZE; ++i) {
        s_ep0Ring[i].parameter = 0;
        s_ep0Ring[i].status = 0;
        s_ep0Ring[i].control = 0;
    }
    s_ep0Ring[EP0_RING_SIZE - 1u].parameter = ep0RingPhys;
    s_ep0Ring[EP0_RING_SIZE - 1u].control =
        (TRB_TYPE_LINK << 10) | (1u << 1) |
        s_ep0RingState.producerCycle;

    const uint64_t devCtxPhys = s_dmaAddresses.deviceCtx;
    if (slotId < 256u) {
        s_dcbaa[slotId] = devCtxPhys & XHCI_DCBAAP_PTR_MASK;
    }

    const uint64_t inputCtxPhys = s_dmaAddresses.inputCtx;
    dma_write_barrier();
    CommandResult result;
    if (!submit_command(trb_address_device(inputCtxPhys, false, slotId), &result, 1000u)) {
        serial_puts("[XHCI] Address Device timeout slot=");
        serial_u32_dec(slotId);
        serial_puts("\n");
        diagnostic_stage(modern_input_diagnostics::Stage::AddressDevice,
                         modern_input_diagnostics::Status::Timeout,
                         1000u, true, 0u, false, slotId, port);
        return false;
    }

    if (result.completionCode != CC_SUCCESS) {
        serial_puts("[XHCI] Address Device failed slot=");
        serial_u32_dec(slotId);
        serial_puts(" cc=");
        serial_puts(completion_code_name(result.completionCode));
        serial_puts("\n");
        diagnostic_stage(modern_input_diagnostics::Stage::AddressDevice,
                         modern_input_diagnostics::Status::Fail,
                         result.completionCode, false, 0u, false,
                         slotId, port, 0u, result.completionCode, true);
        return false;
    }

    serial_puts("[XHCI] Address Device slot=");
    serial_u32_dec(slotId);
    serial_puts(" success\n");
    diagnostic_stage(modern_input_diagnostics::Stage::AddressDevice,
                     modern_input_diagnostics::Status::Pass,
                     0u, false, 0u, false, slotId, port,
                     0u, result.completionCode, true);
    return true;
}

static bool evaluate_ep0_max_packet_size(uint8_t slotId, uint8_t speed,
                                         uint8_t descriptorMps)
{
    uint32_t updatedMps = 0u;
    if (!xhci_ep0_mps_from_descriptor(speed, descriptorMps, &updatedMps)) {
        diagnostic_stage(modern_input_diagnostics::Stage::AddressDevice,
                         modern_input_diagnostics::Status::Fail,
                         descriptorMps, true, 0u, false, slotId,
                         s_selectedPort, 1u, 0u, false,
                         "DEVICE_DESCRIPTOR_EP0_MPS_INVALID_FOR_SPEED");
        return false;
    }
    if (updatedMps == initial_max_packet_size(speed)) return true;

    const uint32_t ctxSize = context_size();
    for (uint32_t i = 0u; i < INPUT_CTX_SIZE; ++i) s_inputCtx[i] = 0u;
    uint32_t* icc = reinterpret_cast<uint32_t*>(s_inputCtx);
    icc[1] = XHCI_ADD_CONTEXT_FLAG_EP0;

    uint32_t* ep0Input = reinterpret_cast<uint32_t*>(
        s_inputCtx + 2u * ctxSize);
    const uint32_t* ep0Output = reinterpret_cast<const uint32_t*>(
        s_deviceCtx + ctxSize);
    for (uint32_t i = 0u; i < ctxSize / sizeof(uint32_t); ++i) {
        ep0Input[i] = ep0Output[i];
    }
    ep0Input[1] = ep_ctx_set_max_packet_size(ep0Input[1], updatedMps);

    dma_write_barrier();
    CommandResult result;
    if (!submit_command(trb_evaluate_context(s_dmaAddresses.inputCtx, slotId),
                        &result, 1000u)) {
        diagnostic_stage(modern_input_diagnostics::Stage::AddressDevice,
                         modern_input_diagnostics::Status::Timeout,
                         1000u, true, 0u, false, slotId,
                         s_selectedPort, 1u);
        return false;
    }
    if (result.completionCode != CC_SUCCESS) {
        diagnostic_stage(modern_input_diagnostics::Stage::AddressDevice,
                         modern_input_diagnostics::Status::Fail,
                         result.completionCode, true, 0u, false, slotId,
                         s_selectedPort, 1u, result.completionCode, true,
                         "EVALUATE_CONTEXT_REJECTED_EP0_MPS_UPDATE");
        return false;
    }
    return true;
}

// ================================================================
// EP0 control transfer (Section 9)
// ================================================================

struct ControlTransferResult {
    bool     valid;
    uint8_t  completionCode;
    uint32_t bytesTransferred;
};

static bool ep0_control_transfer(uint8_t slotId, const UsbControlRequest& req,
                                  const void* dataOut, void* dataIn,
                                  ControlTransferResult* result)
{
    if (result != nullptr) {
        result->valid = false;
        result->completionCode = 0;
        result->bytesTransferred = 0;
    }

    const bool hasDataStage = (req.wLength > 0u);
    const bool dataInDir = req.dataIn;
    if (req.wLength > CONTROL_BUF_SIZE) {
        diagnostic_stage(modern_input_diagnostics::Stage::ControlTransfer,
                         modern_input_diagnostics::Status::Blocked,
                         req.wLength, true, 0u, false, slotId,
                         0u, 1u, 0u, false,
                         "CONTROL_TRANSFER_EXCEEDS_QUALIFIED_BUFFER");
        return false;
    }

    usb::SetupPacket setup;
    setup.bmRequestType = req.bmRequestType;
    setup.bRequest      = req.bRequest;
    setup.wValue        = req.wValue;
    setup.wIndex        = req.wIndex;
    setup.wLength       = req.wLength;

    const uint8_t trt = hasDataStage ? (dataInDir ? 2u : 3u) : 0u;

    XhciTrb transferTrbs[3] = {};
    uint32_t trbCount = 0u;
    transferTrbs[trbCount++] = trb_setup_stage(setup, trt, false);

    if (hasDataStage) {
        const void* dataBuffer = dataInDir ? dataIn : dataOut;
        if (dataBuffer != s_controlBuf) {
            diagnostic_stage(modern_input_diagnostics::Stage::ControlTransfer,
                             modern_input_diagnostics::Status::Blocked,
                             req.wLength, true, 0u, false,
                             slotId, 0u, 1u, 0u, false,
                             "CONTROL_BUFFER_NOT_IN_EXCLUSIVE_DMA_WORKSPACE");
            return false;
        }
        uint64_t bufPhys = 0u;
        if (!dma_region_address(dataBuffer, req.wLength, 1u, &bufPhys)) {
            diagnostic_stage(modern_input_diagnostics::Stage::ControlTransfer,
                             modern_input_diagnostics::Status::Blocked,
                             req.wLength, true, 0u, false,
                             slotId, 0u, 1u, 0u, false,
                             "CONTROL_DMA_BUFFER_OUTSIDE_VERIFIED_KERNEL_IMAGE");
            return false;
        }
        if (!xhci_range_within_boundary(bufPhys, req.wLength, 0x10000u)) {
            diagnostic_stage(modern_input_diagnostics::Stage::ControlTransfer,
                             modern_input_diagnostics::Status::Blocked,
                             req.wLength, true, 0u, false,
                             slotId, 0u, 1u, 0u, false,
                             "CONTROL_BUFFER_CROSSES_XHCI_64K_BOUNDARY");
            return false;
        }
        transferTrbs[trbCount++] =
            trb_data_stage(bufPhys, req.wLength, dataInDir, false, true);
    }

    const bool statusIn = hasDataStage ? !dataInDir : true;
    transferTrbs[trbCount++] = trb_status_stage(statusIn, true);

    uint32_t trbIndices[3] = {};
    uint8_t trbCycles[3] = {};
    bool crossedLink = false;
    uint8_t linkCycle = 0u;
    if (!xhci_transfer_ring_reserve(
            &s_ep0RingState, trbCount, trbIndices, trbCycles, 3u,
            &crossedLink, &linkCycle)) {
        diagnostic_stage(modern_input_diagnostics::Stage::ControlTransfer,
                         modern_input_diagnostics::Status::Blocked,
                         s_ep0RingState.outstandingTrbs, true, 0u, false,
                         slotId, 0u, 1u, 0u, false,
                         s_ep0RingState.poisoned
                            ? "EP0_RING_QUARANTINED_AFTER_TIMEOUT"
                            : "EP0_TRANSFER_RING_FULL_OR_CURSOR_INVALID");
        return false;
    }

    const uint64_t ep0RingPhys = s_dmaAddresses.ep0Ring;
    for (uint32_t i = 0u; i < trbCount; ++i) {
        transferTrbs[i].control =
            (transferTrbs[i].control & ~0x01u) | trbCycles[i];
        s_ep0Ring[trbIndices[i]] = transferTrbs[i];
    }
    if (crossedLink) {
        s_ep0Ring[EP0_RING_SIZE - 1u].parameter = ep0RingPhys;
        s_ep0Ring[EP0_RING_SIZE - 1u].status = 0u;
        s_ep0Ring[EP0_RING_SIZE - 1u].control =
            (TRB_TYPE_LINK << 10) | (1u << 1) | linkCycle;
    }

    dma_write_barrier();
    ring_doorbell(slotId, 1u);
    serial_puts("[XHCI] EP0 request queued slot=");
    serial_u32_dec(slotId);
    serial_puts(" request=0x");
    serial_hex_n(req.bRequest, 2u);
    serial_puts(" value=0x");
    serial_hex_n(req.wValue, 4u);
    serial_puts(" index=");
    serial_u32_dec(req.wIndex);
    serial_puts(" length=");
    serial_u32_dec(req.wLength);
    serial_puts(" firstTrb=");
    kernel::serial::put_hex64(ep0RingPhys +
        static_cast<uint64_t>(trbIndices[0]) * sizeof(XhciTrb));
    serial_puts("\n");

    const uint64_t startTick = kernel::pit::ticks();
    do {
        XhciEventTrb evt;
        while (process_one_event(&evt)) {
            if (trb_type(reinterpret_cast<const XhciTrb&>(evt)) == TRB_TYPE_TRANSFER_EVENT) {
                const uint8_t evtSlot = event_transfer_slot_id(evt);
                const uint8_t evtEp   = event_transfer_ep_id(evt);
                const uint8_t cc      = static_cast<uint8_t>(trb_completion_code(evt));
                const uint32_t residual = event_transfer_length(evt);
                const uint64_t eventPointer = event_transfer_trb_ptr(evt);

                if (evtSlot == slotId && evtEp == 1u &&
                    xhci_transfer_event_matches(eventPointer, ep0RingPhys,
                                                trbIndices, trbCount)) {
                    update_erdp();
                    serial_puts("[XHCI] EP0 completion slot=");
                    serial_u32_dec(slotId);
                    serial_puts(" request=0x");
                    serial_hex_n(req.bRequest, 2u);
                    serial_puts(" cc=");
                    serial_puts(completion_code_name(cc));
                    serial_puts(" residual=");
                    serial_u32_dec(residual);
                    serial_puts(" eventTrb=");
                    kernel::serial::put_hex64(eventPointer);
                    serial_puts("\n");
                    if (residual > req.wLength ||
                        !xhci_transfer_ring_complete(&s_ep0RingState, trbCount)) {
                        xhci_transfer_ring_poison(&s_ep0RingState);
                        diagnostic_stage(modern_input_diagnostics::Stage::ControlTransfer,
                                         modern_input_diagnostics::Status::Fail,
                                         residual, true, 0u, false, slotId,
                                         0u, evtEp, cc, true,
                                         "TRANSFER_EVENT_RESIDUAL_OR_RING_ACCOUNTING_INVALID");
                        return false;
                    }
                    if (result != nullptr) {
                        result->valid = (cc == CC_SUCCESS || cc == CC_SHORT_PACKET);
                        result->completionCode = cc;
                        result->bytesTransferred = req.wLength - residual;
                    }
                    if (cc == CC_SUCCESS || cc == CC_SHORT_PACKET) {
                        diagnostic_stage(modern_input_diagnostics::Stage::ControlTransfer,
                                         modern_input_diagnostics::Status::Pass,
                                         residual, true, 0u, false, slotId,
                                         0u, evtEp, cc, true);
                        return true;
                    }
                    diagnostic_stage(modern_input_diagnostics::Stage::ControlTransfer,
                                     modern_input_diagnostics::Status::Fail,
                                     residual, true, 0u, false, slotId,
                                     0u, evtEp, cc, true);
                    serial_puts("[XHCI] control transfer failed cc=");
                    serial_puts(completion_code_name(cc));
                    serial_puts("\n");
                    return false;
                }
                update_erdp();
            }
        }
        if (timeout_elapsed(startTick, req.timeoutMs)) break;
        wait_for_timer_progress();
    } while (true);

    update_erdp();
    xhci_transfer_ring_poison(&s_ep0RingState);
    serial_puts("[XHCI] control transfer timeout slot=");
    serial_u32_dec(slotId);
    serial_puts("\n");
    diagnostic_stage(modern_input_diagnostics::Stage::ControlTransfer,
                     modern_input_diagnostics::Status::Timeout,
                     req.timeoutMs, true, 0u, false, slotId,
                     0u, 1u, 0u, false,
                     "EP0_RING_QUARANTINED_AFTER_TIMEOUT");
    return false;
}

// ================================================================
// GET_DESCRIPTOR (Section 10)
// ================================================================

static bool get_device_descriptor(uint8_t slotId, uint8_t speed,
                                    uint8_t* buf, uint32_t len,
                                    UsbDeviceDescriptorInfo* info)
{
    if (buf == nullptr || info == nullptr) {
        return false;
    }

    UsbControlRequest req = usb_get_device_descriptor_request(static_cast<uint16_t>(len));
    ControlTransferResult result;

    if (!ep0_control_transfer(slotId, req, nullptr, buf, &result)) {
        serial_puts("[XHCI] GET_DESCRIPTOR(Device) failed slot=");
        serial_u32_dec(slotId);
        serial_puts(" cc=");
        serial_puts(completion_code_name(result.completionCode));
        serial_puts("\n");
        diagnostic_stage(modern_input_diagnostics::Stage::DeviceDescriptor,
                         result.completionCode == 0u
                             ? modern_input_diagnostics::Status::Timeout
                             : modern_input_diagnostics::Status::Fail,
                         0u, false, 0u, false, slotId,
                         s_selectedPort,
                         1u, result.completionCode,
                         result.completionCode != 0u);
        return false;
    }

    if (len < 18u) {
        const bool validPrefix = validate_usb_device_descriptor_prefix(
            buf, result.bytesTransferred, speed);
        modern_input_diagnostics::record_device_descriptor(
            s_diagnosticControllerIndex, true, false, 0u, 0u);
        diagnostic_stage(modern_input_diagnostics::Stage::DeviceDescriptor,
                         validPrefix ? modern_input_diagnostics::Status::Pass
                                     : modern_input_diagnostics::Status::Fail,
                         result.bytesTransferred, !validPrefix, 0u, false,
                         slotId, 0u, 1u);
        if (!validPrefix) {
            serial_puts("[XHCI] GET_DESCRIPTOR(Device) invalid 8-byte prefix\n");
            return false;
        }
        return true;
    }

    *info = validate_usb_device_descriptor(buf, result.bytesTransferred, speed);
    modern_input_diagnostics::record_device_descriptor(
        s_diagnosticControllerIndex, true, info->valid,
        info->valid ? info->idVendor : 0u,
        info->valid ? info->idProduct : 0u);
    if (!info->valid) {
        serial_puts("[XHCI] GET_DESCRIPTOR(Device) invalid descriptor\n");
        diagnostic_stage(modern_input_diagnostics::Stage::DeviceDescriptor,
                         modern_input_diagnostics::Status::Fail,
                         result.bytesTransferred, true, 0u, false,
                         slotId, 0u, 1u);
        return false;
    }

    serial_puts("[XHCI] GET_DESCRIPTOR(Device) success\n");
    diagnostic_stage(modern_input_diagnostics::Stage::DeviceDescriptor,
                     modern_input_diagnostics::Status::Pass,
                     result.bytesTransferred, true, 0u, false,
                     slotId, 0u, 1u);
    return true;
}

static UsbControlRequest make_control_request(uint8_t requestType,
                                              uint8_t request,
                                              uint16_t value,
                                              uint16_t index,
                                              uint16_t length,
                                              bool dataIn)
{
    UsbControlRequest req = {};
    req.bmRequestType = requestType;
    req.bRequest = request;
    req.wValue = value;
    req.wIndex = index;
    req.wLength = length;
    req.dataIn = dataIn;
    req.timeoutMs = 1000u;
    return req;
}

static bool execute_exact_control_request(uint8_t slotId,
                                          const UsbControlRequest& request,
                                          void* data,
                                          ControlTransferResult* result)
{
    ControlTransferResult transfer = {};
    if (!ep0_control_transfer(slotId, request,
                              request.dataIn ? nullptr : data,
                              request.dataIn ? data : nullptr,
                              &transfer)) {
        if (result != nullptr) *result = transfer;
        return false;
    }
    if (result != nullptr) *result = transfer;
    const bool completionOk = transfer.valid &&
        (transfer.completionCode == CC_SUCCESS ||
         (request.wLength != 0u &&
          transfer.completionCode == CC_SHORT_PACKET));
    return completionOk &&
        (request.wLength == 0u || transfer.bytesTransferred == request.wLength);
}

static void log_hid_descriptor_bytes(const char* label,
                                     const uint8_t* bytes,
                                     uint16_t length)
{
    serial_puts("[USB-HID] ");
    serial_puts(label);
    serial_puts(" length=");
    serial_u32_dec(length);
    serial_puts(" bytes=");
    for (uint16_t i = 0u; i < length; ++i) serial_hex_n(bytes[i], 2u);
    serial_puts("\n");
}

static bool configure_hid_interrupt_endpoint(uint8_t slotId, uint8_t speed,
                                              const usb_hid::BootKeyboardConfiguration& config,
                                              uint8_t* endpointIdOut)
{
    if (speed == XHCI_SPEED_SUPER || speed == XHCI_SPEED_SUPER_PLUS) {
        diagnostic_stage(modern_input_diagnostics::Stage::HidDiscovery,
                         modern_input_diagnostics::Status::Unsupported,
                         speed, true, 0u, false, slotId, s_selectedPort,
                         0u, 0u, false,
                         "SUPERSPEED_HID_COMPANION_DESCRIPTOR_UNSUPPORTED");
        return false;
    }
    if (endpointIdOut == nullptr || config.maxPacketSize < 8u ||
        config.maxPacketSize > HID_REPORT_BUF_SIZE) {
        diagnostic_stage(modern_input_diagnostics::Stage::HidDiscovery,
                         modern_input_diagnostics::Status::Blocked,
                         config.maxPacketSize, true, 0u, false,
                         slotId, s_selectedPort, 0u, 0u, false,
                         "INTERRUPT_IN_PACKET_SIZE_OUT_OF_BOUNDS");
        return false;
    }

    uint8_t endpointId = 0u;
    uint32_t endpointContext[16] = {};
    const uint32_t ctxSize = context_size();
    const uint32_t contextDwords = ctxSize / sizeof(uint32_t);
    if (contextDwords > 16u ||
        !xhci_build_interrupt_in_endpoint_context(
            speed, config.endpointAddress, config.maxPacketSize,
            config.interval, 8u, s_dmaAddresses.hidRing, 1u,
            endpointContext, contextDwords, &endpointId) || endpointId > 31u) {
        diagnostic_stage(modern_input_diagnostics::Stage::HidDiscovery,
                         modern_input_diagnostics::Status::Blocked,
                         config.endpointAddress, true, 0u, false,
                         slotId, s_selectedPort, 0u, 0u, false,
                         "INTERRUPT_IN_ENDPOINT_CONTEXT_INVALID");
        return false;
    }

    for (uint32_t i = 0u; i < INPUT_CTX_SIZE; ++i) s_inputCtx[i] = 0u;
    uint32_t* inputControl = reinterpret_cast<uint32_t*>(s_inputCtx);
    inputControl[1] = XHCI_ADD_CONTEXT_FLAG_SLOT | (1u << endpointId);

    uint32_t* inputSlot = reinterpret_cast<uint32_t*>(s_inputCtx + ctxSize);
    const uint32_t* outputSlot = reinterpret_cast<const uint32_t*>(s_deviceCtx);
    for (uint32_t i = 0u; i < contextDwords; ++i) inputSlot[i] = outputSlot[i];
    inputSlot[0] = slot_ctx_set_context_entries(inputSlot[0], endpointId);

    uint32_t* inputEndpoint = reinterpret_cast<uint32_t*>(
        s_inputCtx + static_cast<uint32_t>(endpointId + 1u) * ctxSize);
    for (uint32_t i = 0u; i < contextDwords; ++i) {
        inputEndpoint[i] = endpointContext[i];
    }

    dma_write_barrier();
    CommandResult command = {};
    if (!submit_command(trb_configure_endpoint(s_dmaAddresses.inputCtx, slotId),
                        &command, 1000u)) {
        diagnostic_stage(modern_input_diagnostics::Stage::HidDiscovery,
                         modern_input_diagnostics::Status::Timeout,
                         1000u, true, 0u, false, slotId, s_selectedPort,
                         endpointId, 0u, false,
                         "CONFIGURE_ENDPOINT_COMMAND_TIMEOUT");
        return false;
    }
    if (!command.valid || command.completionCode != CC_SUCCESS) {
        diagnostic_stage(modern_input_diagnostics::Stage::HidDiscovery,
                         modern_input_diagnostics::Status::Fail,
                         command.completionCode, true, 0u, false,
                         slotId, s_selectedPort, endpointId,
                         command.completionCode, true,
                         "CONFIGURE_ENDPOINT_COMMAND_REJECTED");
        return false;
    }
    serial_puts("[USB-HID] configure-endpoint PASS slot=");
    serial_u32_dec(slotId);
    serial_puts(" ep=");
    serial_u32_dec(endpointId);
    serial_puts(" cc=");
    serial_puts(completion_code_name(command.completionCode));
    serial_puts(" interval=");
    serial_u32_dec(ep_ctx_interval(endpointContext[0]));
    serial_puts(" maxEsit=");
    serial_u32_dec(ep_ctx_max_esit_payload_low(endpointContext[4]));
    serial_puts(" avgTrb=");
    serial_u32_dec(ep_ctx_avg_trb_length(endpointContext[4]));
    serial_puts(" entries=");
    serial_u32_dec(endpointId);
    serial_puts("\n");

    UsbControlRequest setConfiguration = make_control_request(
        0x00u, 0x09u, config.configurationValue, 0u, 0u, false);
    ControlTransferResult transfer = {};
    if (!execute_exact_control_request(slotId, setConfiguration, nullptr,
                                       &transfer)) {
        diagnostic_stage(modern_input_diagnostics::Stage::HidDiscovery,
                         modern_input_diagnostics::Status::Fail,
                         transfer.completionCode, true, 0u, false,
                         slotId, s_selectedPort, endpointId,
                         transfer.completionCode, true,
                         "SET_CONFIGURATION_FAILED_AFTER_CONFIGURE_ENDPOINT");
        return false;
    }
    serial_puts("[USB-HID] set-configuration PASS value=");
    serial_u32_dec(config.configurationValue);
    serial_puts(" cc=");
    serial_puts(completion_code_name(transfer.completionCode));
    serial_puts("\n");

    *endpointIdOut = endpointId;
    s_hidEndpointConfigured = true;
    return true;
}

static bool discover_and_configure_boot_keyboard(uint8_t slotId, uint8_t speed,
                                                  uint8_t usbAddress,
                                                  uint8_t configurationCount)
{
    s_hidKeyboardReady = false;
    s_hidEndpointConfigured = false;
    s_hidTransportFailed = false;
    if (configurationCount == 0u) {
        diagnostic_stage(modern_input_diagnostics::Stage::HidDiscovery,
                         modern_input_diagnostics::Status::Unsupported,
                         0u, false, 0u, false, slotId, s_selectedPort,
                         0u, 0u, false, "DEVICE_ADVERTISES_NO_CONFIGURATIONS");
        return false;
    }

    ControlTransferResult transfer = {};
    UsbControlRequest configHeaderRequest = make_control_request(
        0x80u, 0x06u, static_cast<uint16_t>(usb::DESC_CONFIGURATION << 8),
        0u, 9u, true);
    for (uint32_t i = 0u; i < CONTROL_BUF_SIZE; ++i) s_controlBuf[i] = 0u;
    if (!execute_exact_control_request(slotId, configHeaderRequest,
                                       s_controlBuf, &transfer) ||
        s_controlBuf[0] != 9u || s_controlBuf[1] != usb::DESC_CONFIGURATION) {
        diagnostic_stage(modern_input_diagnostics::Stage::HidDiscovery,
                         modern_input_diagnostics::Status::Fail,
                         transfer.bytesTransferred, true, 0u, false,
                         slotId, s_selectedPort, 1u,
                         transfer.completionCode, transfer.valid,
                         "GET_CONFIGURATION_DESCRIPTOR_HEADER_FAILED");
        return false;
    }

    const uint16_t totalLength = usb_hid::usb_hid_read_le16(s_controlBuf + 2u);
    if (totalLength < 9u || totalLength > CONTROL_BUF_SIZE) {
        diagnostic_stage(modern_input_diagnostics::Stage::HidDiscovery,
                         modern_input_diagnostics::Status::Blocked,
                         totalLength, true, 0u, false, slotId, s_selectedPort,
                         1u, 0u, false,
                         "CONFIGURATION_DESCRIPTOR_TOTAL_LENGTH_OUT_OF_BOUNDS");
        return false;
    }

    UsbControlRequest fullConfigRequest = make_control_request(
        0x80u, 0x06u, static_cast<uint16_t>(usb::DESC_CONFIGURATION << 8),
        0u, totalLength, true);
    for (uint32_t i = 0u; i < CONTROL_BUF_SIZE; ++i) s_controlBuf[i] = 0u;
    if (!execute_exact_control_request(slotId, fullConfigRequest,
                                       s_controlBuf, &transfer)) {
        diagnostic_stage(modern_input_diagnostics::Stage::HidDiscovery,
                         modern_input_diagnostics::Status::Fail,
                         transfer.bytesTransferred, true, 0u, false,
                         slotId, s_selectedPort, 1u,
                         transfer.completionCode, transfer.valid,
                         "GET_COMPLETE_CONFIGURATION_DESCRIPTOR_FAILED");
        return false;
    }
    log_hid_descriptor_bytes("CONFIGURATION_DESCRIPTOR", s_controlBuf,
                             totalLength);

    usb_hid::BootKeyboardConfiguration config = {};
    if (!usb_hid::parse_boot_keyboard_configuration(
            s_controlBuf, totalLength, &config)) {
        diagnostic_stage(modern_input_diagnostics::Stage::HidDiscovery,
                         modern_input_diagnostics::Status::Unsupported,
                         totalLength, true, 0u, false, slotId, s_selectedPort,
                         0u, transfer.completionCode, true,
                         "NO_UNIQUE_BOUNDED_BOOT_KEYBOARD_CONFIGURATION");
        serial_puts("[USB-HID] no boot keyboard accepted from configuration\n");
        return false;
    }

    serial_puts("[USB-HID] boot keyboard iface=");
    serial_u32_dec(config.interfaceNumber);
    serial_puts(" alt=");
    serial_u32_dec(config.alternateSetting);
    serial_puts(" class=0x");
    serial_hex_n(config.interfaceClass, 2u);
    serial_puts(" subclass=0x");
    serial_hex_n(config.interfaceSubClass, 2u);
    serial_puts(" protocol=0x");
    serial_hex_n(config.interfaceProtocol, 2u);
    serial_puts(" endpoints=");
    serial_u32_dec(config.interfaceEndpointCount);
    serial_puts(" hidVersion=0x");
    serial_hex_n(config.hidVersion, 4u);
    serial_puts(" endpoint=0x");
    serial_hex_n(config.endpointAddress, 2u);
    serial_puts(" mps=");
    serial_u32_dec(config.maxPacketSize);
    serial_puts(" interval=");
    serial_u32_dec(config.interval);
    serial_puts(" reportLength=");
    serial_u32_dec(config.reportDescriptorLength);
    serial_puts(" configuration=");
    serial_u32_dec(config.configurationValue);
    serial_puts(" interfaces=");
    serial_u32_dec(config.interfaceCount);
    serial_puts(" attributes=0x");
    serial_hex_n(config.attributes, 2u);
    serial_puts(" maxPower=");
    serial_u32_dec(config.maxPower);
    serial_puts("\n");

    uint8_t endpointId = 0u;
    if (!configure_hid_interrupt_endpoint(slotId, speed, config,
                                          &endpointId)) {
        return false;
    }

    UsbControlRequest reportDescriptorRequest = make_control_request(
        0x81u, 0x06u,
        static_cast<uint16_t>((usb::DESC_HID_REPORT << 8) | 0u),
        config.interfaceNumber, config.reportDescriptorLength, true);
    for (uint32_t i = 0u; i < CONTROL_BUF_SIZE; ++i) s_controlBuf[i] = 0u;
    if (!execute_exact_control_request(slotId, reportDescriptorRequest,
                                       s_controlBuf, &transfer) ||
        !usb_hid::validate_keyboard_report_descriptor(
            s_controlBuf, static_cast<uint16_t>(transfer.bytesTransferred),
            config.reportDescriptorLength)) {
        diagnostic_stage(modern_input_diagnostics::Stage::HidDiscovery,
                         modern_input_diagnostics::Status::Fail,
                         transfer.bytesTransferred, true, 0u, false,
                         slotId, s_selectedPort, endpointId,
                         transfer.completionCode, transfer.valid,
                         "HID_REPORT_DESCRIPTOR_FETCH_OR_VALIDATION_FAILED");
        return false;
    }
    log_hid_descriptor_bytes("REPORT_DESCRIPTOR", s_controlBuf,
                             config.reportDescriptorLength);

    UsbControlRequest setProtocol = make_control_request(
        0x21u, 0x0Bu, 0u, config.interfaceNumber, 0u, false);
    if (!execute_exact_control_request(slotId, setProtocol, nullptr, &transfer)) {
        diagnostic_stage(modern_input_diagnostics::Stage::HidDiscovery,
                         modern_input_diagnostics::Status::Fail,
                         transfer.completionCode, true, 0u, false,
                         slotId, s_selectedPort, endpointId,
                         transfer.completionCode, transfer.valid,
                         "HID_SET_PROTOCOL_BOOT_FAILED");
        return false;
    }
    serial_puts("[USB-HID] set-protocol PASS mode=boot cc=");
    serial_puts(completion_code_name(transfer.completionCode));
    serial_puts("\n");

    UsbControlRequest setIdle = make_control_request(
        0x21u, 0x0Au, 0u, config.interfaceNumber, 0u, false);
    if (!execute_exact_control_request(slotId, setIdle, nullptr, &transfer)) {
        diagnostic_stage(modern_input_diagnostics::Stage::HidDiscovery,
                         modern_input_diagnostics::Status::Fail,
                         transfer.completionCode, true, 0u, false,
                         slotId, s_selectedPort, endpointId,
                         transfer.completionCode, transfer.valid,
                         "HID_SET_IDLE_FAILED");
        return false;
    }
    serial_puts("[USB-HID] set-idle PASS cc=");
    serial_puts(completion_code_name(transfer.completionCode));
    serial_puts("\n");

    s_hidSlotId = slotId;
    s_hidUsbAddress = usbAddress;
    s_hidInterfaceNumber = config.interfaceNumber;
    s_hidEndpointId = endpointId;
    s_hidEndpointAddress = config.endpointAddress;
    s_hidMaxPacketSize = config.maxPacketSize;
    s_hidInterval = config.interval;
    modern_input_diagnostics::record_hid_keyboard_configuration(
        s_diagnosticControllerIndex, usbAddress, config.interfaceNumber,
        config.endpointAddress, endpointId, config.maxPacketSize,
        config.interval, config.reportDescriptorLength);
    s_hidKeyboardReady = true;
    diagnostic_stage(modern_input_diagnostics::Stage::HidDiscovery,
                     modern_input_diagnostics::Status::Pass,
                     config.reportDescriptorLength, true, 0u, false,
                     slotId, s_selectedPort, endpointId,
                     transfer.completionCode, true);
    serial_puts("[USB-HID] discovery/configuration PASS address=");
    serial_u32_dec(usbAddress);
    serial_puts(" slot=");
    serial_u32_dec(slotId);
    serial_puts(" endpointId=");
    serial_u32_dec(endpointId);
    serial_puts("\n");
    return true;
}

// ================================================================
// Enumeration orchestration (Section 5)
// ================================================================

static bool enumerate_first_device(EnumeratedDevice* out)
{
    if (out != nullptr) {
        out->valid = false;
    }

    if (!s_running) {
        serial_puts("[XHCI] enumerate: controller not running\n");
        return false;
    }
    if (!s_dmaReady) {
        serial_puts("[XHCI] enumerate: DMA prerequisites were not satisfied\n");
        diagnostic_stage(modern_input_diagnostics::Stage::DmaPrerequisites,
                         modern_input_diagnostics::Status::Blocked);
        return false;
    }

    uint8_t port = 0u;
    uint32_t connectedPorts = 0u;
    for (uint32_t portValue = 1u; portValue <= s_portCount; ++portValue) {
        const uint8_t p = static_cast<uint8_t>(portValue);
        XhciPortStatus ps;
        if (port_status(p, &ps)) {
            if (ps.connected) {
                ++connectedPorts;
                if (port == 0u) port = p;
            }
        }
    }
    s_selectedPort = port;
    modern_input_diagnostics::record_root_ports(
        s_diagnosticControllerIndex, s_portCount, connectedPorts, port);
    diagnostic_stage(modern_input_diagnostics::Stage::RootPorts,
                     modern_input_diagnostics::Status::Pass,
                     connectedPorts, true);

    if (port == 0u) {
        serial_puts("[XHCI] enumerate: no connected port\n");
        return false;
    }

    if (!debounce_port_connection(port)) {
        serial_puts("[XHCI] enumerate: port connection did not stabilize\n");
        diagnostic_stage(modern_input_diagnostics::Stage::PortReset,
                         modern_input_diagnostics::Status::Timeout,
                         0u, false, port_read32(port, XHCI_PORT_SC), true,
                         0u, port, 0u, 0u, false,
                         "PORT_CONNECTION_DID_NOT_STABILIZE_WITHIN_3_SECONDS");
        return false;
    }

    serial_puts("[XHCI] enumerate: port ");
    serial_u32_dec(port);
    serial_puts(" connected speed=");
    serial_puts(speed_name(portsc_get_speed(port_read32(port, XHCI_PORT_SC))));
    serial_puts("\n");

    if (!reset_port(port)) {
        return false;
    }

    uint8_t slotId = 0u;
    if (!enable_slot(&slotId)) {
        return false;
    }

    XhciPortStatus ps;
    port_status(port, &ps);
    const uint8_t speed = ps.speed;

    if (!address_device(slotId, port, speed)) {
        return false;
    }

    UsbDeviceDescriptorInfo info;

    if (!get_device_descriptor(slotId, speed, s_controlBuf, 8u, &info)) {
        return false;
    }

    serial_puts("[XHCI] device descriptor prefix speed=");
    serial_u32_dec(speed);
    serial_puts(" ep0Mps=");
    serial_u32_dec(s_controlBuf[7]);
    serial_puts(" bytes=");
    for (uint32_t i = 0u; i < 8u; ++i) serial_hex_n(s_controlBuf[i], 2u);
    serial_puts("\n");

    if (!evaluate_ep0_max_packet_size(slotId, speed, s_controlBuf[7])) {
        serial_puts("[XHCI] device descriptor EP0 max-packet-size rejected speed=");
        serial_u32_dec(speed);
        serial_puts(" ep0Mps=");
        serial_u32_dec(s_controlBuf[7]);
        serial_puts("\n");
        return false;
    }
    serial_puts("[XHCI] device descriptor EP0 max-packet-size accepted\n");

    if (!get_device_descriptor(slotId, speed, s_controlBuf, 18u, &info)) {
        return false;
    }
    serial_puts("[XHCI] full device descriptor accepted configurations=");
    serial_u32_dec(info.numConfigurations);
    serial_puts("\n");

    const uint32_t* outputSlotContext =
        reinterpret_cast<const uint32_t*>(s_deviceCtx);
    const uint8_t usbAddress = static_cast<uint8_t>(
        slot_ctx_usb_address(outputSlotContext[3]));
    if (usbAddress == 0u) {
        diagnostic_stage(modern_input_diagnostics::Stage::AddressDevice,
                         modern_input_diagnostics::Status::Fail,
                         0u, false, 0u, false, slotId, port,
                         1u, 0u, false,
                         "ADDRESS_DEVICE_OUTPUT_SLOT_HAS_ZERO_USB_ADDRESS");
        return false;
    }

    if (out != nullptr) {
        out->valid = true;
        out->slotId = slotId;
        out->usbAddress = usbAddress;
        out->port = port;
        out->speed = speed;
        out->descriptor = info;
    }

    serial_puts("[USB] VID=");
    serial_hex_n(info.idVendor, 4u);
    serial_puts(" PID=");
    serial_hex_n(info.idProduct, 4u);
    serial_puts(" class=");
    serial_hex_n(info.deviceClass, 2u);
    serial_puts(" mps0=");
    serial_u32_dec(info.maxPacketSize0);
    serial_puts(" configs=");
    serial_u32_dec(info.numConfigurations);
    serial_puts("\n");

    if (info.deviceClass == 0x09u) {
        serial_puts("[USB] device is a hub; downstream enumeration deferred to INPUT4\n");
    }

    (void)discover_and_configure_boot_keyboard(
        slotId, speed, usbAddress, info.numConfigurations);

    return true;
}

#endif // ARCH_HAS_PORT_IO

} // anonymous namespace

// ================================================================
// Public interface
// ================================================================

bool init()
{
    modern_input_diagnostics::record_boot_milestone(
        modern_input_diagnostics::BootStage::XhciInitEntered);
    modern_input_diagnostics::Snapshot bootSnapshot = {};
    modern_input_diagnostics::copy_snapshot(&bootSnapshot);
    serial_puts("BOOT: XHCI_INIT_ENTERED sequence=");
    kernel::serial::put_hex64(bootSnapshot.bootSequence);
    serial_puts(" snapshot=");
    kernel::serial::put_hex64(bootSnapshot.snapshotSequence);
    serial_puts("\n");
    if (s_initialized || s_initializationAttempted) {
        return s_running;
    }
    s_initializationAttempted = true;
    s_dmaWorkspaceExclusive = false;
    s_dmaReady = false;
    s_dmaAuthorized = false;
    s_dmaWorkspaceQualified = false;
    s_dmaProtectionQualified = false;
    s_haltObservedWithinBound = false;
    s_controllerResetCompleted = false;

    serial_puts("[XHCI] init begin\n");

#if ARCH_HAS_PORT_IO
    if (kernel::pit::ticks_per_second() == 0u) {
        diagnostic_stage(modern_input_diagnostics::Stage::BiosOwnership,
                         modern_input_diagnostics::Status::Blocked,
                         0u, false, 0u, false, 0u, 0u, 0u, 0u, false,
                         "CALIBRATED_PIT_CLOCK_UNAVAILABLE");
        serial_puts("[XHCI] initialization blocked: PIT timing is unavailable\n");
        return false;
    }
    if (!find_xhci_controller()) {
        serial_puts("[XHCI] PCI device not found\n");
        return false;
    }
    modern_input_diagnostics::Snapshot selectedSnapshot = {};
    modern_input_diagnostics::copy_snapshot(&selectedSnapshot);
    s_dmaWorkspaceExclusive =
        s_diagnosticControllerIndex >= 0 &&
        s_diagnosticControllerIndex == selectedSnapshot.selectedControllerIndex;
    serial_puts("[XHCI] PCI device found\n");

    s_pciBar0 = pci_read32(s_bus, s_dev, s_func, 0x10u);
    s_pciBar1 = pci_read32(s_bus, s_dev, s_func, 0x14u);
    s_pciCommand = pci_read16(s_bus, s_dev, s_func, 0x04u);
    s_bmeEnabledOnEntry = (s_pciCommand & 0x0004u) != 0u;
    serial_puts("[XHCI] PCI BME on entry=");
    serial_puts(s_bmeEnabledOnEntry ? "enabled\n" : "disabled\n");
    const bool barIoSpace = (s_pciBar0 & 0x01u) != 0u;
    const uint8_t barType = static_cast<uint8_t>((s_pciBar0 >> 1) & 0x03u);
    const bool barIs64 = !barIoSpace && barType == 0x02u;
    const bool barPrefetchable = !barIoSpace && (s_pciBar0 & 0x08u) != 0u;
    modern_input_diagnostics::record_mmio_configuration(
        s_diagnosticControllerIndex, s_pciBar0, s_pciBar1, s_pciCommand,
        barType, barIoSpace, barIs64, barPrefetchable);

    static const uint64_t kInitialCapabilitySpan =
        static_cast<uint64_t>(XHCI_CAP_DWORD_COUNT) * sizeof(uint32_t);
    const XhciBarInfo initialBar = validate_mmio_bar(
        s_pciBar0, s_pciBar1, kInitialCapabilitySpan);
    if (!initialBar.valid) {
        modern_input_diagnostics::record_mmio_mapping(
            s_diagnosticControllerIndex, "initial PCI BAR decode",
            kInitialCapabilitySpan, false,
            0u, 0u, initialBar.reason);
        serial_puts("[XHCI] initial BAR validation failed: ");
        serial_puts(initialBar.reason);
        serial_puts("\n");
        diagnostic_stage(modern_input_diagnostics::Stage::BarMmio,
                         modern_input_diagnostics::Status::Fail,
                         0u, false, 0u, false, 0u, 0u, 0u, 0u, false,
                         initialBar.reason);
        return false;
    }
    modern_input_diagnostics::record_mmio_base(s_diagnosticControllerIndex,
                                               initialBar.base);
    if (!enable_pci_memory_space(initialBar)) {
        static const char* reason = "PCI memory-space decoding is disabled after enable attempt";
        modern_input_diagnostics::record_mmio_mapping(
            s_diagnosticControllerIndex, "PCI command memory-enable readback",
            kInitialCapabilitySpan, false,
            0u, 0u, reason);
        diagnostic_stage(modern_input_diagnostics::Stage::BarMmio,
                         modern_input_diagnostics::Status::Fail,
                         0u, false, 0u, false, 0u, 0u, 0u, 0u, false,
                         reason);
        serial_puts("[XHCI] PCI memory-space decoding could not be enabled\n");
        return false;
    }
    if (!map_initial_capabilities(initialBar)) {
        return false;
    }

    if (!parse_capabilities()) {
        return false;
    }

    if (!validate_bar()) {
        return false;
    }

    if (!acquire_ownership()) {
        return false;
    }

    if (!halt_controller()) {
        return false;
    }

    // BME may be active on entry while firmware still owns live queues. The
    // OS first requests ownership and observes HCHalted; only then is it safe
    // to clear BME. This is a quiescence action, not an authorization of new
    // controller DMA, and readback must confirm BME=0 before reset/qualifying
    // direct-physical DMA addresses.
    if (!disable_pci_bus_master_after_halt()) {
        const uint16_t command = pci_read16(s_bus, s_dev, s_func, 0x04u);
        const uint32_t status = op_read32(XHCI_OP_USBSTS);
        serial_puts("[XHCI] unsafe to continue after halt; BME readback=0x");
        serial_hex_n(command, 4u);
        serial_puts(" USBSTS=0x");
        serial_hex_n(status, 8u);
        serial_puts("\n");
        diagnostic_stage(modern_input_diagnostics::Stage::DmaPrerequisites,
                         modern_input_diagnostics::Status::Blocked,
                         command, true, status, true,
                         0u, 0u, 0u, 0u, false,
                         "BUS_MASTER_NOT_DISABLED_AFTER_VERIFIED_HALT");
        return false;
    }

    if (!reset_controller()) {
        return false;
    }

    // Qualify all addresses, memory protection and VT-d/RMRR requirements
    // only after ownership, halt, reset, and BME-off are established.
    if (!validate_dma_prerequisites()) {
        return false;
    }

    if (!configure_max_slots()) {
        diagnostic_stage(modern_input_diagnostics::Stage::RingInitialization,
                         modern_input_diagnostics::Status::Blocked,
                         s_caps.maxSlots, true);
        return false;
    }

    init_dcbaa();
    init_command_ring();
    init_event_ring();
    init_interrupter();

    if (!enable_pci_bus_master()) {
        diagnostic_stage(modern_input_diagnostics::Stage::RingInitialization,
                         modern_input_diagnostics::Status::Blocked,
                         pci_read16(s_bus, s_dev, s_func, 0x04u), true,
                         0u, false, 0u, 0u, 0u, 0u, false,
                         "PCI_BUS_MASTER_ENABLE_FAILED_AFTER_DMA_VALIDATION");
        serial_puts("[XHCI] PCI bus mastering blocked after DMA validation and ring memory setup\n");
        return false;
    }
    s_pciCommand = pci_read16(s_bus, s_dev, s_func, 0x04u);

    // Publishing ERSTBA causes some controllers to fetch the ERST immediately.
    // All DMA addresses and ring memory are validated and initialized above;
    // bus mastering must be enabled before that final publication step.
    program_event_ring();
    diagnostic_stage(modern_input_diagnostics::Stage::RingInitialization,
                     modern_input_diagnostics::Status::Pass);

    if (!start_controller()) {
        return false;
    }

    uint32_t connectedPorts = 0u;
    uint8_t firstConnectedPort = 0u;
    bool rootPortReadFailed = false;
    uint8_t failedRootPort = 0u;
    serial_puts("[XHCI] ROOT_PORTS bdf=");
    serial_hex_n(s_bus, 2u);
    kernel::serial::putc(':');
    serial_hex_n(s_dev, 2u);
    kernel::serial::putc('.');
    serial_hex_n(s_func, 1u);
    serial_puts(" count=");
    serial_u32_dec(s_portCount);
    serial_puts("\n");
    for (uint32_t portValue = 1u; portValue <= s_portCount; ++portValue) {
        const uint8_t port = static_cast<uint8_t>(portValue);
        XhciPortStatus status;
        serial_puts("[XHCI] ROOT_PORT bdf=");
        serial_hex_n(s_bus, 2u);
        kernel::serial::putc(':');
        serial_hex_n(s_dev, 2u);
        kernel::serial::putc('.');
        serial_hex_n(s_func, 1u);
        serial_puts(" index=");
        serial_u32_dec(port);
        if (!port_status(port, &status)) {
            serial_puts(" status=READ_FAILED\n");
            rootPortReadFailed = true;
            if (failedRootPort == 0u) failedRootPort = port;
            continue;
        }
        if (status.connected) {
            ++connectedPorts;
            if (firstConnectedPort == 0u) firstConnectedPort = port;
        }
        serial_puts(" connected=");
        serial_puts(status.connected ? "yes" : "no");
        serial_puts(" enabled=");
        serial_puts(status.enabled ? "yes" : "no");
        serial_puts(" speed=");
        serial_u32_dec(status.speed);
        serial_puts(" link=");
        serial_u32_dec(status.linkState);
        serial_puts(" raw=0x");
        serial_hex_n(status.rawStatus, 8u);
        serial_puts(" changes=CSC:");
        serial_puts(status.connectChange ? "1" : "0");
        serial_puts(",PRC:");
        serial_puts(status.resetChange ? "1" : "0");
        serial_puts(",PLC:");
        serial_puts(status.linkStateChange ? "1" : "0");
        serial_puts(",CEC:");
        serial_puts(status.configError ? "1" : "0");
        serial_puts(",OCA:");
        serial_puts(status.overCurrent ? "1" : "0");
        serial_puts(",WPR:");
        serial_puts(status.warmReset ? "1" : "0");
        serial_puts(" removable=");
        serial_puts(status.deviceRemovable ? "yes\n" : "no\n");
    }
    modern_input_diagnostics::record_root_ports(
        s_diagnosticControllerIndex, s_portCount, connectedPorts,
        firstConnectedPort);
    diagnostic_stage(modern_input_diagnostics::Stage::RootPorts,
                     rootPortReadFailed
                         ? modern_input_diagnostics::Status::Fail
                         : modern_input_diagnostics::Status::Pass,
                     rootPortReadFailed ? failedRootPort : connectedPorts,
                     true, 0u, false, 0u, failedRootPort, 0u, 0u, false,
                     rootPortReadFailed ? "ROOT_PORT_STATUS_READ_FAILED" : nullptr);

    s_initialized = true;
    serial_puts("[XHCI] init complete\n");
    return true;
#else
    serial_puts("[XHCI] not supported on this architecture\n");
    return false;
#endif
}

bool is_running()
{
    return s_running;
}

uint32_t poll_events()
{
#if ARCH_HAS_PORT_IO
    if (!s_running) {
        return 0u;
    }
    if (s_hidReportRearmDeferred && s_hidReportsStarted &&
        !s_hidTransportFailed && !s_hidReportOutstanding) {
        s_hidReportRearmDeferred = false;
        if (!queue_hid_keyboard_report()) {
            s_hidTransportFailed = true;
            usb_hid::release(s_hidUsbAddress);
            diagnostic_stage(modern_input_diagnostics::Stage::HidReportDelivery,
                             modern_input_diagnostics::Status::Blocked,
                             0u, false, 0u, false, s_hidSlotId, s_selectedPort,
                             s_hidEndpointId, 0u, false,
                             "HID_REPORT_DEFERRED_REQUEUE_FAILED");
        }
    }
    return process_events();
#else
    return 0u;
#endif
}

XhciControllerState get_state()
{
    return s_state;
}

XhciOwnershipState get_ownership_state()
{
    return s_ownership;
}

uint8_t port_count()
{
    return s_portCount;
}

bool port_status(uint8_t portIndex, XhciPortStatus* out)
{
    if (out == nullptr || portIndex == 0u || portIndex > s_portCount) {
        return false;
    }

#if ARCH_HAS_PORT_IO
    const uint32_t portsc = port_read32(portIndex, XHCI_PORT_SC);
    *out = decode_port_status(portIndex, portsc);
    return true;
#else
    return false;
#endif
}

uint64_t mmio_base()
{
    return s_mmioPhysicalBase;
}

const XhciCapabilities* capabilities()
{
    return &s_caps;
}

// Set the kernel physical base for DMA address translation.  Must be called
// before enumerate_device() on UEFI boot (see pci_audio::set_kernel_physical_base).
void set_kernel_physical_base(uint64_t physicalBase)
{
    if (physicalBase != 0u) {
        s_kernelPhysicalBase = physicalBase;
        s_kernelPhysicalBaseValid = true;
    } else {
        s_kernelPhysicalBaseValid = false;
    }
}

void set_acpi_dma_remapping_state(bool scanValid, bool remappingTablePresent)
{
    s_acpiDmaRemappingScanValid = scanValid;
    s_acpiDmaRemappingTablePresent = scanValid && remappingTablePresent;
}

void set_uefi_memory_map(const uint8_t* bytes, uint64_t entryCount,
                         uint64_t descriptorSize)
{
    s_uefiMemoryMap.bytes = bytes;
    s_uefiMemoryMap.entryCount = entryCount;
    s_uefiMemoryMap.descriptorSize = descriptorSize;
    if (!dma_memory::valid_view(s_uefiMemoryMap)) {
        s_uefiMemoryMap = {};
    }
}

// Enumerate the first connected USB device: port reset, Enable Slot,
// Address Device, GET_DESCRIPTOR(Device).  Returns true on success.
bool enumerate_device(EnumeratedDevice* out)
{
#if ARCH_HAS_PORT_IO
    return enumerate_first_device(out);
#else
    (void)out;
    return false;
#endif
}

bool start_hid_keyboard_reports()
{
#if ARCH_HAS_PORT_IO && ARCH_HAS_USB
    if (!s_hidKeyboardReady || !s_hidEndpointConfigured ||
        s_hidReportsStarted || s_hidTransportFailed) {
        return false;
    }
    if (!usb_hid::register_boot_keyboard_transport(
            s_hidUsbAddress, s_hidInterfaceNumber)) {
        diagnostic_stage(modern_input_diagnostics::Stage::HidReportDelivery,
                         modern_input_diagnostics::Status::Blocked,
                         0u, false, 0u, false, s_hidSlotId, s_selectedPort,
                         s_hidEndpointId, 0u, false,
                         "GENERIC_HID_KEYBOARD_REGISTRATION_FAILED");
        return false;
    }

    for (uint32_t i = 0u; i < HID_RING_SIZE; ++i) {
        s_hidRing[i] = {};
    }
    s_hidRing[HID_RING_SIZE - 1u].parameter = s_dmaAddresses.hidRing;
    s_hidRing[HID_RING_SIZE - 1u].status = 0u;
    s_hidRing[HID_RING_SIZE - 1u].control =
        (TRB_TYPE_LINK << 10) | (1u << 1) | 1u;
    for (uint32_t i = 0u; i < HID_REPORT_BUF_SIZE; ++i) {
        s_hidReportBuf[i] = 0u;
    }
    for (uint32_t i = 0u; i < sizeof(s_hidLastReport); ++i) {
        s_hidLastReport[i] = 0u;
    }
    s_hidLastReportValid = true;
    s_hidReportCount = 0u;
    s_hidPressCount = 0u;
    s_hidReleaseCount = 0u;
    s_hidInvalidReportStreak = 0u;
    s_hidReportRearmDeferred = false;
    s_hidReportOutstanding = false;
    if (!xhci_transfer_ring_initialize(&s_hidRingState, HID_RING_SIZE, 1u)) {
        s_hidTransportFailed = true;
        usb_hid::release(s_hidUsbAddress);
        return false;
    }
    s_hidReportsStarted = true;
    if (!queue_hid_keyboard_report()) {
        s_hidReportsStarted = false;
        s_hidTransportFailed = true;
        usb_hid::release(s_hidUsbAddress);
        return false;
    }
    serial_puts("[USB-HID] interrupt-IN reports started endpoint=");
    serial_u32_dec(s_hidEndpointId);
    serial_puts(" address=0x");
    serial_hex_n(s_hidEndpointAddress, 2u);
    serial_puts(" maxPacket=");
    serial_u32_dec(s_hidMaxPacketSize);
    serial_puts(" ring=0x");
    kernel::serial::put_hex64(s_dmaAddresses.hidRing);
    serial_puts(" ringTrbs=");
    serial_u32_dec(HID_RING_SIZE - 1u);
    serial_puts(" cycle=1 reportDma=0x");
    kernel::serial::put_hex64(s_dmaAddresses.hidReportBuf);
    serial_puts(" reportBytes=8 interval=");
    serial_u32_dec(s_hidInterval);
    serial_puts(" usbAddress=");
    serial_u32_dec(s_hidUsbAddress);
    serial_puts("\n");
    return true;
#else
    return false;
#endif
}

} // namespace controller
} // namespace xhci
} // namespace usb
} // namespace kernel
