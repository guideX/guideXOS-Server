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

## S22R34R1 closeout — 2026-12-04

This section is the current R1 status. The preceding Current disposition records the separate 2026-12-03 snapshot and is retained as history.

### Source baseline and corrected transition

- Repository: D:\dev\guideXOSServer. Local branch main was clean at the start of this closeout.
- Source HEAD: 079212c87b0809bbab6e1f6cdc89ea8e2371af0f, parent 9634a89dcc377e8f90d260482b4a132e333316f2. GitHub reports main at the same commit.
- The current candidate source-delta manifest is SHA-256 24e1249af89bdd458a22eccaabdbb4b1fe1d6f830b8fb4ea09e0de38c1093c74. All nine files listed in that manifest match the current checkout.
- Source and final-candidate disassembly show kernel FS/GS capture before selector changes, then DS/ES/FS/GS selector loads, then the task FS/GS base MSR writes, then the IRETQ frame. No segment-selector write follows the task-base writes before IRETQ. The scheduler return helper selects the incoming generation-bound bases; the kernel exit path loads kernel selectors before restoring kernel FS/GS bases.

### Candidate identity

The corrected candidate was not rebuilt or modified during R1. Its actual hashes match the expected component identities:

| Component | Actual SHA-256 | Result |
| --- | --- | --- |
| Diagnostic ISO | 8076911a7b2b12bd0ed548fe44aee2f12e5865aaf16562dbda555a13bbd6e199 | Match |
| Diagnostic ELF | 73998cd9f1e094c8fe57754b0d1c3f91483c962c8a8182141f981d08875a6421 | Match |
| Diagnostic PE build artifact | 49fbe71121d902bf7ac792fd445aa22599cd1ab282f007a565c9f46833441a1d | Match |
| Embedded ESP image | 8ff5467811da47b1ac857d04fb23e298f4dd1fa5e05a571a46d2622e9f9bc09a | Match |
| UEFI loader in candidate ESP | ac55ce9ed59f09ab4489b944fab31176b97691f1702c5da4150655fc1455772d | Match |
| RAMDISK in candidate ESP | ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05 | Match |

The ISO verifier receipt identifies the embedded UEFI image at LBA 32 with 90,177,536 bytes. Hashing that byte range directly from the ISO reproduced the expected embedded-ESP digest; the staged UEFI_BOOT.IMG has the same digest. The diagnostic PE is a separate build artifact and is not embedded in the ESP.

One older receipt, build-evidence/identities.txt, does not describe these final component files: it lists the earlier ELF hash b39fd453db387c80e87c95b6386f6e26754f256cab772441319d147a7cb363ff, PE hash 7504f4f0390cbda0fc3679f31df60be53554be711721d790845a52813ccfa4b7, and source-delta hash da7432d9f0b087f84433586a5eb3240bd7872f27b37af9de07cce9e56ce6062b. That receipt is preserved unchanged as historical evidence. The current candidate, current source-delta manifest, and actual embedded ISO contents were verified independently above.

### Default-off and diagnostic builds

- A fresh isolated AMD64 kernel build used GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE with CPL3_DIAGNOSTIC, CPL3_FAULT_RECOVERY_DIAGNOSTIC, S22R30_TIMER_PREEMPTION_DIAGNOSTIC, S22R31_CPL3_TERMINATION_DIAGNOSTIC, S22R32_MULTITASK_DIAGNOSTIC, S22R33_ISOLATION_DIAGNOSTIC, and S22R34_PROCESSOR_STATE_DIAGNOSTIC all set to zero. It passed. ELF SHA-256: 111ed019e21a9d3e12b55865021a66322b6b9fea5bdd5e7fe0a6fc2d207c82ae. PE SHA-256: cb3892e1f2a0db56adba0266962a115e4b7ac386f794d49f6debc912acb2d52a.
- The default-off build log contains no CPL3 or S22R34 diagnostic define and no AVX compiler flag. The source build keeps the public-preview kernel flags, including no red zone and no MMX/SSE compiler code generation.
- A fresh Release UEFI loader build passed in an isolated output directory. Its SHA-256 is 4e7d4a5021048d0bb4050d32168fa64b617445604e4ec0d414176e36adde3f1e. This separate build was not substituted for the candidate loader and did not alter the accepted ISO.
- A fresh diagnostic-on build with -fstack-usage passed. It produced 163 .su records; its ELF SHA-256 is identical to the candidate diagnostic ELF. Its separately linked PE is 122b53dd9f0bc8cc63eca55fc73c5ddaf29c58f10fa6e90002b0674ff033fbd6 and was not substituted for the candidate component.
- Kernel ELF/PE symbol audits passed for both fresh builds with no relocations or imports. The Native ELF policy regression passed with zero failures; the read-only approved PacMan package remains accepted, while writable, altered, unexpected, or ambiguously mounted packages fail closed. The release RAMDISK mount test passed all 9 checks, including trusted /Apps enumeration and the approved package identity.
- The first default-off invocation selected the Git shell for a Windows-specific make recipe and stopped before compilation. Its log is retained. Re-running with SHELL=cmd.exe passed; no source change was needed.

### Hosted contracts and storage regressions

| Area | R1 result |
| --- | --- |
| Extended-state contract: CPUID/OSXSAVE/XCR0 rules, XSAVE/FXSAVE formats, masks, sizing, alignment, ownership, task bases, and RSP0 predicates | PASS |
| Protected task, timer IRQ, scheduler context, exception recovery, task termination, selective cancellation, and off-stack cleanup contracts | PASS |
| Memory foundation and repeated frame/address-space teardown | PASS |
| Native ELF security and trusted package admission | PASS, zero failures |
| RAMDISK integrity diagnostic | PASS |
| Release RAMDISK, root VFS, /Apps, and approved PacMan package | PASS, 9/9 |
| VFS mount-table integrity | PASS, 19/19 |
| Hosted VFS reads | PASS, 4/4 |
| UserDataVolume policy | PASS |
| FAT/VFS persistence on a writable disposable copy | PASS, 44/44 |

The accepted source data image was verified as 3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148 before and after the FAT/VFS test. The test changed only its disposable copy. These hosted checks do not establish hardware delivery, guest shutdown, or guest-originated persistence. Existing warnings in unchanged FAT/ext4 code did not fail the hosted tests.

### Stack audit

The diagnostic stack-usage build emitted 163 per-function .su records. Key GCC frame sizes were: run_s22r33_isolation_diagnostic 576 bytes; entry-probe dispatch 256; handle_s22r30_irq0 240; prepare_s22r34_user_return 128; S22R34 IRQ0 and exception entry helpers 64 each; FS/GS capture 64; and task resource validation 144. These are per-function figures, not a complete additive call-chain proof.

Assembly review recorded the additional entry costs separately. The user-entry probe saves 15 GPRs (120 bytes), aligns RSP to 16 bytes, reserves 32 bytes of Microsoft x64 shadow space, calls C++, restores RSP from the saved frame pointer, and returns through IRETQ. The timer stub normalizes vector/error slots, saves 15 GPRs, aligns the call stack, reserves shadow space, and calls the dispatcher. The CPL3 exception entry frame is 176 bytes (15 GPRs, vector/error pair, and five-word hardware frame); dispatch then switches to a distinct 16 KiB exception stack, aligns it, and reserves 32 bytes of shadow space. Nested exception entry is guarded and halts on unsafe nesting.

Each task owns a 16 KiB RSP0 stack. Timer and exception gates remain IST-backed; the scheduler, lifecycle, and exception stacks are separate 16 KiB regions. Extended-state buffers are kernel allocations rather than call-stack storage. The existing boot stack budget guard passed. Its selected CPL3 fault lifecycle path measured 3,448 of 16,384 bytes with 12,936 bytes headroom, including the script's interrupt, boot-entry, and unmodeled-call reserves. Unrelated paths remain high: the Settings Display guarded path is 11,528 bytes with 4,856 bytes headroom, and the legacy Display Options guarded path is 11,912 bytes with 4,472 bytes headroom. No whole-kernel stack-safety claim is made, and the budget guard does not model every S22R34 nested timer/scheduler/exception call chain.

### QAC admission and preserved attempts

The current QAC CLI status, list, and queue commands each returned exit code 2 with “Coordinator unavailable: Coordinator connection timed out or is unavailable.” No QAC reservation could be verified, so no R1 request was submitted and no guest was started. A local Windows process query returned no QEMU process, but that is not a substitute for QAC's live ownership census. The prior closeout's reservation 22338fb2c655425fafca7e5203dd38a9 is neither assumed active nor assumed released. No coordinator restart, force-clear, guest termination, reservation release, or QEMU launch was performed.

All six historical attempt directories remain present. Their recorded candidate ISO identities are:

| Attempt | Historical result | Candidate ISO SHA-256 | QAC reservation |
| --- | --- | --- | --- |
| 1 | Preflight refused before guest start | No guest candidate run | 7caca04ff0fb4ad082065b42a3b762f7 was the other active owner |
| 2 | Extended-state completion mismatch | 3f06f9ea6517234278fcb8391e37fef1c8c50b1cb6bf03edc1720ea7b087b394 | 379ac17c158344deb2821556ac30764b |
| 3 | Diagnostic output mismatch | dff432360d786ab3299ebaebb4c5ad2bdb6719d8c28ac18c5b8b3c184126e7b5 | 32323490586340de9d6380ed51c640c2 |
| 4 | Runner-interrupted diagnostic logging attempt | 2ed2eb585b5f4ee8b74d7dab442629c711db2e6b865cf7b713a1bd8dfd03472c | d4a0e76d07b2442d8b7bd728e01b9505 |
| 5 | x87 status capture clobbered RAX; corrected payload result preserved | 3fef282f6a35c7fa020d5f6cd66143b9502f80b1c5919cd76c4eeeda8e9e2b59 | 4425acd9b0794652a0d1bc5db8b864db |
| 6 | Workload state passed; FS/GS bases were zero | 3427252a20628071043e050c767550ceca8e218e3558cc939c6e9e5d54f3d39d | 248749d6a0534f59b540f754f54027b8 |

Attempt 1 acquired no reservation and launched no guest; the reservation shown is the verified session that blocked admission. Attempt 4 has its manifest and QAC logs but no final execution-summary file. These records are preserved without changing their outcomes. The corrected ISO hash 8076911a7b2b12bd0ed548fe44aee2f12e5865aaf16562dbda555a13bbd6e199 has not been run.

### Guest gates and whole-system results

| Gate | Historical evidence | R1 current candidate |
| --- | --- | --- |
| A — OS baseline | Passed before S22R34 on attempt 6 | Not rerun on the corrected ISO |
| B — kernel entry and FS/GS | Attempt 6 observed actual int 0x81 hardware frames on each task-owned RSP0, matching task CR3, supervisor mapping, and canary. It also observed FS=0 and GS=0 for both tasks and failed the task-base checks. | Selector ordering is verified in source and candidate bytes; per-task nonzero bases, timer-driven restoration, and kernel-base restoration remain unverified in a fresh guest. |
| C — extended state | Attempt 6 reported CPUID.XSAVE=1, OSXSAVE=1, XCR0=0x7, component mask 0x7, XSAVE size 0x340, and 64-byte alignment. Its x87, SSE/XMM, MXCSR, and AVX/YMM outputs and checksums matched before the final FS/GS gate failed. | No corrected-ISO guest rerun. Current guest feature exposure and A/B preservation are unknown. |
| D — fault/cancellation with live state | Not reached on attempt 6. The diagnostic source contains extended-state fault and kernel-owned cancellation scenarios, with a normal result-42 task between them. | Scenarios are present but were not exercised in a guest. |
| E — whole-system continuation | Not attempted for the S22R34 stateful run. | Desktop/input, Settings, PacMan interaction, and continued filesystem access remain unqualified. |

Attempt 6 results are evidence for its separately hashed predecessor ISO, not the corrected R1 candidate. The S22R33 integer-only fault/cancellation guest pass remains historical and is not evidence for extended-state survival.

No guest-originated shutdown or known-content guest document save/readback was demonstrated. Earlier guests ended through host QMP quit with guest=false. R1 performed no guest action. The hosted FAT persistence pass exercised a disposable host-side image copy only; it does not prove guideXOS guest persistence or power-loss durability. Desktop input, keyboard, and mouse were not tested in an R1 guest.

### R1 outcome and S22R35 prerequisite

R1 disposition is QAC_UNAVAILABLE. The underlying processor-state and kernel-entry qualification remains PROCESSOR_STATE_FOUNDATION_PARTIAL. The current source and ISO identity are prepared, and the selector-order correction is verified statically and in the candidate binary, but no corrected-ISO guest retest exists.

The exact remaining gates are: rerun Gate A on the corrected ISO; verify both tasks' nonzero generation-bound FS/GS bases before and after real timer switches; verify actual RSP0 entry and kernel FS/GS restoration; rerun x87/SSE and AVX preservation using guest-reported features; exercise live-state fault and cancellation with survivor-state and frame-accounting checks; then record Gate E, guest shutdown, and known-content persistence separately. Do not begin S22R35 processor-state expansion or general Native ELF multitasking until these limitations are resolved or retained as explicit boundaries.

No reservation was acquired, so there was no R1 QAC shutdown or release to perform.

## S22R34R1 managed-guest follow-up — 2026-12-05

This section is the latest closeout state and supersedes the earlier `QAC_UNAVAILABLE` disposition. It preserves all earlier attempt results and distinguishes the accepted processor-state gates from the still-unqualified whole-system work.

### Source and artifact identity

- Local repository: `D:\dev\guideXOSServer`, branch `main`, base HEAD `36b396fcc834a5dd976439c19a4c1f2e9d360776`, parent `079212c87b0809bbab6e1f6cdc89ea8e2371af0f`. GitHub `main` was independently read through the GitHub API and matched `36b396f`; the validated source delta used for the candidate has SHA-256 `7bb7b3d81abb82ef623c088e56254ded88b79293a83ad14f22aa19a26e931339`.
- Guest candidate: `D:\CodexArtifacts\S22R34\candidate-diagnostic-s22r34-state-handoff-init-window-20261205-qac\artifacts\guideXOS-S22R34-PROCESSOR-STATE-DIAGNOSTIC-INIT-WINDOW-TRACE-QAC-CANDIDATE-NOT-PUBLIC-RELEASE.iso`; SHA-256 `4cea913328ead8388fd616bd7f5673810d7f5d1e87c9d97718ac8398a9d07ef8`. The accepted 2026-12-03 ISO remains `8076911a7b2b12bd0ed548fe44aee2f12e5865aaf16562dbda555a13bbd6e199`.
- The accepted data source at `E:\CodexArtifacts\S22R22\persistent-data\guidexos-user-data.img` was verified before and after at SHA-256 `3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148`. The guest used a separate disposable clone.
- Fresh default-off Public Preview AMD64 ELF/PE hashes are `111ed019e21a9d3e12b55865021a66322b6b9fea5bdd5e7fe0a6fc2d207c82ae` and `c7cd0e15cb12c2f5eb1d0f87e9ff6984aa6a524b37a85ccc6c86555224aba3a9`. The diagnostic-off audit found no S22R34/XSAVE symbols or instructions and no ELF relocations or PE imports. The separate Release UEFI loader build passed; its SHA-256 is `4e7d4a5021048d0bb4050d32168fa64b617445604e4ec0d414176e36adde3f1e`. The candidate ISO was not replaced with that loader build.

### Managed QAC Gates A–D

Attempt 14 (`guest-qualification-attempt-14-20261205`) completed as `GuestAcceptedAndCleanedUp`, QAC exit code 0. QAC reservation `24018ae7c7534bb8ba554e84b36da71c` ran under `LEON2_RDT\guideX` (QAC CLI PID 26696) and was released cleanly. Admission used paused QMP; the verified configuration was UEFI, one vCPU, `qemu64,+xsave,+avx`, read-only diagnostic ISO, networking disabled, and disposable read-write `GXOS-DATA-V1` data image.

| Gate | Result | Guest evidence |
| --- | --- | --- |
| A — OS baseline | PASS | UEFI startup, trusted RAMDISK/root, `/Apps`, `GXOS-DATA-V1`, `/Documents`, `/AppData`, desktop initialization, result-42 task, S22R30–S22R33 sequence, and frame baseline all passed. |
| B — kernel entry and FS/GS | PASS | Tasks `0x00523600`/`0x00523601` had distinct nonzero FS/GS bases, verified across timer switching. Each executed `int 0x81` with a hardware frame on its task-owned TSS RSP0 stack; task identity/generation, CR3, supervisor mapping, bounds, and canary passed. Kernel bases were restored. |
| C — extended state | PASS for observed XSAVE/AVX guest | CPUID.XSAVE=1, OSXSAVE=1, XCR0 `0x7`, components `0x1f`, XSAVE mask `0x7`, area 832 bytes/64-byte aligned, AVX enabled. Distinct task state patterns and checksums passed with saves/restores 7/7 and 5/5. |
| D — fault and cancellation with live state | PASS | CPL3 #PF retired only A; B's state survived with 8 saves/restores. Kernel-owned non-cooperative cancellation retired A after progress; B survived with 7 saves/restores. Both reported zero state leaks, frame baseline, and a subsequent result-42 task passed. |

Attempt 13 reached the guest scenarios but ended `FailedOrIncomplete` because the then-stale runner expected two task results while the serial log contained four (the integer baseline and extended-state pair). The candidate runner parser was corrected and revalidated against that log; attempt 14 then passed the full accepted runner. Attempt 15 did not launch a guest: live QAC admission found a different active acceptance reservation. Its current read-only census is reservation `83cf6a659fd744699aecf5c3f295e685`, verified owner `LEON2_RDT\guideX` (PID 18996), managed QEMU PID 16824, queue empty. No foreign session was attached, terminated, released, or force-cleared.

### Stack and hosted verification

The current diagnostic stack build emitted 163 GCC `.su` records. Selected frames: `initialize_s22r32_task` 720 bytes, `s22r32_scheduler_step` 288, `run_s22r33_isolation_diagnostic` 560, `reap_s22r32_task` 832, entry-probe dispatcher 256, IRQ0 handler 64, user-return preparation 128, exception-entry handler 64, user-exit dispatcher 272, and fault recorder 384. Assembly review covered the RSP0 entry frame, GPR saves, 16-byte alignment, 32-byte Microsoft x64 shadow space, IRETQ return, XSAVE helpers, and separate timer/exception IST paths. Each task RSP0 stack is 16 KiB with a canary. This is not a complete nested worst-case call-chain proof. Unrelated high-stack Settings/Display paths remain documented in the preceding audit.

Hosted results passed for extended state and scheduler contracts; memory foundation; protected tasks; timer preemption; task termination; exception recovery; Native ELF security (27 checks); FAT mount diagnostics on/off (15/15 and 7/7); release RAMDISK mount (12/12); RAMDISK integrity (17); VFS mount table (19/19); hosted VFS reads (4/4); FAT persistence on a disposable copy (44); and user-data policy (9). The persistent-profile fixture's eight assertions were synthetic, not guest persistence evidence. These tests do not replace the QAC hardware evidence.

### Gate E, shutdown, and data — attempt 14 snapshot

The guest desktop remained rendered and a screenshot was saved at `D:\CodexArtifacts\S22R34\candidate-diagnostic-s22r34-state-handoff-init-window-20261205-qac\guest-qualification-attempt-14-20261205\output\screenshots\desktop-after-s22r34.ppm`. Attempt 14's runner input closed immediately, so that attempt did not test keyboard or mouse input, Settings, PacMan interaction, or post-diagnostic filesystem operations. Later attempts 16–18 are recorded below.

The guest run ended with host QMP `quit`; `guestShutdownObserved=false` and `shutdownSerialObserved=false`. QAC confirmed clean host cleanup and reservation release. The disposable data image's post-run inventory matched the pre-run inventory, but the guest did not create and read back a new known-content document. The accepted source image hash stayed unchanged. No power-loss durability claim is made.

The accepted guest result is `CPL3_EXTENDED_STATE_AND_KERNEL_ENTRY_GUEST_VERIFIED` for the tested single-vCPU `qemu64` XSAVE/AVX diagnostic configuration (Gates A–D). The FXSAVE-only fallback, full Gate E interaction, guideXOS-originated shutdown, known-content guest persistence, production Native ELF multitasking, SMP, and public release remain unqualified.

Before S22R35 processor-state expansion, retain S22R34 as default-off and require an authorized free QAC lane; qualify the FXSAVE fallback on a CPU profile without XSAVE; then exercise keyboard/mouse, Settings, and supported PacMan behavior, followed by known-content save/readback and guest-originated shutdown on a disposable image. Keep the stack audit's call-chain limits explicit and prove any broader lifecycle/interrupt nesting budget before changing stack ownership or increasing concurrency. This closeout does not authorize signing, publication, production multitasking, or SMP.

## S22R34R1 interactive follow-up — attempts 16–18 — 2026-12-05

These later managed runs supersede the earlier Gate E snapshot. All reused the immutable diagnostic ISO (`4cea913328ead8388fd616bd7f5673810d7f5d1e87c9d97718ac8398a9d07ef8`) and a fresh writable clone of the accepted data image. Each passed Gates A–D before the desktop window. Attempt 16 used QAC reservation `4696281966a0448498a0fdfd771bd91a`; attempt 17 used `4defb19a344b49fbae45814129808a34`; attempt 18 used `32c565c7a01942efac4da6dd0e4bf78b`. The managed owner was `LEON2_RDT\guideX` for each run; QAC verified each owner and released all three reservations cleanly. Attempt 18's launcher PID was 12244 and managed QEMU child PID was 22360. QAC status/list/queue after attempt 18 reported zero sessions, reservations, and queued work.

| Gate E check | Attempt 16–18 result |
| --- | --- |
| Desktop and PIT | PASS — desktop remained rendered; PIT heartbeat continued after processor-state work and after PacMan exit. |
| Keyboard | PASS — the Start key opened the Start Menu in a captured framebuffer. F12 launched Nexgen PacMan; Escape was delivered to the app and exited with result 0, `requested=1`, no fault, 146 rendered frames, and lifecycle cleanup PASS. The desktop shortcut returned PASS. |
| Mouse and Settings | NOT VERIFIED — QMP mouse movement/button commands were sent, but no Settings launch was observed. Settings open/close remains unqualified. |
| Root, `/Apps`, `/Documents`, `/AppData` | PASS for Gate A readiness; no separate post-diagnostic file operation was performed. |

Attempt 18 tried QEMU's ACPI `system_powerdown` guest stimulus. `shutdown-status` still reported `status=running`; the runner recorded `guestShutdownObserved=false` and `shutdownSerialObserved=false`. The managed runner then sent `host-qmp-quit`, verified QAC cleanup, and released reservation `32c565c7a01942efac4da6dd0e4bf78b`. This is host cleanup, not guest-originated shutdown. The post-run disposable-image inventory matched its input. No known-content document was created/read back, and the accepted source image remained at SHA-256 `3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148`.

The latest outcome remains `CPL3_EXTENDED_STATE_AND_KERNEL_ENTRY_GUEST_VERIFIED` for Gates A–D and the single-vCPU XSAVE/AVX profile. Gate E is partial: keyboard and the existing PacMan launch/exit path passed, while mouse-driven Settings remains unverified. Guest shutdown and known-content persistence remain open. The FXSAVE-only profile, production Native ELF multitasking, SMP, signing, and public release remain outside this qualification. S22R35 should first qualify the FXSAVE fallback and close the Settings/mouse, known-content persistence, and guest shutdown evidence gaps on disposable media.
