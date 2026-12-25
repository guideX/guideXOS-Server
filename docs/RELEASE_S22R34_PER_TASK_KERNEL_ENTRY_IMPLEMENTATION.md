# S22R34 Per-Task Kernel-Entry Implementation

**Classification: DIAGNOSTIC — NOT PUBLIC RELEASE**

S22R34 extends the existing S22R32 task slots and scheduler. It does not create a second scheduler. The implementation is opt-in and retains the accepted S22R33 fault, cancellation, identity, and cleanup paths as prerequisites.

## Task-owned entry stacks

Each runnable diagnostic slot owns a 16 KiB kernel-entry stack with a generation-bound identity, supervisor-only mapping, alignment checks, and a guard canary. The stack remains allocated while the task can resume and is reclaimed only after the task is quiesced. The page-table checks verify the mapping under the task’s CR3.

The scheduler selects the incoming slot, validates its stack owner and mapping, and updates the active TSS RSP0 before that task returns to CPL3. It validates the TSS value against the selected stack top again at the return boundary.

## Which entry paths use RSP0

The S22R34 probe vector `0x81` and the CPL3 exit gate `0x80` are configured with IST index zero. A privilege transition through either gate therefore uses the current TSS RSP0. The extended-state payload emits `int 0x81` for each task; its assembly stub preserves the interrupted user registers, and the C++ probe compares the actual hardware frame address with the expected stack top and size. It also checks the active CR3, task identity/generation, user selectors, bounds, canary, and supervisor mapping. The existing exit gate `0x80` uses the same TSS policy; the bounded S22R34 task-completion case retires on a later timer IRQ rather than exiting through `0x80`.

The timer IRQ and emergency exception paths retain their dedicated IST configuration. Setting TSS RSP0 does not change those gates into RSP0 paths. Gate B exercises RSP0 through the real `int 0x81` probe for task A and task B, while preserving the existing IST stack for timer and exception handling.

## User FS/GS and kernel return

The entry path captures the outgoing task’s FS/GS base MSRs before C++ dispatch and restores the kernel bases for kernel work. The scheduler selects the incoming bases at the return boundary. On initial user entry, assembly now loads all data selectors before writing the task FS/GS bases, so selector loads cannot silently reset the diagnostic bases. The exit stub restores kernel selectors and saved kernel base MSRs before returning to the kernel continuation.

No SWAPGS is added: the active paths use interrupt gates and explicit MSR ownership, with no SYSCALL/SYSRET transition. FS/GS validation is bound to both task identity and generation and rejects zero or non-user-range values in the S22R34 task contract.

## Lifecycle and failure policy

Entry-stack and extended-state metadata are checked before outgoing saves, incoming restores, and CPL3 returns. Fault and cancellation paths retain the S22R33 off-stack cleanup design. A task’s entry stack and extended-state buffer must remain owned until the task is quiescent; a terminal task’s state is not restored. Failed ownership, stack, state-format, or return checks stop the diagnostic through its existing scheduler failure path.

## Evidence

The guest qualification report records the exact ISO identity and each managed QAC attempt. In particular, it distinguishes TSS-RSP0 observations from IST-backed timer/exception entry and records task A and task B separately. A hosted predicate or a TSS field read alone is not treated as hardware-entry evidence.

## S22R34R1 correction and closeout — 2026-12-04

The current user-entry source and candidate ELF show selector loads before task FS/GS base writes. No later selector write occurs between those task-base writes and IRETQ. The scheduler return helper restores the selected generation-bound task bases, while the protected exit and exception-recovery paths restore kernel selectors and saved kernel bases before kernel C++ continues. Hosted contracts passed for nonzero canonical bases, identity and generation binding, state-buffer ownership, format selection, XCR0 mask validation, alignment, and RSP0 ownership.

The stack audit measured the C++ S22R34 entry, capture, return, and scheduler helpers independently and inspected the assembly entry frames. The 16 KiB task-owned RSP0 stacks remain distinct from IST-backed timer and exception stacks. The evidence does not provide a whole-kernel worst-case call-chain proof.

Attempt 6 demonstrated actual int 0x81 hardware entry on both task-owned RSP0 stacks, but its FS/GS observations were zero and the extended-state completion gate failed. The R1 selector correction has not been retested in a guest: QAC status, reservation, and queue queries timed out, and no R1 session was requested. The current disposition and exact remaining guest gates are in [the S22R34 extended-state qualification report](RELEASE_S22R34_EXTENDED_STATE_GUEST_QUALIFICATION.md).

## S22R34R1 guest retest — 2026-12-05

The current managed guest confirms the selector-order correction. Task `0x00523600` (generation `0x10`) reported FS.base `0x7f8000001100` and GS.base `0x7f8000003100`; task `0x00523601` (generation `0x11`) reported the reverse pair. Each task recorded seven or five XSAVE saves and restores, respectively, and one kernel-entry probe. Both task CR3s and generations matched their entry reports.

The vector `0x81` probe uses IST index zero, so CPL3 entry must use the active TSS RSP0. For task A, QAC serial evidence recorded RSP0 `0x21af0fe0` and the CPU-created frame at `0x21af0f40`; for task B it recorded RSP0 `0x21af4fe0` and frame `0x21af4f40`. In both cases the frame equals RSP0 minus the five-qword hardware frame, the active RSP remained inside the task-owned stack, and the supervisor mapping and canary checks passed. These are observed hardware frames, separate from IST-backed timer and exception entry.

The current stack-usage build emitted 163 `.su` records. Selected static frames were: task initialization 720 bytes; S22R32 scheduler step 288; isolation diagnostic 560; survivor reaper 832; entry-probe dispatcher 256; IRQ0 handler 64; user-return validation 128; exception-entry handler 64; user-exit dispatcher 272; and fault recorder 384. The vector `0x81` assembly saves 15 GPRs, aligns RSP, reserves 32 bytes of Microsoft x64 shadow space, calls C++, restores the saved frame pointer, and returns with IRETQ. The TSS RSP0 stacks are 16 KiB with a 64-byte canary. Per-function figures and reviewed entry frames do not establish an additive worst-case for nested call chains; the prior unrelated high-stack findings remain in force.

Attempt 14 used QAC reservation `24018ae7c7534bb8ba554e84b36da71c` (QAC CLI PID 26696, Windows owner `LEON2_RDT\guideX`) and released cleanly. The exact guest status, later QAC admission block, and remaining interactive checks are in [the extended-state qualification report](RELEASE_S22R34_EXTENDED_STATE_GUEST_QUALIFICATION.md).

### Final R1 continuation

QAC attempts 16–18 independently repeated the A–D processor-state gates. Attempt 18 also delivered keyboard events to launch and exit the installed PacMan Native ELF app, then observed desktop/PIT continuation. The per-task entry, FS/GS, XSAVE, fault, and cancellation results match the attempt 14 measurements. No further kernel-entry or state-ownership changes were made after those accepted gates. Settings/mouse, guest shutdown, and document persistence remain separate open checks; see the latest attempt table in [the guest qualification report](RELEASE_S22R34_EXTENDED_STATE_GUEST_QUALIFICATION.md).
