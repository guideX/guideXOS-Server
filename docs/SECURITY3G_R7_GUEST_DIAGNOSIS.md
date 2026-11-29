# SECURITY3G-R7 Guest Diagnosis

**Outcome: `SECURITY3G_R7_ROOT_CAUSE_IDENTIFIED_PARTIAL`**

R7 obtained authentic AMD64 guest evidence for the timer path and identified the saved-stack failure. The smallest source correction is built into a separate 32-pass candidate, but QAC was occupied before that corrected candidate could run. Timer-preemption qualification is therefore incomplete.

## Repository and preserved baseline

- Branch: `SECURITY_SETTINGS`
- Starting local and verified remote HEAD: `48eb6b021ed355675a47143f2c82e511ea4b851d`
- The checkout was clean at the start of R7. No R6 candidate was modified.
- The R6 positive pilot ELF remains `FB19B9E771F27FEE7D266DCDBAEAAA545980ED0033B2292A28808CB014DD6706`; its unmodified kernel is `495B8598E24C43294E3F149F0BAEDC3E66A6C918231F73BB620688EDFD41EE8A`.
- Original R5 observations remain unchanged. R5 used one 8,000,000-iteration pass. Its serial log places heartbeats at `0x12C0` before and `0x1324` after the pilot, but R5 did not record workload duration, TSC, IF, or interval PIT/IRQ0 snapshots. At roughly 100 Hz, those coarse heartbeats cannot establish whether a tick fell inside the workload.

The R5 zero scheduler-hook delta therefore remains unexplained conclusively. A short interval that did not overlap a PIT tick remains plausible, but R5 evidence alone cannot distinguish that from its unobserved callback/workload boundary. R7 proves IRQ0 reached the scheduler while the instrumented pilot was active; it does not supply a valid END snapshot for the original R5 interval.

## Guest configuration and identities

The admitted runs used QAC-managed QEMU 11.0.0 with `-machine pc,accel=tcg -smp 1 -m 1024M -cpu max`, OVMF x64 CODE, a private FAT-backed ESP, and a fresh writable VARS copy. QEMU SHA-256 is `A930E028F93D0FA47E4D58BDAD2432F7466DC2B6AF0AE376F77EF7A298FFDD02`; OVMF CODE is `33090CC07675BAA5190D9F1E84BF5176B33BCBFA9BACAC522961150CDB6DBB2A`; VARS template is `5D2AC383371B408398ACCEE7EC27C8C09EA5B74A0DE0CEEA6513388B15BE5D1E`.

| Guest image | Kernel SHA-256 | Pilot SHA-256 | Use |
| --- | --- | --- | --- |
| R6 baseline | `495B8598E24C43294E3F149F0BAEDC3E66A6C918231F73BB620688EDFD41EE8A` | `FB19B9E771F27FEE7D266DCDBAEAAA545980ED0033B2292A28808CB014DD6706` | Original one-pass and 32-pass reproductions |
| R7 diagnostic | `EBB6C7449095E324C9FAEBF7D477566ED04DE3A0858C0FB0F64B423CB2ADED23` | `0316381DB1E4147E9CB6A3CF514567331632AE190EF35F9185FA1FC81D78D1CB` | One-pass saved-context instrumentation |
| R7 IRQ0 stack correction | `0896BDB96F55F14BFD470818FAF12A0D0A1B7E54FE4B8A7DABAC0C98254D596F` | `FB19B9E771F27FEE7D266DCDBAEAAA545980ED0033B2292A28808CB014DD6706` | Prepared 32-pass candidate; **not guest-run** |

The R7 diagnostic kernel added proof-build-only logging at existing saved-context rejection points. The correction kernel combines those diagnostics with the IRQ0 IDT change. It was built by recompiling `interrupts.cpp` with the R6 guest-proof flags, linking the R7 diagnostic `native_scheduler.o` and the existing R6 guest-proof object set, then converting the PE image to ELF. The R6 kernel hash remained unchanged. The R7 corrected candidate manifest and private VARS template are under `out/validation/security3g-r7/candidates/irq0-stack-fix-positive-32-pass/`.

## R7 guest runs

All launched QEMU instances were direct children of their QAC CLI owners. Every admitted reservation was released, each owned QEMU exited with code 0, and final QAC state after those runs was empty. The QMP runner verified the reservation, child PID, executable path, and loopback listener before sending commands.

Full serial logs, QMP transcripts, screenshots, and debug logs remain in each local run folder under `out/validation/security3g-r7/runs/`. The commit includes launch/result records and the decisive serial excerpts in `evidence/key-serial-excerpts.txt`. The complete corrected ESP is 71.55 MiB because it duplicates the R6 ramdisk and application payload; to avoid adding that generated duplicate to Git, the commit includes the corrected kernel, VARS template, build identity, and candidate manifest while the full candidate remains available locally.

| Run | QAC reservation / QEMU child | Observation |
| --- | --- | --- |
| `baseline-one-pass-20261129T152906Z-0818aeed` | `bf6b72323e0d43e08e1026b4718b3a13` / PID `17464` | Pilot BEGIN observed; no END; `SavedContextInvalid`; managed cleanup and QAC release completed. This earlier runner version did not stop immediately on the pilot fault and reached its 600-second bound. |
| `r7-diagnostic-one-pass-20261129T154940Z-4227b239` | `455df2c1ae7849ceb7d43fb2877783b3` / PID `23140` | Reproduced the fault and captured the exact invalid continuation. QAC release verified. |
| `positive-32-pass-20261129T155425Z-fce995d3` | `a24ae7a0d88b444e83a2d56dc1730699` / PID `12956` | Original R6 32-pass candidate reached BEGIN and faulted at the same scheduler boundary. QAC release verified. |
| `irq0-stack-fix-positive-32-pass-20261129T160133Z-a28d7a5c` | No reservation and no QEMU child | Admission preflight returned `SECURITY3G_R7_QAC_DEFERRED`; candidate files were staged locally but not launched. |

Two early harness attempts are retained in the run directory: one used an invalid QEMU machine option and did not boot; another booted the proof desktop but stopped at the SECURITY3F HelloWorld window before the SECURITY3G pilot. They are not counted as pilot runs. The runner was updated to close that window via owned QMP Escape and to stop only on the pilot runtime's own lifecycle or fault line.

## Measured timer and scheduler evidence

At the diagnostic one-pass pilot BEGIN, the guest reported:

```text
pitTicks=0x5E9 irq0Dispatches=0x5E9 schedulerTimerInterrupts=0x55D
RFLAGS.IF=1 picMasterMask=0xF0 currentSlot=2 state=Running
owner=NativeElf eligible=yes preemptionDisableDepth=0 transition=no
dispatching=yes pending=no
```

Thus IRQ0 was unmasked, IF was enabled, the pilot was running and eligible, and no scheduler transition or preemption guard blocked it at the boundary. At saved-context rejection, PIT ticks and raw IRQ0 dispatches had each advanced to `0x5EA`; the scheduler hook had advanced to `0x55E`. That is one real PIT/IRQ0/scheduler-hook event after the BEGIN snapshot. No synthetic interrupt or counter increment was used.

The diagnostic rejection was:

```text
stage=after-context-switch-ready slot=2 state=Ready owner=NativeElf
savedFromTimer=yes eligible=yes savedSP=0x219767C8
stackLow=0x00664470 stackTop=0x00674470 savedRIP=0
savedInBounds=0 frameInBounds=0 guards=intact
```

The same record showed aggregate scheduler totals `decisions=2 timerSwitches=2 deferred=1 resumptions=1`. These are boot-lifetime counters, not pilot deltas: the preemption self-test accounts for the earlier decision, switch, defer, and resumption. The pilot added one decision and one transfer to the root scheduler, but the pilot continuation was rejected before it resumed. `FaultKind::SavedContextInvalid` is enum value `0x2`; the pilot logged `returned=no`, `schedulerState=Faulted`, and `stackReleased=yes` after execution had stopped.

The pilot never emitted its workload END marker. Its end snapshot is an uninitialized zero record and must not be interpreted as zero IRQs, zero elapsed time, or successful completion. The 32-pass R6 run reproduced the same fault. Its BEGIN snapshot again showed IF set, PIC IRQ0 unmasked, and an eligible running Native ELF; it had no valid end delta either. Neither run produced a valid checksum/CPU-state completion. No in-workload trusted-service dispatch, desktop pump, or desktop input callback was established. The post-fault screenshot shows the desktop state after the fault only.

## Proven root cause and correction

On AMD64, `interrupts::init()` assigned IST1 to every IRQ gate. TSS.IST1 points at the shared `gxos_exception_stack`. Therefore IRQ0 did **not** run on the interrupted Native ELF stack, despite the IRQ stub and timer-switch comments assuming a same-CPL IRQ stack. The timer path stores its current RSP in `context.savedStackPointer`; with IST1, that RSP belongs to the shared exception stack, outside the scheduler-owned application stack. The dispatcher correctly rejects the continuation before attempting to resume it. Reusing a single IST stack for parked timer continuations would also allow a later IRQ to reuse that stack area.

The minimal correction in `kernel/core/interrupts.cpp` assigns IST0 to IRQ0 only. IRQ0 then keeps the hardware frame and saved IRQ call chain on the interrupted task's own stack, which is the stack the timer-switch continuation validates and resumes. Other IRQs retain IST1. This change preserves the scheduler's stack bounds checks, IRQ-frame restoration, pilot-only eligibility, and existing XSAVE policy.

The corrected kernel compiled, linked, and converted successfully. The candidate is ready with CPU `max`, 32 passes, a fresh private VARS template, and the original R6 pilot ELF. QAC admission prevented the guest verification, so the correction is not yet qualified. No separate unit test was added; the intended regression is the corrected authentic guest run, which remains pending.

## QAC disposition and remaining gates

At `2026-11-29T16:01:34Z`, QAC was Online with one unrelated owner-verified acceptance reservation (`0c5822be6c654c01ae4d3dab8c5fde2f`, owner PID `28100`, managed QEMU child PID `21708`), one managed QEMU and zero foreign QEMU. The queue was empty. R7 did not request a reservation or join the queue. The preflight and exact status/list/queue output are preserved with the fixed-candidate attempt.

Still required:

- Run the corrected 32-pass positive candidate under QAC. Require valid BEGIN/END snapshots with PIT, raw IRQ0, and scheduler-hook deltas; multiple timer switches and application resumptions; preserved GPR/SIMD state and checksum; and normal lifecycle/stack cleanup.
- Demonstrate trusted-service and desktop progress while the pilot is suspended. QMP acknowledgment alone is not proof of guest input processing.
- Run the `qemu64` negative candidate only after the positive guest passes. Verify unsupported XSAVE is rejected before pilot dispatch.
- Revisit the R5 zero-delta question with valid workload-boundary duration and counter snapshots. The current evidence proves a real event in R7 but does not retroactively prove why no hook was counted in R5.

Do not begin SECURITY3H or SECURITY-VNC1 from this partial result.
