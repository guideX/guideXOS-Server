# S22R34 Extended-State Guest Qualification

**Classification: DIAGNOSTIC — NOT PUBLIC RELEASE**

This report preserves the QAC guest evidence for the S22R34 candidate under `D:\CodexArtifacts\S22R34`. S22R34 is not qualified for public release, arbitrary Native ELF execution, general application isolation, or SMP scheduling.

## Provenance and current candidate

- Repository: `D:\dev\guideXOSServer`
- Branch and starting commit: `main`, `9634a89dcc377e8f90d260482b4a132e333316f2`
- Live GitHub `main` was read through the GitHub API and matched the starting commit before implementation.
- Historical checkout `E:\dev\guideXOSServer` and accepted S22R33 artifacts were preserved.
- Current candidate ISO: `D:\CodexArtifacts\S22R34\candidate-diagnostic-s22r34-20261203\artifacts\guideXOS-S22R34-PROCESSOR-STATE-DIAGNOSTIC-NOT-PUBLIC-RELEASE.iso`
- Current candidate ISO SHA-256: `8076911a7b2b12bd0ed548fe44aee2f12e5865aaf16562dbda555a13bbd6e199`
- Current embedded ESP SHA-256: `8ff5467811da47b1ac857d04fb23e298f4dd1fa5e05a571a46d2622e9f9bc09a`
- Current diagnostic ELF SHA-256: `73998cd9f1e094c8fe57754b0d1c3f91483c962c8a8182141f981d08875a6421`
- Current diagnostic PE SHA-256: `49fbe71121d902bf7ac792fd445aa22599cd1ab282f007a565c9f46833441a1d`
- Current source-delta manifest SHA-256: `24e1249af89bdd458a22eccaabdbb4b1fe1d6f830b8fb4ea09e0de38c1093c74`
- Hosted contract test executable: `D:\CodexArtifacts\S22R34\hosted-contract\amd64_extended_state_contract_test.exe`; SHA-256 `61b30bbb0bd906d64b7f3bea20941c9cc7928f7b6aa707e90793fe2f1f225335`; compiled and exited with code 0
- BootInfo v3 UEFI loader `EFI/BOOT/BOOTX64.EFI` SHA-256: `ac55ce9ed59f09ab4489b944fab31176b97691f1702c5da4150655fc1455772d`
- Read-only RAMDISK SHA-256: `ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05`
- Toolchain: MinGW-W64 GCC/G++ 15.2.0, GNU ld 2.46.0.20260210, NASM 2.16.03
- Pinned TLS dependencies: Mbed TLS 4.1.0 and TF-PSA-Crypto 1.1.0, with three guideXOS integration patches
- Compiler profile: `GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE`, kernel SIMD disabled, no red zone

The accepted S22R33 diagnostic ISO SHA-256 `d7bd1e6845b321c84c0a2d96ae99474340daffb76ccc13fada9d6cae3bf2358c` is preserved at its historical location and was not overwritten.

The candidate uses a fresh disposable copy of accepted S22R22 user data. Its source image SHA-256 was `3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148`; the source remained unchanged in the recorded runs. The ISO and UEFI firmware were read-only. QMP confirmed one `qemu64` vCPU with XSAVE and AVX exposed, no network device, and the intended ISO, firmware, and disposable user-data attachments.

## Qualification environment

- Managed coordinator: guideXOS QAC 2.0.0 at `D:\dev\QAC`
- CLI: `D:\dev\QAC\src\GuideXOS.QAC.Cli\bin\Debug\net10.0-windows\GuideXOS.QAC.Cli.exe`
- QEMU observed through QMP: `v11.0.0-12122-ga4bb4b10c9`
- Machine: `pc,accel=whpx`; one vCPU; CPU model `qemu64` with `+xsave,+avx`
- Serial: stable guideXOS diagnostic console
- Network: disabled
- Firmware and ISO: read-only
- Guest data: per-attempt disposable image; never the accepted source image

Every actual QEMU launch was made as the direct child of an exclusive QAC acceptance reservation. No unmanaged QEMU process was launched and no other owner’s reservation was interrupted. QAC returned to zero managed sessions after attempts 2, 3, 5, and 6. Attempt 4 was stopped through the runner after diagnostic logging prevented useful progress; QAC also returned to zero sessions. Attempt 1 correctly refused to start while another acceptance reservation was active and acquired no reservation.

## CPU feature evidence

Attempt 6 reached the S22R34 feature gate after the S22R33 baseline passed. The guest reported:

```text
CPUID.XSAVE=1 OSXSAVE=1 XCR0=0x7 XCR0-components=0x1F
format=XSAVE enabled-mask=0x7 size=0x340 alignment=0x40
AVX=enabled XSAVEOPT=supported-unused XSAVEC=supported-unused
```

This is the QAC guest's runtime observation. The candidate uses the enabled x87/SSE and AVX/YMM components, the CPUID-derived 832-byte area, 64-byte alignment, and eager XSAVE/XRSTOR. Optional save variants are not used. Final qualification must be tied to the current ISO hash listed above; attempts 2–6 used earlier, separately identified images.

## Guest gates

| Gate | Result so far | Evidence and limit |
|---|---|---|
| A — existing baseline | Passed on attempt 6 | Boot, filesystem/package readiness, CPL3, S22R30–S22R33 sequence, and frame baseline passed before S22R34. The final candidate still requires a fresh full run. |
| B — kernel entry | Partial on attempt 6 | Both extended-state tasks executed the actual `int 0x81` probe. Each observation showed IST index 0, task-owned TSS RSP0, actual hardware frame on the expected stack, correct task CR3, supervisor mapping, and intact canary. The same run exposed incorrect FS/GS bases during task execution; the current candidate reorders initial selector/base setup and awaits a fresh guest result. Timer and exception gates remain IST-backed. |
| C — extended state | Partial on attempt 6 | The guest ran distinct x87, SSE/XMM, MXCSR, and AVX/YMM payloads. At the completion check, x87 value/control/status, XMM, MXCSR, YMM, iteration output, checksum, and marker matched. Attempt 6 failed only the two task FS/GS-base checks. The current candidate includes the selector-order correction and awaits requalification. |
| D — fault and cancellation | Not reached | The S22R33 fault and cancellation baseline passed. The S22R34 extended-state fault and cancellation scenarios were not exposed because the extended multitask completion gate failed first. |
| E — whole-system continuation | Not attempted | No desktop, Settings, keyboard/mouse, authorized PacMan, or data-document smoke test was completed in these runs. |
| Guest shutdown and persistence | Not demonstrated | Attempts that reached a failure were stopped by host QMP quit; QMP recorded `guest=false`, `reason=host-qmp-quit`. Attempt 4 was interrupted through the runner before QMP shutdown. No guest-originated shutdown or persisted-document claim is made. |

## Failure history and corrections

All attempt directories are retained below the candidate root.

1. **Attempt 1 — preflight refusal.** The runner observed a different active managed acceptance session. It acquired no reservation and preserved the refusal evidence.
2. **Attempt 2 — initial state mismatch.** S22R33 and the feature gate passed. The S22R34 scheduler failed at the extended-state completion gate. The build lacked a failure detail for the short-circuited output predicate.
3. **Attempt 3 — added diagnostic build.** The first diagnostic hook still did not cover the common workload-output checks, so the failure detail was absent. The runner preserved the failure and QAC released cleanly.
4. **Attempt 4 — diagnostic logging too early.** Work/state diagnostics ran on each incomplete timer tick, producing repeated serial traffic before the task reached its exit. The run was interrupted through the runner and QAC returned to idle. The hook was restricted to the expected exit RIP.
5. **Attempt 5 — RAX clobbered by payload.** Failure-only telemetry isolated the sole common-output mismatch to RAX. `FNSTSW AX` captured x87 status by overwriting the low 16 bits of the loop count after the result was stored. The generated payload now uses memory-form `FNSTSW [RDX+56]`, preserving RAX.
6. **Attempt 6 — initial FS/GS bases reset.** The x87/SSE/AVX outputs and common workload results passed. State telemetry reported only FS/GS mismatch (`flags=0x60`); both bases were zero. The initial-entry assembly wrote task bases before loading FS/GS selectors, and those selector loads reset the bases. The current candidate loads selectors first, then writes task bases. The hosted contract now rejects zero task bases. Attempt 6 did not qualify the corrected current ISO.

## Current disposition

The current ISO is staged and independently verified, and the hosted AMD64 extended-state contract executable exits successfully after the FS/GS correction. The current artifact has not yet completed its final QAC guest run because another verified acceptance session is active. That reservation is being preserved. Until the current ISO passes Gates A–D, the overall outcome remains **Outcome B — `PROCESSOR_STATE_FOUNDATION_PARTIAL`**; Outcome A is not claimed.

The final report must append the current ISO’s QAC reservation and child identity, gates A–E, exact guest shutdown status, desktop/data results, and post-run QAC status. A host QMP quit must not be reported as guest shutdown. Any optional CPU feature not actually enabled in the final guest must remain explicitly unqualified.
