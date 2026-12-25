# DOTNET RECOVERY3-R3B3 step 1: stoppable finalizer worker

## Outcome

**Verified hosted and in a guest.** The first guest boot failed at the worker stop because of an older defect in the kernel's context switch. With that fixed in `d68e39c4`, a second, separately authorized boot passed all 17 milestones. See "Second guest boot" below.

In the task-arena fixture profile, the NativeAOT finalizer worker can be stopped, joined and its slot released. It never enters runtime code. This is the first step of the discard order in `DOTNET_RECOVERY3_R3B3_ARENA_REFERENCE_INVENTORY.md`.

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

The kernel prints one line: `[TASK-ARENA-R3B3] worker-stop=… status=… thread-state=… workers=… events=… finalizers=never-run`. The `events` field counts the event slots still in use, which settled the inventory's open question about the 8-slot table: all 8 are in use.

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
- The R3B2 evaluator does not check the new line. `scripts/dotnet/r3b3-guest-evaluate.py` adds M16 and M17 for it.
- Until `d68e39c4` the hosted suites replaced the register switch with Windows fibers, which preserve every register, so they could not catch the defect below. They now run the real switch.

## Second guest boot: PASS

One QAC-managed boot on 2026-12-25, no retry. Run directory: `recovery3-r3b3-guest-20261225T135000Z`.

| Item | Value |
| --- | --- |
| Kernel | `EFDDB4B5EE0777551D61659BA76EF9BE4D97851965E370F425E97BA975C99F7A`, clean `d68e39c4` |
| Ramdisk and evaluator rules | Same as the first boot |
| Result | **PASS**, M1-M17. Reservation released, no QEMU left running |

```
[TASK-ARENA-R3B3] worker-stop=pass status=stopped thread-state=unchanged workers=0x00000000 events=0x00000008 finalizers=never-run
```

All 8 event slots are still in use after the stop. Releasing them is a later step of the discard order.

## First guest boot: FAIL

One QAC-managed boot on 2026-12-25, no retry. Run directory: `recovery3-r3b3-guest-20261225T130604Z`.

| Item | Value |
| --- | --- |
| Kernel | `2634129CFADD566515C23908B4442AE80E044570C19ABB39C30FD0781F413C68`, clean `90b9fc0a` |
| Ramdisk | `0A07DE0F8AB95CB6498124599D3BCE644E3DEBFDB1608881042DFD0A21BC7538`, same as R3B2 |
| Evaluator | `0baf6670`, committed before the boot. Rehearsal 17/17; real R3B2 evidence fails exactly M16 and M17 |
| Result | **FAIL**. The QAC reservation was released and no QEMU was left running |

```
[TASK-ARENA-R3B3] worker-stop=fail status=join-failed thread-state=unchanged workers=0x00000001 events=0x00000008 finalizers=never-run
```

- **M16 and M17 fail** because of the stop itself.
- **M1, M9 and M15 fail as a consequence.** All three need the successful launch result, the main loop or a passing run. The runner ended the guest at the failure line.
- **The other twelve pass**, including the whole R3B2 arena session.
- The failure was reported rather than hidden: the launch returned `-1` and the slot was kept.
- **All 8 event slots are in use.** A second image cannot start until the first one's events are released.

### Cause: `switch_context` loses two registers

The kernel is built with MinGW, so it follows the Windows x64 calling convention. A called function must preserve `rsi`, `rdi` and `xmm6`-`xmm15`. `switch_context` in `kernel/arch/amd64/context_switch.cpp` saves only `rbx`, `rbp` and `r12`-`r15`.

In this kernel binary:

1. The joining thread blocks in `wait_park`, which keeps the pointer to its own thread record in `rsi`.
2. The worker exits through `terminate_thread`, which has the pointer to the worker's record in `rsi`, and switches back.
3. `wait_park` then runs `blocked->state = Running` (`0x1d4971`) through the stale `rsi`. The **worker's** state changes from Terminated to Running.
4. `native_join_hook` requires the worker to be Terminated (`0x1d4753`). It is not, so the join is refused.

| Evidence | Kind |
| --- | --- |
| `join-failed`, slot still active | Guest |
| Steps 1 to 4 | Read from the disassembly of the booted kernel. The register values were not captured in the guest |
| The real `switch_context` text loses `rsi`, `rdi` and `xmm6`, and preserves the other six | Run on the host; source and output in the run directory's `diagnosis` folder |

**Fixed in `d68e39c4`;** see `docs/runtime/AMD64_CONTEXT_SWITCH_REGISTERS.md`. The defect is older than R3B3. It was in every AMD64 kernel built this way, the accepted production kernel included, and matters whenever a blocked thread is resumed by a switch. What it damages depends on what the compiler kept in those registers.

## Scheduler defect found

**Update:** fixed later in `90b9fc0a`; see `docs/runtime/SCHEDULER_THREAD_EXIT_HANG.md`. The text below describes the state at `0f8b0808`.

`exit_current_thread` in `kernel/core/process.cpp` halts forever if no thread is ready at the moment a thread exits. It never looks at the ready queue again, so a thread woken later by the timer is never resumed. The hosted suite hit this when a helper thread exited while the main thread was in a timed wait and the worker was parked. `terminate_process_threads` has the same loop.

The normal stop is not affected: the worker's exit makes the joining thread ready before the next thread is chosen. It could matter **after a stop that timed out**, if the worker then exits while the main thread is in another timed wait.

`process.cpp` is part of the accepted production kernel, so changing it would end the byte-identical match. That needs its own decision.

## Next

1. Decide whether to accept the new production candidate. Notes passed one guest boot on it; see `docs/runtime/AMD64_CONTEXT_SWITCH_REGISTERS.md`.
2. The rest of the discard order: fiber-local storage and thread store, TLS and GS base, events, VM regions, image pages, kernel copies, arena.

## Files

- `kernel/core/include/kernel/dotnet_worker_gate.h`: the gate
- `kernel/core/nativeaot_application.cpp`: hook and stop, all inside fixture blocks
- `tests/dotnet_worker_gate_test.cpp`, `scripts/test-dotnet-r3b3-worker-gate.ps1`
- Evidence (not committed): `out\dotnet\recovery3-r3b3-gate\`
