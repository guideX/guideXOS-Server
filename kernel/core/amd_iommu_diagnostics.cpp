#include "include/kernel/amd_iommu.h"

#include "include/kernel/amd_ivrs.h"
#include "include/kernel/mmio.h"
#include "include/kernel/modern_input_diagnostics.h"
#include "include/kernel/msi.h"
#include "include/kernel/serial_debug.h"
#include "include/kernel/iommu_route_validation.h"
#include "iommu_service_internal.h"

namespace kernel {
namespace amd_iommu {
namespace {

static amd_ivrs::Table s_table = {};
static uintptr_t s_ivrsProvenance = 0;
static unsigned s_serviceScanStarted = 0;

static uint16_t requester_id(uint8_t bus, uint8_t device, uint8_t function)
{
    return static_cast<uint16_t>((static_cast<uint16_t>(bus) << 8u) |
                                  (static_cast<uint16_t>(device) << 3u) |
                                  static_cast<uint16_t>(function & 7u));
}

static void log_route(const modern_input_diagnostics::ControllerSnapshot& controller,
                      const amd_ivrs::Route& route)
{
    serial::puts("[IOMMU] xHCI ");
    serial::put_hex8(controller.bus);
    serial::puts(":");
    serial::put_hex8(controller.device);
    serial::puts(".");
    serial::put_hex8(controller.function);
    serial::puts(" seg=");
    serial::put_hex16(route.segment);
    serial::puts(" rid=");
    serial::put_hex16(route.requesterId);
    if (route.effectiveRequesterId != route.requesterId) {
        serial::puts(" alias=");
        serial::put_hex16(route.effectiveRequesterId);
    }
    serial::puts(" route=");
    serial::puts(modern_input_diagnostics::iommu_route_status_name(route.status));
    if (route.unitIndex >= 0 &&
        static_cast<uint32_t>(route.unitIndex) < s_table.unitCount) {
        const amd_ivrs::IommuUnit& unit =
            s_table.units[static_cast<uint32_t>(route.unitIndex)];
        serial::puts(" unit=");
        serial::put_hex8(static_cast<uint8_t>(route.unitIndex));
        serial::puts(" iommu-rid=");
        serial::put_hex16(unit.deviceId);
        serial::puts(" base=");
        serial::put_hex64(unit.mmioBase);
    }
    serial::puts("\n");
}

static amd_ivrs::RegisterSnapshot inspect_unit(const amd_ivrs::IommuUnit& unit)
{
    amd_ivrs::RegisterSnapshot result = {};
    result.status = amd_ivrs::InspectionStatus::InvalidResource;
    result.translation = amd_ivrs::TranslationState::Unknown;
    if (unit.segment != 0u || unit.capabilityOffset < 0x40u ||
        unit.capabilityOffset > 0xF4u || (unit.capabilityOffset & 3u) != 0u ||
        !amd_ivrs::valid_mmio_resource(unit, amd_ivrs::IVHD_MMIO_MIN_BYTES)) {
        return result;
    }

#if defined(__x86_64__) || defined(_M_X64)
    const uint8_t bus = static_cast<uint8_t>(unit.deviceId >> 8u);
    const uint8_t device = static_cast<uint8_t>((unit.deviceId >> 3u) & 0x1Fu);
    const uint8_t function = static_cast<uint8_t>(unit.deviceId & 0x07u);
    const uint32_t identity = msi::pci_config_read32(bus, device, function, 0x00u);
    const uint32_t classRegister = msi::pci_config_read32(bus, device, function, 0x08u);
    const uint16_t pciStatus = msi::pci_config_read16(bus, device, function, 0x06u);
    const uint16_t vendor = static_cast<uint16_t>(identity & 0xFFFFu);
    const uint16_t product = static_cast<uint16_t>(identity >> 16u);
    if (identity == 0xFFFFFFFFu || vendor == 0u || vendor == 0xFFFFu ||
        product == 0xFFFFu || (classRegister >> 24u) != 0x08u ||
        ((classRegister >> 16u) & 0xFFu) != 0x06u ||
        ((classRegister >> 8u) & 0xFFu) != 0x00u ||
        (pciStatus & 0x0010u) == 0u ||
        msi::find_capability(bus, device, function,
                             amd_ivrs::PCI_IOMMU_CAPABILITY_ID) !=
            static_cast<uint8_t>(unit.capabilityOffset)) {
        result.status = amd_ivrs::InspectionStatus::InvalidIdentity;
        return result;
    }

    const uint32_t capabilityHeader = msi::pci_config_read32(
        bus, device, function, static_cast<uint8_t>(unit.capabilityOffset));
    if ((capabilityHeader & 0xFFu) != amd_ivrs::PCI_IOMMU_CAPABILITY_ID ||
        ((capabilityHeader >> 16u) & 0x07u) != 0x03u) {
        result.status = amd_ivrs::InspectionStatus::InvalidIdentity;
        return result;
    }
    result.capabilityRevision = static_cast<uint8_t>((capabilityHeader >> 19u) & 0x1Fu);

    const uint32_t baseLow = msi::pci_config_read32(
        bus, device, function, static_cast<uint8_t>(unit.capabilityOffset + 4u));
    const uint32_t baseHigh = msi::pci_config_read32(
        bus, device, function, static_cast<uint8_t>(unit.capabilityOffset + 8u));
    const uint64_t configuredBase =
        (static_cast<uint64_t>(baseHigh) << 32u) |
        static_cast<uint64_t>(baseLow & 0xFFFFC000u);
    if ((baseLow & 1u) == 0u || configuredBase != unit.mmioBase ||
        !amd_ivrs::valid_mmio_resource(unit, amd_ivrs::IVHD_MMIO_MIN_BYTES)) {
        result.status = amd_ivrs::InspectionStatus::InvalidResource;
        return result;
    }
    if (result.capabilityRevision != 1u) {
        result.status = amd_ivrs::InspectionStatus::UnsupportedRevision;
        return result;
    }

    uint64_t mappedVirtual = 0u;
    mmio::MappingReport mapping = {};
    const uint32_t mapFlags = mmio::MAP_FLAG_NON_USER |
                              mmio::MAP_FLAG_NO_EXEC |
                              mmio::MAP_FLAG_UNCACHED;
    const bool mapped = mmio::mapForDevice(
        unit.mmioBase, amd_ivrs::IVHD_MMIO_MIN_BYTES,
        &mappedVirtual, &mapping, mapFlags);
    if (!mapped || !mapping.success || mappedVirtual == 0u ||
        mapping.length < 0x2028u ||
        mappedVirtual > UINT64_MAX - 0x2028u) {
        result.status = amd_ivrs::InspectionStatus::MappingUnavailable;
        return result;
    }

    // AMD IOMMU Specification 48882 Rev 3.09: the control register is a
    // 64-bit read at MMIO 0018h; IommuEn is bit 0. The 64-bit status register
    // is at MMIO 2020h. Both are volatile read-only accesses here.
    const volatile uint64_t* control = reinterpret_cast<const volatile uint64_t*>(
        static_cast<uintptr_t>(mappedVirtual + amd_ivrs::IOMMU_CONTROL_OFFSET));
    const volatile uint64_t* status = reinterpret_cast<const volatile uint64_t*>(
        static_cast<uintptr_t>(mappedVirtual + amd_ivrs::IOMMU_STATUS_OFFSET));
    result.control = *control;
    result.iommuStatus = *status;
    result.controlValid = true;
    result.statusValid = true;
    result.translation = amd_ivrs::classify_translation(
        result.controlValid, result.capabilityRevision, result.control);
    result.status = amd_ivrs::InspectionStatus::Readable;
    return result;
#else
    result.status = amd_ivrs::InspectionStatus::InvalidIdentity;
    return result;
#endif
}

} // namespace

void initialize(const uint8_t* ivrsCopy, uint32_t ivrsLength,
                uint32_t ivrsTableCount, bool acpiScanValid,
                bool remappingTablePresent)
{
    iommu_service::notify_change(iommu_service::ChangeReason::AcpiChanged);
    s_ivrsProvenance = 0;
    amd_ivrs::clear(&s_table);
    amd_ivrs::ParseStatus status = amd_ivrs::ParseStatus::NotPresent;

    if (ivrsTableCount > 1u) {
        status = amd_ivrs::ParseStatus::AmbiguousTables;
        s_table.status = status;
        s_table.hasUnsupportedTopology = true;
        s_table.unsupportedStructureCount = ivrsTableCount;
    } else if (ivrsTableCount == 1u) {
        if (ivrsCopy == nullptr || ivrsLength < amd_ivrs::IVRS_HEADER_BYTES ||
            ivrsLength > amd_ivrs::MAX_TABLE_BYTES) {
            status = amd_ivrs::ParseStatus::Malformed;
            s_table.status = status;
        } else {
            status = amd_ivrs::parse(ivrsCopy, ivrsLength, &s_table);
        }
    }

    if (acpiScanValid && remappingTablePresent && ivrsTableCount == 1 &&
        status == amd_ivrs::ParseStatus::Valid && !s_table.hasUnsupportedTopology)
        s_ivrsProvenance = reinterpret_cast<uintptr_t>(ivrsCopy);
    modern_input_diagnostics::record_ivrs_discovery(
        status, acpiScanValid, remappingTablePresent, ivrsTableCount,
        s_table.unitCount, s_table.ivmdCount,
        s_table.unsupportedStructureCount);

    const char* reason = "NO_REMAP_TABLE_OBSERVED";
    if (!acpiScanValid) {
        reason = "ACPI_REMAP_SCAN_UNKNOWN";
    } else if (ivrsTableCount > 1u) {
        reason = "MULTIPLE_IVRS_TABLES_AMBIGUOUS";
    } else if (remappingTablePresent && ivrsTableCount == 0u) {
        reason = "NON_IVRS_REMAP_TABLE_PRESENT";
    } else if (ivrsTableCount == 1u &&
               (status == amd_ivrs::ParseStatus::Malformed ||
                status == amd_ivrs::ParseStatus::CapacityExceeded)) {
        reason = "IVRS_PRESENT_UNPARSED";
    } else if (s_table.hasUnsupportedTopology) {
        reason = "IVRS_TOPOLOGY_UNSUPPORTED";
    } else if (ivrsTableCount == 1u && s_table.unitCount == 0u) {
        reason = "IVRS_HAS_NO_IOMMU_UNITS";
    } else if (remappingTablePresent) {
        reason = "DEVICE_DMA_MAPPING_NOT_ESTABLISHED";
    }
    modern_input_diagnostics::record_dma_safety(reason, false);

    serial::puts("[IOMMU] ACPI remap scan=");
    serial::puts(acpiScanValid ? "VALID" : "UNKNOWN");
    serial::puts(" IVRS count=");
    serial::put_hex32(ivrsTableCount);
    serial::puts(" status=");
    serial::puts(modern_input_diagnostics::ivrs_status_name(status));
    serial::puts(" IVHD units=");
    serial::put_hex32(s_table.unitCount);
    serial::puts(" IVMD ranges=");
    serial::put_hex32(s_table.ivmdCount);
    serial::puts(" DMA remains blocked unless existing direct-DMA contract applies\n");
}

bool observe_service_route(const iommu_manager::RequesterIdentity& id, iommu_service::PciProof& out)
{
    out = {};
#if defined(__x86_64__) || defined(_M_X64)
    if (!s_ivrsProvenance || !intel_vtd::read_service_pci(id.segment, id.bus, id.device, id.function, out)) return false;
    uint16_t rid = requester_id(id.bus, id.device, id.function);
    auto route = iommu_route_validation::amd_route(s_table, id.segment, rid);
    if (route.status != amd_ivrs::RouteStatus::Resolved || route.unitIndex < 0 ||
        unsigned(route.unitIndex) >= s_table.unitCount) return false;
    const auto& unit = s_table.units[route.unitIndex];
    uint8_t b = uint8_t(unit.deviceId >> 8), d = uint8_t((unit.deviceId >> 3) & 31), f = uint8_t(unit.deviceId & 7);
    if (unit.capabilityOffset < 0x40 || unit.capabilityOffset > 0xf4 || (unit.capabilityOffset & 3) ||
        msi::find_capability(b, d, f, amd_ivrs::PCI_IOMMU_CAPABILITY_ID) != unit.capabilityOffset) return false;
    uint32_t cls = msi::pci_config_read32(b, d, f, 8);
    uint32_t cap = msi::pci_config_read32(b, d, f, uint8_t(unit.capabilityOffset));
    uint32_t low = msi::pci_config_read32(b, d, f, uint8_t(unit.capabilityOffset+4));
    uint32_t high = msi::pci_config_read32(b, d, f, uint8_t(unit.capabilityOffset+8));
    if ((cls >> 8) != 0x080600u || (cap & 0xff) != amd_ivrs::PCI_IOMMU_CAPABILITY_ID ||
        ((cap >> 16) & 7) != 3 || !(low & 1) ||
        ((uint64_t(high)<<32) | (low & 0xffffc000u)) != unit.mmioBase ||
        !amd_ivrs::valid_mmio_resource(unit, amd_ivrs::IVHD_MMIO_MIN_BYTES)) return false;
    if (route.effectiveRequesterId != rid) {
        iommu_service::PciProof alias{};
        uint16_t a = route.effectiveRequesterId;
        if (!intel_vtd::read_service_pci(id.segment, uint8_t(a>>8), uint8_t((a>>3)&31), uint8_t(a&7), alias)) return false;
        out.aliasPath = alias.path;
        for (unsigned i=0;i<intel_dmar::MAX_SCOPE_PATH;++i) {
            out.aliasBridgeIdentity[i]=alias.bridgeIdentity[i]; out.aliasBridgeBuses[i]=alias.bridgeBuses[i];
        }
        out.aliasIdentity = uint32_t(alias.identity.vendor) | (uint32_t(alias.identity.deviceId)<<16);
    }
    out.unit = {iommu_manager::Provider::AmdIommu, 0, unit.mmioBase, s_ivrsProvenance, unit.tableOffset, 0};
    out.effectiveId = route.effectiveRequesterId;
    out.type = iommu_service::RouteType::AmdIvhd;
    for (unsigned i=0;i<s_table.ivmdCount;++i) if (s_table.ivmd[i].segment == 0) out.reservedMemory = true;
    return true;
#else
    (void)id;
    return false;
#endif
}

void collect_service_routes()
{
#if defined(__x86_64__) || defined(_M_X64)
    if (!s_ivrsProvenance) return;
    if (__atomic_exchange_n(&s_serviceScanStarted, 1u, __ATOMIC_ACQ_REL)) return;
    iommu_service::notify_change(iommu_service::ChangeReason::PciRescan);
    for (unsigned bus = 0; bus < 256; ++bus) {
        for (unsigned dev = 0; dev < 32; ++dev) {
            uint8_t b = uint8_t(bus), d = uint8_t(dev);
            uint32_t first = msi::pci_config_read32(b, d, 0, 0);
            if (!(first & 0xffffu) || (first & 0xffffu) == 0xffffu) continue;
            unsigned functions = (msi::pci_config_read8(b, d, 0, 0x0e) & 0x80) ? 8 : 1;
            for (unsigned fn = 0; fn < functions; ++fn) {
                uint8_t f = uint8_t(fn);
                uint32_t identity = msi::pci_config_read32(b, d, f, 0);
                if (!(identity & 0xffffu) || (identity & 0xffffu) == 0xffffu) continue;
                uint32_t cls = msi::pci_config_read32(b, d, f, 8);
                uint16_t rid = requester_id(b, d, f);
                auto route = iommu_route_validation::amd_route(s_table, 0, rid);
                if (route.status != amd_ivrs::RouteStatus::Resolved || route.unitIndex < 0 ||
                    unsigned(route.unitIndex) >= s_table.unitCount) {
                    iommu_service::DiscoveryPublisher::unresolved();
                    continue;
                }
                const auto& unit = s_table.units[route.unitIndex];
                uint8_t ub = uint8_t(unit.deviceId >> 8), ud = uint8_t((unit.deviceId >> 3) & 31);
                uint8_t uf = uint8_t(unit.deviceId & 7);
                if (unit.capabilityOffset < 0x40 || unit.capabilityOffset > 0xf4 ||
                    (unit.capabilityOffset & 3) ||
                    msi::find_capability(ub, ud, uf, amd_ivrs::PCI_IOMMU_CAPABILITY_ID) != unit.capabilityOffset) continue;
                uint32_t uc = msi::pci_config_read32(ub, ud, uf, 8);
                uint32_t cap = msi::pci_config_read32(ub, ud, uf, uint8_t(unit.capabilityOffset));
                uint32_t low = msi::pci_config_read32(ub, ud, uf, uint8_t(unit.capabilityOffset + 4));
                uint32_t high = msi::pci_config_read32(ub, ud, uf, uint8_t(unit.capabilityOffset + 8));
                uint64_t base = (uint64_t(high) << 32) | (low & 0xffffc000u);
                if ((uc >> 8) != 0x080600u || (cap & 0xff) != amd_ivrs::PCI_IOMMU_CAPABILITY_ID ||
                    ((cap >> 16) & 7) != 3 || !(low & 1) || base != unit.mmioBase ||
                    !amd_ivrs::valid_mmio_resource(unit, amd_ivrs::IVHD_MMIO_MIN_BYTES)) continue;
                uint16_t alias = route.effectiveRequesterId;
                if (alias != rid) {
                    uint32_t target = msi::pci_config_read32(uint8_t(alias >> 8),
                        uint8_t((alias >> 3) & 31), uint8_t(alias & 7), 0);
                    if (!(target & 0xffffu) || (target & 0xffffu) == 0xffffu) continue;
                }
                if (identity != msi::pci_config_read32(b, d, f, 0) ||
                    cls != msi::pci_config_read32(b, d, f, 8)) continue;
                bool reserved = false;
                for (unsigned i = 0; i < s_table.ivmdCount; ++i)
                    if (s_table.ivmd[i].segment == 0) reserved = true;
                iommu_manager::UnitIdentity id{iommu_manager::Provider::AmdIommu, 0,
                    unit.mmioBase, s_ivrsProvenance, unit.tableOffset, 0};
                iommu_manager::RequesterIdentity requester{0, b, d, f, uint16_t(identity),
                    uint16_t(identity >> 16), cls >> 8};
                iommu_service::DiscoveryPublisher::publish(id, requester, alias,
                    iommu_service::RouteType::AmdIvhd, reserved);
            }
        }
    }
    __atomic_store_n(&s_serviceScanStarted, 0u, __ATOMIC_RELEASE);
#endif
}

void qualify_xhci_controllers()
{
    modern_input_diagnostics::Snapshot snapshot = {};
    modern_input_diagnostics::copy_snapshot(&snapshot);
    amd_ivrs::InspectionStatus inspectionByUnit[amd_ivrs::MAX_IOMMU_UNITS] = {};
    amd_ivrs::TranslationState translationByUnit[amd_ivrs::MAX_IOMMU_UNITS] = {};
    bool controlByUnit[amd_ivrs::MAX_IOMMU_UNITS] = {};
    bool statusByUnit[amd_ivrs::MAX_IOMMU_UNITS] = {};
    bool inspected[amd_ivrs::MAX_IOMMU_UNITS] = {};

    for (uint32_t i = 0u; i < snapshot.storedControllerCount; ++i) {
        const modern_input_diagnostics::ControllerSnapshot& controller =
            snapshot.controllers[i];
        if (!controller.occupied ||
            controller.kind != modern_input_diagnostics::ControllerKind::XHCI) {
            continue;
        }
        const uint16_t rid = requester_id(
            controller.bus, controller.device, controller.function);
        const amd_ivrs::Route route = amd_ivrs::route_device(s_table, 0u, rid);
        const uint64_t iommuBase = route.status == amd_ivrs::RouteStatus::Resolved &&
                                   route.unitIndex >= 0 &&
                                   static_cast<uint32_t>(route.unitIndex) < s_table.unitCount
            ? s_table.units[static_cast<uint32_t>(route.unitIndex)].mmioBase : 0u;
        uint16_t iommuDeviceId = 0u;
        if (route.unitIndex >= 0 &&
            static_cast<uint32_t>(route.unitIndex) < s_table.unitCount) {
            iommuDeviceId = s_table.units[static_cast<uint32_t>(route.unitIndex)].deviceId;
        }
        modern_input_diagnostics::record_iommu_route(
            static_cast<int32_t>(i), 0u, rid, route.effectiveRequesterId,
            route.status, route.unitIndex, iommuDeviceId, iommuBase);
        log_route(controller, route);

        const bool selectedController =
            static_cast<int32_t>(i) == snapshot.selectedControllerIndex;
        if (selectedController && snapshot.acpiRemappingTablePresent) {
            const char* reason = route.status == amd_ivrs::RouteStatus::Ambiguous
                ? "DEVICE_ROUTING_AMBIGUOUS"
                : (route.status == amd_ivrs::RouteStatus::Unsupported
                    ? "DEVICE_ROUTING_UNSUPPORTED"
                    : (route.status == amd_ivrs::RouteStatus::Unmatched
                        ? "DEVICE_ROUTING_UNRESOLVED"
                        : "IOMMU_STATE_UNKNOWN"));
            modern_input_diagnostics::record_dma_safety(reason, false);
        }

        if (route.status != amd_ivrs::RouteStatus::Resolved || route.unitIndex < 0 ||
            static_cast<uint32_t>(route.unitIndex) >= s_table.unitCount) {
            modern_input_diagnostics::record_iommu_registers(
                static_cast<int32_t>(i), amd_ivrs::InspectionStatus::NotAttempted,
                amd_ivrs::TranslationState::Unknown);
            continue;
        }

        const uint32_t unitIndex = static_cast<uint32_t>(route.unitIndex);
        if (!inspected[unitIndex]) {
            const amd_ivrs::RegisterSnapshot registers =
                inspect_unit(s_table.units[unitIndex]);
            inspectionByUnit[unitIndex] = registers.status;
            translationByUnit[unitIndex] = registers.translation;
            controlByUnit[unitIndex] = registers.controlValid;
            statusByUnit[unitIndex] = registers.statusValid;
            inspected[unitIndex] = true;
            serial::puts("[IOMMU] unit=");
            serial::put_hex8(static_cast<uint8_t>(unitIndex));
            serial::puts(" registers=");
            serial::puts(modern_input_diagnostics::iommu_inspection_status_name(registers.status));
            serial::puts(" translation=");
            serial::puts(modern_input_diagnostics::iommu_translation_state_name(registers.translation));
            serial::puts(" (read-only)\n");
        }
        modern_input_diagnostics::record_iommu_registers(
            static_cast<int32_t>(i), inspectionByUnit[unitIndex],
            translationByUnit[unitIndex], controlByUnit[unitIndex],
            statusByUnit[unitIndex]);
        if (selectedController && snapshot.acpiRemappingTablePresent) {
            const bool readable = inspectionByUnit[unitIndex] ==
                                  amd_ivrs::InspectionStatus::Readable;
            modern_input_diagnostics::record_dma_safety(
                readable ? "DEVICE_DMA_MAPPING_NOT_ESTABLISHED"
                         : "IOMMU_STATE_UNKNOWN",
                false);
        }
    }
}

} // namespace amd_iommu
} // namespace kernel
