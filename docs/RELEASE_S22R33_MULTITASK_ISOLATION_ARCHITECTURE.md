# S22R33 Multi-Task Fault and Termination Isolation Architecture

**Classification: DIAGNOSTIC — NOT A PUBLIC RELEASE**

## Result and scope

S22R33 demonstrates selective retirement of one fixed-capacity, integer-only CPL3 diagnostic task while a second task retains its existing execution context, private address space, and owned frames. The guest passed a processor-generated task-A page fault and a separate kernel-owned cancellation scenario. In each scenario task B resumed from saved progress, completed its bounded sum, and was reaped; a later result-42 CPL3 task also passed.

This does not establish arbitrary Native ELF isolation, x87/SSE/AVX state preservation, SMP scheduling, general kernel preemption, graphics-resource isolation, or general application termination. The diagnostic is gated off by default and requires the S22R32 scheduler gate.

## Provenance

The active checkout is `D:\dev\guideXOSServer`, branch `main`. At the start of this work, local `HEAD` and the live GitHub `main` both resolved to `f4f48595cd92cacd706e911d9cb56ddbbf49f174` (S22R32). The accepted S22R32 ISO was preserved at SHA-256 `c648859bb54d5e8e8f36bc7b77355f54efc04e5756d06cd31cf6aaee345485d8`.

The S22R33 build and guest evidence are under `D:\CodexArtifacts\S22R33\candidate-diagnostic-s22r33-20261201`. The implementation source commit is `e5db336f26cfc00f305236992b256d4d8c2b4969`, tree `bceb6d2badb1daba40c9efbe820414750a71c24a`. The candidate ISO was produced before the Git commit object was created, from the same implementation source files; the commit also contains the regression tests and design documentation. Those documentation and test files do not change the kernel image.

## S22R32 assumptions addressed

The S22R32 path was qualified for normal switching and completion, while its cleanup was not yet qualified for removing one terminal task with a survivor still runnable. The relevant constraints were:

- The scheduler held a fixed task table and runnable queue. Task identity alone was insufficient because descriptor reuse must not validate an old handle; checks now include the task generation and slot.
- The prior cleanup rule depended on an empty runnable queue. That rule cannot reap A while B remains live. S22R33 uses a bounded selective-retirement predicate instead: A is terminal and quiesced, absent from selection, no longer active, its saved context has been retired, kernel CR3 is active, the cleanup stack is active, resource ownership is valid, and any survivor's handle, context, and frames remain valid.
- The kernel lifecycle continuation is shared kernel state. Re-entering it after lifecycle C++ code had reused its stack could corrupt the caller's return path. S22R33 preserves the continuation's return address, stack pointer, flags, and nonvolatile registers in stable kernel storage, then restores them on return. Task B's interrupted user context remains in B's task slot and is validated before resumption.
- An unrelated single-task descriptor's kernel CR3 must not be used to validate task A's cleanup transition. The S22R33 path checks against the affected task's recorded kernel root.
- A task cannot be reaped while the processor is on its private stack or address space. Fault and cancellation hand off to kernel CR3 and a separate aligned 16 KiB lifecycle cleanup stack before page tables or task frames are released.

## Ownership and state contract

Each task has a generation-bound identity, its own address-space root, private code/data/stack frames, saved user context, lifecycle state, queue membership, and progress records. Shared kernel mappings, interrupt infrastructure, and the single-vCPU scheduler remain kernel-owned.

The terminal paths are:

```text
Running -> Faulted -> Quiesced -> Reaped
Running -> TerminationRequested -> Quiesced -> Reaped
```

The scheduler removes only the terminal handle. It does not alter the survivor's context or resources. Before selecting a task, the scheduler validates its identity, generation, saved-context ownership, and address-space metadata. Reaping is exactly once; stale generations, duplicate reaps, still-runnable tasks, inactive lifecycle stack, wrong CR3, invalid survivor state, and resource-ownership mismatches are rejected by the retirement contract.

S22R33 does not create one kernel call stack per user task. It retains one kernel lifecycle entry continuation, made safely reusable through stable saved state. The interrupted user context and task ownership remain per-task. The exception frame on shared IST2 is consumed during exception handling and is not retained as the survivor's long-lived context.

## Continuation, interrupt, and stack handling

The S22R33 assembly path preserves the reusable kernel return address and Microsoft x64 nonvolatile registers (`RBX`, `RBP`, `RSI`, `RDI`, `R12`–`R15`), plus the continuation stack pointer and flags. The diagnostic-only cleanup helper switches stacks with interrupts disabled, maintains 16-byte call alignment and shadow space, and does not return through a user interrupt frame. After task-local resources are retired, the scheduler validates B and restores its task-owned context through the existing S22R32 resume path.

The cancellation path observes IRQ0, records the bounded kernel-owned decision after two eligible interrupts, completes the PIC EOI path, and abandons the task's interrupt return frame. The fault path uses the actual saved CPL3 frame and CR2 address. Neither path frees task frames before kernel CR3 is active.

The diagnostic exercises the existing single-vCPU IRQ0 scheduler and shared kernel interrupt infrastructure only. It does not establish general reentrant interrupt safety or SMP safety. The build has per-function stack-usage output, but no whole-program worst-case call-chain bound; no whole-kernel stack-safety claim is made.

## Diagnostic gate and reference files

`S22R33_ISOLATION_DIAGNOSTIC=1` requires `S22R32_MULTITASK_DIAGNOSTIC=1`. Both default-off and opt-in AMD64 kernels were built with the Public Preview security profile. The default-off ELF passed the S22R33 symbol gate. See:

- `kernel/core/protected_task.cpp`
- `kernel/arch/amd64/protected_task.asm`
- `kernel/core/include/kernel/amd64_multitask_scheduler_contract.h`
- `kernel/core/include/kernel/amd64_exception_contract.h`
- `kernel/core/include/kernel/amd64_protected_task_contract.h`
- `docs/RELEASE_S22R33_FAULT_AND_CANCELLATION_IMPLEMENTATION.md`
- `docs/RELEASE_S22R33_GUEST_ISOLATION_QUALIFICATION.md`
