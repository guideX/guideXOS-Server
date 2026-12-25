# Scheduler: hang after a thread exits with nothing ready

**Fixed in `90b9fc0a`. Verified hosted.** The one guest boot with this fix did not exercise it, and failed on a separate context-switch defect: see "Guest boot" in `docs/dotnet/DOTNET_RECOVERY3_R3B3_STOPPABLE_FINALIZER_WORKER.md`.

## Defect

`exit_current_thread` and `terminate_process_threads` (when it removes its own caller) in `kernel/core/process.cpp` picked the next ready thread. If there was none, they halted in a loop that never looked at the ready queue again. A thread woken later by a timer or another interrupt became ready but was never resumed, so the kernel hung.

It needs a thread to exit while every other thread is waiting. It was found while testing the finalizer-worker stop.

## Fix

Both paths now call `wait_for_ready()`. It halts with interrupts enabled until a thread is ready, then returns it, and the normal switch follows. `wait_park` already idled this way. Behaviour is unchanged when a thread is already ready.

## Hosted verification

`scripts/test-kernel-thread-exit.ps1` runs the real `process.cpp` and bare-metal runtime sources:

| Variant | Result |
| --- | --- |
| Before the fix (`03501ef7`) | 6 of 7 cases hang; the control case passes |
| Fixed | **7/7** |
| Four mutants | All caught |

The cases cover a timer wake, an interrupt wake, a chain of waking threads, 40 detached exits, ordinary kernel threads, process self-teardown, and the control case with a thread already ready.

| Other suite | Result |
| --- | --- |
| Worker gate | 15/15 cases, including a worker that exits after a timed-out stop; 15/15 mutants. Script checks 23/24 |
| R3B2 | 52/53, 18/18 mutants |
| R3B1 | Adapter 406/406, ledger 2326/2326, window 15/15. Script checks 137/140 |
| R3A5 Notes | 67/67 |
| R3A4 | 101/103 |
| C188R11 lifecycle | 7/7 |
| Mutex and stack-bounds smoke | PASS; stack-bounds run with `-SkipFullKernelBuild` |
| Local-storage smoke | Hosted and adapter tests pass. Its in-tree kernel build step fails under this shell (makefile syntax), so the script reports FAIL |

**Failures that remain.** The worker gate and R3B2 suites each fail one check: they pin the production kernel to the previously accepted hash, which this fix deliberately changes. The other five are the superseded source pins in the R3B2 report. No check was changed to hide them.

**Simulated:** the register switch, the timer and the interrupt flag.

## Production kernel

| Kernel | SHA-256 |
| --- | --- |
| Previously accepted | `1252F46BD2DE7D4B4CF8C4A45B1CD69984E4DF3B6E461E49261D6BD3A0DC96A7` |
| New candidate, built from clean `90b9fc0a` | `BA26A96508AADC64CFA9FE74D03829A18E880D0D03B60144DB57201E05EE3373` |
| Task-arena fixture kernel, same commit | `2634129CFADD566515C23908B4442AE80E044570C19ABB39C30FD0781F413C68` |

Compared object by object with the accepted build, only `core/process.o` changed. `arch/boot.o` differs in its build timestamp alone.

**The candidate has not been booted, so it does not yet replace the accepted kernel.** Notes should be qualified on it in a guest before the pinned hash is updated.
