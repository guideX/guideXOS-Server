// Hosted tests for the xHCI controller bring-up pure logic.
//
// Covers:
//   - PCI/BAR validation (32-bit, 64-bit, I/O, zero, all-ones, overflow)
//   - Ownership detection (no capability, BIOS-owned, OS-owned, timeout)
//   - Controller state machine helpers
//   - Ring helpers (size validation, power-of-two, index wrapping)
//   - ERST helpers (size validation, base encoding)
//   - Port status decoding
//   - TRB decoding (type, cycle bit, completion code)
//   - Link state and speed name helpers
//   - Completion code name helpers
//
// Build (see scripts/run-xhci-test.ps1):
//   g++ -std=c++17 -Wall -Wextra -O2 -iquote kernel/core/include
//       tests/xhci_test.cpp -o out/.../xhci_test.exe
//
// Copyright (c) 2026 guideXOS Server
//

#include "kernel/xhci.h"
#include "kernel/mmio.h"

#include <cstring>
#include <iostream>

namespace {
namespace dma_policy = kernel::dma_policy;

int g_failures = 0;
int g_assertions = 0;

bool expect(bool value, const char* label)
{
    ++g_assertions;
    if (!value) {
        std::cerr << "FAIL: " << label << "\n";
        ++g_failures;
    }
    return value;
}

using namespace kernel::usb::xhci;

void test_runtime_register_offsets()
{
    expect(XHCI_RT_MFINDEX == 0x00u && XHCI_RT_IMAN == 0x20u &&
           XHCI_RT_IMOD == 0x24u && XHCI_RT_ERSTSZ == 0x28u &&
           XHCI_RT_ERSTBA == 0x30u && XHCI_RT_ERDP == 0x38u,
           "runtime interrupter offsets include the MFINDEX prefix");
}

void test_split_register_write_order()
{
    XhciSplitRegisterWrite order[2] = {};
    expect(xhci_split_register_write_order(order, 2u) == 2u &&
           order[0] == XhciSplitRegisterWrite::Low &&
           order[1] == XhciSplitRegisterWrite::High,
           "64-bit xHCI register writes publish the high dword last");
    expect(xhci_split_register_write_order(order, 1u) == 0u,
           "64-bit xHCI register write order rejects short output");
}

// ================================================================
// BAR validation tests
// ================================================================

void test_bar_validation()
{
    // 32-bit MMIO BAR
    {
        const XhciBarInfo bar = validate_mmio_bar(0xF0000000u, 0, 0x1000u);
        expect(bar.valid && !bar.is64 && bar.base == 0xF0000000u,
               "BAR 32-bit MMIO");
    }
    // Memory BAR attributes are removed from the decoded base.
    {
        const XhciBarInfo bar = validate_mmio_bar(0xF0000008u, 0x12345678u, 0x1000u);
        expect(bar.valid && !bar.is64 && bar.prefetchable &&
               bar.base == 0xF0000000u, "BAR 32-bit prefetchable attributes masked");
    }
    // 64-bit MMIO BAR (bits [2:1] = 10)
    {
        const XhciBarInfo bar = validate_mmio_bar(0xF0000004u, 0x00000001u, 0x1000u);
        expect(bar.valid && bar.is64 && bar.base == 0x1F0000000ULL,
               "BAR 64-bit MMIO");
    }
    // I/O BAR rejected
    {
        const XhciBarInfo bar = validate_mmio_bar(0x00000001u, 0, 0x1000u);
        expect(!bar.valid, "BAR I/O rejected");
    }
    // Zero BAR rejected
    {
        const XhciBarInfo bar = validate_mmio_bar(0x00000000u, 0, 0x1000u);
        expect(!bar.valid, "BAR zero rejected");
    }
    // All-ones BAR rejected
    {
        const XhciBarInfo bar = validate_mmio_bar(0xFFFFFFFFu, 0, 0x1000u);
        expect(!bar.valid, "BAR all-ones rejected");
    }
    // A zero high dword is valid for a 64-bit BAR below 4 GiB.
    {
        const XhciBarInfo bar = validate_mmio_bar(0xF0000004u, 0x00000000u, 0x1000u);
        expect(bar.valid && bar.is64 && bar.base == 0xF0000000ULL,
               "BAR 64-bit zero upper accepted");
    }
    // BAR1 is address data. Physical-width checks belong to the mapper.
    {
        const XhciBarInfo bar = validate_mmio_bar(0xE1020004u, 0xFFFFFFFFu, 0x1000u);
        expect(bar.valid && bar.base == 0xFFFFFFFFE1020000ULL,
               "BAR1 all-ones retained as high address bits");
    }
    // PCI memory type 01 is a below-1-MiB BAR and is decoded within 20 bits.
    {
        const XhciBarInfo bar = validate_mmio_bar(0x000A0002u, 0, 0x1000u);
        expect(bar.valid && bar.type == 1u && bar.base == 0x000A0000u,
               "below-1-MiB memory BAR decoded");
    }
    {
        const XhciBarInfo highBits = validate_mmio_bar(0xE0000002u, 0, 0x1000u);
        const XhciBarInfo crossing = validate_mmio_bar(0x000FF002u, 0, 0x2000u);
        const XhciBarInfo reserved = validate_mmio_bar(0x000A0006u, 0, 0x1000u);
        expect(!highBits.valid && !crossing.valid && !reserved.valid,
               "malformed and reserved memory BAR encodings rejected");
    }
    // The complete requested span must stay representable in the decoded BAR.
    {
        const XhciBarInfo bar = validate_mmio_bar(0xFFFFFFF4u, 0xFFFFFFFFu, 0x20u);
        expect(!bar.valid && bar.reason != nullptr,
               "BAR required span overflow rejected");
    }
}

void test_mmio_mapping_validation()
{
    const XhciBarInfo bar = validate_mmio_bar(0xE1020004u, 0u, 0x100u);
    expect(bar.valid && bar.is64 && bar.base == 0xE1020000ULL,
           "physical xHCI BAR shape decodes with zero upper dword");

    const XhciMmioAccess unavailable = validate_mmio_access(
        bar, true, 0x100u, false, bar.base, 0u, 0u);
    expect(!unavailable.valid &&
           unavailable.failure == XhciMmioAccessFailure::MappingUnavailable,
           "unavailable MMIO mapping blocks access");

    const XhciMmioAccess memoryDisabled = validate_mmio_access(
        bar, false, 0x100u, true, bar.base, 0xFFFFC00000000000ULL, 0x1000u);
    expect(!memoryDisabled.valid &&
           memoryDisabled.failure == XhciMmioAccessFailure::MemorySpaceDisabled,
           "PCI memory-space decoding required before access");

    const XhciMmioAccess shortMapping = validate_mmio_access(
        bar, true, 0x1000u, true, bar.base, 0xFFFFC00000000000ULL, 0x100u);
    expect(!shortMapping.valid &&
           shortMapping.failure == XhciMmioAccessFailure::MappingTooShort,
           "incomplete MMIO mapping blocks access");

    const XhciMmioAccess wrongTranslation = validate_mmio_access(
        bar, true, 0x100u, true, bar.base + 0x1000u,
        0xFFFFC00000000000ULL, 0x1000u);
    expect(!wrongTranslation.valid &&
           wrongTranslation.failure == XhciMmioAccessFailure::MappingPhysicalMismatch,
           "physical-to-virtual translation mismatch blocks access");

    const XhciMmioAccess valid = validate_mmio_access(
        bar, true, 0x100u, true, bar.base,
        0xFFFFC00000000000ULL, 0x1000u);
    expect(valid.valid && valid.failure == XhciMmioAccessFailure::None,
           "complete verified MMIO mapping permits access");

    expect(kernel::mmio::physical_range_fits_bits(0xE1020000ULL, 0x1000u, 36u),
           "MMIO address fits implemented physical address width");
    expect(!kernel::mmio::physical_range_fits_bits(0x100000000000ULL, 0x1000u, 36u),
           "MMIO address beyond physical width rejected");
    const kernel::mmio::MappingReport overflow = kernel::mmio::describeRange(
        0xFFFFFFFFFFFFF800ULL, 0x2000u,
        kernel::mmio::MAP_FLAG_NON_USER | kernel::mmio::MAP_FLAG_NO_EXEC |
        kernel::mmio::MAP_FLAG_UNCACHED);
    expect(overflow.pageCount == 0u && !overflow.withinSafeDirectMap &&
           overflow.reason != nullptr &&
           std::strcmp(overflow.reason, "MMIO range overflows address space") == 0,
           "page-rounded MMIO address overflow rejected");
}

// ================================================================
// Ownership detection tests
// ================================================================

void test_ownership_detection()
{
    // These masks are taken from xHCI USBLEGSUP bit positions, independently
    // of the implementation constants: BIOS semaphore bit 16, OS bit 24.
    expect(XHCI_USBLEGSUP_HC_BIOS_OWNED_SEM == (1u << 16),
           "USBLEGSUP BIOS semaphore uses spec bit 16");
    expect(XHCI_USBLEGSUP_HC_OS_OWNED_SEM == (1u << 24),
           "USBLEGSUP OS semaphore uses spec bit 24");
    // With the capability present, neither semaphore set means unowned.
    {
        const XhciOwnershipState os = detect_ownership(0x00000000u);
        expect(os == XhciOwnershipState::Unowned, "ownership neither semaphore is unowned");
    }
    // BIOS-owned
    {
        const XhciOwnershipState os = detect_ownership(1u << 16);
        expect(os == XhciOwnershipState::BiosOwned, "ownership BIOS-owned");
    }
    // OS-owned
    {
        const XhciOwnershipState os = detect_ownership(1u << 24);
        expect(os == XhciOwnershipState::OsOwned, "ownership OS-owned");
    }
    // Both set is a conflicting state; callers must not infer either owner.
    {
        const XhciOwnershipState os = detect_ownership(
            (1u << 16) | (1u << 24));
        expect(os == XhciOwnershipState::Conflict, "ownership both set conflicts");
    }
    expect(xhci_ownership_acquired(0x01000000u),
           "ownership succeeds only with OS bit 24 and BIOS bit 16 clear");
    expect(!xhci_ownership_acquired(0x00010000u) &&
           !xhci_ownership_acquired(0x01010000u) &&
           !xhci_ownership_acquired(0u),
           "BIOS-owned, conflicting, and unowned states do not acquire ownership");
    expect(xhci_ownership_handoff_result(0x00010000u, false) ==
               XhciOwnershipHandoffResult::Wait &&
           xhci_ownership_handoff_result(0x01000000u, false) ==
               XhciOwnershipHandoffResult::Acquired &&
           xhci_ownership_handoff_result(0x00010000u, true) ==
               XhciOwnershipHandoffResult::Timeout,
           "ownership handoff distinguishes wait, success, and bounded timeout");
    expect((XHCI_USBLEGCTLSTS_SMI_ENABLE_MASK & 0x0000E011u) == 0x0000E011u,
           "USBLEGCTLSTS SMI enable positions match bits 0, 4, 13, 14, and 15");
    expect(xhci_usb_legacy_smi_disable_value(0xFFFFFFFFu) == 0x000E1FEEu,
           "USBLEGCTLSTS write preserves RsvdP and writes SMI and RW1C bits as zero");
}

// ================================================================
// Ring helper tests
// ================================================================

void test_ring_helpers()
{
    expect(ring_size_valid(2u), "ring size 2 valid");
    expect(ring_size_valid(256u), "ring size 256 valid");
    expect(!ring_size_valid(0u), "ring size 0 invalid");
    expect(!ring_size_valid(1u), "ring size 1 invalid");
    expect(!ring_size_valid(257u), "ring size 257 invalid");
    expect(!ring_size_valid(1024u), "ring size 1024 invalid");

    expect(ring_is_power_of_two(2u), "ring power-of-two 2");
    expect(ring_is_power_of_two(64u), "ring power-of-two 64");
    expect(ring_is_power_of_two(256u), "ring power-of-two 256");
    expect(!ring_is_power_of_two(0u), "ring power-of-two 0");
    expect(!ring_is_power_of_two(3u), "ring power-of-two 3");
    expect(!ring_is_power_of_two(100u), "ring power-of-two 100");

    expect(ring_index(0u, 64u) == 0u, "ring index 0");
    expect(ring_index(63u, 64u) == 63u, "ring index 63");
    expect(ring_index(64u, 64u) == 0u, "ring index wrap 64");
    expect(ring_index(65u, 64u) == 1u, "ring index wrap 65");
    expect(ring_index(128u, 64u) == 0u, "ring index wrap 128");

    uint32_t commandIndex = 61u;
    uint32_t commandCycle = 1u;
    bool commandWrapped = false;
    expect(xhci_command_ring_advance(64u, &commandIndex, &commandCycle,
                                     &commandWrapped) &&
           commandIndex == 62u && commandCycle == 1u && !commandWrapped,
           "command ring reserves its final entry for the Link TRB");
    expect(xhci_command_ring_advance(64u, &commandIndex, &commandCycle,
                                     &commandWrapped) &&
           commandIndex == 0u && commandCycle == 0u && commandWrapped,
           "command producer wraps before the Link TRB and toggles cycle");
    expect(xhci_command_ring_advance(64u, &commandIndex, &commandCycle,
                                     &commandWrapped) &&
           commandIndex == 1u && commandCycle == 0u && !commandWrapped,
           "command producer retains the toggled cycle after wrapping");
    expect(!xhci_command_ring_advance(64u, nullptr, &commandCycle,
                                     &commandWrapped),
           "command ring rejects a missing cursor");

    uint32_t eventIndex = 62u;
    uint32_t eventCycle = 1u;
    expect(xhci_event_ring_advance(64u, &eventIndex, &eventCycle) &&
           eventIndex == 63u && eventCycle == 1u,
           "event consumer advances through the final segment entry");
    expect(xhci_event_ring_advance(64u, &eventIndex, &eventCycle) &&
           eventIndex == 0u && eventCycle == 0u,
           "event consumer wraps and toggles cycle state");
    expect(!xhci_event_ring_advance(64u, nullptr, &eventCycle),
           "event ring rejects a missing cursor");

    XhciTransferRingState transfer = {};
    expect(xhci_transfer_ring_initialize(&transfer, 8u, 1u) &&
           transfer.producerIndex == 0u && transfer.producerCycle == 1u,
           "EP0 transfer ring begins at index zero with cycle state one");
    uint32_t indices[3] = {};
    uint8_t cycles[3] = {};
    bool crossed = false;
    uint8_t linkCycle = 0u;
    expect(xhci_transfer_ring_reserve(&transfer, 3u, indices, cycles, 3u,
                                      &crossed, &linkCycle) &&
           indices[0] == 0u && indices[2] == 2u &&
           cycles[0] == 1u && cycles[2] == 1u && !crossed,
           "first control TD reserves three persistent producer entries");
    expect(xhci_transfer_ring_complete(&transfer, 3u) &&
           xhci_transfer_ring_reserve(&transfer, 3u, indices, cycles, 3u,
                                      &crossed, &linkCycle) &&
           indices[0] == 3u && indices[2] == 5u &&
           cycles[0] == 1u && !crossed,
           "second control TD continues producer state without ring reset");
    expect(xhci_transfer_ring_complete(&transfer, 3u) &&
           xhci_transfer_ring_reserve(&transfer, 2u, indices, cycles, 3u,
                                      &crossed, &linkCycle) &&
           indices[0] == 6u && indices[1] == 0u &&
           cycles[0] == 1u && cycles[1] == 0u && crossed && linkCycle == 1u,
           "third control TD wraps through Link and toggles producer cycle");
    expect(xhci_transfer_ring_complete(&transfer, 2u) &&
           xhci_transfer_ring_reserve(&transfer, 2u, indices, cycles, 3u,
                                      &crossed, &linkCycle) &&
           indices[0] == 1u && cycles[0] == 0u && !crossed,
           "fourth control TD retains cycle zero after wrap");

    XhciTransferRingState full = {};
    expect(xhci_transfer_ring_initialize(&full, 8u, 1u) &&
           xhci_transfer_ring_reserve(&full, 7u, indices, cycles, 7u,
                                      &crossed, &linkCycle) &&
           full.outstandingTrbs == 7u &&
           !xhci_transfer_ring_reserve(&full, 1u, indices, cycles, 7u,
                                       &crossed, &linkCycle),
           "ring-full state refuses reuse before completion");
    xhci_transfer_ring_poison(&transfer);
    expect(!xhci_transfer_ring_reserve(&transfer, 1u, indices, cycles, 3u,
                                       &crossed, &linkCycle),
           "timed-out transfer ring remains quarantined");
    const uint32_t unmatchedIndex[1] = {0u};
    expect(!xhci_transfer_event_matches(0x10F0u, 0x1000u,
                                       unmatchedIndex, 1u),
           "transfer completion pointer must match the outstanding TD");
    const uint32_t expectedIndex[2] = {6u, 0u};
    expect(xhci_transfer_event_matches(0x1060u, 0x1000u,
                                       expectedIndex, 2u) &&
           !xhci_transfer_event_matches(0x1010u, 0x1000u,
                                        expectedIndex, 2u),
           "transfer completion correlation accepts only its TD TRB pointers");
}

// ================================================================
// ERST helper tests
// ================================================================

void test_erst_helpers()
{
    expect(erst_size_valid(1u), "ERST size 1 valid");
    expect(erst_size_valid(256u), "ERST size 256 valid");
    expect(!erst_size_valid(0u), "ERST size 0 invalid");
    expect(!erst_size_valid(257u), "ERST size 257 invalid");

    expect(erst_encode_base(0x1234567890ABCDEFULL) == 0x1234567890ABCDC0ULL,
           "ERST encode base alignment");
    expect(erst_encode_base(0x0000000000000000ULL) == 0x0000000000000000ULL,
           "ERST encode base zero");
    expect(erst_encode_base(0xFFFFFFFFFFFFFFFFULL) == 0xFFFFFFFFFFFFFFC0ULL,
           "ERST encode base all-ones");

    uint64_t erdp = 0u;
    expect(xhci_encode_erdp(0x1234567890ABCDF0ULL, &erdp) &&
           erdp == (0x1234567890ABCDF0ULL | XHCI_ERDP_EHB),
           "ERDP encodes an aligned address and clears event-handler-busy");
    expect(!xhci_encode_erdp(0x1234567890ABCDF1ULL, &erdp),
           "ERDP rejects an unaligned event address");
    expect(!xhci_encode_erdp(0x1000u, nullptr),
           "ERDP rejects a missing output");
    XhciErstRegisterWrite order[3] = {};
    expect(xhci_erst_register_write_order(order, 3u) == 3u &&
           static_cast<uint8_t>(order[0]) == 0u &&
           static_cast<uint8_t>(order[1]) == 1u &&
           static_cast<uint8_t>(order[2]) == 2u,
           "ERST initialization writes size, dequeue pointer, then base address");
    expect(xhci_erst_register_write_order(order, 2u) == 0u,
           "ERST order helper rejects insufficient output capacity");
}

// ================================================================
// Port status decoding tests
// ================================================================

void test_port_status_decoding()
{
    // Connected, enabled, powered, Super speed, U0
    {
        const uint32_t portsc = XHCI_PORTSC_CCS | XHCI_PORTSC_PED |
                                XHCI_PORTSC_PP |
                                (XHCI_SPEED_SUPER << 10) |
                                (XHCI_PLS_U0 << 5);
        const XhciPortStatus ps = decode_port_status(1u, portsc);
        expect(ps.portIndex == 1u, "port status index");
        expect(ps.rawStatus == portsc, "port status preserves raw PORTSC value");
        expect(ps.connected, "port status connected");
        expect(ps.enabled, "port status enabled");
        expect(ps.powered, "port status powered");
        expect(ps.speed == XHCI_SPEED_SUPER, "port status speed");
        expect(ps.linkState == XHCI_PLS_U0, "port status link state");
        expect(!ps.connectChange, "port status no connect change");
        expect(!ps.resetChange, "port status no reset change");
    }
    // Disconnected, not enabled, Full speed, RxDetect
    {
        const uint32_t portsc = (XHCI_SPEED_FULL << 10) |
                                (XHCI_PLS_RX_DETECT << 5);
        const XhciPortStatus ps = decode_port_status(2u, portsc);
        expect(!ps.connected, "port status disconnected");
        expect(!ps.enabled, "port status not enabled");
        expect(!ps.powered, "port status not powered");
        expect(ps.speed == XHCI_SPEED_FULL, "port status full speed");
        expect(ps.linkState == XHCI_PLS_RX_DETECT, "port status rx detect");
    }
    // All change bits set
    {
        const uint32_t portsc = XHCI_PORTSC_CCS | XHCI_PORTSC_CSC |
                                XHCI_PORTSC_PRC | XHCI_PORTSC_PLC |
                                XHCI_PORTSC_CEC | XHCI_PORTSC_OCA |
                                XHCI_PORTSC_WPR | XHCI_PORTSC_DR;
        const XhciPortStatus ps = decode_port_status(3u, portsc);
        expect(ps.connectChange, "port status connect change");
        expect(ps.resetChange, "port status reset change");
        expect(ps.linkStateChange, "port status link state change");
        expect(ps.configError, "port status config error");
        expect(ps.overCurrent, "port status over current");
        expect(ps.warmReset, "port status warm reset");
        expect(ps.deviceRemovable, "port status device removable");
    }
}

// ================================================================
// TRB decoding tests
// ================================================================

void test_trb_decoding()
{
    // Normal TRB
    {
        XhciTrb trb{};
        trb.parameter = 0x123456789ABCDEF0ULL;
        trb.status = 0x00000000u;
        trb.control = (TRB_TYPE_NORMAL << 10) | 0x01u;
        expect(trb_type(trb) == TRB_TYPE_NORMAL, "TRB type normal");
        expect(trb_cycle_bit(trb) == 1u, "TRB cycle bit set");
    }
    // Link TRB with cycle bit clear
    {
        XhciTrb trb{};
        trb.parameter = 0x0000000000000040ULL;
        trb.status = 0x00000000u;
        trb.control = (TRB_TYPE_LINK << 10) | 0x00u;
        expect(trb_type(trb) == TRB_TYPE_LINK, "TRB type link");
        expect(trb_cycle_bit(trb) == 0u, "TRB cycle bit clear");
    }
    // Port status change event
    {
        XhciEventTrb evt{};
        evt.eventData = 0x00000002ULL;
        evt.status = (CC_SUCCESS << 24);
        evt.control = (TRB_TYPE_PORT_STATUS_CHANGE << 10) | 0x01u;
        expect(trb_is_port_status_change(evt), "TRB is port status change");
        expect(trb_completion_code(evt) == CC_SUCCESS, "TRB completion code success");
        expect(trb_event_data(evt) == 0x00000002u, "TRB event data");
    }
    // Command completion event
    {
        XhciEventTrb evt{};
        evt.eventData = 0x0000000000000100ULL;
        evt.status = (CC_SUCCESS << 24);
        evt.control = (TRB_TYPE_COMMAND_COMP << 10) | 0x01u;
        expect(!trb_is_port_status_change(evt), "TRB is not port status change");
        expect(trb_completion_code(evt) == CC_SUCCESS, "TRB command completion code");
    }
    // Transfer event with error
    {
        XhciEventTrb evt{};
        evt.eventData = 0x0000000000000200ULL;
        evt.status = (CC_STALL_ERROR << 24);
        evt.control = (TRB_TYPE_TRANSFER_EVENT << 10) | 0x01u;
        expect(trb_completion_code(evt) == CC_STALL_ERROR, "TRB transfer event stall");
    }
}

// ================================================================
// Name helper tests
// ================================================================

void test_name_helpers()
{
    expect(std::strcmp(link_state_name(XHCI_PLS_U0), "U0") == 0, "link state U0");
    expect(std::strcmp(link_state_name(XHCI_PLS_U1), "U1") == 0, "link state U1");
    expect(std::strcmp(link_state_name(XHCI_PLS_U3), "U3") == 0, "link state U3");
    expect(std::strcmp(link_state_name(XHCI_PLS_DISABLED), "Disabled") == 0,
           "link state Disabled");
    expect(std::strcmp(link_state_name(XHCI_PLS_RX_DETECT), "RxDetect") == 0,
           "link state RxDetect");
    expect(std::strcmp(link_state_name(XHCI_PLS_POLLING), "Polling") == 0,
           "link state Polling");
    expect(std::strcmp(link_state_name(XHCI_PLS_RESUME), "Resume") == 0,
           "link state Resume");
    expect(std::strcmp(link_state_name(0xFFu), "Unknown") == 0, "link state unknown");

    expect(std::strcmp(speed_name(XHCI_SPEED_FULL), "Full") == 0, "speed Full");
    expect(std::strcmp(speed_name(XHCI_SPEED_LOW), "Low") == 0, "speed Low");
    expect(std::strcmp(speed_name(XHCI_SPEED_HIGH), "High") == 0, "speed High");
    expect(std::strcmp(speed_name(XHCI_SPEED_SUPER), "Super") == 0, "speed Super");
    expect(std::strcmp(speed_name(XHCI_SPEED_SUPER_PLUS), "SuperPlus") == 0,
           "speed SuperPlus");
    expect(std::strcmp(speed_name(0xFFu), "Unknown") == 0, "speed unknown");

    expect(std::strcmp(completion_code_name(CC_SUCCESS), "Success") == 0,
           "cc Success");
    expect(std::strcmp(completion_code_name(CC_STALL_ERROR), "StallError") == 0,
           "cc StallError");
    expect(std::strcmp(completion_code_name(CC_SHORT_PACKET), "ShortPacket") == 0,
           "cc ShortPacket");
    expect(std::strcmp(completion_code_name(CC_COMMAND_RING_STOPPED),
                        "CommandRingStopped") == 0, "cc CommandRingStopped");
    expect(std::strcmp(completion_code_name(0xFFu), "Unknown") == 0, "cc unknown");

    expect(std::strcmp(trb_type_name(TRB_TYPE_NORMAL), "Normal") == 0,
           "TRB type Normal");
    expect(std::strcmp(trb_type_name(TRB_TYPE_LINK), "Link") == 0, "TRB type Link");
    expect(std::strcmp(trb_type_name(TRB_TYPE_PORT_STATUS_CHANGE),
                        "PortStatusChange") == 0, "TRB type PortStatusChange");
    expect(std::strcmp(trb_type_name(TRB_TYPE_COMMAND_COMP),
                        "CommandCompletion") == 0, "TRB type CommandCompletion");
    expect(std::strcmp(trb_type_name(0xFFu), "Unknown") == 0, "TRB type unknown");
}

// ================================================================
// Port SC bit tests
// ================================================================

void test_portsc_bits()
{
    // CCS
    expect(portsc_is_connected(XHCI_PORTSC_CCS), "PORTSC CCS");
    expect(!portsc_is_connected(0), "PORTSC no CCS");
    // PED
    expect(portsc_is_enabled(XHCI_PORTSC_PED), "PORTSC PED");
    expect(!portsc_is_enabled(0), "PORTSC no PED");
    // PP
    expect(portsc_is_powered(XHCI_PORTSC_PP), "PORTSC PP");
    expect(!portsc_is_powered(0), "PORTSC no PP");
    // CSC
    expect(portsc_is_connect_change(XHCI_PORTSC_CSC), "PORTSC CSC");
    expect(!portsc_is_connect_change(0), "PORTSC no CSC");
    // PRC
    expect(portsc_is_reset_change(XHCI_PORTSC_PRC), "PORTSC PRC");
    expect(!portsc_is_reset_change(0), "PORTSC no PRC");
    // PLC
    expect(portsc_is_link_change(XHCI_PORTSC_PLC), "PORTSC PLC");
    expect(!portsc_is_link_change(0), "PORTSC no PLC");
    // CEC
    expect(portsc_is_config_error(XHCI_PORTSC_CEC), "PORTSC CEC");
    expect(!portsc_is_config_error(0), "PORTSC no CEC");
    // OCA
    expect(portsc_is_over_current(XHCI_PORTSC_OCA), "PORTSC OCA");
    expect(!portsc_is_over_current(0), "PORTSC no OCA");
    // WPR
    expect(portsc_is_warm_reset(XHCI_PORTSC_WPR), "PORTSC WPR");
    expect(!portsc_is_warm_reset(0), "PORTSC no WPR");
    // DR
    expect(portsc_is_removable(XHCI_PORTSC_DR), "PORTSC DR");
    expect(!portsc_is_removable(0), "PORTSC no DR");
}

// ================================================================
// PLS and speed extraction tests
// ================================================================

void test_pls_speed_extraction()
{
    // PLS extraction
    expect(portsc_get_pls(XHCI_PLS_U0 << 5) == XHCI_PLS_U0, "PLS U0");
    expect(portsc_get_pls(XHCI_PLS_U1 << 5) == XHCI_PLS_U1, "PLS U1");
    expect(portsc_get_pls(XHCI_PLS_U3 << 5) == XHCI_PLS_U3, "PLS U3");
    expect(portsc_get_pls(XHCI_PLS_DISABLED << 5) == XHCI_PLS_DISABLED,
           "PLS Disabled");
    expect(portsc_get_pls(XHCI_PLS_RX_DETECT << 5) == XHCI_PLS_RX_DETECT,
           "PLS RxDetect");
    expect(portsc_get_pls(XHCI_PLS_POLLING << 5) == XHCI_PLS_POLLING,
           "PLS Polling");
    expect(portsc_get_pls(XHCI_PLS_RESUME << 5) == XHCI_PLS_RESUME,
           "PLS Resume");

    // Speed extraction
    expect(portsc_get_speed(XHCI_SPEED_FULL << 10) == XHCI_SPEED_FULL,
           "speed Full");
    expect(portsc_get_speed(XHCI_SPEED_LOW << 10) == XHCI_SPEED_LOW,
           "speed Low");
    expect(portsc_get_speed(XHCI_SPEED_HIGH << 10) == XHCI_SPEED_HIGH,
           "speed High");
    expect(portsc_get_speed(XHCI_SPEED_SUPER << 10) == XHCI_SPEED_SUPER,
           "speed Super");
    expect(portsc_get_speed(XHCI_SPEED_SUPER_PLUS << 10) == XHCI_SPEED_SUPER_PLUS,
           "speed SuperPlus");
}

// ================================================================
// Context field helper tests (Section 7)
// ================================================================

void test_context_helpers()
{
    expect(xhci_input_context_bytes(false) == 33u * 32u &&
           xhci_device_context_bytes(false) == 32u * 32u,
           "32-byte CSZ input and output contexts size every context entry");
    expect(xhci_input_context_bytes(true) == 33u * 64u &&
           xhci_device_context_bytes(true) == 32u * 64u,
           "64-byte CSZ input and output contexts size every context entry");
    expect(ep_ctx_set_dequeue_cycle(0x12345000u, 1u) == 0x12345001u &&
           ep_ctx_set_dequeue_cycle(0x12345001u, 0u) == 0x12345000u,
           "EP0 dequeue pointer carries the initial Dequeue Cycle State");
    uint32_t mps = 0u;
    expect(xhci_ep0_mps_from_descriptor(XHCI_SPEED_FULL, 8u, &mps) && mps == 8u,
           "full-speed EP0 packet size comes from bMaxPacketSize0");
    expect(xhci_ep0_mps_from_descriptor(XHCI_SPEED_HIGH, 64u, &mps) && mps == 64u,
           "high-speed EP0 packet size is validated from its descriptor");
    expect(xhci_ep0_mps_from_descriptor(XHCI_SPEED_SUPER, 9u, &mps) && mps == 512u,
           "SuperSpeed EP0 descriptor exponent maps to 512 bytes");
    expect(!xhci_ep0_mps_from_descriptor(XHCI_SPEED_LOW, 64u, &mps) &&
           !xhci_ep0_mps_from_descriptor(XHCI_SPEED_SUPER, 0xFFu, &mps),
           "invalid EP0 packet sizes are rejected for their bus speeds");

    expect(xhci_range_within_boundary(0x1FF00u, 0x100u, 0x10000u) &&
           !xhci_range_within_boundary(0x1FFF0u, 0x20u, 0x10000u) &&
           !xhci_range_within_boundary(0x1000u, 0x10001u, 0x10000u),
           "DMA object boundary helper catches 64 KiB crossing and oversize");
    // Slot context: speed
    {
        const uint32_t dw0 = slot_ctx_set_speed(0u, XHCI_SPEED_HIGH);
        expect(slot_ctx_speed(dw0) == XHCI_SPEED_HIGH, "slot ctx speed High");
        expect(slot_ctx_route_string(dw0) == 0u, "slot ctx route string clear");
    }
    // Slot context: context entries
    {
        const uint32_t dw0 = slot_ctx_set_context_entries(0u, 1u);
        expect(slot_ctx_context_entries(dw0) == 1u, "slot ctx context entries 1");
    }
    // Slot context: root port
    {
        const uint32_t dw1 = slot_ctx_set_root_port(0xA5000000u, 9u);
        expect(slot_ctx_root_port(dw1) == 9u, "slot ctx root port 9");
        expect((dw1 & 0xFF000000u) == 0xA5000000u,
               "slot ctx root port setter preserves number-of-ports field");
    }
    // Slot context: interrupter target is in DWORD2, USB address in DWORD3.
    {
        const uint32_t dw2 = slot_ctx_set_interrupter_target(0u, 17u);
        const uint32_t dw3 = slot_ctx_set_usb_address(0xA5A50000u, 5u);
        expect(slot_ctx_interrupter_target(dw2) == 17u,
               "slot ctx DWORD2 interrupter target bits 31:22");
        expect(slot_ctx_usb_address(dw3) == 5u,
               "slot ctx DWORD3 USB address bits 7:0");
        expect((dw3 & 0xFFFFFF00u) == 0xA5A50000u,
               "slot ctx USB address setter preserves DWORD3 non-address bits");
    }
    // Endpoint context: max packet size
    {
        const uint32_t dw1 = ep_ctx_set_max_packet_size(0u, 64u);
        expect(ep_ctx_max_packet_size(dw1) == 64u, "ep ctx mps 64 in DW1");
    }
    // Endpoint context: type + cerr + max burst
    {
        const uint32_t dw1 = ep_ctx_set_type(0u, XHCI_EP_TYPE_CONTROL) |
                             ep_ctx_set_cerr(0u, 3u) |
                             ep_ctx_set_max_burst(0u, 0u);
        expect(ep_ctx_type(dw1) == XHCI_EP_TYPE_CONTROL, "ep ctx type control");
        expect(ep_ctx_cerr(dw1) == 3u, "ep ctx cerr 3");
        expect(ep_ctx_max_burst(dw1) == 0u, "ep ctx max burst 0");
    }
    // Endpoint context: dequeue pointer
    {
        const uint64_t ptr = ep_ctx_dequeue_ptr(0x12345678u, 0x9ABCDEF0u);
        expect(ptr == 0x9ABCDEF012345678ULL, "ep ctx dequeue ptr");
    }
    // Endpoint context: interval
    {
        const uint32_t dw0 = ep_ctx_set_interval(0u, 5u);
        expect(ep_ctx_interval(dw0) == 5u, "ep ctx interval 5");
    }
    {
        uint8_t interval = 0u;
        expect(xhci_interrupt_interval(XHCI_SPEED_FULL, 10u, &interval) &&
               interval == 6u,
               "full-speed interrupt bInterval rounds down in microframes");
        expect(xhci_interrupt_interval(XHCI_SPEED_HIGH, 4u, &interval) &&
               interval == 3u,
               "high-speed interrupt bInterval uses exponent minus one");
        expect(!xhci_interrupt_interval(XHCI_SPEED_HIGH, 0u, &interval) &&
               !xhci_interrupt_interval(XHCI_SPEED_FULL, 0u, &interval),
               "zero interrupt bInterval rejected");

        uint8_t endpointId = 0u;
        uint32_t context[8] = {};
        expect(xhci_build_interrupt_in_endpoint_context(
                   XHCI_SPEED_FULL, 0x81u, 8u, 10u, 8u, 0x2000u, 1u,
                   context, 8u, &endpointId) && endpointId == 3u,
               "interrupt-IN endpoint context selects DCI from endpoint address");
        expect(ep_ctx_interval(context[0]) == 6u &&
               ep_ctx_type(context[1]) == XHCI_EP_TYPE_INT_IN &&
               ep_ctx_cerr(context[1]) == 3u &&
               ep_ctx_max_packet_size(context[1]) == 8u &&
               ep_ctx_avg_trb_length(context[4]) == 8u &&
               ep_ctx_max_esit_payload_low(context[4]) == 8u &&
               ep_ctx_dequeue_ptr(context[2], context[3]) == 0x2001u,
               "interrupt-IN endpoint context fields and dequeue cycle");
        expect(!xhci_build_interrupt_in_endpoint_context(
                   XHCI_SPEED_FULL, 0x01u, 8u, 10u, 8u, 0x2000u, 1u,
                   context, 8u, &endpointId),
               "interrupt OUT address rejected by IN context builder");
        expect(!xhci_build_interrupt_in_endpoint_context(
                   XHCI_SPEED_FULL, 0x81u, 8u, 10u, 9u, 0x2000u, 1u,
                   context, 8u, &endpointId),
               "interrupt average TRB length cannot exceed endpoint packet size");
    }
    // Invalid speed value (should be masked to 4 bits)
    {
        const uint32_t dw0 = slot_ctx_set_speed(0u, 0xFFu);
        expect(slot_ctx_speed(dw0) == 0x0Fu, "slot ctx speed masked");
    }
}

// ================================================================
// TRB builder tests (Sections 6, 8, 9)
// ================================================================

void test_trb_builders()
{
    {
        const XhciTrb trb = trb_configure_endpoint(0x4000u, 3u);
        expect(trb_type(trb) == TRB_TYPE_CONFIGURE_EP &&
               trb.parameter == 0x4000u &&
               ((trb.control >> 24) & 0xFFu) == 3u,
               "Configure Endpoint carries input context and slot id");
    }
    {
        const XhciTrb trb = trb_normal(0x5000u, 8u, true, true);
        expect(trb_type(trb) == TRB_TYPE_NORMAL &&
               trb.parameter == 0x5000u && (trb.status & 0x1FFFFu) == 8u &&
               ((trb.control >> 5) & 1u) == 1u &&
               ((trb.control >> 2) & 1u) == 1u,
               "interrupt report Normal TRB requests IOC and short packet event");
    }
    // Enable Slot
    {
        const XhciTrb trb = trb_enable_slot(0);
        expect(trb_type(trb) == TRB_TYPE_ENABLE_SLOT, "enable slot type");
        expect(trb_cycle_bit(trb) == 0u, "enable slot cycle clear");
        expect(trb.parameter == 0u, "enable slot parameter zero");
    }
    // Address Device
    {
        const XhciTrb trb = trb_address_device(0x1000u, false, 1u);
        expect(trb_type(trb) == TRB_TYPE_ADDRESS_DEVICE, "address device type");
        expect(trb.parameter == 0x1000u, "address device parameter");
        expect(((trb.control >> 24) & 0xFFu) == 1u, "address device slot id");
    }
    // Address Device BSR
    {
        const XhciTrb trb = trb_address_device(0x2000u, true, 2u);
        expect(((trb.control >> 9) & 0x01u) == 1u, "address device BSR set");
        expect(((trb.control >> 24) & 0xFFu) == 2u, "address device BSR slot id");
    }
    // Setup Stage TRB
    {
        kernel::usb::SetupPacket setup{};
        setup.bmRequestType = 0x80;
        setup.bRequest = 0x06;
        setup.wValue = 0x0100;
        setup.wIndex = 0;
        setup.wLength = 18;
        const XhciTrb trb = trb_setup_stage(setup, 2u, false);
        expect(trb_type(trb) == TRB_TYPE_SETUP_STAGE, "setup stage type");
        expect((trb.status & 0x0000FFFFu) == 8u, "setup stage length 8");
        expect(((trb.status >> 16) & 0x03u) == 2u, "setup stage TRT IN");
        expect(((trb.control >> 6) & 0x01u) == 1u, "setup stage IDT");
        expect(((trb.control >> 4) & 0x01u) == 1u, "setup stage chains the data or status stage");
        expect((trb.control & 0x01u) == 0u, "setup stage cycle clear");
    }
    // Data Stage TRB IN
    {
        const XhciTrb trb = trb_data_stage(0x3000u, 18u, true, false, true);
        expect(trb_type(trb) == TRB_TYPE_DATA_STAGE, "data stage type");
        expect((trb.status & 0x0000FFFFu) == 18u, "data stage length");
        expect(((trb.control >> 16) & 0x01u) == 1u, "data stage IN direction bit");
        expect((trb.control & 0x02u) == 0x02u, "data stage chain");
    }
    // Data Stage TRB OUT
    {
        const XhciTrb trb = trb_data_stage(0x4000u, 64u, false, false, false);
        expect(((trb.control >> 16) & 0x01u) == 0u, "data stage OUT direction bit");
        expect((trb.control & 0x02u) == 0u, "data stage no chain");
    }
    // Status Stage TRB
    {
        const XhciTrb trb = trb_status_stage(true, true);
        expect(trb_type(trb) == TRB_TYPE_STATUS_STAGE, "status stage type");
        expect(((trb.control >> 16) & 0x01u) == 1u, "status stage IN direction bit");
        expect(((trb.control >> 5) & 0x01u) == 1u, "status stage IOC");
    }
}

// ================================================================
// Event field accessor tests (Section 14)
// ================================================================

void test_event_accessors()
{
    // Command completion event
    {
        XhciEventTrb evt{};
        evt.eventData = 0x1234567890ABCDEFULL;
        evt.status = (CC_SUCCESS << 24);
        evt.control = (TRB_TYPE_COMMAND_COMP << 10) | (1u << 1) | (5u << 24);
        expect(event_cmd_comp_slot_id(evt) == 5u, "cmd comp slot id");
        expect(event_cmd_comp_trb_ptr(evt) == 0x1234567890ABCDEFULL, "cmd comp trb ptr");
    }
    // Transfer event
    {
        XhciEventTrb evt{};
        evt.eventData = 0x2000ULL;
        evt.status = (10u & 0x00FFFFFFu) | (CC_SUCCESS << 24);
        evt.control = (TRB_TYPE_TRANSFER_EVENT << 10) | (1u << 1) | (2u << 16) | (3u << 24);
        expect(event_transfer_slot_id(evt) == 3u, "transfer event slot id");
        expect(event_transfer_ep_id(evt) == 2u, "transfer event ep id");
        expect(event_transfer_length(evt) == 10u, "transfer event length");
        expect(event_transfer_trb_ptr(evt) == 0x2000ULL, "transfer event trb ptr");
    }
    // Transfer event with error
    {
        XhciEventTrb evt{};
        evt.status = (CC_STALL_ERROR << 24);
        evt.control = (TRB_TYPE_TRANSFER_EVENT << 10) | (1u << 1);
        expect(trb_completion_code(evt) == CC_STALL_ERROR, "transfer event stall");
    }
}

// ================================================================
// USB descriptor validation tests (Section 10)
// ================================================================

void test_descriptor_validation()
{
    // Valid device descriptor
    {
        const uint8_t desc[18] = {
            18, 0x01, 0x00, 0x02, 0x00, 0x00, 0x00, 64,
            0xEF, 0x17, 0x99, 0x60, 0x00, 0x01, 0, 0, 0, 1
        };
        const UsbDeviceDescriptorInfo info = validate_usb_device_descriptor(desc, 18);
        expect(info.valid, "valid device descriptor");
        expect(info.bcdUSB == 0x0200, "descriptor bcdUSB");
        expect(info.maxPacketSize0 == 64, "descriptor mps0");
        expect(info.idVendor == 0x17EF, "descriptor VID");
        expect(info.idProduct == 0x6099, "descriptor PID");
        expect(info.numConfigurations == 1, "descriptor num configs");
    }
    // Short descriptor
    {
        const uint8_t desc[8] = { 18, 0x01, 0, 2, 0, 0, 0, 64 };
        const UsbDeviceDescriptorInfo info = validate_usb_device_descriptor(desc, 8);
        expect(!info.valid, "short descriptor invalid");
        expect(validate_usb_device_descriptor_prefix(desc, 8),
               "valid initial eight-byte descriptor prefix accepted");
        expect(!validate_usb_device_descriptor_prefix(desc, 7),
               "short initial descriptor prefix rejected");
    }
    // Wrong descriptor type
    {
        const uint8_t desc[18] = {
            18, 0x02, 0x00, 0x02, 0x00, 0x00, 0x00, 64,
            0xEF, 0x17, 0x99, 0x60, 0x00, 0x01, 0, 0, 0, 1
        };
        const UsbDeviceDescriptorInfo info = validate_usb_device_descriptor(desc, 18);
        expect(!info.valid, "wrong descriptor type invalid");
    }
    // Invalid bLength
    {
        const uint8_t desc[18] = {
            8, 0x01, 0x00, 0x02, 0x00, 0x00, 0x00, 64,
            0xEF, 0x17, 0x99, 0x60, 0x00, 0x01, 0, 0, 0, 1
        };
        const UsbDeviceDescriptorInfo info = validate_usb_device_descriptor(desc, 18);
        expect(!info.valid, "invalid bLength");
    }
    // Malformed EP0 packet size
    {
        const uint8_t desc[18] = {
            18, 0x01, 0x00, 0x02, 0x00, 0x00, 0x00, 12,
            0xEF, 0x17, 0x99, 0x60, 0x00, 0x01, 0, 0, 0, 1
        };
        const UsbDeviceDescriptorInfo info = validate_usb_device_descriptor(desc, 18);
        expect(!info.valid, "malformed mps0");
    }
    // Null pointer
    {
        const UsbDeviceDescriptorInfo info = validate_usb_device_descriptor(nullptr, 18);
        expect(!info.valid, "null descriptor invalid");
    }
    // SuperSpeed uses bMaxPacketSize0 = 9 to represent a 512-byte EP0.
    {
        const uint8_t desc[18] = {
            18, 0x01, 0x00, 0x03, 0x00, 0x00, 0x00, 9,
            0x34, 0x12, 0x78, 0x56, 0x00, 0x01, 0, 0, 0, 1
        };
        expect(validate_usb_device_descriptor_prefix(desc, 8, XHCI_SPEED_SUPER),
               "SuperSpeed eight-byte descriptor prefix accepts EP0 encoding 9");
        expect(validate_usb_device_descriptor(desc, 18, XHCI_SPEED_SUPER).valid,
               "SuperSpeed device descriptor accepts 512-byte EP0 encoding");
        expect(!validate_usb_device_descriptor(desc, 18, XHCI_SPEED_FULL).valid,
               "USB 2.0 descriptor rejects SuperSpeed EP0 encoding");
    }
}

void test_dma_address_translation()
{
    uint64_t physical = 0u;
    expect(translate_kernel_dma_address(0x101000u, 0x100000u, 0x200000u, 0x800000u,
                                        128u, 64u, true, &physical),
           "relocated kernel DMA address translates");
    expect(physical == 0x801000u,
           "DMA translation adds the kernel physical load base offset");
    expect(!translate_kernel_dma_address(0x100FFFu, 0x100000u, 0x200000u, 0x800000u,
                                         64u, 64u, true, &physical),
           "address before kernel link base is rejected");
    expect(!translate_kernel_dma_address(0x101001u, 0x100000u, 0x200000u, 0x800000u,
                                         64u, 64u, true, &physical),
           "misaligned virtual DMA address is rejected");
    expect(!translate_kernel_dma_address(0x101000u, 0x100000u, 0x200000u, 0x800001u,
                                         64u, 64u, true, &physical),
           "misaligned translated physical address is rejected");
    expect(!translate_kernel_dma_address(0x101000u, 0x100000u, 0x200000u, 0u,
                                         64u, 64u, true, &physical),
           "unknown physical load base is rejected");
    expect(!translate_kernel_dma_address(0x101000u, 0x100000u, 0x200000u, 0x800000u,
                                         0u, 64u, true, &physical),
           "empty DMA span is rejected");
    expect(!translate_kernel_dma_address(0x101000u, 0x100000u, 0x200000u, 0x800000u,
                                         64u, 0u, true, &physical),
           "zero DMA alignment is rejected");
    expect(!translate_kernel_dma_address(0x101000u, 0x100000u, 0x200000u, 0x100000000ULL,
                                         64u, 64u, false, &physical),
           "32-bit-only controller rejects a span above 4 GiB");
    expect(translate_kernel_dma_address(0x101000u, 0x100000u, 0x200000u, 0x100000000ULL,
                                        64u, 64u, true, &physical) &&
           physical == 0x100001000ULL,
           "64-bit-capable controller accepts translated span above 4 GiB");
    expect(!translate_kernel_dma_address(0x101000u, 0x100000u, 0x200000u, ~0ULL - 0xFFFu,
                                         64u, 64u, true, &physical),
           "DMA physical arithmetic overflow is rejected");
    expect(!translate_kernel_dma_address(0x101000u, 0x100000u, 0x200000u, 0x800000u,
                                         64u, 3u, true, &physical),
           "non-power-of-two DMA alignment is rejected");
    expect(!translate_kernel_dma_address(0x101000u, 0x100000u, 0x200000u, 0x800000u,
                                         64u, 64u, true, nullptr),
           "null DMA output is rejected");
    expect(!translate_kernel_dma_address(0x1FFFFFu, 0x100000u, 0x200000u, 0x800000u,
                                         2u, 1u, true, &physical),
           "DMA span crossing the loaded kernel image end is rejected");
    expect(!translate_kernel_dma_address(0x201000u, 0x100000u, 0x200000u, 0x800000u,
                                         64u, 64u, true, &physical),
           "DMA address outside the loaded kernel image is rejected");
}

void test_dma_policy_contract()
{
    using namespace dma_policy;
    Evidence e = {};
    e.addressability = Check::Verified;
    e.ownership = Check::Verified;
    e.busMasterDisabled = true;
    e.requester = 0x18u;
    e.generation = 1u;
    for (Isolation state : {Isolation::Unknown, Isolation::Unavailable,
                            Isolation::Bounded, Isolation::Conflict}) {
        e.isolation = state;
        expect(evaluate(e) != Decision::Authorized, "unverified isolation blocks activation");
    }
    e.isolation = Isolation::Verified;
    e.isolationRequester = e.requester;
    e.isolationGeneration = e.generation;
    expect(evaluate(e) == Decision::Authorized, "requester-bound current verified mapping permits admission");
    e.isolationRequester++;
    expect(evaluate(e) != Decision::Authorized, "different requester cannot reuse authorization");
    e.isolationRequester = e.requester;
    e.isolationGeneration++;
    expect(evaluate(e) != Decision::Authorized, "stale mapping cannot authorize");
    e.isolationGeneration = e.generation;
    e.routingAmbiguous = true;
    expect(evaluate(e) == Decision::RoutingAmbiguous, "ambiguous routing blocks");
    e.routingAmbiguous = false;
    e.busMasterDisabled = false;
    expect(evaluate(e) == Decision::BusMaster, "preexisting BME blocks admission");
    e.busMasterDisabled = true;
    e.ownership = Check::Invalid;
    expect(evaluate(e) == Decision::Ownership, "reserved or expired ownership blocks");
    e.ownership = Check::Verified;
    e.addressability = Check::Invalid;
    expect(evaluate(e) == Decision::Addressability, "invalid backing blocks");
}

void test_scratchpad_dma_plan()
{
    // Missing remapping information leaves isolation unknown even with valid buffers.
    dma_policy::Evidence missing = {};
    missing.addressability = dma_policy::Check::Verified;
    missing.ownership = dma_policy::Check::Verified;
    missing.busMasterDisabled = true;
    expect(dma_policy::evaluate(missing) != dma_policy::Decision::Authorized,
           "missing remapping tables cannot establish DMA isolation");

    XhciScratchpadPlan plan = {};
    expect(make_xhci_scratchpad_plan(0u, 0u,
                                    XHCI_MAX_DMA_SCRATCHPAD_BUFFERS,
                                    XHCI_MAX_DMA_SCRATCHPAD_PAGE_SIZE,
                                    XHCI_DMA_SCRATCHPAD_STORAGE_SIZE, &plan) &&
           plan.count == 0u && plan.pageSize == 0u && plan.storageBytes == 0u,
           "zero scratchpads need no page-size allocation");
    expect(make_xhci_scratchpad_plan(1u, 1u,
                                    XHCI_MAX_DMA_SCRATCHPAD_BUFFERS,
                                    XHCI_MAX_DMA_SCRATCHPAD_PAGE_SIZE,
                                    XHCI_DMA_SCRATCHPAD_STORAGE_SIZE, &plan) &&
           plan.pageSize == 4096u && plan.storageBytes == 4096u,
           "one scratchpad uses the smallest advertised page size");
    expect(make_xhci_scratchpad_plan(2u, 1u,
                                    XHCI_MAX_DMA_SCRATCHPAD_BUFFERS,
                                    XHCI_MAX_DMA_SCRATCHPAD_PAGE_SIZE,
                                    XHCI_DMA_SCRATCHPAD_STORAGE_SIZE, &plan) &&
           plan.count == 2u && plan.storageBytes == 8192u,
           "two advertised scratchpads receive separate backing pages");
    expect(make_xhci_scratchpad_plan(4u, 1u,
                                    XHCI_MAX_DMA_SCRATCHPAD_BUFFERS,
                                    XHCI_MAX_DMA_SCRATCHPAD_PAGE_SIZE,
                                    XHCI_DMA_SCRATCHPAD_STORAGE_SIZE, &plan) &&
           plan.count == 4u,
           "larger valid scratchpad counts use controller-advertised count");
    expect(make_xhci_scratchpad_plan(34u, 1u,
                                    XHCI_MAX_DMA_SCRATCHPAD_BUFFERS,
                                    XHCI_MAX_DMA_SCRATCHPAD_PAGE_SIZE,
                                    XHCI_DMA_SCRATCHPAD_STORAGE_SIZE, &plan) &&
           plan.count == 34u && plan.storageBytes == 34u * 4096u,
           "34-buffer physical scratchpad report fits the bounded DMA pool");
    expect(make_xhci_scratchpad_plan(2u, 1u << 2,
                                    XHCI_MAX_DMA_SCRATCHPAD_BUFFERS,
                                    XHCI_MAX_DMA_SCRATCHPAD_PAGE_SIZE,
                                    XHCI_DMA_SCRATCHPAD_STORAGE_SIZE, &plan) &&
           plan.pageSize == 16384u && plan.storageBytes == 32768u,
           "scratchpad plan respects the advertised 16 KiB page size");
    expect(!make_xhci_scratchpad_plan(
               XHCI_MAX_DMA_SCRATCHPAD_BUFFERS + 1u, 1u,
               XHCI_MAX_DMA_SCRATCHPAD_BUFFERS,
               XHCI_MAX_DMA_SCRATCHPAD_PAGE_SIZE,
               XHCI_DMA_SCRATCHPAD_STORAGE_SIZE, &plan) &&
           plan.error == XhciScratchpadPlanError::CountExceedsCapacity,
           "scratchpad count overflow is rejected");
    expect(!make_xhci_scratchpad_plan(1023u, 1u,
                                     XHCI_MAX_DMA_SCRATCHPAD_BUFFERS,
                                     XHCI_MAX_DMA_SCRATCHPAD_PAGE_SIZE,
                                     XHCI_DMA_SCRATCHPAD_STORAGE_SIZE, &plan) &&
           plan.error == XhciScratchpadPlanError::CountExceedsCapacity,
           "architectural count beyond verified static capacity remains blocked");
    expect(!make_xhci_scratchpad_plan(1u, 0u,
                                     XHCI_MAX_DMA_SCRATCHPAD_BUFFERS,
                                     XHCI_MAX_DMA_SCRATCHPAD_PAGE_SIZE,
                                     XHCI_DMA_SCRATCHPAD_STORAGE_SIZE, &plan) &&
           plan.error == XhciScratchpadPlanError::NoSupportedPageSize,
           "empty controller page-size bitmap is rejected");
    expect(!make_xhci_scratchpad_plan(1u, 1u << 15,
                                     XHCI_MAX_DMA_SCRATCHPAD_BUFFERS,
                                     XHCI_MAX_DMA_SCRATCHPAD_PAGE_SIZE,
                                     XHCI_DMA_SCRATCHPAD_STORAGE_SIZE, &plan) &&
           plan.error == XhciScratchpadPlanError::PageSizeExceedsCapacity,
           "page size beyond the fixed pool capacity is rejected");
    expect(!make_xhci_scratchpad_plan(16u, 1u << 4,
                                     XHCI_MAX_DMA_SCRATCHPAD_BUFFERS,
                                     XHCI_MAX_DMA_SCRATCHPAD_PAGE_SIZE,
                                     16u * 65536u - 1u, &plan) &&
           plan.error == XhciScratchpadPlanError::StorageInsufficient,
           "pool capacity is checked without multiplying into overflow");
    expect(!make_xhci_scratchpad_plan(1u, 1u,
                                     XHCI_MAX_DMA_SCRATCHPAD_BUFFERS,
                                     XHCI_MAX_DMA_SCRATCHPAD_PAGE_SIZE,
                                     XHCI_DMA_SCRATCHPAD_STORAGE_SIZE, nullptr),
           "null scratchpad plan output is rejected");
}

void test_scratchpad_array_validation()
{
    uint64_t addresses[4] = {0x2000u, 0x3000u, 0x4000u, 0x5000u};
    uint64_t array[4] = {~0ULL, ~0ULL, ~0ULL, ~0ULL};
    expect(build_xhci_scratchpad_array(0u, 4096u, nullptr, 4u, false,
                                      array, 4u) &&
           array[0] == 0u && array[3] == 0u,
           "zero scratchpads leave the array empty");
    expect(build_xhci_scratchpad_array(1u, 4096u, addresses, 4u, false,
                                      array, 4u) &&
           array[0] == addresses[0] && array[1] == 0u,
           "one scratchpad address is registered without stale entries");
    expect(build_xhci_scratchpad_array(2u, 4096u, addresses, 4u, false,
                                      array, 4u) &&
           array[0] == addresses[0] && array[1] == addresses[1],
           "two scratchpad addresses are registered independently");
    expect(build_xhci_scratchpad_array(4u, 4096u, addresses, 4u, false,
                                      array, 4u) &&
           array[3] == addresses[3],
           "larger scratchpad array is fully populated");

    addresses[1] = 0u;
    expect(!build_xhci_scratchpad_array(2u, 4096u, addresses, 4u, true,
                                       array, 4u) &&
           array[0] == 0u && array[1] == 0u,
           "partial scratchpad failure does not leave a publishable array");
    addresses[1] = 0x2800u;
    expect(!build_xhci_scratchpad_array(2u, 4096u, addresses, 4u, true,
                                       array, 4u),
           "misaligned scratchpad physical address is rejected");
    addresses[1] = addresses[0];
    expect(!build_xhci_scratchpad_array(2u, 4096u, addresses, 4u, true,
                                       array, 4u),
           "overlapping scratchpad pages are rejected");
    addresses[0] = 0x100000000ULL;
    addresses[1] = 0x100000000ULL;
    expect(!build_xhci_scratchpad_array(1u, 4096u, addresses, 4u, false,
                                       array, 4u),
           "32-bit controller rejects scratchpad address above its limit");
    expect(build_xhci_scratchpad_array(1u, 4096u, addresses + 1u, 4u, true,
                                      array, 4u) &&
           array[0] == 0x100000000ULL,
           "64-bit controller accepts a verified high scratchpad page");
    addresses[0] = ~0ULL - 0xFFEu;
    expect(!build_xhci_scratchpad_array(1u, 4096u, addresses, 4u, true,
                                       array, 4u),
           "malformed near-limit scratchpad address is rejected");
    expect(!build_xhci_scratchpad_array(5u, 4096u, addresses, 4u, true,
                                       array, 4u),
           "scratchpad count cannot exceed address or array capacity");
    expect(!build_xhci_scratchpad_array(1u, 4096u, nullptr, 4u, true,
                                       array, 4u),
           "missing scratchpad address list is rejected");
    expect(!build_xhci_scratchpad_array(1u, 3000u, addresses, 4u, true,
                                       array, 4u),
           "invalid scratchpad page geometry is rejected");

    uint32_t arrayBytes = 0u;
    expect(xhci_scratchpad_array_bytes(34u, 34u, &arrayBytes) &&
           arrayBytes == 34u * sizeof(uint64_t),
           "scratchpad array byte count covers all 34 entries");
    expect(!xhci_scratchpad_array_bytes(35u, 34u, &arrayBytes) && arrayBytes == 0u,
           "scratchpad array byte count rejects capacity overflow");
    expect(!xhci_scratchpad_array_bytes(UINT32_MAX, UINT32_MAX, &arrayBytes) &&
           arrayBytes == 0u,
           "scratchpad array byte multiplication overflow is rejected");

    uint64_t dcbaaEntry = ~0ULL;
    expect(xhci_scratchpad_dcbaa_entry(0u, 34u, 0u, false, &dcbaaEntry) &&
           dcbaaEntry == 0u,
           "zero-buffer controller keeps DCBAA[0] clear");
    expect(xhci_scratchpad_dcbaa_entry(34u, 34u, 0x8000u, false, &dcbaaEntry) &&
           dcbaaEntry == 0x8000u,
           "validated array physical address is registered in DCBAA[0]");
    expect(!xhci_scratchpad_dcbaa_entry(1u, 34u, 0x8020u, false, &dcbaaEntry) &&
           dcbaaEntry == 0u,
           "misaligned array address cannot be published");
    expect(!xhci_scratchpad_dcbaa_entry(1u, 34u, 0x100000000ULL, false,
                                        &dcbaaEntry) && dcbaaEntry == 0u,
           "32-bit controller cannot publish a high DCBAA scratchpad pointer");
    expect(!xhci_scratchpad_dcbaa_entry(35u, 34u, 0x8000u, true,
                                        &dcbaaEntry) && dcbaaEntry == 0u,
           "DCBAA scratchpad registration rejects counts beyond capacity");
}

// ================================================================
// Control request tests (Section 9)
// ================================================================

void test_control_request()
{
    // GET_DESCRIPTOR(Device) request
    {
        const UsbControlRequest req = usb_get_device_descriptor_request(18);
        expect(req.bmRequestType == 0x80, "get desc bmRequestType");
        expect(req.bRequest == USB_REQ_GET_DESCRIPTOR, "get desc bRequest");
        expect(req.wValue == (USB_DESC_TYPE_DEVICE << 8), "get desc wValue");
        expect(req.wLength == 18, "get desc wLength");
        expect(req.dataIn, "get desc dataIn");
        expect(req.timeoutMs > 0u, "get desc timeout");
    }
}

void test_controller_state_change_preconditions()
{
    expect(xhci_controller_state_change_allowed(
               false, true, true, true),
           "BME-on-entry takeover can halt before DMA authorization");
    expect(!xhci_controller_state_change_allowed(
               true, false, true, true),
           "firmware ownership must resolve before controller mutation");
    expect(!xhci_controller_state_change_allowed(
               true, true, false, true),
           "controller mutation requires an exclusive DMA workspace");
    expect(!xhci_controller_state_change_allowed(
               true, true, true, false),
           "unselected controller cannot be halted or reset");
    expect(xhci_controller_state_change_allowed(
               true, true, true, true),
           "state changes are permitted after every controller precondition passes");
    expect(!xhci_pci_bus_master_disable_allowed(false, true, true),
           "bus mastering remains enabled when halt status cannot be observed");
    expect(!xhci_pci_bus_master_disable_allowed(true, false, true),
           "bus mastering remains enabled until the controller reports halted");
    expect(!xhci_pci_bus_master_disable_allowed(true, true, false),
           "bus mastering remains enabled while Run/Stop is still set");
    expect(xhci_pci_bus_master_disable_allowed(true, true, true),
           "bus mastering can be cleared after bounded halt is verified");

    using D = dma_policy::Decision;
    expect(!xhci_dma_authorization_allowed(true, true, true, true, D::BusMaster, false),
           "DMA authorization refuses BME that is still enabled");
    expect(!xhci_dma_authorization_allowed(false, true, true, true, D::Authorized, true),
           "DMA authorization refuses unresolved firmware ownership");
    expect(!xhci_dma_authorization_allowed(true, false, true, true, D::Authorized, true),
           "DMA authorization refuses an unhalted controller");
    expect(!xhci_dma_authorization_allowed(true, true, false, true, D::Authorized, true),
           "DMA authorization refuses an incomplete controller reset");
    expect(!xhci_dma_authorization_allowed(true, true, true, false, D::Authorized, true),
           "DMA authorization refuses an unqualified workspace");
    expect(!xhci_dma_authorization_allowed(true, true, true, true, D::IsolationUnknown, true),
           "DMA authorization refuses unverified isolation");
    expect(xhci_dma_authorization_allowed(true, true, true, true, D::Authorized, true) &&
           xhci_controller_dma_enable_allowed(true, true) &&
           !xhci_controller_dma_enable_allowed(false, true),
           "DMA enable follows complete authorization and verified readback");
    expect(xhci_timeout_ticks(1000u, 100u) == 100u &&
           xhci_timeout_ticks(1u, 100u) == 1u &&
           xhci_timeout_ticks(XHCI_HALT_TIMEOUT_MS, 100u) == 2u &&
           xhci_timeout_ticks(100u, 0u) == 0u &&
           xhci_timeout_ticks_with_phase_guard(1u, 100u) == 2u &&
           xhci_timeout_ticks_with_phase_guard(XHCI_HALT_TIMEOUT_MS, 100u) == 3u &&
           xhci_timeout_ticks_with_phase_guard(100u, 0u) == 0u,
           "PIT deadlines round up and include one tick to account for counter phase");
    expect(xhci_link_cycle_before_toggle(0u) == 1u &&
           xhci_link_cycle_before_toggle(1u) == 0u,
           "Link TRB gets the pre-toggle cycle state");
    expect(xhci_command_completion_matches(0x1230u, 0x1230u) &&
           !xhci_command_completion_matches(0x1240u, 0x1230u),
           "command completion is correlated to the submitted TRB pointer");
    expect(!xhci_controller_reset_allowed(true, true, true, false) &&
           !xhci_controller_reset_allowed(true, true, false, true) &&
           !xhci_controller_reset_allowed(true, false, true, true) &&
           !xhci_controller_reset_allowed(false, true, true, true) &&
           xhci_controller_reset_allowed(true, true, true, true),
           "reset requires observed halt, cleared Run/Stop, and BME off");
}

} // namespace

int main()
{
    test_runtime_register_offsets();
    test_split_register_write_order();
    test_bar_validation();
    test_mmio_mapping_validation();
    test_ownership_detection();
    test_ring_helpers();
    test_erst_helpers();
    test_port_status_decoding();
    test_trb_decoding();
    test_name_helpers();
    test_portsc_bits();
    test_pls_speed_extraction();
    test_context_helpers();
    test_trb_builders();
    test_event_accessors();
    test_descriptor_validation();
    test_dma_address_translation();
    test_dma_policy_contract();
    test_scratchpad_dma_plan();
    test_scratchpad_array_validation();
    test_control_request();
    test_controller_state_change_preconditions();

    if (g_failures == 0) {
        std::cout << "xHCI bring-up tests PASS (" << g_assertions
                  << " assertions)\n";
        return 0;
    }
    std::cerr << g_failures << " xHCI bring-up test failure(s)\n";
    return 1;
}
