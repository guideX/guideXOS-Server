#pragma once

namespace kernel {
namespace protected_task {

#if defined(__x86_64__) && defined(GXOS_ENABLE_CPL3_DIAGNOSTIC)
// CPL3 diagnostic profile only (DOTNET_RECOVERY3-R1). Reports whether the
// privilege foundation, transition stack and linked entry assembly are
// present, and halts if any is missing. It never enters CPL3: the task
// lifecycle (Main S22R28 run_cpl3_diagnostic) is not ported in R1.
void report_foundation_readiness();
#endif

} // namespace protected_task
} // namespace kernel
