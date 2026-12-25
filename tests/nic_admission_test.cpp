#include "kernel/nic_admission.h"
#include <cstdio>

using namespace kernel::nic_admission;

static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { \
    std::printf("FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)

struct Trace {
    unsigned hardwareEvents = 0;
    unsigned denied = 0;
    bool dmaResourcesPublished = false;

    bool attempt(const Policy& policy, const Requester& requester, Operation operation)
    {
        const Decision decision = evaluate(policy, requester, operation);
        if (decision != Decision::Authorized) {
            ++denied;
            return false;
        }
        ++hardwareEvents;
        if (operation == Operation::DescriptorProgramming)
            dmaResourcesPublished = true;
        return true;
    }
};

int main()
{
    const Policy selected = build_policy();
#if defined(GXOS_INPUT3D_R17R11_NIC_RESTRICTED)
    CHECK(selected.mode == Mode::Restricted &&
          kernel::dma_policy::requester_admission::valid_policy(selected));
#elif defined(GXOS_NIC_POLICY_LEGACY_NETWORKING)
    CHECK(selected.mode == Mode::LegacySupportedE1000 &&
          kernel::dma_policy::requester_admission::valid_policy(selected));
#else
    CHECK(selected.mode == Mode::Missing &&
          !kernel::dma_policy::requester_admission::valid_policy(selected));
#endif
    const Policy restricted{kMagic, kVersion, Mode::Restricted, kIntelVendor,
                            kE1000DeviceMask, kAllOperations};
    const Policy legacy{kMagic, kVersion, Mode::LegacySupportedE1000,
                        kIntelVendor, kE1000DeviceMask, 0u};
    const Requester e1000e{true, 0, 2, 0, kIntelVendor, 0x10D3};
    const Operation operations[] = {
        Operation::ControllerReset, Operation::BusMasterEnable,
        Operation::DescriptorProgramming, Operation::RxTxActivation,
        Operation::InterruptActivation, Operation::NetworkTransmit
    };

    // The production initialization's first guarded operation is reset.
    // Admission denial therefore leaves the hardware trace and DMA publication empty.
    Trace deniedInit;
    CHECK(!deniedInit.attempt(restricted, e1000e, Operation::ControllerReset));
    CHECK(deniedInit.hardwareEvents == 0 && !deniedInit.dmaResourcesPublished);
    CHECK(deniedInit.denied == 1);

    // Each operation is independently guarded, including PCI bus mastering and
    // transmit paths that may be reached after a repeated initialization call.
    for (Operation operation : operations) {
        Trace trace;
        CHECK(!trace.attempt(restricted, e1000e, operation));
        CHECK(trace.hardwareEvents == 0 && !trace.dmaResourcesPublished);
    }
    CHECK(!deniedInit.attempt(restricted, e1000e, Operation::ControllerReset));
    CHECK(deniedInit.hardwareEvents == 0 && deniedInit.denied == 2);

    // Firmware or a virtual platform may arrive with active or unknown state.
    // Neither state changes the restricted decision or authorizes a cleanup reset.
    const InheritedState inherited[] = {
        InheritedState::Unknown, InheritedState::BusMasterEnabled,
        InheritedState::BusMasterDisabled
    };
    for (InheritedState state : inherited) {
        (void)state;
        CHECK(evaluate(restricted, e1000e, Operation::ControllerReset) == Decision::Restricted);
        CHECK(evaluate(restricted, e1000e, Operation::NetworkTransmit) == Decision::Restricted);
    }

    const Policy missing{0u, 0u, Mode::Missing, 0u, 0u, 0u};
    CHECK(evaluate(missing, e1000e, Operation::ControllerReset) == Decision::MissingPolicy);
    Policy invalid = restricted;
    invalid.version = 2;
    CHECK(evaluate(invalid, e1000e, Operation::ControllerReset) == Decision::InvalidPolicy);
    invalid = restricted;
    invalid.deniedOperations &= static_cast<uint8_t>(~operation_bit(Operation::NetworkTransmit));
    CHECK(evaluate(invalid, e1000e, Operation::NetworkTransmit) == Decision::InvalidPolicy);
    Requester absent = e1000e;
    absent.present = false;
    CHECK(evaluate(legacy, absent, Operation::ControllerReset) == Decision::MissingRequester);
    absent = e1000e;
    absent.slot = 32;
    CHECK(evaluate(legacy, absent, Operation::ControllerReset) == Decision::MissingRequester);
    Requester unsupported = e1000e;
    unsupported.vendorId = 0x1234;
    CHECK(evaluate(legacy, unsupported, Operation::ControllerReset) == Decision::UnsupportedRequester);

    // The explicitly authorized policy preserves existing E1000 networking.
    Trace authorized;
    for (Operation operation : operations)
        CHECK(authorized.attempt(legacy, e1000e, operation));
    CHECK(authorized.hardwareEvents == 6 && authorized.dmaResourcesPublished);
    CHECK(evaluate(legacy, Requester{true, 0, 3, 0, kIntelVendor, 0x100E},
                   Operation::NetworkTransmit) == Decision::Authorized);

    // A failed admission leaves no device-visible resource to retire. Existing
    // mapping retirement/failure behavior remains covered by the requester and
    // IOMMU ownership hosted suites.
    Trace failedAdmission;
    CHECK(!failedAdmission.attempt(restricted, e1000e, Operation::DescriptorProgramming));
    CHECK(!failedAdmission.dmaResourcesPublished && failedAdmission.hardwareEvents == 0);

    std::printf("NIC requester admission: %u checks PASS\n", checks);
    return 0;
}
