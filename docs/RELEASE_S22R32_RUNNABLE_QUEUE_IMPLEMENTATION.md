# S22R32 Runnable Queue and Task Switch Implementation

## Changes

- `kernel/core/include/kernel/amd64_multitask_scheduler_contract.h` adds a two-entry FIFO runnable queue, generation-bound `TaskHandle`, queue membership and removal, `enqueue_ready`, and saved-context validation.
- `kernel/core/protected_task.cpp` adds two isolated integer workloads, S22R32 initialization and scheduling, timer-frame capture/restoration, progress and sequence evidence, normal completion, and off-stack cleanup.
- `kernel/Makefile` adds `S22R32_MULTITASK_DIAGNOSTIC=1`, which requires the S22R31 termination diagnostic and leaves the new path off by default.
- `tests/amd64_multitask_scheduler_contract_test.cpp` and `scripts/test-amd64-multitask-scheduler-contract.ps1` exercise the queue and context contract.

The default-off AMD64 profile uses `-DGXOS_PUBLIC_PREVIEW_SECURITY_PROFILE` with all CPL3 diagnostics disabled. The opt-in profile retains that security flag and enables CPL3, fault-recovery, S22R30 timer preemption, S22R31 termination, S22R32 multitasking, FAT mount, and RAMDISK integrity/stage diagnostics.

## Queue and identity rules

Capacity is deliberately fixed at two. A handle contains the existing task identity, generation, and task-slot index. `enqueue_ready` accepts only `Ready` tasks; duplicate handles are rejected; a full queue returns `Full`; an empty dequeue returns `Empty`; removal preserves FIFO order. Selection resolves the handle back to the existing task slot and checks identity, generation, state, terminal status, resource ownership, context validity, and CR3 before any restore. Reaping requires an empty queue and no active task. A stale generation cannot resolve as a current task.

The queue is not a second descriptor registry. The two static S22R32 slots hold the existing `ProtectedTaskDescriptor`, the new stable saved context, and diagnostic counters. Their contexts are global/static slot storage, not stack-local copies. The queue contains handles only.

## Actual selection path

The starting task is A and B is admitted Ready. An actual user-origin IRQ0 saves A's complete supported context. The scheduler enqueues A and selects B from the queue; it does not call B directly from user-task setup. Later IRQ0 entries re-enqueue the current Ready task and select the other task. The return frame on IST2 becomes the selected task's frame and its CR3 is switched before the ISR restores registers and returns with IRETQ.

The task payloads cannot voluntarily yield: each executes its full integer loop and then spins at a kernel-recognized completion RIP. The kernel recognizes completion from private data and the saved integer registers at a subsequent timer interrupt, marks the descriptor Exited, and does not return to that payload.

The success predicate requires both independent CR3 roots and private code/data/stack frames, observed progress for both tasks, a saved and resumed context for each, zero invalid context count, the initial `A,B,A,B` identity sequence, at least three genuine switches, both expected checksums, queue empty, two reaped tasks, baseline frame accounting, intact scheduler/IRQ canaries, and successful subsequent normal CPL3 execution. These are expected serial markers; no guest serial evidence was collected in this run.

## Synchronization and unsupported transitions

IF is clear during queue mutation and context selection. A busy flag plus an interrupt-state check rejects recursive scheduler entry. IRQ0's EOI occurs before scheduler dispatch. The design has one boot-CPU owner, no AP startup path, and no cross-CPU lock or CPU-ID gate; SMP safety is not established.

The diagnostic supports normal completion only. Fault recovery, cancellation, and task-local kernel continuations while two tasks are runnable are not implemented. S22R31's single-task cancellation is preserved and executes before this stage. General applications, blocking/wakeup, per-task RSP0, task-local FS/GS, and extended processor state are outside the contract.

## Stack analysis

The diagnostic stack-audit build completed with `-fstack-usage -fcallgraph-info=su -Wframe-larger-than=4096 -Wstack-usage=8192`. It emitted 3,655 per-function records across the AMD64 diagnostic build and no dynamic-size records. In `protected_task.cpp`, the largest S22R32 frame was 720 bytes (`initialize_s22r32_task`); `reap_s22r32_task` used 672 bytes, `run_diagnostic_cycles` 400 bytes, and `s22r32_scheduler_step` 192 bytes. `irq_dispatch` used 128 bytes and `handle_s22r30_irq0` 176 bytes. The 208-byte `SavedTaskContext` objects and two-task slots are static storage.

The IRQ stub saves 15 GPRs plus the normalized vector/error slots and the CPU's user IRET frame on the 16 KiB IST2 stack. It then calls dispatch with Microsoft x64 shadow space. The scheduler-stack trampoline saves its nonvolatile registers on the interrupted IST2 stack and switches to a distinct 16 KiB stack with shadow space before entering C++. Lifecycle work resumes on a separate 16 KiB lifecycle stack. TSS RSP0 names the separate 16 KiB user-entry stack. Each user stack is one owned 4 KiB frame, mapped privately under its task CR3.

These per-function measurements and the emitted call graphs are not a whole-program maximum call-chain proof. The kernel-wide audit still contains unrelated large frames: display startup restore (10,272 bytes), display startup fallback (9,232), Navigator block submission (8,928), and desktop shortcut persistence frames (8,672 and 8,304). No whole-kernel stack-safety claim is made. The complete `.su` and `.ci` files are preserved in the S22R32 candidate's `build-evidence/stack-usage` directory.

## Hosted checks

All 20 hosted checks passed. They include the new queue/context contract; existing protected-task, exception, timer, termination, and memory-foundation contracts; Microsoft x64 context-switch ABI; CPL3 diagnostic gating; VFS mount-table and hosted-read checks; Native ELF security policy; the S22R31 RAMDISK/FAT/VFS mount against its read-only RAMDISK; UserDataVolume policy; FAT persistence (44 checks against a disposable copy); settings inventory and presentation; Settings native runtime (908 checks); and compositor pointer, resize-notification, and window-UI regressions. The candidate stores the test executables and a hash summary under `hosted-tests`.

Hosted tests validate production predicates and related integration where available. The desktop and Settings checks are hosted contracts; they do not establish actual guest display/input response. These tests do not execute an AMD64 guest or establish hardware timer delivery, interleaving, CR3 isolation, reaping, or shutdown.
