#pragma once

#include <stdint.h>
#include "cpl3_fault_recovery_diagnostic_gate.h"

namespace kernel {
namespace amd64_timer_preemption {
struct InterruptContext;
}
namespace protected_task {

#if defined(GXOS_S22R40_MANIFEST_VIEWER) && defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
bool launch_manifest_viewer();
#if defined(GXOS_ENABLE_S22R42_PROTECTED_WINDOWS)
void window_pilot_tick();
bool cancel_window_pilot(uint32_t identity, uint32_t generation);
#if defined(GXOS_S22R51_NOTEPAD_QUALIFICATION)
bool fault_window_pilot(uint32_t identity, uint32_t generation);
#endif
#endif
#endif

// Runs the bounded CPL3 exit diagnostic only in a build configured with
// CPL3_DIAGNOSTIC=1. Production application loading remains on the existing
// ring-0 Native ELF route.
bool run_cpl3_diagnostic();

// Runs one processor-generated CPL3 exception followed by a normal task when both
// CPL3_DIAGNOSTIC=1 and CPL3_FAULT_RECOVERY_DIAGNOSTIC=1 are selected.
bool run_cpl3_fault_recovery_diagnostic(cpl3_fault_recovery_diagnostic::FaultStage stage);

// S22R30 proof hook. It accepts only the fixed CPL3 timer diagnostic while
// that task owns the active address space; all other timer IRQs stay on the
// existing non-preemptive path.
void handle_s22r30_irq0(const amd64_timer_preemption::InterruptContext* context);
#if defined(GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC)
void handle_s22r34_irq0_entry(const amd64_timer_preemption::InterruptContext* context);
void prepare_s22r34_user_return(const amd64_timer_preemption::InterruptContext* context);
void handle_s22r34_exception_entry(uint64_t codeSelector);
#endif

// True only while the bounded S22R30 task is executing, so routine PIT
// heartbeat text does not lengthen its measured interval.
bool s22r30_preemption_active();

} // namespace protected_task
} // namespace kernel
