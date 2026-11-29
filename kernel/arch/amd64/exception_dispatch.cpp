//
// AMD64 C++ exception dispatcher for the opt-in CPU7C2 exception-entry port
// (DOTNET_RECOVERY3-R2, kernel/Makefile EXCEPTION_ENTRY_PORT=1).
//
// exception_entry.asm calls gxos_amd64_exception_dispatch(frame) on the
// dedicated exception stack, with DF clear, IF clear and the dispatch depth
// claimed. The decision itself is kernel/core/include/kernel/
// amd64_exception_dispatch_policy.h (shared with the hosted harness); this
// file only collects the environment and reports.
//
// Every outcome except an accepted NativeAOT expected page fault returns the
// fail-stop disposition. In particular, R2 does not recover arbitrary kernel
// faults and does not translate faults into managed exceptions.
//
// Compiled only in the EXCEPTION_ENTRY_PORT=1 profile.
//

#if defined(__x86_64__) && defined(GXOS_ENABLE_EXCEPTION_ENTRY_PORT)

#include "include/arch/amd64.h"
#include "include/arch/interrupt_stacks.h"
#include "kernel/amd64_exception_dispatch_policy.h"
#include "kernel/interrupts.h"
#include "kernel/serial_debug.h"

namespace policy = kernel::amd64_exception_entry;

// Linker script: the kernel executable image (.boot through .text).
extern "C" const unsigned char __guidexos_native_executable_start[];
extern "C" const unsigned char __guidexos_native_executable_end[];

extern "C" {
// exception_entry.asm reads these on the recovery disposition. .NET has no
// recorded kernel continuation in R2, so they stay zero and the recovery
// path, were it ever selected, fail-stops.
uint64_t gxos_amd64_exception_recovery_rsp = 0;
uint64_t gxos_amd64_exception_recovery_rip = 0;
}

namespace {

void report_failure(const policy::ExceptionFrame* frame, const policy::DispatchDecision& d,
                    uint64_t cr2)
{
    namespace serial = kernel::serial;
    if (frame->vector == policy::kPageFaultVector &&
        d.frameStatus == policy::ExceptionFrameStatus::Valid) {
        // Same first line as the legacy handle_page_fault() report.
        serial::puts("[PageFault] ");
        serial::puts((frame->errorCode & policy::kPfPresent) ? "Protection" : "Not-present");
        serial::puts(" violation on ");
        serial::puts((frame->errorCode & policy::kPfWrite) ? "write" : "read");
        serial::puts((frame->errorCode & policy::kPfUser) ? " (user)" : " (kernel)");
        serial::puts(" at 0x");
        serial::put_hex64(cr2);
        serial::putc('\n');
    }
    serial::puts("[EXC] vector=0x"); serial::put_hex64(frame->vector);
    serial::puts(" error=0x"); serial::put_hex64(frame->errorCode);
    serial::puts(" rip=0x"); serial::put_hex64(frame->rip);
    serial::puts(" cs=0x"); serial::put_hex64(frame->cs);
    serial::puts(" rsp=0x"); serial::put_hex64(frame->rsp);
    serial::puts(" cr2=0x"); serial::put_hex64(cr2);
    serial::puts(" frame="); serial::puts(policy::exception_frame_status_name(d.frameStatus));
    serial::puts(" outcome="); serial::puts(policy::dispatch_outcome_name(d.outcome));
    serial::puts(" action=fail-stop\n");
}

} // namespace

extern "C" uint64_t gxos_amd64_exception_dispatch(policy::ExceptionFrame* frame)
{
    // CR2 first: nothing on this path may fault before it is captured.
    const uint64_t cr2 = kernel::arch::amd64::read_cr2();
    policy::DispatchEnvironment env;
    env.cr2 = cr2;
    env.irqDepth = gxos_amd64_irq_depth;
    env.kernelTextBase = reinterpret_cast<uint64_t>(__guidexos_native_executable_start);
    env.kernelTextEnd = reinterpret_cast<uint64_t>(__guidexos_native_executable_end);
    env.hook = &kernel::interrupts::dispatch_expected_page_fault;

    const policy::DispatchDecision d = policy::decide_exception(frame, env);
    if (d.disposition == policy::kExceptionDispositionResume) {
        return d.disposition;
    }
    report_failure(frame, d, cr2);
    return policy::kExceptionDispositionFailStop;
}

#endif // __x86_64__ && GXOS_ENABLE_EXCEPTION_ENTRY_PORT
