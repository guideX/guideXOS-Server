# DOTNET RECOVERY3-R3B3 step 1: stoppable finalizer worker

## Outcome

**Verified hosted. Not run in a guest.**

In the task-arena fixture profile, the NativeAOT finalizer worker can now be stopped, joined and its slot released. It never enters runtime code. This is the first step of the discard order in `DOTNET_RECOVERY3_R3B3_ARENA_REFERENCE_INVENTORY.md`.

Nothing else is released yet. Task A's arena is still bound and still retained, and the runtime still has no shutdown.

## Why a gate

- `FinalizerStart` waits for a request, then calls `ProcessFinalizers`, which loops forever. It cannot be asked to exit.
- The kernel has no external stop for a native thread. `terminate_process_threads` would also remove the launcher.
- The GS base and the TLS block are shared, so a running worker would use the main thread's allocation cursor.

The kernel therefore holds the worker before the thread-store attach and before any image code. A worker held there has touched no runtime state and can simply return. The runtime image is unchanged.

## Behaviour

| Item | Rule |
| --- | --- |
| Scope | `GXOS_NATIVEAOT_TASK_ARENA_FIXTURE` only, and only once the fixture launch engages the gate |
| Workers | One. A second request is refused with `-4` |
| Stop | Set the flag, signal, join for at most 2 s, then release the slot |
| Join timeout | Reported as a failure. The slot, stack and image are kept, and the stop can be repeated |
| Unexpected wake | The worker still leaves without entering the runtime, and the stop reports `unexpected-exit` |
| When | After the R3B2 census and session report, with interrupts enabled, before the launch result is reported |
| Check | GS base, allocation cursor, limit and transition frame must be the same before and after |
| Failure | The launch reports `-1` |

The kernel prints one line: `[TASK-ARENA-R3B3] worker-stop=… status=… thread-state=… workers=… events=… finalizers=never-run`. The `events` field counts the event slots still in use, which will settle the inventory's open question about the 8-slot table on the next guest boot.

## Hosted verification

| Suite | Result |
| --- | --- |
| Worker gate: `scripts/test-dotnet-r3b3-worker-gate.ps1` | **PASS 24/24**: 14/14 cases, 15/15 mutants caught |
| R3B2 | **PASS 53/53**, 18/18 mutants caught |
| R3B1 | Adapter 406/406, ledger 2326/2326, window 15/15. Script checks 135/138 |
| R3A5 Notes | **PASS 67/67** |
| R3A4 | 101/103 |
| C188R11 lifecycle | **PASS 7/7** |

The five R3B1 and R3A4 failures are the same superseded source pins listed in the R3B2 report. None is new. The checks were not changed.

The gate, R3B2 and R3B1 suites ran on kernels built from `0f8b0808`. The other three ran just before that commit, on the same code apart from two blank lines.

| Artifact | SHA-256 |
| --- | --- |
| Production kernel, rebuilt | `1252F46BD2DE7D4B4CF8C4A45B1CD69984E4DF3B6E461E49261D6BD3A0DC96A7`, **byte-identical** to the accepted kernel |
| Fixture kernel | `C3C02179D3670C6F3768498C133689FB9B33365DA0CF527FED04A8A1776BBFB4` |
| Fixture image | `837E8894108D6F35A73DBB453ABBD5B1F92978DFB46DC6F93FFDF029D593B945`, unchanged |

The fixture kernel's manifest says `sourceDirty: true` only because this report was an untracked file at the time.

The gate suite runs the real scheduler, wait queue, event and thread sources, plus the kernel's worker and stop functions extracted verbatim. It covers a worker that has never run, one already waiting, a second stop, stale handles, a real join timeout with a retry, a refused second worker, thread exhaustion, and the unchanged path for ungated workers.

**Simulated:** the register switch (Windows fibers), the timer and the interrupt flag. The real context switch, the real GS register and real interrupts are not tested here.

## Limits

- **Finalizers never run in this profile**, and `GC.WaitForPendingFinalizers()` would hang. This is not acceptable for Notes without another design: per-thread TLS and a real exit path in the runtime.
- The small `BackgroundWork` block allocated by the runtime is not freed. It belongs to the image discard.
- The R3B2 evaluator does not check the new line. It needs a rule for it before the next guest boot.

## Scheduler defect found

**Update:** fixed later in `90b9fc0a`; see `docs/runtime/SCHEDULER_THREAD_EXIT_HANG.md`. The text below describes the state at `0f8b0808`.

`exit_current_thread` in `kernel/core/process.cpp` halts forever if no thread is ready at the moment a thread exits. It never looks at the ready queue again, so a thread woken later by the timer is never resumed. The hosted suite hit this when a helper thread exited while the main thread was in a timed wait and the worker was parked. `terminate_process_threads` has the same loop.

The normal stop is not affected: the worker's exit makes the joining thread ready before the next thread is chosen. It could matter **after a stop that timed out**, if the worker then exits while the main thread is in another timed wait.

`process.cpp` is part of the accepted production kernel, so changing it would end the byte-identical match. That needs its own decision.

## Next

1. A guest boot of this step, if authorized.
2. Then the rest of the discard order: fiber-local storage and thread store, TLS and GS base, events, VM regions, image pages, kernel copies, arena.

## Files

- `kernel/core/include/kernel/dotnet_worker_gate.h`: the gate
- `kernel/core/nativeaot_application.cpp`: hook and stop, all inside fixture blocks
- `tests/dotnet_worker_gate_test.cpp`, `scripts/test-dotnet-r3b3-worker-gate.ps1`
- Evidence (not committed): `out\dotnet\recovery3-r3b3-gate\`
