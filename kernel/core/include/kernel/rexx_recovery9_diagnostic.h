#pragma once

#include "amd64_exception_contract.h"

#if defined(GXOS_REXX_RECOVERY9_NATIVE_DIAGNOSTIC)
#if !defined(GXOS_BARE_METAL) || !defined(GXOS_REXX_INTEGRATION) || \
    !defined(GXOS_REXX_RECOVERY7_GUARDED_STACK) || !defined(__x86_64__)
#error "RECOVERY9 requires the bare-metal AMD64 guarded diagnostic profile"
#endif

namespace kernel {
namespace interrupts {

enum class Recovery9Scenario : uint32_t {
    PageFault = 1, DoubleFault = 2, InvalidOpcode = 3,
    Nested = 4, Nmi = 5, MachineCheck = 6
};

void run_recovery9_diagnostic(Recovery9Scenario scenario);
void observe_recovery9_exception(const amd64_exception::NormalizedFrame* frame,
                                 uintptr_t landing);

} // namespace interrupts
} // namespace kernel
#endif
