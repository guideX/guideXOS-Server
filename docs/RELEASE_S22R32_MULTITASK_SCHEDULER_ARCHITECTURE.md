# S22R32 Multiple Protected CPL3 Tasks: Scheduler Architecture

## Scope and provenance

S22R32 adds a fixed two-task, integer-only protected diagnostic on top of the S22R30 timer path and the S22R31 termination lifecycle. Both build profiles retain the Public Preview security profile. The diagnostic profile also retains S22R31's FAT and RAMDISK diagnostics. The starting checkout was `main` at `817e5958b7ddfff81523612cae2c558e86e0e4ce`, clean and equal to the live GitHub `main` at the start of this work. The D: checkout is authoritative; the historical E: checkout was not modified. The committed implementation source commit and tree used for the candidate are recorded in `D:\CodexArtifacts\S22R32\candidate-diagnostic-s22r32-multitask-20261130\artifacts\build-identity.txt`.

This is a diagnostic scheduler foundation. It does not enable general application multitasking or change release-readiness markers.

## Prior single-task assumptions

The S22R30/S22R31 path has a single active descriptor (`s_activeTask`), one shared TSS RSP0 entry stack, one shared 16 KiB IST2 IRQ0 stack, one independent 16 KiB scheduler stack, and one saved kernel lifecycle continuation. Its saved IRQ frame lived on IST2 and the single-task scheduler either resumed that task or abandoned it through S22R31's kernel continuation.

Those assumptions mean a second task cannot keep a pointer into IST2: a later IRQ overwrites that shared stack. The S22R32 path copies each interrupted frame into storage owned by its task slot before another task can run. It keeps the existing task descriptor and frame-owner model rather than introducing another process registry.

## Context and address-space ownership

`kernel/core/include/kernel/amd64_multitask_scheduler_contract.h` defines `SavedTaskContext`, aligned to 16 bytes and 208 bytes in size. Its first 176 bytes are the existing IRQ0 `InterruptContext` (15 GPRs, vector/error slots, and the five-word user IRET frame). The remaining fields hold that task's CR3, identity, generation, and validity. Compile-time assertions pin the offsets, size, and alignment.

Each task slot owns its descriptor, saved context, and frame-accounting baseline. Task A (`0x523300`) and task B (`0x523301`) receive separate CR3 roots and separate code, data, and stack frames. Their user mappings use the same virtual addresses under those distinct roots. A's and B's user RSP values are therefore numerically equal but resolve to different owned physical stack frames. The current TSS RSP0 is still shared; S22R32 timer IRQ0 enters through IST2, and these diagnostic payloads make no syscall or exception. Per-task RSP0 and exception continuations remain future work.

The supported CPU state is the complete integer register/IRET context used by the diagnostic. Kernel builds disable MMX/SSE, and the generated CPL3 payloads use integer instructions only. No x87, MMX, SSE, AVX, XSAVE, or task-local FS/GS state is saved. This is not a general-purpose application context contract.

## Timer-to-task switching

The IRQ0 IDT entry uses IST2. The assembly stub adds vector/error slots, saves all 15 GPRs, aligns the Microsoft x64 call, and dispatches with the frame pointer. IRQ dispatch calls the PIT handler and sends PIC EOI before it invokes the protected-task scheduler.

While S22R32 is active, the scheduler runs on the independent 16 KiB scheduler stack with IF clear. It rejects recursive entry, checks that the frame lies on IST2, validates the active descriptor, generation, CR3 and owned mappings, then copies the complete frame into the active task's `SavedTaskContext`. A still-runnable task transitions `Running -> Ready` and enters the bounded FIFO queue. The next generation-bound handle is removed and validated; its task transitions `Ready -> Running`. The selected saved context is copied into the current IST2 return frame, its CR3 is activated, and the assembly stub restores its registers and executes IRETQ. No task retains a raw pointer to the shared interrupt frame.

The policy is deterministic round robin with queue capacity two. Task B is initially Ready and queued; task A begins as the current task. Thus the first timer interrupt must save A and select B. Later IRQ0 entries alternate A and B while both are runnable. User code does not yield. The diagnostic accepts only an observed initial sequence `A,B,A,B`, at least three task-identity switches, at least four IRQ0 entries, progress and a post-preemption resume for both tasks.

Scheduling state is mutated with interrupts disabled, and an explicit busy flag rejects scheduler re-entry. The source has no AP startup path, so this diagnostic is entered on the boot processor. No CPU-ID ownership check or cross-processor synchronization exists, and no SMP-safety claim is made. The managed QAC guest qualification confirmed one configured vCPU through QMP; this remains a single-CPU diagnostic with no SMP-safety claim.

## Completion, retirement, and continued kernel work

Task A performs 100,000,000 integer iterations and computes XOR of `1..N`; task B computes the sum of `1..N`. Each writes its iteration count, checksum, and task-specific completion marker to its private data frame, then spins. The kernel retires a task only on a later validated IRQ0 after matching its saved RIP, RAX/RBX, marker, count, and checksum. The expected checksums are `100000000` for A and `5000000050000000` for B.

The scheduler does not enqueue Exited tasks. After both tasks exit and the queue is empty, S22R31's saved kernel continuation is resumed on the lifecycle stack with kernel CR3 restored. Both task frames and page tables are reaped off-stack, the frame count must return to its baseline, and a fresh normal CPL3 task must return 42. The existing S22R31 single-task controlled-termination test remains before S22R32 in the opt-in diagnostic sequence.

Fault or cancellation while the other task is runnable is not supported by this change. Existing exception and termination paths are singleton-oriented; injecting a fault into one of these two tasks could not safely select the other task. Those scenarios were not qualified and are an S22R33-or-later prerequisite.

## Evidence boundary

The hosted queue/context, lifecycle, memory, timer, storage, authorization, Settings, and desktop interaction checks passed. Both default-off and diagnostic freestanding profiles built, and the diagnostic candidate ISO passed structural creation and independent verification. The managed guest qualification then observed actual timer-driven A/B switching, both task checksums and saved/resumed contexts, off-stack reaping, baseline frame accounting, and the subsequent result-42 task under a single-vCPU QAC session. QAC discovery initially failed because the repository fallback pointed at the wrong sibling directory; the coordinator was online. Guest shutdown and the fault/cancellation isolation scenarios remain unqualified. See [S22R32 guest qualification](RELEASE_S22R32_TASK_SWITCH_GUEST_QUALIFICATION.md) for run IDs, evidence locations, and exact limits.
