#pragma once
#include "kernel/amd_ivrs.h"

namespace kernel { namespace iommu_route_validation {
// Parsed-table adapter. The caller must separately establish table and PCI
// provenance. Chains are bounded and must remain in the same IVHD.
inline amd_ivrs::Route amd_route(const amd_ivrs::Table& table,
                                 uint16_t segment, uint16_t requester)
{
    if ((table.acpiRevision != 1 && table.acpiRevision != 2) ||
        table.unitCount > amd_ivrs::MAX_IOMMU_UNITS) {
        amd_ivrs::Route bad{};
        bad.status = amd_ivrs::RouteStatus::Unsupported;
        bad.unitIndex = -1;
        return bad;
    }
    // Reject malformed alias arithmetic before the legacy resolver narrows it.
    for (unsigned u = 0; u < table.unitCount && u < amd_ivrs::MAX_IOMMU_UNITS; ++u) {
        const auto& unit = table.units[u];
        if ((unit.ivhdType != 0x10 && unit.ivhdType != 0x11 &&
             (unit.ivhdType != 0x40 || table.acpiRevision != 2)) ||
            unit.ruleCount > amd_ivrs::MAX_DEVICE_RULES_PER_UNIT) {
            amd_ivrs::Route bad{};
            bad.status = amd_ivrs::RouteStatus::Unsupported;
            bad.unitIndex = -1;
            return bad;
        }
        for (unsigned i = 0; i < unit.ruleCount; ++i) {
            const auto& rule = unit.rules[i];
            if ((rule.kind == amd_ivrs::RuleKind::AliasSelect ||
                 rule.kind == amd_ivrs::RuleKind::AliasRange) &&
                (rule.lastId < rule.firstId ||
                 unsigned(rule.aliasFirstId) + unsigned(rule.lastId - rule.firstId) > 65535u ||
                 unsigned(rule.aliasFirstId) + unsigned(rule.lastId - rule.firstId) != rule.aliasLastId)) {
                amd_ivrs::Route bad{};
                bad.status = amd_ivrs::RouteStatus::Unsupported;
                bad.unitIndex = -1;
                return bad;
            }
        }
    }
    auto result = amd_ivrs::route_device(table, segment, requester);
    if (table.status != amd_ivrs::ParseStatus::Valid || table.hasUnsupportedTopology) {
        result.status = amd_ivrs::RouteStatus::Unsupported;
        result.unitIndex = -1;
        return result;
    }
    if (result.status != amd_ivrs::RouteStatus::Resolved) return result;
    const int32_t unit = result.unitIndex;
    if (unit < 0 || unsigned(unit) >= table.unitCount) {
        result.status = amd_ivrs::RouteStatus::Unsupported;
        return result;
    }
    uint16_t seen[16]{};
    unsigned count = 0;
    uint16_t current = requester;
    for (;;) {
        if (count == 16) break;
        bool duplicate = false;
        for (unsigned i = 0; i < count; ++i) if (seen[i] == current) duplicate = true;
        if (duplicate) break;
        seen[count++] = current;
        const auto& hardware = table.units[unit];
        bool unsupported = false;
        for (unsigned i = 0; i < hardware.ruleCount; ++i) {
            const auto& rule = hardware.rules[i];
            if (rule.kind == amd_ivrs::RuleKind::SpecialDevice ||
                rule.kind == amd_ivrs::RuleKind::AcpiHid ||
                ((rule.kind == amd_ivrs::RuleKind::ExtendedSelect ||
                  rule.kind == amd_ivrs::RuleKind::ExtendedRange) && rule.extendedData &&
                 amd_ivrs::id_in_rule(rule, current))) unsupported = true;
        }
        if (unsupported) break;
        auto next = amd_ivrs::route_device(table, segment, current);
        if (next.status != amd_ivrs::RouteStatus::Resolved || next.unitIndex != unit) break;
        if (next.effectiveRequesterId == current) {
            result.effectiveRequesterId = current;
            return result;
        }
        current = next.effectiveRequesterId;
    }
    result.status = amd_ivrs::RouteStatus::Unsupported;
    result.unitIndex = -1;
    return result;
}
} }
