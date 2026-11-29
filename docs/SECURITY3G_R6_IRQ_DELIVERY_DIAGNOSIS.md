# SECURITY3G-R6 IRQ Delivery Diagnosis

**Outcome: `SECURITY3G_R6_QAC_DEFERRED`**

**State: offline diagnosis and candidate builds complete; R6 guest execution not admitted**

**Starting reference:** `3bc2221e3a6175b236fab3ce6db3e4d14b40aab8` (`SECURITY_SETTINGS`)

## Disposition

R5 proves that its pilot recorded zero scheduler timer-hook calls during the bounded workload. It does not establish why. The R5 log has no independent PIT or IRQ0 boundary counters, no IF snapshots, and no printed begin/end boundary records. A workload shorter than a 10 ms PIT period is plausible, but masked/disabled delivery or an unobserved marker boundary cannot be ruled out from R5 alone. No scheduler or context-switch correction is justified yet.

The R6 proof build adds read-only, guest-proof-only observations and prepares a one-pass reproduction plus a bounded 32-pass candidate. I did not launch either: the QAC acceptance lane was occupied by another verified acceptance reservation. QAC documents acceptance reservations as exclusive. I did not submit a competing request, touch that reservation, or launch QEMU. The fresh preflight is in `out/validation/security3g-r6/evidence/qac-preflight.json` and `.txt`.

## Preserved R5 evidence

The original `out/validation/security3g-r5/` records were not changed. Their SHA-256 identities and selected observations are in:

- `out/validation/security3g-r6/evidence/r5-observations.json`
- `out/validation/security3g-r6/evidence/r5-selected-serial-lines.txt`
- `out/validation/security3g-r6/evidence/r5-pilot-completion-lines.txt`

R5 attempt 3 used QEMU 11.0.0, `-machine pc,accel=tcg`, `-smp 1`, and `-cpu max`. The serial log reports the IDT/PIC initialized with interrupts enabled, the PIT configured for about 100 Hz, and the master PIC mask changing from `0xFF` to `0xFE` after IRQ0 registration. It later reports heartbeats from `PIT_IRQ0`.

The scheduler initialized XSAVE with XCR0 `0x7` and 832-byte state. Its self-test observed one real timer hook, one preemption decision, one deferred request, one safe switch, and one application resumption, and reported `PASS`. The pilot summary later reported `FAIL` with zero timer interrupts, decisions, timer-driven switches, deferred requests, resumptions, trusted dispatches, desktop pumps, input callbacks, eligibility rejections, and voluntary yields in its measured interval. The runtime then reported entry-stack verification, normal return with exit code 0, `Completed`, stack release, resource release, and scheduler-stack reaping; the overall scheduled pilot lifecycle still failed its preemption acceptance gate. Under the R5 app source at artifact commit `78aaf4ff`, exit code 0 means its mandatory checksum, XMM6 marker, and xstate checks did not take the `GX_ERROR_INTERNAL` path.

The old source's internal marker strings were `SECURITY3G-NONYIELD-BEGIN` and `SECURITY3G-NONYIELD-END`. They do not appear in R5 serial output because `host_log` consumes these messages when it recognizes them. R5 did not print whether the callbacks matched or where the counters were sampled. Its zero timer-hook count therefore means no call was counted by `timerInterrupt()` during that internal interval; it does not identify whether an IRQ arrived during it.

The log has a heartbeat at tick `0x12C0` before the pilot completion and the next heartbeat at `0x1324` after it. This shows PIT progress outside the pilot window, but the 100-tick heartbeat cadence is too coarse to tell how many ticks elapsed during the 8-million-iteration workload. The R5 application used one 8-million-iteration pass and did not capture TSC or IF. There is no R5 measurement of workload duration.

The R5 QAC completion record reports QEMU exit code 0, verified reservation release, and identical ESP tree hashes before and after. It records the writable OVMF variables file changing, as expected for a guest boot. Those original records remain intact.

## IRQ0 delivery trace

The source trace is:

1. `pit::init(100)` programs PIT channel 0 in mode 2 with divisor `0x2E9B`. `pit::irq_handler()` increments the PIT tick counter.
2. `interrupts::init()` remaps the PIC and installs the IRQ IDT targets. `register_irq(0, pit::irq_handler)` unmasks master-PIC bit 0, producing mask `0xFE` in R5.
3. `irq_stub_0`, generated in `kernel/core/interrupts.cpp`, saves the volatile register set, aligns a temporary C-call stack, calls `irq_dispatch(0)`, restores the interrupt frame, and returns with `iretq`.
4. `irq_dispatch(0)` calls the registered PIT handler, sends PIC EOI, computes whether this is the outermost IRQ, then calls `native_scheduler::Runtime::timerInterrupt(outermost)`.
5. `timerInterrupt()` increments `timerInterrupts` immediately after checking scheduler initialization, before its outermost, transition, current-context, IF, pilot-eligibility, and preemption-disable checks. Thus zero hook calls are not explained by a failed eligibility decision: an invoked, initialized hook would still increment the counter.
6. `enterFromTrampoline()` clears `m_transition` before calling the app entry. The timer-switch continuation in `kernel/arch/amd64/native_context_switch.asm` saves/restores the configured XSAVE state and nonvolatile GPRs. That file is unchanged in R6.

The static path is consistent with R5's observed PIT heartbeats and scheduler self-test. R5 lacks independent interval measurements, so it cannot distinguish an interval with no PIT edge from missing IRQ0 dispatch, IF/mask trouble, or a marker/counter window that was not actually established.

## R6 diagnostic changes and workload

The changes are restricted to the SECURITY3G guest-proof build and pilot:

- Added saturating IRQ0 dispatch counting at `irq_dispatch(0)` and a read-only master PIC mask accessor.
- Added a scheduler snapshot for slot, state, owner, pilot eligibility, dispatching, transition, pending-preemption, and preemption-disable depth.
- Captured PIT ticks, IRQ0 dispatches, scheduler timer-hook counts, IF, mask, scheduler state, and the existing switch/resumption/service counters at the pilot boundaries. Each snapshot briefly disables interrupts, records the prior IF value, and restores the original RFLAGS so the independent counters cannot straddle a PIT edge. Kernel serial boundary records are emitted outside the application's loop.
- The pilot assembly records RFLAGS.IF at entry, midpoint, and exit; raw TSC start/end; actual iteration count; XMM6/YMM6 preservation; and sentinels for all eight Microsoft x64 nonvolatile GPRs. It makes no host calls, serial writes, or yields in the measured loop.
- Added `SECURITY3G_PILOT_PASSES`, capped from 1 through 64. The default candidate uses 32 passes of the original deterministic 8,000,000-iteration computation. The expected aggregate checksum is the original per-pass checksum multiplied by the pass count modulo 2^64. No timer counter is synthesized and application code does not call the timer handler.
- Kept the pilot-only eligibility boundary, callback preemption guards, XSAVE requirements, lifecycle protections, and public-preview restrictions. No scheduler decision path or context-switch assembly was changed.

The new serial delimiters are `[SECURITY3G-R6-WORKLOAD-BEGIN]` and `[SECURITY3G-R6-WORKLOAD-END]`; they are emitted only after the matching host marker callback is recognized. The app reports passes, iterations, TSC values, CPUID-derived TSC frequency when available, approximate microseconds, IF samples, GPR/xstate masks, and checksum after the measured interval.

Timing limits: the PIT is approximately 100 Hz, so a tick delta gives a coarse 10 ms interval and is useful independently of the TSC count. The app reads CPUID leaves `0x15` and `0x16` for a frequency estimate; if neither supplies a usable rate, it records zero for `tscHz`/`elapsedUs` while retaining raw TSC cycles. Under QEMU TCG, guest TSC rate and wall-clock time need not match exactly. R6 guest timing has not been measured because no R6 guest was admitted.

## Offline verification and candidate identities

The kernel guest-proof build completed using the R4 dependency snapshot for the locally absent Mbed TLS headers. It rebuilt the affected objects and linked `kernel/build/security3g-r6/guestproof/bin/kernel.elf`; the final atomic-snapshot adjustment rebuilt `native_elf_baremetal.cpp` and relinked the kernel. The pilot was built twice with Clang 22.1.8 and LLD as AMD64 ELF, with separate isolated staging directories. `readelf` reports ELF64, x86-64, `ET_EXEC`; the pilot has no undefined external symbols. `git diff --check` passed.

The focused existing regression `scripts/test-native-elf-security-policy.ps1` passed **41 checks**, with zero failures and four synthetic native-entry calls. All three prepared ESPs passed file and tree-hash verification, and the source R5 ESP still matches its pre-staging digest. Detailed output and ELF inspection are in `out/validation/security3g-r6/evidence/offline-verification.txt`; candidate checks are in `out/validation/security3g-r6/evidence/candidate-integrity.txt`. The initial kernel compiler log is `out/validation/security3g-r6/kernel-build.log`, and the final source-version build is recorded in `out/validation/security3g-r6/kernel-build-final.log`.

Candidate images are independent copies of the R5 ESP. The R5 source ESP tree digest was the same before and after staging (`3c8735c48547fe0081ed0adfc9757d58cfcb9dce2a62a66aaa9cd13aa122b5cf`). Candidate file/tree hashes and paths are in `out/validation/security3g-r6/candidate-staging-summary.json` and each candidate's `candidate-manifest.json`.

| Candidate | CPU | Passes | Pilot ELF SHA-256 | R6 guest result |
| --- | --- | ---: | --- | --- |
| `baseline-one-pass` | `max` | 1 | `0316381DB1E4147E9CB6A3CF514567331632AE190EF35F9185FA1FC81D78D1CB` | Not run; prepared to measure the original workload duration |
| `positive-32-pass` | `max` | 32 | `FB19B9E771F27FEE7D266DCDBAEAAA545980ED0033B2292A28808CB014DD6706` | Not run; positive preemption gate pending |
| `negative-qemu64` | `qemu64` | 32 | `FB19B9E771F27FEE7D266DCDBAEAAA545980ED0033B2292A28808CB014DD6706` | Not run; unsupported-CPU gate pending |

Kernel SHA-256: `495B8598E24C43294E3F149F0BAEDC3E66A6C918231F73BB620688EDFD41EE8A`.

## QAC gate and remaining acceptance

At `2026-11-29T00:49:14Z` (2026-11-28 Pacific), QAC was Online with one unrelated, verified `guideXOSServer` acceptance reservation Running (reservation `a501fbd5fd6e454ba9d95cfddaa968a4`, owner PID 17468, QEMU child PID 28884). QAC also showed one existing development request queued behind that acceptance reservation. Because acceptance is exclusive, R6 did not submit another request or start QEMU. The active reservation and queued request were left untouched.

To continue R6, rerun QAC preflight when the acceptance lane is clear, then execute the prepared one-pass baseline, the 32-pass `max` positive, and the `qemu64` negative under separate verified QAC runs. Only claim `SECURITY3G_R6_TIMER_PREEMPTION_VERIFIED` after the positive guest proves consistent PIT/IRQ0/scheduler-hook deltas, multiple genuine switches and resumptions, state/checksum preservation, service/desktop progress, normal lifecycle and stack release, and the negative guest cleanly rejects the unsupported CPU without launching the pilot.
