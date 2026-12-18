# S22R36 Guest Service Qualification

## S22R36R2 lifecycle follow-up

**R2 outcome `S22R36_FINAL_GUEST_ACCEPTED`** for the synchronized diagnostic build.

See [the final lifecycle closeout](RELEASE_S22R36R2_FINAL_LIFECYCLE_ACCEPTANCE.md) for the R2 build identities and gate dispositions. The R1 service qualification below remains the historical baseline.

## S22R36R1 results

**Outcome `S22R36_RECONCILED_GUEST_PENDING` for full acceptance.** The protected service gates passed in a managed guest. Desktop continuation passed, and keyboard input launched trusted PacMan. Settings interaction, a new persistence write/readback and guest shutdown remain unverified for this candidate. Host QMP quit ended the run. The historical S22R35 results remain separate.

The tested source was `88b09d937385e20101abaf88151870f5bb2da4e8`, tree `6bc69f3e6ab61711c018e92b53ac47caf10d66a5`. The report commit that follows changes documentation only. The source includes published S22R36 `f606f252`, S22R35 `00a39a39` and main `f7e298ef`. The primary checkout and original S22R36 checkout were preserved. See the [architecture report](RELEASE_S22R36_PROTECTED_SYSCALL_ARCHITECTURE.md) for the merge and assembly preservation.

### Builds and evidence

All evidence is under `D:\CodexArtifacts\S22R36R1`. The diagnostic image is `diagnostic-6.iso`, SHA-256 `c2a5d25e5f32d25a9e491ba37c034358afd371591c850441dabaaf8f4e7d27a6`. Build ID `c771c5c8-291a-49e1-aac9-002cf8fc4dcb` used the Public Preview policy, PHYSICAL1 instrumentation and the opt-in S22R36 diagnostic profile. Kernel SHA-256 `181c8a79c322474cd072da87781330c944e6b487cc276740b286c15de9e889dc`, loader `4671d3bd18492656e11778994776cc4b1bcea484fdabeaee580b8dc3e2ada6f1`, RAMDISK `ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05`.

The separately rebuilt default-off kernel has SHA-256 `4b8514aeb335237240615c97c579b624e9516d43dfc8a0b34da8c681f13f8552`. Its ISO hash is `f23368ae006dd4fb19ed30b46e49a9844eb3050db2f831f8823aa7c5af0d867d`. The default kernel symbol search found no protected resource service or payload symbols. Both builds passed the release symbol and artifact checks. No release markers were changed.

The focused hosted suite passed protected task and syscall contracts, memory, scheduling, termination, exception recovery, timer preemption, context switch, extended state, Native ELF security policy, VFS read and mount integrity, FAT mount diagnostics, RAMDISK integrity and Settings presentation. The assembly test passed. These checks do not cover every desktop or persistence test.

The stack audit compiled the combined diagnostic source with `-fstack-usage`. Selected static frames in bytes were dispatcher 272, range validation 224, copy worker 224, resource open/read/close/close_task 288/160/64/160, VFS open/stat/read/close 720/608/64/96 and FAT read_dir/read_file 400/128. The entry stub reserves and releases 32 bytes of Microsoft x64 shadow space and uses the hardware privilege frame. The prior stack audit and 16 KiB task entry stacks remain relevant. These individual frames do not establish a whole-kernel nested stack bound.

### Managed guest

QAC 2.0 reservation `14161895ee3246d48217b661d9e969a3` admitted the direct QEMU child. Paused QMP verified one vCPU, no network, read-only ISO and firmware, and a fresh writable copy of the accepted data image. The source image remained unchanged. QAC reported zero sessions and zero QEMU processes after release.

The passing service run is `guest-run\S22R36-20261218T133810Z-ddfb7e62`. Its `serial.log`, `qmp.jsonl`, `manifest.json` and `summary.json` contain the full evidence. A later desktop run is `guest-run\S22R36-20261218T134153Z-bdee369c`. Screenshots and QMP input records are in that directory.

* Gate A passed the S22R35 baseline, including mounts, task scheduling, fault and cancellation isolation, FXSAVE, FS/GS and RSP0 ownership. The guest used `qemu64,-xsave,-avx` with TCG. XSAVE was not tested in this run.
* Gates B and C passed real CPL3 `int 0x80` calls. Tasks `00523640` and `00523641` read 956 bytes in four chunks each, checked the bytes, reached EOF and closed. Handles `4758000000000001` and `4758000000000002` were distinct. The foreign read was denied. The service reported 27 calls, zero open handles and baseline frames.
* Gate D passed a real page fault and forced cancellation with open handles. The kernel reaped the victim handle, the survivor read after reaping, stale access returned EBADF, and the handle count and frames returned to baseline. A subsequent result-42 task passed.
* Gate E reached the desktop with continuing PIT activity. F12 launched trusted PacMan and Escape returned to the desktop. Mouse movement was observed. Settings interaction, a known-content save and readback, and guest shutdown remain pending. The desktop run ended through host QMP quit.

Earlier attempts exposed a stale build profile, a fault diagnostic flag mismatch and a predicted-handle race. The first two guest failures and their serial records are retained under `guest-run`. The final candidate used fresh kernel objects and the live handle publication. The corrected runner distinguishes expected recovered faults from rejected recovery.

The branch is suitable for review of the protected service and merged history. Complete Gate E before claiming full acceptance. Keep the service limited to the fixed read-only resource and one vCPU. A future phase can extend lifecycle coverage after these gates pass. S22R37 was not started.

**Outcome: `QAC_UNAVAILABLE`**  
**State: offline implementation and focused regressions pass; no S22R36 guest gate is claimed.**  
**DIAGNOSTIC â€” NOT PUBLIC RELEASE.**

## Qualification boundary

The candidate implements a real CPL3 `int 0x80` service boundary and builds in two modes. Hosted tests validate contracts and regressions. They do not prove hardware page-table access, guest syscalls, QEMU task scheduling, or fault/cancellation cleanup. Guest Gates Aâ€“E remain pending until QAC grants the exclusive acceptance lane.

## QAC preflight and owner state

Final read-only QAC 2.0.0 status/list/queue checks completed on 2026-12-11 at 22:14 PST. The coordinator is online as PID `6916`. Another managed `guideXOSServer` acceptance session is running: reservation `f57e3bc25b8b4f4aad87e9cd37d82428`, child QEMU PID `8856`, verified owner process PID `19468`. QAC reports no foreign QEMU, no queued reservations, and no blocked reservations.

The active acceptance owner holds the exclusive lane. No QAC request or QEMU was started for S22R36. Do not launch the diagnostic ISO until the active owner releases its reservation and a fresh QAC preflight reports an available lane. The user-data source image remains untouched. Any future run must use QAC's direct-child admission, one vCPU, paused QMP, no network, and a fresh disposable copy of the accepted data image.

## Offline builds and focused tests

Both freestanding AMD64 configurations compiled with GCC 15.2.0 MinGW-W64, GNU ld 2.46.0, and NASM 2.16.03:

- Default-off Public Preview profile, no CPL3 diagnostic exposure. ELF SHA-256 `4b8514aeb335237240615c97c579b624e9516d43dfc8a0b34da8c681f13f8552`; PE SHA-256 `4d1a361df6c20dc88b0b910ee2bd2ccce7845142e208527e13764f1ee4254505`. `nm` found no `protected_resource_service` or `s22r36_resource_payload` symbols.
- S22R36 diagnostic-on profile, including the new fault/cancellation payloads. Standalone stack-audit ELF SHA-256 `e5d7b39a8810ec7af174da74ab47b3195aff41e864b6e611d41711adef5a775a`; stack-audit PE SHA-256 `b3025b60895738034a495c3bd8f0f6feb7c577d6aeda748e9c6781491dab4761`. The release build's companion PE SHA-256 is `9b403e7ac0cacb94cb2031659ed1d558bac7e1a70a02c00b3212f48f3bf35a3e`; the ISO boots the ELF.

The focused hosted suite passed: protected-task ABI; new protected-resource syscall ABI; memory foundation and simulated fault lifecycle; runnable-queue scheduler; task termination; extended-state and FXSAVE fallback contracts; exception recovery; timer preemption; Microsoft x64 context-switch ABI; Native ELF/Public Preview security policy; hosted VFS read; VFS mount-table integrity; FAT mount diagnostics on and off; RAMDISK integrity helpers; and the S22R33 continuation assembly audit. Binaries and output are under `D:\CodexArtifacts\S22R36\hosted-tests-final`.

## Stack observations

Compiler `-fstack-usage` output was regenerated after the lifecycle changes. Selected static frame sizes are:

| Function | Bytes |
| --- | ---: |
| CPL3 service dispatcher | 272 |
| resource range validator / copy worker | 224 / 224 |
| resource `open` / `read` / `close` / `close_task` | 288 / 160 / 64 / 160 |
| Public Preview manifest verification | 384 |
| resource authorization / source-current check | 224 / 192 |
| VFS `open` / `stat` / `read` / `close` | 720 / 608 / 64 / 96 |
| FAT `read_dir` / `read_file` / sector read | 400 / 128 / 48 |
| two-task fault/cancellation runner / selective lifecycle continuation | 560 / 416 |

These are individual compiler-reported frames. They are not a whole-kernel nested call-chain bound. Entry/interrupt frames, Microsoft x64 shadow space, assembly transitions, and all nested callers must be considered for any broader stack-safety claim.

## Guest gate disposition

| Gate | Required evidence | S22R36 disposition |
| --- | --- | --- |
| A â€” S22R35 baseline | Boot, mounts, CPL3, scheduler, fault/cancel, entry ownership, desktop and frame baseline | Prior S22R35 qualification remains historical baseline; not rerun in this candidate |
| B â€” first file read | User-originated open/read/EOF/close, expected bytes, handle and frame cleanup | Pending managed guest |
| C â€” two-task isolation | Timer interleave, independent handles, cross-task `-EPERM`, clean close | Pending managed guest |
| D1 â€” fault cleanup | Open/read victim faults; survivor's handle still reads; stale victim token is `-EBADF`; baseline frames | Implemented in candidate, pending managed guest |
| D2 â€” cancellation cleanup | Non-cooperative open/read victim is kernel-cancelled; same survivor and cleanup checks | Implemented in candidate, pending managed guest |
| E â€” whole-system continuation | Desktop/PIT/input/Settings/PacMan/documents and persistence/shutdown checks | Pending managed guest |

No guest serial transcript, QMP trace, QAC launch manifest, or screenshot is attributed to S22R36. The source diagnostics are ready to collect them after authorized QAC admission, but that code is not evidence of a guest pass.

## Candidate identity and next action

The Public Preview diagnostic candidate was built from `cd9edfb8c30f0e76aee209faa91082d5ba3a30ed` (tree `b5275f7b5432a056e83def3ce3b67c8f5c571e0d`) on `codex/s22r36`, build ID `06e5b459-5c90-46b5-9c13-3dd1795d38b8`. ISO size is 90,245,120 bytes; SHA-256 is `44f8869bf0361981834cabb4d322c58a1c70a5d0bdc2c34c0e42edda62ae8343`. Packaged kernel ELF SHA-256 is `e5d7b39a8810ec7af174da74ab47b3195aff41e864b6e611d41711adef5a775a`; UEFI loader SHA-256 is `c526adcb6a7a1c6050720a21977e10b8608d2cb128032f248f71d5bcaf5e1c89`; RAMDISK SHA-256 is `ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05`; generated ESP image SHA-256 is `4a6665effbeb27d7b6eb7119631ed86cc23e8135eb6be6aa1d0df9371e29fa4e`. The accepted resource identity is `/Apps/PacMan/app.json`, 956 bytes, SHA-256 `3f3592e6c76053e323f16d48073e98c67d7f5702b8e47f0b507d6bfb3d126449`.

The full build flags, source tree, toolchain, kernel PE, official release manifest, and QAC preflight are recorded in `D:\CodexArtifacts\S22R36\candidate-manifest.json`. The ISO and exact build inputs are copied to `D:\CodexArtifacts\S22R36\candidate`. It remains isolated under the S22R36 release-profile staging tree and does not overwrite `dist`, release-readiness markers, signing markers, or accepted S22R34/S22R35 artifacts. Live GitHub `main` remained `0ad340eb6e003c589d4de3efc93d2a9bb1f0de88`; no push was made.

Required next step: after QAC reports no conflicting reservation, obtain an exclusive managed acceptance reservation, verify the candidate ISO hash at admission, then run Gates Aâ€“E with explicit stop conditions and preserved serial/QMP evidence. Until then, the correct phase result is `QAC_UNAVAILABLE`, not guest verified.
