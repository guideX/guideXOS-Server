# CPU Improvements — CPU7C4 Consolidated AMD64 Interrupt-System Qualification

- Date: 2026-12-04 (Pacific)
- Branch: CPU_IMPROVEMENTS
- Result: **Outcome A — CPU7C_INTEGRATION_QUALIFIED**, subject to the hardware and evidence limits in §12.
  - CPU7C1 (exception entry), CPU7C2 (stack isolation) and CPU7C3 (PIC acknowledgment) were audited together, and no defect was found. No kernel source changed.
  - Every hosted runner passes. All 28 existing mutations are still rejected (9 exception-entry, 19 PIC).
  - One new hosted integration group adds 91 checks. It covers three interactions no earlier test reached: an exception taken inside an owned PIC dispatch, a handler that fail-stops, and a nested dispatch attempt.
  - **TCG:** every CPU7C behaviour was observed in real guests, with host `-d int` and an independent host PIC-trace oracle. 5,086 traced PIC deliveries were all exact.
  - **WHPX:** desktop, Start menu, pointer, keyboard, PacMan gameplay and clean exit, PIT, PIC counter consistency, CPU7C2's exception-during-IRQ and the three CPL3 cycles all held.
  - Three of the five CPU7C4 kernels are byte-identical to CPU7C3's accepted kernels.

**What this does not cover:**
- A controller-generated spurious IRQ7/IRQ15.
- A real #DF or #MC delivery.
- Hardware stack guard pages.
- A formal PacMan PASS marker.

These limitations were already documented and are isolated from the qualified configuration (§12).

## 1. Starting state

- **Repository:** `E:\dev\guideXOSServer_CPU_IMPROVEMENTS`, branch `CPU_IMPROVEMENTS`, the only worktree.
  - HEAD `35561ce26cf9989f07504eed4f2d2e5f219a79c3` equalled `origin/CPU_IMPROVEMENTS`. This was checked with public HTTPS `ls-remote`, because SSH `git fetch` still hangs on the passphrase prompt.
  - `main` was `36b396fc`.
  - The worktree, ignored files and stash were empty.
  - `35561ce2` differs from the CPU7C3 implementation commit `86b46e9d` only in `docs/CPU_IMPROVEMENTS_CPU7C3.md`.
- **Reports read:** RECOVERY, CPU7B3, CPU7C1, CPU7C2 and CPU7C3.
- **Prior evidence** under `E:\CodexArtifacts\CPU7B3-20261126`, `CPU7C1-20261127`, `CPU7C2-20261128` and `CPU7C3-20261129` was read in place and not modified. CPU7C4 output is under `E:\CodexArtifacts\CPU7C4-20261204`.
- **Environment:**
  - PowerShell 7.7.0, QEMU 11.0.0 (`v11.0.0-12122-ga4bb4b10c9`).
  - MinGW GCC 15.2.0, GNU ld 2.46.0.20260210, NASM 2.16.03, Python 3.12.10.
  - QAC 2.0.0 at `E:\dev\QAC\src\GuideXOS.QAC.Cli\bin\Debug\net10.0-windows\GuideXOS.QAC.Cli.exe` was online with 0 QEMU processes, 0 sessions and 0 queued.
  - OVMF code `33090cc0…b2a`.
  - Another workstream (`guideXOSServer_DOTNET_SUPPORT`) was building on the machine. It was not touched, and it held no QAC guest.
- Nothing was reset, cleaned, rebased or force-pushed.

## 2. Integrated architectural audit

The production AMD64 interrupt path at `35561ce2`, end to end:

```
PIC IRQ n  -> gate 0x8E IST1 -> irq_stub_n (9 volatile GPRs, cld, shadow space) -> irq_dispatch
              -> pic8259::dispatch: enter (irq_depth 0->1, fail-stop if already 1)
                                    classify (IRQ7/15: OCW3 ISR read, IRR restored)
                                    handler (genuine only) -> acknowledge (specific EOI)
                                    leave (IRQ-stack canary, irq_depth 1->0) -> IRETQ
exception  -> gate 0x8E IST0 (NMI IST2, #DF IST3, #MC IST4) -> exception_stub_n (CPU7C1 error-code table)
              -> gxos_amd64_exception_common: 15 GPRs, cld, latch/depth/stack-bound guard,
                 depth 0->1, exception stack (16-aligned, 32-byte shadow), dispatcher, canary,
                 resume | recovery (refused while irq_depth != 0) | fail-stop
```

**CPU7C1 assumptions (all still hold):**
- The stub table is unchanged: #MF has no hardware error code, #AC and #CP have one, and so on.
- The frame is the 176-byte `NativeExceptionFrame`.
- `cld` runs straight after the GPR saves in the exception entry, both IRQ stub variants and the CPL3 exit stub.
- Resume is `mov rsp,r12`, 15 pops, `add rsp,0x10`, IRETQ.
- Recovery requires a nonzero RSP and RIP. Any other disposition fail-stops.
- `classify_exception_frame` still rejects malformed frames before recovery.
- The stock build compiles no resume path: the self-test intercept exists only under `EXCEPTION_ENTRY_DIAGNOSTIC`.

**CPU7C2 assumptions:**
- IST1 is used only by the 16 PIC gates, and IST2/3/4 only by NMI, #DF and #MC.
- Every boot verifies the gates and the TSS after LIDT (`interrupt-stacks=verified`, in all 9 guests).
- Nested ordinary exceptions take the latch with `lock cmpxchg` and report on the nested-fatal stack.
- NMI, #DF and #MC never IRETQ, except the counted NMI-during-fatal path.
- TSS RSP0 and the 0x80 CPL3 gate are unchanged.

**CPU7C3 assumptions:**
- `pic8259.h` is the only writer of the 0x20/0xA0 command ports. The source ownership scan finds 0 handler EOIs, no public `eoi`, and only the 4 pinned dormant writes in `arch/amd64/syscall.cpp`.
- In the linked stock kernel, `syscall::init`, `init_interrupts`, `handle_interrupt` and `ack_irq` have no callers. The only references to them are inside that dormant cluster.

**Cross-milestone interactions checked:**

| Interaction | Finding |
| --- | --- |
| Exception during PIC dispatch | Its frame lands on the IRQ stack and the dispatcher runs on the exception stack. The CPU7C2 guard does not consult `irq_depth`, which is correct: an exception inside IRQ dispatch is a legal depth-0 entry. |
| Native ELF recovery from inside an IRQ | `gxos_native_exception_dispatch` halts with `exception-during-irq-dispatch` before returning RECOVER while `irq_depth != 0`. A recovery jump would otherwise abandon an IRQ frame and its EOI. |
| Fatal exception inside a handler | The halt path keeps IF=0: `arch::halt` is a bare `hlt` and the interrupt gate cleared IF. No IRQ can re-enter IST1. Ownership stays claimed and no EOI is sent. This is correct for a stopped system and is now tested (§3). |
| Nested IRQ | IF stays 0 for the whole dispatch: no handler sets IF, and the only `sti` sites in `core/` and `arch/amd64` are init, the idle loop, the CPU7C3 diagnostic and `amd64_memory_foundation`'s conditional restore of an already-set IF. If nesting happened anyway, `enter()` fail-stops before any PIC I/O. |
| EOI vs. ownership | Every EOI precedes `leave()`, so the canary check and depth release follow acknowledgment. |
| CPU7B3 probe IDT | It runs before STI with IF=0. It uses `vector_ist()` for its NMI/#DF gates and never coexists with the live NMI/#DF gates. Its exact-site handler is unchanged; the GP kernel is byte-identical to CPU7C3's. |
| CPL3 | IF=0 at CPL3 in the diagnostic, so no PIC IRQ is taken from user mode. IST selection would not depend on CPL anyway. |
| Diagnostic ordering in the combined lane | The CPU7C1 self-test runs before STI. The CPU7C3 diagnostic runs with only LPT/IDE unmasked, and IRQ0 is masked until the PIT is registered. The CPU7C2 probe fires from the first IRQ0 dispatch. The three cannot interfere, which the combined guests confirm. |

No defect was found, so no kernel change was made.

## 3. Regression matrix

Logs are in `hosted\regressions` (13 runners) and `hosted\*-stock-objects`, `hosted\pic-ack-cpu7c4`.

| Runner | Result |
| --- | --- |
| boot page tables | PASS, including the 605-page alias fixture and the 1,024-page ceiling |
| BSP APIC | 6 groups PASS |
| BSP APIC-base probe (CPU7B2/CPU7B3 exact-site) | 6 groups PASS: matcher, index exactness and the 0x1B-only publication |
| BSP xAPIC admission | 6 groups PASS |
| context switch | PASS |
| CPU capabilities | 8 groups + native CPUID/NX PASS |
| exception entry (CPU7C1+CPU7C2) | **3,787 checks, 0 failures; 9/9 mutations detected** |
| exception entry with `-KernelObjectDirectory` (stock lane) | 3,787/0, 9/9. All 16 IRQ stubs in `interrupts.o` checked |
| memory foundation | PASS |
| per-CPU | 7/7 |
| PIC acknowledgment (as committed at `35561ce2`) | 628 checks, 0 failures; **19/19 mutations rejected** |
| PIC acknowledgment (CPU7C4 test, stock objects) | **719 checks, 0 failures; 19/19 rejected**; emitted `irq_dispatch` checked |
| processor inventory | 10 groups PASS |
| protected-task contract | PASS |
| Native ELF security policy | `failures=0 nativeEntryCalls=4` |

**New integration group** (`tests/pic8259_ack_test.cpp`, group `integration`, 91 checks). It drives the production `pic8259::dispatch` against the cascaded 8259A model:

1. **Exception at the CPU7C2 probe point.** An exception taken and resumed after `enter()` and before classification, for real IRQ 0/1/3/7/12/15 and spurious 7/15. Checks:
   - classification is unchanged;
   - the exception runs once while ownership is held;
   - it precedes every PIC command access;
   - the oracle's exact EOIs follow;
   - both ISRs are retired and ownership is released last.
2. **Resumed exception inside a handler.** Exactly one EOI, after the resumed handler.
3. **Handler that fail-stops** (IRQ 0/3/7/12/15). No EOI at all (including no partial slave-only EOI) and no `leave()`. Ownership stays claimed, and the dispatched IRQ stays in service (master IR2 too for a slave IRQ).
4. **Nested dispatch from a handler** (nested IRQ 0/7/12/15). The fail-stop happens at the nested `enter()`, with no PIC command I/O (no ISR read, no EOI) and no nested handler. The outer IRQ1 stays owned and in service.

Case 3 is exactly what the guest showed in tcg4 (§5): the fail-stopped IRQ0 got zero EOIs and `irq-depth=1`.

The CPU7B3 exact-site contract is covered by the APIC-base probe runner and by tcg3. The CPU7C1/CPU7C2 frame, canary and IST interactions are covered by the 3,787-check runner.

## 4. Build and artifact identities

All five lanes were built the same way:
- independent full clones at `35561ce2`;
- `create-release-iso.ps1 -Version 0.3.0 -Arch amd64 -ReleaseProfile ServerV03PacManOnly -RequireCleanWorktree -BootstrapTools`, with Mbed TLS copied from the CPU7B2R1 lane;
- `GUIDEXOS_PACMAN_SOURCE_ROOT=E:\CodexArtifacts\CPU7B2-recovery-20261124\pacman\guidexos`.

Every clone was clean after its build, and every ISO is 90,245,120 bytes. The flags column is probe / GP / inventory / CPL3 / entry / stack / pic-ack.

| Lane | Flags | Build ID | Kernel bytes / SHA-256 | ISO SHA-256 | vs CPU7C3 |
| --- | --- | --- | --- | --- | --- |
| Stock | 0/0/0/0/0/0/0 | ad5d83a2-476c-4769-89a4-98e0f09dc527 | 2,855,680 / 291d2af2bd2bb8a1797bc44616b81b486ae2fe7d643ec3bb8610bd09a9aab046 | bfcbec2115e93dc29887307803d7c2e9cde362d04cec358a0829b38fb0e5df09 | kernel identical |
| Integrated diagnostic (CPU7C1+CPU7C2 mode 1+CPU7C3) | 0/0/0/0/1/1/1 | d30f2641-6a8e-4885-8e5c-dfd65aeb35a6 | 2,883,616 / 73ac9935022eda489e1a18cc2c307b303cd10b489115eee0b5644d727aadf359 | 955240304f89fd1d4e0501d470b6c628e643eafdc19546da941370b3525cdde9 | new combination |
| CPU7B3 GP diagnostic | 1/1/0/0/0/0/0 | 53083cf7-6708-4ef5-b61c-8663c744c649 | 2,872,640 / 9d7c95101a0d9044d6f3c3625f6bc21e32f8946a2a64c00cf2c83c79cb986021 | 97bd598c8a7eb393975ff2906b4f8f831c7b0e305fca33a336cbb4d89e2505a3 | kernel identical |
| CPU7C2 stack diagnostic 2 (nested) | 0/0/0/0/1/2/0 | c2ebcbed-672a-499c-9118-1129055a0951 | 2,866,592 / 4fe8f45923d17d060bd380862ad0e3ab4aaeeedf5a61b338e8f2b10d3084e402 | 5285a5c69db0beaa75967af945cf0039306ac32d5ee48a4862856542ebfcf874 | first build since CPU7C3's `interrupts.cpp` change |
| CPL3 control | 1/0/1/1/0/0/0 | 9d32fd80-cb55-4320-aecf-fa4b34511fe8 | 2,895,584 / 604bba85df01fd3ad067e5334141e5cb9bed930648ba7a696399a931d658e7b2 | 177528734af6ccc860ac59621d6caef0ec0f4220319e7922319c69f1b464b9c0 | kernel identical |

`identities.json` records the same values.

**Provenance.**
- Each manifest binds `sourceGitCommit 35561ce2…` and `sourceWorktreeCleanAtBuildStart true`.
- The stock manifest's PacMan ELF is `eeb544bb…` (the historical Native ELF) and its ramdisk is `ead5105a…`. Both equal CPU7C3's.
- BOOTX64.EFI is `28305bef…`, against `301e52d0…` in CPU7C3. The loader PE header and timestamp differ per build, as recorded in the recovery report.

**Consolidation.** CPU7C3 used six lanes; CPU7C4 used five:
- The integrated lane replaces the separate CPU7C1 self-test, CPU7C2 diagnostic 1 and CPU7C3 PIC-diagnostic lanes. It runs all three diagnostics in one boot, so each one's coverage is kept and their interaction is added.
- A CPU7C2 diagnostic-2 lane was added for the nested fail-stop, which CPU7C3 did not rerun.

**Emitted assembly** (stock lane objects):
- `exception_entry.o` passes the CPU7C1/CPU7C2 instruction checks.
- All 16 IRQ stubs have `cld; mov ecx,N` before the call and end in IRETQ.
- `irq_dispatch` (still at 0x175A70) has 4 `outb` and 4 `inb` relocations and the CPU7C3 EOI shape.
- The test-only change does not touch the kernel. `git diff 35561ce2 -- kernel` is empty.

## 5. TCG qualification

Every TCG guest ran under QAC development mode with read-only OVMF and ISO, `-smp 2 -m 2048M`, `-net none` and no writable disk. Each kept its ISO and OVMF hashes unchanged and exited through the runner's QMP quit. Evidence is in `guest\<run>\` (`serial.log`, `qemu-debug.log`, `pic-analysis.json`, `experiment.json`, `watchdog.log`).

| Run | Lane / host capture | Host-side evidence | Guest result |
| --- | --- | --- | --- |
| tcg1-integrated-diag | Integrated. `-d int`, PIC trace, CD on `ide.1`, `-parallel null`, QMP mouse and keys | Exactly 3 exceptions: `v=03 i=1 IP=0008:24abbb` (INT3 before `gxos_amd64_selftest_bp_resume` 0x24ABBC); `v=0d e=0000 i=0 IP=0008:24accc` (`gxos_amd64_selftest_gp_rdmsr`), both at `SP=0010:22b889d0`; `v=03 i=1 IP=0008:175a77 SP=0000:22b95e78` (inside `cpu7c2_raise_bp`, on the IRQ stack). PIC oracle: **1,333 deliveries, 0 mismatches, 0 non-specific EOIs**: IRQ0 ×1,302, IRQ1 ×13, IRQ12 ×13, IRQ7 ×2, IRQ15 ×1 genuine; software IRQ7 → no EOI; software IRQ15 → master 0x62 only | CPU7C1 `bp-entry=resumed … gprs=0x7FFF`, `gp-entry=delivered`, `passed`. CPU7C3 synthetic spurious `classified-spurious`, genuine IRQ7 `acknowledged`, genuine IRQ15 `acknowledged`, `pic-ack-diagnostic=passed masks-restored=0xFF/FF`. CPU7C2 `irq-exception-nesting=resumed … frame-stack=irq dispatcher-stack=exception exception-depth=1 irq-depth=1 irq-sentinel=intact depth-after=0 canaries=intact`, `passed`. Periodic counters `consistent=1` at 0x1F4 and 0x3E8; heartbeats to 0x514 |
| tcg2-stock-com2-nmi | Stock. `-d int`, PIC trace, COM2 on a host socket (24 noise bursts, 216 bytes), mouse and keys, then QMP `inject-nmi` | PIC oracle: **3,752 deliveries, 0 mismatches**: IRQ0 ×3,709, IRQ1 ×10, IRQ12 ×9, **IRQ3 ×24, each with exactly one master 0x63**; 0 non-specific EOIs. Exactly one exception: `v=02 i=0 IP=0008:2404c1 SP=0010:22b82c58` | `[SYSBRIDGE] receive reset reason=partial-request-timeout` (noise discarded). NMI: `frame-stack=nmi report-stack=nmi`, frame 0x22B92F50 = NMI stack top − 176, interrupted RIP 0x2404C1 = the `ret` after `hlt` in `kernel::arch::amd64::halt` (idle loop), depths 0, latch 3 (vector 2 + 1), all six canaries ok, `halted=1`. Heartbeats to 0xE74 before the NMI |
| tcg3-cpu7b3-gp | CPU7B3 GP. `-d int` | Exactly one `v=0d e=0000 i=0 cpl=0 IP=0008:2474ce SP=0010:22b86970`. 0x2474CE is `gxos_amd64_apic_base_rdmsr` | `[CPU7B3] x2apic-reserved-msr-gp=delivered vector=13 error=0 … continuation=0x2474DE reached=1 integrity=0x7 result=suppressed cleanup=clean` (0x2474DE is `gxos_amd64_apic_base_fault`); 0xFFFFFFFF `not-delivered`, suppressed, clean; follow-up `0xFEE00900`; CPU7B1 one online, `mapping=not-installed`; heartbeats. Same RIP, continuation and kernel as CPU7C3 |
| tcg4-stack-diag2-nested | Stack diagnostic 2. `-d int`, PIC trace | CPU7C1's two, then `v=03 IP=0008:175a77` (resumed IRQ probe), `v=03 IP=0008:175a77` (outer), `v=03 IP=0008:175a90 SP=0000:22b89ea8` (nested, on the exception stack). PIC oracle: one IRQ0 INTA with **0 EOIs** (in flight at the fail-stop) | IRQ test `passed`. `[CPU-FATAL] nested-exception … nested-frame-stack=exception active-frame-stack=irq report-stack=nested-fatal`, `active-preserved=below-nested`, `nested-exception=fail-stopped active-frame=intact dispatcher-sentinel=intact … resumed=0`, `exception-depth=1 irq-depth=1 latch=4`, all canaries ok, `halted=1` |
| deadline-test | Stock (watchdog test, §10) | no exceptions; 215 heartbeats | the guest was stopped by the watchdog's QMP quit |

Further observations:
- Every TCG guest printed `[CPU7C2] interrupt-stacks=verified … guard-pages=none` and `Page tables built … (606/1024 pages)`, the same as CPU7C3.
- Each TCG log has 10 `CPU Reset` lines. These are OVMF's AP handling, the same count as CPU7C2/CPU7C3.
- The 17 master/slave command writes before the first delivery are the ICW1 bytes (0x11) of firmware and kernel initialization, not EOIs. CPU7C3's audits show the same 17/17.

## 6. WHPX qualification

All three runs used QAC acceptance mode, QEMU 11.0.0 `pc,accel=whpx` and `tools\input-acceptance.txt`: desktop, Start menu, pointer move, F12 PacMan, left/up, Escape.

| Run | Result |
| --- | --- |
| whpx1-stock | `interrupt-stacks=verified`; 605/1024 page tables. Desktop, Start menu and pointer frames. PacMan score 0 → **210** after input, ghosts moved and a life was lost (`screenshots\pacman*.png`). `exit result=0x0 requested=1 fault=none frames=0xF3 inputEvents=0xD`, `lifecycle PASS window/resource cleanup complete`. 133 PIT heartbeats (to 0x33F4) |
| whpx2-cpl3-control | CPU3 roster 2 descriptors, 1 online. `apic-base-msr=observed raw=0xFEE00900`, CPU7B1 `ownership-unverified … mapping=not-installed`. Three CPL3 entries at CS 0x23 / SS 0x1B / IF=0, each with `trap origin=CPL3 vector=0x80 kernel-stack=verified CR3=restored` and `exit … result=0x2A cleanup=verified state=reaped`; `[CPL3] status=passed cycles=3 nonfaulting=1 preemption=0`. PacMan `exit result=0 fault=none inputEvents=0xD`, `lifecycle PASS`. 133 heartbeats |
| whpx3-integrated-diag | CPU7C1 `bp-entry=resumed` (hardware-assisted #BP), `gp-entry=not-delivered rdmsr-returned=1 cleanup=clean` (the known QEMU 11.0.0 WHPX MSR behaviour), `passed`. CPU7C3 diagnostic `passed` under WHPX: real LPT IRQ7 and IDE IRQ15. CPU7C2 `irq-exception-nesting=resumed … frame-stack=irq dispatcher-stack=exception … canaries=intact`, `passed`. **26 periodic PIC counter reports, all `consistent=1`**; the last is IRQ0 0x32C8, IRQ1 0x1F, IRQ12 5, master-eoi 0x32F0 = genuine 0x32EF + spurious15 1, slave-eoi 6 = IRQ12 + IRQ15. PacMan `exit result=0 fault=none inputEvents=0xD`, `lifecycle PASS`. 133 heartbeats |

- In every WHPX run, the desktop, PacMan and after-input frame hashes all differ.
- No WHPX run logged a kernel fault, user fault, malformed frame, spurious or invalid IRQ line, unexpected reset or shutdown.
- Each WHPX log has 4 `CPU Reset` lines, QEMU's start-up resets, as in CPU7C3.
- The 605 (WHPX) vs 606 (TCG) page-table count is firmware placement. CPU7C3 shows the same split.
- In whpx2, the third `[CPL3] exit` line is split by one bounded first-ten `[IRQ] dispatch irq=00` line printed from IRQ context. CPU7C3's whpx2b shows the same COM1 interleave, and the exit line is complete across the two lines.
- I did not run a WHPX reserved-MSR #GP experiment. Under QEMU 11.0.0 WHPX the MSR read returns zero and no #GP is delivered, as established in CPU7B3. WHPX does not qualify CPU7B3 #GP delivery.

## 7. PIC acknowledgment evidence

- **Host oracle.** Across tcg1, tcg2 and tcg4, `analyze-pic-trace.py` attributed 5,086 hardware and software deliveries. Every completed delivery received exactly the contracted specific EOIs, with no non-specific EOI. Genuine sources were IRQ0, 1, 3, 7, 12 and 15. Spurious IRQ7/IRQ15 were software-delivered and classified against the real ISR.
- **Exception inside a dispatch.** In tcg1, the IRQ0 INTA at log line 26,267 is followed by the CPU7C2 #BP (line 26,290). After resume comes exactly one `pic_ioport_write master addr 0x0 val 0x60` (line 26,311), then the next INTA. An exception taken and resumed during dispatch does not change the acknowledgment.
- **Fail-stop inside a dispatch.** In tcg4, the IRQ0 dispatch that fail-stopped received no EOI, and `irq-depth=1` was still held. This matches hosted integration case 3.
- **WHPX.** The counter identities held for 0x32EF genuine deliveries over the whole acceptance run (whpx3).
- **Not observed:** a controller-generated spurious IRQ7/IRQ15. QEMU 11.0.0's i8259 withdraws the CPU request instead of running a spurious INTA (CPU7C3 §13). The guest spurious evidence is software `INT 0x27`/`INT 0x2F` against the real emulated ISR, and the controller-side spurious INTA is exercised only in the hosted model.

## 8. Exception and IST evidence

| Path | Evidence | Delivery |
| --- | --- | --- |
| #BP, synthetic error code, resume | tcg1, tcg4: host `v=03`; frame, GPRs, DF and RSP restored | TCG + WHPX (whpx3) |
| #GP(0), hardware error code, resume | tcg1, tcg4: host `v=0d e=0000` | TCG only |
| CPU7B3 exact-site #GP(0) | tcg3 | TCG only |
| Exception during PIC dispatch (IST1 frame, exception-stack dispatcher) | tcg1, tcg4, whpx3 | TCG + WHPX |
| Nested exception → nested-fatal stack, fail-stop | tcg4 | TCG |
| NMI on IST2, fatal, no IRETQ | tcg2 (host-injected) | TCG |
| #DF on IST3, #MC on IST4 | hosted execution of the production stubs and the assembly checks only | not delivered (not induced, per the brief) |
| Canaries | all six `ok` in every fatal report; `canaries=intact` in every IRQ probe | — |

## 9. QAC classifier outcomes

`Get-QacS22R10GuestResult -ObservedSerialLines` was run over the non-empty serial lines (`qac\classifier-results.txt`):

```
whpx1-stock            Result=INCOMPLETE Reason=No existing PacMan gameplay PASS/FAIL marker was observed.
whpx2-cpl3-control     Result=INCOMPLETE Reason=No existing PacMan gameplay PASS/FAIL marker was observed.
whpx3-integrated-diag  Result=INCOMPLETE Reason=No existing PacMan gameplay PASS/FAIL marker was observed.
```

The kernels emit no `[PACMAN-SMOKE]` marker, and none was added or simulated. The evidence types are kept separate:

1. Classifier: `INCOMPLETE`.
2. QMP and screenshot gameplay: score 210, distinct frames.
3. Serial lifecycle: `exit result=0 fault=none`, `lifecycle PASS`.
4. Host exception/PIC traces: TCG only.
5. Teardown and reservations: §10.

Adding a PacMan gameplay marker is an integration item for the PacMan/mainline workstream, not CPU7C4. As in CPU7C2/CPU7C3, the formal S22R10 runner was not used, because it cannot shut down an INCOMPLETE guest without recording FAIL.

## 10. Watchdog and teardown evidence

The guest tooling is `tools\run-guest.ps1` and `tools\run-batch.ps1`, carried over from CPU7C3. Each guest has:

- **Identity:** a unique `-name gxos-cpu7c4-<run>-<id>` token and a private QMP port.
- **Admission:** a refusal to start unless QAC reports 0 sessions, 0 queued and 0 QEMU.
- **Detached watchdog:** `tools\guest-watchdog.ps1`, started through WMI under Windows PowerShell 5.1 with a hard deadline (1,500 s; 240 s in the deadline test).
- **In-process teardown:** QMP quit, then termination of the one verified PID after 60 s.

**Watchdog extension (CPU7C4).** The watchdog now also owns the run's QAC client, matched by the same token in the client's command line:
- If no guest was ever started (for example, the client was queued behind another workstream and the runner died), it terminates that client at the grace deadline. Before, it simply exited, and a queued client could later have started an unwatched guest.
- After the guest exits, it waits up to 60 s for the client to exit, which releases the reservation, and terminates only that verified client if it hangs.
- It refuses to act if more than one process carries the token.

**Tests:**
- `watchdog-selftest.log`: two dummy `GuideXOS.QAC.Cli.exe` processes with different tokens. The watchdog withdrew only its own client after its grace period, and the decoy survived: `RESULT=PASS`.
- `deadline-test`: a real stock TCG guest whose stop pattern never appears. At the 240 s deadline the watchdog sent QMP quit (`SHUTDOWN reason=host-qmp-quit`), found 0 owned processes, and logged `own qac client exited (reservation released by its owner)`. QAC went back to idle.

**Every qualification run** (tcg1–tcg4, whpx1–whpx3):
- QMP quit with QAC exit 0 and 0 owned QEMU afterwards;
- no forced termination;
- the ISO and OVMF hashes unchanged;
- the watchdog logged `guest exited before deadline` and `own qac client exited`.

**Runner quirk.** Three batch invocations started no guest at all:
- `pwsh -File` joined the comma list into one `[string]` parameter, so `-Only` matched nothing. That parameter's type then re-joined the split array.
- The selection is now held in an untyped variable.
- The three logs are kept as `batch-tcg12-attempt{1,2,3}-nothing-started.log`.

**Final state.**
- QAC: online, 0 QEMU processes (0 foreign), 0 sessions, 0 queued, 0 blocked.
- No CPU7C4 QEMU, watchdog or QAC client process remains.

**Protected artifacts.** `protected-before.json` and `protected-after.json` are equal (19 of 19):
- the 13 artifacts in the CPU7C3 record, which still matched it: the CPU7C2, CPU7C1 and CPU7B3 ISOs and OVMF;
- the six CPU7C3 ISOs, which also match the CPU7C3 report: stock `e71c16ba…`, PIC `12822b7c…`, GP `5ff6c5a5…`, self-test `b24905f8…`, CPL3 `9dfabf90…`, stack 1 `69b84499…`.

## 11. Hardware guard-page assessment

**Current state:**
- The CPU7C2 separator pages are mapped, present and writable 4 KiB pages.
- Overflow is detected only afterwards, by canaries.
- The kernel image is mapped twice by the loader: once at the link (virtual) address and once as a physical identity alias. Both mappings are 4 KiB, writable and supervisor-only, and cover all of `.bss` (CPU4).

**Prerequisites for enforced protection:**

1. **A kernel-side, transactional single-page editor on the active root.**
   - It must clear (and on teardown restore) a leaf, check ownership and ancestors, and run `invlpg`. It must also re-validate the CPU4 walk and accept intentional non-present holes.
   - The separators sit in already-allocated 4 KiB leaves, so guarding them needs no table split and no new table pages. The 1,024-page budget is unaffected.
   - This is the same primitive CPU7B1 requires before any LAPIC page, so one qualified mapper serves both.
2. **Unmap the separators in the virtual alias.** This makes a stack-pointer overflow fault. Overflow uses the linked virtual addresses, so this alone stops the realistic case.
3. **Close the identity alias for the stack block,** or make it non-writable. Otherwise a stray write through the physical alias still bypasses the guard. That changes the CPU4 handoff contract, which treats the kernel identity alias as live. It needs its own audit of who uses identity addresses of `.bss`.
4. **Every root that maps the kernel half must see the same leaves.** That includes the protected-task roots in `task_address_space.cpp`. Check whether task roots share or copy the kernel-half entries.
5. **Fault routing must reach #DF safely.** An overflow of the exception, IRQ or nested-fatal stack into a guard raises #PF on IST0 while the stack is unusable. The push then faults again, and the CPU raises #DF on IST3. So guard pages make the #DF path load-bearing. Qualify that path in an opt-in TCG lane with a controlled overflow at the same time; it is the first safe way to obtain a real #DF delivery. NMI/#DF/#MC overflowing their own IST stacks would triple-fault, so those three would need guard-aware sizing.

**Recommendation:** a dedicated milestone (proposed **CPU7D1: kernel page-protection foundation**). It would deliver items 1, 2, 4 and 5 for the separators, plus an alias inventory for item 3. A broad page-table redesign is not needed, and none was attempted here.

## 12. Remaining qualification gaps

| Gap | Status |
| --- | --- |
| Controller-generated spurious IRQ7/IRQ15 | Unobserved: QEMU 11.0.0 does not produce one. Software and hosted evidence only. A hardware evidence limitation, not a CPU7C3 regression |
| Real #DF and #MC delivery | Unqualified (hosted and assembly only). Conservative fatal handling kept. Not induced |
| Hardware guard pages and alias protection | Absent (§11) |
| WHPX RDMSR #GP | Impossible with QEMU 11.0.0 WHPX. CPU7B3/CPU7C1 #GP delivery is TCG-qualified only |
| PacMan PASS/FAIL marker | Absent; the classifier stays `INCOMPLETE` (§9) |
| NIC (e1000) IRQ path | Source, object and ownership scan only. No e1000 attached. PCI INTx sharing unchanged |
| 32-bit x86 build of `interrupts.cpp` | Not built or tested |
| Dormant `arch/amd64/syscall.cpp` PIC path | Linked, uncalled, pinned by the scan. Retire or gate it before anything could call `amd64::syscall::init` |
| Native ELF recovery continues with IF clear | Unchanged since CPU7C1 |
| Physical hardware | No physical-hardware run; all guest evidence is QEMU TCG or QEMU/WHPX |

## 13. APIC/SMP prerequisite reassessment (CPU7B1 gates)

| Gate | State after CPU7C |
| --- | --- |
| Fault-contained entry (exception entry, nesting, NMI/#DF stacks) | **Met** for BSP qualification (CPU7C1–CPU7C4). #DF/#MC delivery is still unqualified |
| Interrupt-controller ownership (8259) | **Met**: one EOI owner, specific EOIs, spurious classification. A LAPIC EOI owner and the 8259 → LAPIC hand-over (mask all 8259 lines, SVR spurious vector) do not exist |
| Platform memory ownership of the LAPIC page | Not met: no positive platform reservation producer |
| Verified LAPIC MMIO mapping | Not met: no transactional mapper (§11, item 1) |
| Alias and permission correctness | Not met: kernel and identity aliases are writable; no alias inventory |
| Effective cacheability (PAT/MTRR → strong UC) | Not met: no PAT/MTRR producer |
| Page-table budget accounting | Partially met: the CPU4 1,024-page ceiling holds (605/606 used). The runtime MMIO pool is still unaccounted |
| Safe mapping rollback and teardown | Not met: the mapper is not transactional |
| NMI routing and firmware topology | NMI is fatal on IST2; MADT LINT/NMI topology is inventoried (CPU5); no NMI policy for LINT1 |
| PCI routing | Config-space `irqLine` only. ACPI `_PRT` is needed before IOAPIC routing |

LAPIC MMIO, IOAPIC routing, IPIs and AP startup stay out of scope. The PIC/PIT path stays the default.

## 14. Next recommended milestone and readiness decision

**Next milestone: CPU7D1, kernel page-protection foundation.** It is the shared blocker for both remaining CPU7C hardening items and the APIC path:

- a transactional single-page leaf editor on the active root, with ownership and alias checks, local `invlpg`, rollback, and CPU4 walk acceptance of intentional holes;
- non-present stack separators in the virtual alias, an identity-alias inventory for the stack block, and a decision on closing it;
- an opt-in TCG controlled-overflow lane: the first real #DF delivery, on IST3;
- retiring or gating the dormant `arch/amd64/syscall.cpp` PIC path.

After that, the LAPIC mapping work (CPU7B1 gates 3–6) can reuse the qualified mapper.

**Readiness:**

| Area | Decision |
| --- | --- |
| CPU7C integration correctness | **Qualified** (audit, 4,506 hosted checks, 28 mutations, combined TCG/WHPX guests) |
| Stock-kernel stability | **Qualified** in QEMU TCG and QEMU/WHPX; kernel byte-identical to CPU7C3 |
| Exception-entry compatibility | **Qualified**. #GP delivery is **conditionally qualified** (TCG only) |
| Interrupt-stack safety | **Qualified** for IRQ, ordinary, nested and NMI paths. #DF/#MC delivery **unqualified**. Guard pages absent |
| PIC acknowledgment correctness | **Qualified**. Controller-generated spurious IRQs **unqualified** (no emulator source) |
| Native ELF / CPL3 compatibility | **Qualified** (security policy test, three CPL3 cycles, PacMan lifecycle) |
| Boot page tables and memory limits | **Qualified** within the CPU4 contract. Alias and guard protection **unqualified** |
| Guest acceptance confidence | **Conditionally qualified**: independent serial, QMP and screenshot evidence; the formal classifier is `INCOMPLETE` for want of a PacMan marker |
| Next CPU milestone (CPU7D1) | **Ready** |
| LAPIC/IOAPIC/SMP activation | **Blocked** on the CPU7B1 gates in §13 |

**Outcome A — CPU7C_INTEGRATION_QUALIFIED.** The remaining limitations are the ones the brief names: no PacMan marker, no hardware-generated spurious IRQ, no guard pages, no #DF/#MC delivery. In addition, WHPX cannot raise RDMSR #GP. None of them comes from a defect, and all of them are documented outside the qualified configuration. A successful regression here does not qualify physical hardware or arbitrary applications.

## 15. Repository result

- One commit on `CPU_IMPROVEMENTS`: the integration test group (`tests/pic8259_ack_test.cpp`) and this report. No kernel source changed.
- The CPU7C4 tooling and evidence are under `E:\CodexArtifacts\CPU7C4-20261204`:
  - `tools\`: the extended watchdog, batch runner, summarizer, PPM converter and hash scripts;
  - `hosted\`, `guest\`, `qac\`;
  - `identities.json`, `protected-before.json`, `protected-after.json`, `watchdog-selftest.log`.
- No force-push, rebase or merge to `main`.
