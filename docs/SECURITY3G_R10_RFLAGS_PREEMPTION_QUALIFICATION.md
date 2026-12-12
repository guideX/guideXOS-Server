# SECURITY3G-R10 RFLAGS Preemption Qualification

**Outcome: `SECURITY3G_R10_QAC_DEFERRED`**

SECURITY3G-R10's bounded probe, isolated guest candidate, disassembly review, hosted checks, and focused regressions are prepared. The positive guest was not launched because the authoritative QAC acceptance lane already had a running guest and a queued reservation. The runner submitted no reservation. No R10 PIT-preemption or guest CPU-state result is claimed.

## Repository and provenance

- Repository: `D:\dev\guideXOSServer_SECURITY_SETTINGS`
- Branch: `SECURITY_SETTINGS`
- Starting HEAD and final HEAD: `97daf28f710dc53708a1c4d5d5e6ab41029ca0ad`
- `origin/SECURITY_SETTINGS` matched that HEAD at preflight and at the final local check. No commit or push was made.
- The seven R10 source changes remain uncommitted. The requested report and ignored evidence were added after the QAC deferral.
- `git diff --check` found no whitespace errors; Git reported only the existing LF-to-CRLF warning for `workload.S`.

The R9 run metadata records source HEAD `e325bbc349245b093a8e8449df7c97a9e4aa80db`. Its actual kernel and pilot SHA-256 values match the R8 candidate manifest and the copied R9 ESP. The change from that R9 source HEAD to `97daf28` is the R9 report only. R10 explicitly rebuilt the affected proof objects and pilot from the current source tree instead of treating the R9 source-head field as evidence of a fresh binary build.

## R10 probe design

The comparison mask is `0x0000000000000AD5`: CF, PF, AF, ZF, SF, OF, and IF. Its arithmetic subset is `0x00000000000008D5`.

| Pattern | Arithmetic operation | Expected arithmetic flags | Expected value under mask, with IF |
|---|---|---|---:|
| 1 | `0xFF + 1` | CF, PF, AF, ZF | `0x255` |
| 2 | `0x7F + 1` | AF, SF, OF | `0xA90` |

Each pattern runs a configurable, finite 50,000,000-iteration loop; CMake rejects values outside 1 through 1,000,000,000. Before measurement, the assembly records the original flags, verifies IF=1 and DF/TF=0, creates the requested pattern with `ADD`, reads back the actual arithmetic bits, then restores that captured initial RFLAGS value. The measured interval is only the `LOOP` instruction. It reads no data, makes no calls, and changes no RFLAGS bits. `PUSHFQ` immediately follows the loop to capture the final value before storing it.

The built ELF disassembly is preserved in `out/validation/security3g-r10/rflags-probe-disassembly.txt`. At link-time addresses `0x202E41`–`0x202E43`, the interval is one `LOOP` instruction encoded `E2 FE`; `PUSHFQ` at `0x202E43` is the next instruction. The loop uses RCX, terminates at zero, and is capped by the caller and assembly checks. The function uses only volatile GPRs, makes no calls, balances its temporary flag-stack operations, and leaves caller shadow space untouched. A hosted ABI wrapper verified 16-byte call alignment, restored RSP, and RBX/RBP/RSI/RDI/R12–R15 preservation (`mask=0x7FF`).

The probe restores the original readable flags before returning to C++. The result comparison includes the tested mask, DF, TF, IOPL, and fixed bit 1 for restoration checks. DF and TF must be clear; IF must be set. Reserved bits and other flags are not part of the measured `0xAD5` comparison. IOPL is restored from its captured original value but is not included in the timer comparison mask. NT, RF, VM, AC, ID, reserved bits, and platform-specific state are not deliberately changed or independently qualified. VM is not an applicable long-mode state for this probe. No claim is made that all raw 64 RFLAGS bits were tested.

## Interrupt and scheduler review

`kernel/core/interrupts.cpp` installs IRQ gates with type attributes `0x8E` and sets IRQ0's IST field to zero. Here zero means no alternate IST stack: the same-CPL IRQ frame and continuation remain on the interrupted Native ELF stack. The proof-only IRQ stub passes the CPU-saved RIP to the dispatcher; after ten saved GPRs, `80(%r12)` addresses the hardware frame's RIP. Probe IRQ counters increment only if that saved RIP is in `[loopBegin, loopEnd)`. Timer-switch and resumption counters increment only after the parked timer continuation is selected again.

The timer-specific context switch does not add `POPFQ` or speculative `STI` operations. The interrupt gate clears IF on entry. The first timer transfer enables IF for the root scheduler. Before dispatching a saved timer continuation, `dispatchOne` executes `CLI` and keeps IF masked when `savedFromTimerInterrupt` is true. The restored handler unwinds on the application stack, and `IRETQ` restores the CPU interrupt frame's RFLAGS and IF. This preserves the R9 distinction: the saved stack pointer belongs inside the pilot stack; the continuation RIP is a kernel-text return address.

No scheduler eligibility expansion was made. The added saved-RIP instrumentation is guarded by `GXOS_SECURITY3G_TIMER_PREEMPTION_GUEST_PROOF` and remains restricted to the existing controlled pilot path.

## Offline checks

- Clang 22.1.8 built the freestanding AMD64 Native ELF pilot with 32 original workload passes and 50,000,000 loop iterations per pattern.
- The hosted assembly probe passed both patterns and the zero-count control. Its captured initial/final pattern bits matched in both cases; the hosted run did not provide timer preemption evidence.
- The hosted ABI wrapper passed call alignment, stack restoration, and all eight nonvolatile GPR checks.
- `tests/native_elf_layout_test.cpp`: all 9 alignment cases passed.
- `scripts/test-native-elf-security-policy.ps1`: passed with zero failures.
- `scripts/run-native-abi-layout-test.ps1`: passed.
- `tests/qac_development_launcher_contract_test.ps1`: all 80 checks passed.
- Kernel proof objects for `interrupts.cpp`, `native_scheduler.cpp`, and `native_elf_baremetal.cpp` were recompiled with the AMD64 freestanding flags and proof macros, then linked and converted using the kernel Makefile's PE-to-ELF rule. The response file records 175 object inputs, including the three R10 objects. Unaffected qualified objects were reused. There were no compile or link errors. The compiler emitted existing `extern` initialization, enum conditional, and unused-function warnings in the touched translation units; none point into the new probe or proof-counter code.
- The original workload assembly was not changed. Its 32-pass expected checksum remains `0xE9B4358A6BD589A0`; R10 guest execution has not yet confirmed that checksum.

## Isolated candidate

Candidate root: `out/validation/security3g-r10/candidates/rflags-loop-32-pass/`.

The 52-file ESP starts from the preserved R9 positive ESP. Only `kernel.elf`, the SchedulerPreemptionPilot ELF, and `build-identity.txt` differ in that ESP. A fresh writable VARS copy is prepared separately for every run.

| Artifact | SHA-256 |
|---|---|
| Kernel ELF | `3c8f269c26aebbf0de415c7df6b6818bf7977975ba437941e13da18baef0fd25` |
| Pilot ELF | `cae267ad0db1ec2a258eeb7c7ba34785594726e2abb35791f8da3d270decd91f` |
| Bootloader | `b80db0395234b037c881a0a80bb9a12d9581ed8f112486c4c85dbfaa2c43f0ea` |
| Ramdisk | `8abc0482c83c2c00d55377506bde6c64f245bcfc2943788271ca64f7f18195fb` |
| OVMF VARS template | `5d2ac383371b408398accee7ec27c8c09ea5b74a0de0ceea6513388b15be5d1e` |
| ESP tree (52 files) | `6b37484af18ed4c71718d52c06dc11d348663b9df65a9e8f4179d787b2f89bd6` |
| QEMU 11.0 executable | `a930e028f93d0fa47e4d58bdad2432f7466dc2b6af0ae376f77ef7a298ffdd02` |
| OVMF x86_64 CODE | `33090cc07675baa5190d9f1e84bf5176b33bcbfa9bacac522961150cdb6dbb2a` |
| QAC CLI at `D:\dev\QAC` | `268dfe0a8a315aa2912c67665df77061f51609b65a94a0596024c12b114800f0` |

The positive configuration is `-machine pc,accel=tcg -smp 1 -m 1024M -cpu max`; the negative candidate uses `qemu64`. QEMU's installed VARS template hash matches the copied template used with the x86_64 OVMF CODE file. Candidate identities and source/build hashes are recorded in `candidate-manifest.json`, `r10-source-manifest.json`, and `kernel-link-inputs.json`.

## QAC preflight and deferred work

At `2026-12-04T14:17:56Z`, the coordinator was online and owned by the current user, but exclusive acceptance was unavailable:

- Coordinator PID `13956`; verified image under `D:\dev\QAC`.
- One managed QEMU, PID `4892`, owned by verified QAC process PID `16324`; zero foreign QEMU processes.
- Reservation `310a851d1be644fbac6e0bc855f1bf29` was `Running`.
- Reservation `0d1aadf5ed0f4dabb998d7fdee154a8e` was `Waiting` at queue position 1.

The R10 runner stopped at its initial preflight and printed `SECURITY3G_R10_QAC_DEFERRED`. It did not request or join the queue, start QEMU, connect to the other guest's QMP endpoint, cancel another reservation, or restart QAC. There is no R10 reservation, child PID, QMP endpoint, QEMU exit code, or release to report. The preflight record is `out/validation/security3g-r10/qac-deferred-positive-20261204T141756Z.json`.

Because the R10 kernel changed, R9's `qemu64` rejection is not reused as R10 negative evidence. The positive timer-preemption guest, negative `qemu64` guest, desktop rendering/input observations, guest RFLAGS values and per-pattern switch counts, GPR/SIMD checks, checksum, lifecycle cleanup, and QAC release remain outstanding. R9 measurements remain inherited history only.

## Readiness

SECURITY3G-R10 is **not yet accepted** and SECURITY3G is **not ready to transition toward SECURITY3H**. Resume with the preserved candidate when QAC reports the exclusive acceptance lane is available. Run the positive guest first and the `qemu64` negative guest under separate fresh VARS copies, using the R10 runner's preflight before each execution. Do not start SECURITY3H automatically.
