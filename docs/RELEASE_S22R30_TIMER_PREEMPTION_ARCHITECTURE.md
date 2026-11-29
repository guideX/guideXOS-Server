# S22R30 Timer Driven Preemption Architecture

**Status:** diagnostic implementation and guest preemption verified. **DIAGNOSTIC — NOT PUBLIC RELEASE.**

## Provenance and scope

The work started from `main` commit `a367dae4de5810524d87f77237648039e7521f1d`, the accepted S22R29 fault-recovery line. S22R30 implementation is commit `1135bbb70510b98478b2e6d88bc0bc652e2c6c22`, tree `24427cc8520c816c80ce7afaf0533a7344a54c66`. The prior S22R29R1R3 guest fault-recovery evidence and historical images remain preserved outside this diagnostic candidate.

S22R30 demonstrates that a bounded, protected CPL3 diagnostic task can be interrupted by PIT IRQ0, scheduled through kernel code without a voluntary yield, and resumed with its computation intact. Its scheduler decision is intentionally limited to one known diagnostic task. This is a preemptive scheduling foundation, not a general multi-process scheduler.

## Existing interrupt behavior

The AMD64 PIT runs at approximately 100 Hz and routes IRQ0 through the legacy PIC. Before S22R30, ordinary protected CPL3 diagnostic tasks entered with IF clear, so they did not receive maskable IRQ0 while executing. The kernel continued to receive timer interrupts in its own context. Existing exception recovery uses its own exception stack and lifecycle continuation; S22R30 leaves that mechanism intact.

The opt-in timer diagnostic temporarily unmasks only master PIC IRQ0 (`master=0xFE`, `slave=0xFF`) and restores the prior masks after the workload. IRQ dispatch calls the normal PIT handler, sends the PIC EOI, then considers the saved user-origin context for S22R30 scheduling. Other IRQs and kernel-origin timer interrupts do not enter the S22R30 scheduler. The IRQ gate clears IF on entry; the handler and scheduler never re-enable interrupts, so the scheduler cannot be nested by another maskable timer interrupt.

## Interrupt entry and saved context

IRQ0 uses TSS IST2 with a separate, aligned 16 KiB kernel-owned stack and a 64-byte canary. It does not use the CPL3 stack. The diagnostic IRQ stub pushes a synthetic zero error code and vector 32, then saves all 15 general-purpose registers. The resulting packed `InterruptContext` is 176 bytes:

| Field group | Contents |
| --- | --- |
| Saved GPRs | R15 through R8, RDI, RSI, RBP, RBX, RDX, RCX, RAX |
| Normalized prefix | Vector and error code |
| CPU frame | RIP, CS, RFLAGS, user RSP, SS |

The structure and assembly offsets are compile-time checked. The interrupt stub preserves the original frame pointer across ABI alignment and shadow-space setup, calls dispatch, restores every GPR, discards the synthetic prefix, and returns through `IRETQ`. The processor restores the saved CPL3 RIP, RSP, selectors, and RFLAGS, including the user IF bit.

For an eligible frame, the kernel verifies vector 32, zero error code, user selectors CS `0x23` and SS `0x1B`, RFLAGS bit 1, IF set, forbidden TF/DF/IOPL/NT/VM flags clear, RIP and RSP within the task's owned code and stack ranges, a nonzero matching task identity, `Running` state, and task CR3 ownership matching the active CR3. Invalid frames fail closed with a bounded diagnostic and halt; they are not resumed speculatively.

This contract saves integer GPR state and the privilege-transition frame. It does not save/restore x87, MMX, SSE, AVX, XSAVE, arbitrary segment state, or per-task FS/GS bases. The diagnostic payload is fixed integer-only code, and AMD64 freestanding builds disable MMX/SSE/SSE2 code generation. These assumptions are not sufficient for arbitrary application code. General task support needs an explicit extended-state policy and validation before it can use this interrupt context.

## Stacks and execution boundaries

The IST2 IRQ stack and scheduler stack are independent 16 KiB allocations with canaries. The scheduler stack is entered only after the IRQ frame is stable on IST2. Microsoft x64 shadow space and call alignment are established explicitly. With IF clear, neither path can nest another maskable IRQ0 scheduler entry. Exception entry remains on its existing independent exception dispatch stack; task setup, exit, and cleanup remain on the lifecycle stack after kernel CR3 has been restored.

Compiler stack-usage output for the diagnostic build reports 128 bytes for `irq_dispatch`, 128 bytes for the PIT handler, 80 bytes for the S22R30 IRQ handler, 48 bytes for the scheduler step, 64 bytes for snapshot capture, and 928 bytes for the lifecycle's `run_one_cycle`. The IRQ frame is 176 bytes including the hardware transition frame, synthetic vector/error words, and GPR saves. The IRQ call path stays below 1 KiB on its 16 KiB IST stack; the scheduler call path stays below 128 bytes on its separate 16 KiB stack. No S22R30 IRQ/scheduler function exceeded the configured 4 KiB frame or 8 KiB stack-usage warnings.

The compile-wide logs do contain high-stack warnings in pre-existing, unrelated code in both profiles. Examples include a 5,008-byte frame in `app_launch_target_resolver.cpp`, an 8,544-byte frame in `desktop.cpp`, and 10,272 bytes of stack usage in `display_configuration_service.cpp`. The warning set is the same in the default-off and diagnostic-on builds, and these functions are not in the IRQ/scheduler call path. S22R30 does not claim that every kernel function stays below 4 KiB or resolve those existing stack risks; they remain part of the wider kernel stack audit.

## Interrupt policy and eligibility

Only the S22R30 finite diagnostic task receives initial user RFLAGS `0x202` (reserved bit 1 plus IF). Normal protected tasks keep IF clear. The privileged entry code sanitizes the user flags and now accepts only the known `0x2` and `0x202` forms; user code cannot request IOPL, TF, DF, NT, or VM flags through this path.

The IRQ handler schedules only while the S22R30 diagnostic is active and the saved frame passes the ownership/range/flags predicate. It transitions the single descriptor from `Running` to `Ready`, enters the kernel scheduler stack, verifies active-task identity, state, address-space ownership and CR3, records kernel progress, and transitions that same descriptor back to `Running`. The common IRQ stub then restores the saved context. IRQ0 outside this narrow window follows the existing timer behavior.

Kernel code is not preempted by this scheduler. Interrupt gates keep IF clear through dispatch and scheduler work; normal protected tasks remain non-preemptible by IRQ0. This milestone does not add task-to-task context selection, CPU migration, SMP scheduler locks, arbitrary kernel critical-section preemption, or general fairness/time-slice policy.

## Build and artifact policy

`S22R30_TIMER_PREEMPTION_DIAGNOSTIC` is off by default. The diagnostic-on build additionally requires the CPL3 and fault-recovery diagnostics. The independent diagnostic-off AMD64 preview build was also produced and audited. Both binaries pass their PE/ELF audits with no relocations or imports and no unexplained required dependency. Exact binary hashes and the isolated ISO hash are recorded in the external candidate manifest at `E:\CodexArtifacts\S22R30\candidate-diagnostic-1135bbb7\artifact-manifest.json`.

The ISO has a distinct diagnostic identity and marker, `DIAGNOSTIC — NOT PUBLIC RELEASE`. The accepted public-preview ISO and S22R29 historical artifacts were not replaced. No release readiness marker, signature, promotion, or `dist` artifact was changed.

## Next architectural scope

S22R31 should define a reusable interrupt-frame/context object, an explicit x87/SSE/XSAVE save policy, per-task stack and address-space ownership checks that cover arbitrary user RIP/RSP, and a scheduler queue with lock/interrupt rules before extending preemption to general applications. Kernel preemption and SMP dispatch should remain separate design decisions. Safe termination must be designed around ownership and off-stack cleanup before a non-cooperative task can be killed.
