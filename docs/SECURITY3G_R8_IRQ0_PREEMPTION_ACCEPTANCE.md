# SECURITY3G-R8 IRQ0 Preemption Acceptance

**Outcome: `SECURITY3G_R8_PREEMPTION_PARTIAL`**

The IRQ0 stack correction was guest exercised and the pilot advanced through its measured workload while the trusted service context made progress. That run stopped on a separate Native ELF load-alignment fault after the workload END marker. A focused loader repair and proof-only scheduler telemetry were built and passed targeted offline regressions, but the repaired R8 candidate has not yet been guest tested. Full timer-preemption acceptance is pending.

## Repository and preserved baseline

- Repository: `E:\dev\guideXOSServer_SECURITY_SETTINGS`; branch: `SECURITY_SETTINGS`.
- Starting local and GitHub branch HEAD: `7812e254dfd6cebf82f0eb9175e2bc973d3641f5`; expected parent: `48eb6b021ed355675a47143f2c82e511ea4b851d`.
- Starting worktree was clean. `git fsck --full` reported no object issues.
- The R7 corrected candidate was independently checked before running: kernel SHA-256 `0896BDB96F55F14BFD470818FAF12A0D0A1B7E54FE4B8A7DABAC0C98254D596F`, pilot SHA-256 `FB19B9E771F27FEE7D266DCDBAEAAA545980ED0033B2292A28808CB014DD6706`, and 52-file ESP tree SHA-256 `34cdb6d63f4f10fe30d45795144ba2d63abb33d540d3d3e5f9e6ab60c9d06baa`. Its manifest and source-patch provenance match the committed R7 correction. The frozen R6 and R7 diagnostic artifacts were not changed.
- R7's guest used the corrected R7 kernel candidate, not the original diagnostic kernel. Its preserved launch, result, QMP, serial, and QAC records are under `out/validation/security3g-r8/evidence/initial-positive-run/`; the full run directory remains under `out/validation/security3g-r7/runs/`.

## Guest run and observed result

The corrected R7 candidate was admitted through QAC while the coordinator was initially empty. The owned reservation was `62d83ddd42ac42408d57a103a295f1b6`, CLI PID `25148`, and QEMU child PID `23120`. The owner, direct child, and QMP listener were verified. QEMU 11.0.0 used `-machine pc,accel=tcg -smp 1 -m 1024M -cpu max`, the verified OVMF CODE image, an isolated writable ESP, and a fresh VARS copy. QAC reported child exit 0 and released this reservation.

The guest completed UEFI boot, kernel and desktop initialization, IDT/PIC and PIT setup, scheduler initialization and self-test, Native ELF initialization, production pilot discovery, and authentic pilot launch as runtime `0000000000000003`. It reported `XCR0=0x7` and 832 bytes of enabled XSAVE state. The IRQ0 handler was registered and unmasked; the PIT was configured at approximately 100 Hz.

The pilot emitted workload BEGIN and END markers 9,376.526 ms apart by host observation. Four `service-progress-during-app-suspension` records appeared during the pilot interval, with trusted dispatch counts increasing from `0xED` through `0xF0`. This establishes useful system-service progress while the pilot was suspended and resumed far enough to finish the workload. The original R7 saved-pointer rejection did not recur in this run. However, that kernel did not emit R8's per-resumption stack record, so this run does not provide the exact saved-SP, continuation, stack-guard, or pilot-only timer-switch counters required for acceptance.

Immediately after workload END, the pilot faulted with `#GP` (vector `0x0D`, error `0`) at runtime RIP `0x6578A4`, with RSP `0x66AFD0`. The reported pilot scheduler stack was `0x65B470..0x66B470`; the fault RSP was within it, 0x4A0 below the top. This is the app fault state, not a captured scheduler saved-SP record. No pilot checksum/result, GPR/SIMD comparison, normal lifecycle completion, scheduler-stack reaping, or desktop input callback was reported. QMP acknowledged an Escape input event, but the guest did not report processing it; desktop responsiveness therefore remains unproved. The runner sent QMP quit after the fault; it did not verify ACPI powerdown.

## Fault diagnosis and focused repair

The faulting RIP maps to ELF VMA `0x20146C`, where the pilot executes `movaps xmm0, XMMWORD PTR [rax]`. The referenced aligned static object is at ELF VMA `0x203040` in `.rodata`, whose section alignment is 32 bytes. Its runtime address was `0x659478`, which is 8 modulo 16 and therefore invalid for this `movaps` memory operand.

The Native ELF loader allocated its image with `new[]` and used that address directly as the runtime image base. The pilot's `PT_LOAD` segments declare `p_align=0x1000`; the observed relocation base `0x656438` minus minimum VMA `0x200000` produced load bias `0x456438`, whose low 12 bits are `0x438`. The loader copied all segment contents but did not preserve the ELF load-bias alignment. This explains the post-workload general-protection fault independently of IRQ continuation stack ownership.

The repair in `kernel/core/native_elf_baremetal.cpp` validates ELF `p_align` power-of-two and offset/VMA congruence, allocates enough padding, and places the runtime image so the load bias satisfies the maximum segment alignment. It retains the raw allocation pointer for every cleanup path. The calculation and segment-alignment checks live in `kernel/core/include/kernel/native_elf_layout.h`, with nine hosted regression cases in `tests/native_elf_layout_test.cpp`.

The proof build also adds at most four `[NATIVE-SCHEDULER-R8] timer-resumption` records, only after a timer continuation has returned successfully to the pilot. Each record reports scheduler slot/runtime ID, saved SP, stack bounds, saved return continuation, headroom, saved-stack validity, guards, aggregate IRQ0/PIT/timer/preemption counters, and interrupt/preemption state. This instrumentation is gated by `GXOS_SECURITY3G_TIMER_PREEMPTION_GUEST_PROOF`; it is absent from ordinary builds. The R8 candidate must be guest run to collect this evidence.

## R8 candidate identity

The prepared positive candidate is `out/validation/security3g-r8/candidates/irq0-stack-fix-loader-aligned-positive-32-pass/`:

| Artifact | SHA-256 |
| --- | --- |
| Kernel ELF | `51F34F84E4BFC43A2088F0B46BA30FB107B60661F1B38E133D35C0385B38B6EC` |
| Pilot ELF | `FB19B9E771F27FEE7D266DCDBAEAAA545980ED0033B2292A28808CB014DD6706` |
| UEFI bootloader | `B80DB0395234B037C881A0A80BB9A12D9581ED8F112486C4C85DBFAA2C43F0EA` |
| Ramdisk | `8ABC0482C83C2C00D55377506BDE6C64F245BCFC2943788271CA64F7F18195FB` |
| VARS template | `5D2AC383371B408398ACCEE7EC27C8C09EA5B74A0DE0CEEA6513388B15BE5D1E` |
| ESP tree (52 files) | `9a7a1d9de24c633c41b6071064a2cfb583dd2837ea3c5ef67e4dd25f002435f2` |

The ESP digest was recomputed and matches its manifest. Compared with the preserved R5 ESP, only `kernel.elf`, `build-identity.txt`, and the pilot ELF differ. The R7 candidate tree still hashes to its original `34cdb6...` identity. QEMU SHA-256 is `A930E028F93D0FA47E4D58BDAD2432F7466DC2B6AF0AE376F77EF7A298FFDD02`; OVMF CODE is `33090CC07675BAA5190D9F1E84BF5176B33BCBFA9BACAC522961150CDB6DBB2A`; the installed VARS template matches the candidate VARS SHA above. The R8 manifest records source base `7812e254...` plus patch SHA-256 `2938E52B9EA8842AC73AA710A73436D5D860F2109965B993F252F8F44542FF12`.

The verified R8 source repair commit is `05fc005de2e8d2cecf098130794d8cd099f1549d`, directly after the starting HEAD. The acceptance record is a separate documentation change; no source files changed after that repair commit.

## Offline regressions

- Hosted `native_elf_layout_test.cpp`, compiled with `-Wall -Wextra -Werror`: all 9 cases passed, including invalid alignment rejection, load-bias placement, insufficient padding, and negative load bias.
- Freestanding AMD64 compilation succeeded for `native_elf_baremetal.cpp` and `native_scheduler.cpp` in both ordinary and guest-proof configurations. The compile retained existing warnings in `native_elf_baremetal.cpp` (initialized `extern` declarations, enum/non-enum conditionals, and unused helpers); no new compile errors occurred.
- `git diff --check` passed before the source commit.
- A full `mingw32-make` did not reach kernel compilation because the checkout's Mbed TLS profile is incomplete and requests `scripts/bootstrap-mbedtls.ps1 -Install`. The affected objects were compiled directly with the repository's freestanding AMD64 flags and the focused kernel was linked from the preserved guest-proof object set. The resulting kernel hash is recorded above. No Mbed TLS source or configuration was changed.

Fresh audit and regression records are in `out/validation/security3g-r8/evidence/candidate-audit.json`, `regression-results.json`, `native-elf-layout-test.txt`, and `loader-alignment-diagnosis.txt`.

## QAC disposition and remaining acceptance

The QAC snapshot at `2026-11-29T17:26:57Z` found the coordinator online with one unrelated verified acceptance reservation `8123c8b07e474b859352460b8c022d0a` (owner CLI PID `25172`, QEMU child PID `29300`) and one queued reservation `1d74141cebcd4b83a8091ada8c5cd49a` (owner CLI PID `20072`). There was one managed QEMU process, zero foreign QEMU processes, and no available exclusive acceptance lane. The snapshot is preserved in `out/validation/security3g-r8/evidence/qac-before-retest.json`. No R8 reservation was requested, no guest was terminated, and the coordinator was not restarted.

At the final read-only check (`2026-11-29T19:47:13Z`), the same verified reservation and QEMU child were still active. Its queued request had cleared, but the acceptance lane remained occupied; `qac-final-state.json` preserves the updated status, list, queue, and process snapshot.

The prepared R8 runner performed another final preflight at `2026-11-29T19:49:01Z`. A new verified reservation `854013809f654f1ab252e6bcb4c27437` had started (owner CLI PID `22196`, child PID `17344`), so it wrote `SECURITY3G_R8_QAC_DEFERRED` with `localQemuCount=1` and submitted no request. By `2026-11-29T19:50:34Z`, that reservation remained active and two requests were queued (`a0923d437e114c5b9faa13f142aa4b3c`, owner PID `27860`; `01e57a4b03264d35ab86570b454fd6e1`, owner PID `22760`). The runner's preflight and the follow-up owner snapshot are preserved under the matching run directory and in `out/validation/security3g-r8/evidence/qac-after-deferred-attempt.json`.

The final snapshot at `2026-11-29T19:53:45Z` showed reservation `a0923d437e114c5b9faa13f142aa4b3c` running under owner CLI PID `27860` with QEMU child PID `4968`, plus queued reservation `01e57a4b03264d35ab86570b454fd6e1` (owner PID `22760`). There was one managed QEMU, zero foreign QEMU, and no eligible acceptance lane. The current status, list, queue, and process identities are in `out/validation/security3g-r8/evidence/qac-final-state.json`.

The R8 aligned candidate has therefore not been guest run. The unsupported-CPU `qemu64` negative guest was not run because the positive candidate did not pass. The current phase proves useful R7 IRQ0-path progress and diagnoses a separate loader fault; it does not accept timer-driven preemption.

When the QAC acceptance lane and queue are both clear, run the prepared R8 positive candidate with a fresh writable VARS copy. Require valid saved-stack records and multiple successful timer switches/resumptions, alternate-context execution, intact GPR/XSTATE/checksum, service and desktop progress, normal pilot completion, and stack/resource cleanup. Only after the positive gate passes should the `qemu64` negative qualification run. Do not start SECURITY3H from this partial result.
