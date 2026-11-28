#include "../kernel/core/include/kernel/cpl3_fault_recovery_diagnostic_gate.h"

#include <cassert>

using kernel::cpl3_fault_recovery_diagnostic::Gate;
using kernel::cpl3_fault_recovery_diagnostic::GateState;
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

    Gate oneShot;
    assert(oneShot.establish_readiness(true));
    assert(oneShot.request('d', kTriggerModifiers));
    assert(!oneShot.request('d', kTriggerModifiers));
    assert(oneShot.begin(true));
    assert(oneShot.state() == GateState::Running);
    assert(!oneShot.begin(true));
    assert(oneShot.finish(true));
    assert(oneShot.state() == GateState::Completed);
    assert(!oneShot.request('d', kTriggerModifiers));

    Gate failedDiagnostic;
    assert(failedDiagnostic.establish_readiness(true));
    assert(failedDiagnostic.request('d', kTriggerModifiers));
    assert(failedDiagnostic.begin(true));
    assert(failedDiagnostic.finish(false));
    assert(failedDiagnostic.state() == GateState::Failed);
    assert(!failedDiagnostic.begin(true));
    return 0;
}
