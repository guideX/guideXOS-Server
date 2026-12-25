# S22R31 CPL3 Termination Architecture

Status: **DIAGNOSTIC FOUNDATION AND CONTROLLED GUEST TERMINATION VERIFIED**
Outcome: **NONCOOPERATIVE_CPL3_TERMINATION_GUEST_VERIFIED**. The result is limited to the opt-in integer-only diagnostic task. Guest-requested shutdown, a known post-termination document write, Settings interaction and mouse input remain unqualified.

## Provenance and scope

S22R31 starts from the accepted S22R30 documentation head 7df44761eeaf7bbc93662b21a82fb651e63bcf12, with S22R30 implementation 1135bbb70510b98478b2e6d88bc0bc652e2c6c22 and accepted diagnostic ISO SHA-256 4ac47c8276950ffa36d3cf5d49228e8c100ae9e0aed2c57279371bbd6f2ebf9c preserved unchanged. The S22R31 implementation and Gate A ordering correction are source commit dfe5a2a995db701fe5949a6308c1274aac4aa50d (tree d1e0146701d71caceaf6d223ced81058cf5aa3fe). It extends the existing protected-task descriptor and lifecycle; it does not create a second task registry.

The only eligible workload is the opt-in, integer-only CPL3 diagnostic loop allocated in task-owned code and data frames. It has no syscall, yield, fault injection, voluntary exit, or arbitrary application entry. This work does not authorize termination of arbitrary Native ELF applications, does not migrate PacMan to CPL3, and does not establish x87/SSE/AVX or general application context handling.

Production builds leave S22R31_CPL3_TERMINATION_DIAGNOSTIC disabled. The opt-in flag requires the existing CPL3 fault-recovery and S22R30 timer-preemption diagnostics.

## S22R30 behavior retained

The S22R30 path still captures all 15 general-purpose registers and the normalized interrupt frame on IST2, validates CPL3 origin and CR3 ownership, executes scheduler work on an independent stack, and resumes through the hardware interrupt frame with IRETQ. Its finite 100,000,000-iteration integer workload remains a separate diagnostic. Its existing fault recovery, PIC EOI order, frame owner, address-space and default-off behavior remain in place.

The S22R31 timer loop resets its own scheduler counters. The first three validated user-origin IRQ0s each enter the existing scheduler path and commit a resume. On the fourth, the kernel's armed diagnostic policy requests cancellation before normal resume selection. The request depends on IRQ count and kernel-owned state; user code never observes or acknowledges a kill flag.

## Lifecycle and scheduler contract

The protected-task state machine now includes:

    Created -> Ready -> Running -> TerminationRequested -> Quiesced -> Reaped
                               \-> Exited or Faulted -> Reaped

A cancellation request is bound to both task identity and a monotonically increasing generation in the existing descriptor. The cancellation gate requires:

- The S22R31 diagnostic class is armed and has not consumed a request.
- The active descriptor, task identity and generation all match.
- The descriptor is Running; the interrupt frame is a validated CPL3 IRQ0 frame on IST2.
- The active CR3 is the task-owned root and the address-space owner matches the task.
- The lifecycle continuation points into the 16 KiB lifecycle stack and its saved RIP is the existing gxos_amd64_user_kernel_resume.
- Reaper ownership and the IRQ acknowledgement have already been established.
- Scheduler counters prove the three earlier decision/resume commits and the scheduler stack canary is intact.

Rejected predicates are logged by name. A duplicate request, stale generation, CPL0 frame, inconsistent CR3, invalid continuation, corrupted scheduler state, or unowned frames fail closed. This policy is diagnostic-specific; it is not a general KillTask API.

TerminationRequested, Quiesced, Exited, Faulted and Reaped are terminal for scheduler selection. Only Ready is selectable and only Running is resumable. The cancellation path clears the active descriptor before abandoning the interrupt path, so no later scheduler decision can select the task.

## IRQ-to-lifecycle continuation

The IRQ0 stub normalizes the hardware frame and preserves the complete InterruptContext (176 bytes). The IDT uses interrupt gates, so maskable interrupts remain disabled while the IRQ handler evaluates cancellation. irq_dispatch invokes the task handler only for a user-origin frame and only after the PIC EOI. The kernel validates and records the interrupted context, commits Running -> TerminationRequested, sets terminal status, clears the active descriptor, and disables the diagnostic scheduler path.

The S22R31-only assembly handoff then:

1. Disables maskable interrupts.
2. Loads the recorded kernel CR3 and verifies the active root.
3. Restores kernel data selectors and saved kernel FS/GS base MSRs.
4. Loads the already-saved lifecycle continuation RSP.
5. Restores the saved kernel RFLAGS and jumps to the already-existing continuation RIP.

No interrupt frame is fabricated and the handoff never executes IRETQ. It abandons both the IST2 dispatcher frames and any IRQ-local state. Before entering the handoff, C++ has validated the saved RSP range and exact continuation symbol. This is a one-way termination transfer; failure to verify the kernel CR3 halts with interrupts disabled rather than returning to unknown state.

The lifecycle continuation resumes after the original gxos_amd64_enter_user call on the kernel-owned lifecycle stack. It verifies kernel CR3, inactive task identity, terminal generation, intact IRQ/scheduler canaries, unchanged nonzero user progress and an unchanged voluntary-exit dispatch count. It then commits Quiesced and reaps. The lifecycle continuation is the smallest existing safe continuation that can be reused; the task's active user stack, IST2 stack and scheduler stack are not reclaimed.

## Interrupt nesting assumptions

The interrupt gate and CLI keep maskable IRQs from nesting inside the cancellation commit and handoff. The handoff restores the saved kernel RFLAGS only after kernel CR3, kernel selectors/FS/GS and the lifecycle RSP are active; pending maskable interrupts then run in kernel context with no active task. The PIC EOI was already sent before cancellation was decided.

CLI does not block NMI. Vector 2 uses IST index 0 in the current IDT, so an NMI would nest on the currently active IST2 or lifecycle stack and return before the handoff continues. The 16 KiB stacks have headroom for the reviewed maskable path, but no nested-NMI stress test was run. The QAC guest used QEMU `-smp 2`; the diagnostic path did not exercise concurrent scheduling or cross-CPU task/frame ownership. S22R31 does not establish SMP safety. NMI and SMP behavior require explicit qualification before general preemptive scheduling.

## Address-space and resource ownership

The interrupted task runs on its private page-table root with owned code, data and user-stack frames. Kernel code and the lifecycle continuation are mapped in the task address space for interrupt handling, but they are kernel-owned shared mappings. The kernel root is restored before teardown, s_activeTask is cleared, and the current RSP is proven to be on the lifecycle stack.

The reaper checks task identity/generation, committed terminal state, kernel CR3, absence of an active descriptor, lifecycle-stack activity, inactive IRQ/scheduler/user-entry stack ranges, frame ownership, and duplicate-reap state. Existing cleanup releases the task's code, data and stack frames and destroys task-owned page tables. It checks frame accounting returns to the pre-creation baseline and leaves shared kernel mappings intact. No task-private heap allocation is used by this diagnostic. The descriptor is reset only after Reaped is confirmed.

## CPU-state policy

The IRQ contract preserves all integer GPRs, RIP, RSP, RFLAGS, CS and SS. The task starts with sanitized RFLAGS and zero user FS/GS bases; the cancellation handoff restores kernel FS/GS bases before kernel continuation. The AMD64 kernel is compiled with -mno-mmx -mno-sse -mno-sse2; the diagnostic payload is integer-only and contains no x87/MMX/SSE/AVX instructions. This avoids requiring extended-state save/restore for this particular test.

No general extended-state policy is implemented. The kernel does not establish arbitrary CPUID/XCR0-dependent XSAVE state for protected tasks, and this work makes no claim about arbitrary application use of x87, MMX, SSE, AVX, PKRU, or other extended state. Before general preemptive applications, define per-task FPU state ownership, CPUID and OSXSAVE checks, a supported XCR0 mask, aligned XSAVE storage and save/restore rules; define FS/GS base ownership per task and kernel entry/exit rules.

## Guest evidence

Run `S22R31-CPL3-TERMINATION-20261129T125000PST-R2` booted the exact dfe5a2a9 candidate through QAC acceptance reservation `0dfa31039ead4e9f81f5b0d0049a1d8e`. Gate A validated the trusted RAMDISK root, `/Apps`, `GXOS-DATA-V1`, `/Documents`, `/AppData`, PacMan package discovery, three normal result-42 CPL3 cycles and the finite S22R30 timer test before entering the S22R31 task.

The guest then entered task `0x00523100`, generation `0x00000005`, as a non-cooperative infinite integer loop with no exit path. On the fourth validated user IRQ0, after three committed scheduler resumes, kernel policy requested termination. The serial log records `resume=forbidden`, IRQ EOI complete, the same nonzero private counter at request and continuation, `IRETQ-to-task=0`, and `user-exit-dispatches=0`. The saved kernel lifecycle continuation ran with kernel CR3 and reaped code, data, stack and page tables off-stack. The reaper reported frames at baseline, shared mappings retained and no duplicate reap. A fresh task `0x00523200` entered CPL3, returned result 42 through the normal exit path, and passed CR3/frame checks. The guest emitted `[S22R31] status=PASS` and continued PIT heartbeat and desktop execution.

The guest also passed the four gated exception stages (#PF, #UD, #GP and repeated #PF), each followed by a normal protected task. QMP keyboard input launched the existing PacMan CPL0 app; the guest processed Escape and reported its clean lifecycle and `[PACMAN-SMOKE] result=PASS`. This remains a CPL0 application regression and does not establish CPL3 Native ELF execution. Desktop screenshots and full serial/QMP/QAC evidence are retained under `E:\CodexArtifacts\S22R31\candidate-diagnostic-dfe5a2a9\guest-run\S22R31-CPL3-TERMINATION-20261129T125000PST-R2`.

The accepted source data image SHA-256 stayed `3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148`. After host cleanup, a read-only FAT32 inspection of the disposable copy found the `GXOSDATA` volume, marker, `/APPDATA` directory and the same pre-existing file paths/content hashes as the accepted source. No known post-termination document was created, so durable post-termination writes are not qualified. The desktop Start menu was displayed and keyboard input was processed, but a Settings interaction and successful mouse click were not established. The guest did not request shutdown: QMP recorded `SHUTDOWN` with `guest=false` and reason `host-qmp-quit`; guest shutdown remains unqualified.

Run 1 stopped after the host runner's parser failed to account for a PIT heartbeat splitting the reaper marker. Its serial record already shows the cancellation and reaping markers. The failure was in the runner's line parser, not a guest cancellation rejection or restoration failure. Run 2 used a fresh disposable data copy and parsed the full marker after removing only the heartbeat record. No failed guest cancellation was repeated.

## Limits and next milestone

S22R31 qualifies only the opt-in integer-only diagnostic task in the QEMU reference environment (`-smp 2`); concurrent SMP scheduling and ownership were not exercised. It does not establish arbitrary task termination, arbitrary Native ELF execution, CPL3 PacMan, x87/SSE/AVX save/restore, SMP-safe ownership, or nested-NMI stress safety. Settings interaction, successful mouse input, guest-requested shutdown and durable document writes remain unqualified. The host QMP quit is recorded separately and is not guest shutdown evidence.

Recommended S22R32 scope: add a bounded runnable queue for multiple protected diagnostic-class tasks and real task-to-task integer context switching, retaining generation-bound ownership and off-stack reaping. Establish blocking/wakeup and kernel-mediated service contracts separately. Full x87/SSE/AVX and FS/GS handling, window/application handles, protected Native ELF execution, and general application termination remain separate prerequisites. Do not broaden S22R31's diagnostic cancellation authorization into an arbitrary `KillTask` API.
