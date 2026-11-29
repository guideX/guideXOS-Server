#include "../kernel/core/include/kernel/cpl3_fault_recovery_diagnostic_gate.h"

#include <cassert>

using kernel::cpl3_fault_recovery_diagnostic::Gate;
using kernel::cpl3_fault_recovery_diagnostic::GateState;
using kernel::cpl3_fault_recovery_diagnostic::FaultStage;
using kernel::cpl3_fault_recovery_diagnostic::kTriggerModifiers;

int main()
{
    Gate notReady;
    assert(!notReady.request('d', kTriggerModifiers));
    assert(!notReady.establish_readiness(false));
    assert(notReady.state() == GateState::Blocked);
    assert(!notReady.establish_readiness(true));
    assert(!notReady.request('d', kTriggerModifiers));
    assert(!notReady.begin(true));

    Gate wrongTrigger;
    assert(wrongTrigger.establish_readiness(true));
    assert(!wrongTrigger.request('d', 0x02u));
    assert(!wrongTrigger.request('D', kTriggerModifiers));
    assert(!wrongTrigger.request('d', kTriggerModifiers | 0x01u));
    assert(wrongTrigger.state() == GateState::Armed);

    Gate staleReadiness;
    assert(staleReadiness.establish_readiness(true));
    assert(staleReadiness.request('d', kTriggerModifiers));
    assert(!staleReadiness.begin(false));
    assert(staleReadiness.state() == GateState::Blocked);
    assert(!staleReadiness.request('d', kTriggerModifiers));

    Gate staged;
    assert(staged.establish_readiness(true));
    assert(staged.stage() == FaultStage::PageFault);
    assert(!staged.request('u', kTriggerModifiers));
    const char stageKeys[] = {'d', 'u', 'g', 'p'};
    for (const char key : stageKeys) {
        assert(staged.request(key, kTriggerModifiers));
        assert(!staged.request(key, kTriggerModifiers));
        assert(staged.begin(true));
        assert(staged.state() == GateState::Running);
        assert(!staged.begin(true));
        assert(staged.finish(true));
        assert(!staged.request(key, kTriggerModifiers));
    }
    assert(staged.state() == GateState::Completed);
    assert(staged.stage() == FaultStage::Complete);
    assert(!staged.request('d', kTriggerModifiers));

    Gate failedDiagnostic;
    assert(failedDiagnostic.establish_readiness(true));
    assert(failedDiagnostic.request('d', kTriggerModifiers));
    assert(failedDiagnostic.begin(true));
    assert(failedDiagnostic.finish(false));
    assert(failedDiagnostic.state() == GateState::Failed);
    assert(!failedDiagnostic.request('u', kTriggerModifiers));
    assert(!failedDiagnostic.begin(true));
    return 0;
}
