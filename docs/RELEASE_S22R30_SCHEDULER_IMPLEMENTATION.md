# S22R30 Scheduler Implementation

**Status:** fixed diagnostic task successfully preempted and resumed in an AMD64 guest. General task scheduling and forced termination remain out of scope.

## Diagnostic build gate

The default AMD64 preview build keeps timer preemption disabled. An explicit `S22R30_TIMER_PREEMPTION_DIAGNOSTIC=1` enables the scheduler instrumentation and IRQ path. The option is rejected unless the CPL3 and fault-recovery diagnostic gates are also enabled. Separate fresh output directories were used for the diagnostic-off and diagnostic-on preview builds; both completed their Mbed TLS profile checks and PE/ELF symbol audits.

The preemption workload is a generated CPL3 integer loop with a fixed 100,000,000 iteration bound. It does not yield, invoke `int 0x80`, or call into the kernel during the measured interval. It stores a running result in task-private data and exits through the existing user exit gate only after all iterations finish. It has no unbounded loop, external input, storage writes, or kernel-owned stop request.

## IRQ0 path

1. The PIT IRQ0 gate selects IST2, an independent 16 KiB stack with a canary.
2. The assembly stub normalizes the frame with vector 32 and error code 0, saves all 15 GPRs, aligns the ABI call frame, and calls `irq_dispatch` with a stable context pointer.
3. IRQ dispatch increments the global bounded IRQ0 count, calls the registered PIT handler, acknowledges the PIC, and then routes a user-origin frame to `handle_s22r30_irq0`.
4. Eligibility verifies the active descriptor and CR3, `Running` state, identity, user selectors, allowed RFLAGS, vector/error values, and task code/stack bounds. The workload RIP and RAX iteration position are also range-checked and monotonic.
5. The handler records the saved context and changes the descriptor `Running -> Ready`.
6. Assembly switches from the IRQ stack to a separate 16 KiB scheduler stack. The scheduler verifies ownership and CR3, increments scheduler/kernel-progress counters, and changes the same task `Ready -> Running`.
7. The assembly helper returns to IST2. The handler verifies task state and scheduler canary, commits the resume, and returns through the IRQ stub. The stub restores GPRs and executes `IRETQ` to the interrupted CPL3 instruction.

IF stays clear from interrupt-gate entry through the scheduler step, preventing nested IRQ0 scheduling. No task switch to another descriptor occurs in S22R30: the same task is selected and resumed. That distinction is why the evidence establishes genuine preemption and scheduling progress without claiming a general-purpose scheduler.

## Counters and acceptance checks

The bounded snapshots contain PIT ticks, IRQ0 dispatches, user-origin IRQ0 entries, scheduler entries, eligible decisions, context-switch/resume commits, observed task progress after resume, restore failures, termination requests, reaping events, task/kernel IF, PIC masks, task/active CR3, and the last saved RIP/RSP/CS/SS/RFLAGS/vector/error/RAX/RBX/iteration count.

The workload passes only if the result and iteration count match the expected computation, PIT and IRQ0 advance at least three times, at least three IRQ0 entries are from CPL3, scheduler/eligibility/context/resume/progress counters agree, progress is observed after resumption, no restore failure occurs, user IF remains enabled, and the expected PIC masks are present.

In the successful QAC guest run, task `0x523000` advanced from PIT tick 6 to 13 (delta 7) and IRQ0 dispatch count 6 to 13 (delta 7). Four IRQ0 interrupts arrived while the CPL3 workload was active. The guest recorded four eligible decisions, scheduler entries, context switches, kernel-progress increments, and resume commits, with three later observations of task progress. Restore failures were zero. The saved context sample had vector `0x20`, CS `0x23`, SS `0x1B`, IF set in RFLAGS `0x287`, RIP in the workload loop, RAX `0x05A9841E`, and RBX `0x05A9841F`.

The user loop completed all 100,000,000 iterations and reported checksum `0x05F5E100`, matching the expected result. The diagnostic then exited through the existing CPL3 exit gate, performed normal off-stack teardown, and reported inactive resources and one reaping event. The final task counter reported `termination-requests=0`: this was natural workload completion and reaping, not a forced stop.

## Lifecycle and termination

S22R30 does not implement kernel-controlled termination of a task that refuses to cooperate. The fixed diagnostic is finite and reaches its existing syscall exit after the measured interval. Its context is preempted and resumed; it is not killed. The current ownership model has verified cleanup after a normal exit and after bounded exception recovery, but that alone does not prove that every asynchronously interrupted task can be terminated safely. No unsafe kill path was added.

S22R31 should first specify cancellation state, scheduler ownership, resource quiescence, active-stack abandonment, address-space retirement, and a kernel continuation that reaps only after the task cannot resume. A generalized scheduler should add queued task selection and cross-task tests after that contract exists.

## Hosted verification

The focused `scripts/test-amd64-timer-preemption-contract.ps1` test passes frame size/offset, eligibility and task-state contract checks. Existing protected-task and exception-recovery contract tests, context-switch ABI, AMD64 memory foundation, CPL3 fault-recovery gate, Native ELF authorization, RAMDISK integrity/mount, FAT mount diagnostics, VFS mount/read, user-data policy, FAT persistence, Settings runtime/presentation/layout regressions all passed. These hosted tests validate source contracts and lifecycle simulations; only the QAC guest run establishes actual processor IRQ entry, `IRETQ` restoration, and preemption.

The `.su` records for the S22R30 scheduler path are within its dedicated stacks, but both whole-kernel build logs retain the same pre-existing stack warnings in unrelated paths. The largest is 10,272 bytes in `display_configuration_service.cpp`; `desktop.cpp` and other services also have frames over 4 KiB. These functions are outside the IRQ/scheduler call graph and were not changed or qualified by S22R30.

## Artifact identities

The source commit is `1135bbb70510b98478b2e6d88bc0bc652e2c6c22`; its tree is `24427cc8520c816c80ce7afaf0533a7344a54c66`. Diagnostic ELF SHA-256 is `662a1a5668b2e209ae84b1586253d34b173a2e4048d4948506cf27bf05845307`; diagnostic PE is `cc303378360559c3e9d8f6411bf4ff64f51c02cc29ef30018435ed5aa0d1a593`. Diagnostic-off ELF is `e3cd6f20885c2cca165fc5c49bf9dbdad22783e7f4bb8b37eb0b891717d2195e`; diagnostic-off PE is `31f65fad8e95e9724453c55d6eae1bcbf1457c627cd5383c9bfb1ace8177d08a`. The independent candidate ISO is `E:\CodexArtifacts\S22R30\candidate-diagnostic-1135bbb7\artifacts\guideXOS-S22R30-TIMER-PREEMPTION-DIAGNOSTIC-NOT-PUBLIC-RELEASE.iso`.
