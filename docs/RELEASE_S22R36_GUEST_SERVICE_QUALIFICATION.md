# S22R36 Guest Service Qualification

**Outcome: `QAC_UNAVAILABLE`**  
**State: offline implementation and focused regressions pass; no S22R36 guest gate is claimed.**  
**DIAGNOSTIC — NOT PUBLIC RELEASE.**

## Qualification boundary

The candidate implements a real CPL3 `int 0x80` service boundary and builds in two modes. Hosted tests validate contracts and regressions. They do not prove hardware page-table access, guest syscalls, QEMU task scheduling, or fault/cancellation cleanup. Guest Gates A–E remain pending until QAC grants the exclusive acceptance lane.

## QAC preflight and owner state

Read-only QAC 2.0.0 status/list/queue checks completed on 2026-12-11 at 22:06 PST. The coordinator is online as PID `6916`. One managed `guideXOSServer` development session is running: reservation `bcc79a8fb1864d19951418fa36503149`, child QEMU PID `17492`, verified owner process PID `15720`. QAC reports no foreign QEMU, no queued reservations, and no blocked reservations.

The active managed QEMU prevents exclusive acceptance admission. No QAC request or QEMU was started for S22R36. Do not launch the diagnostic ISO until the active owner releases its reservation and a fresh QAC preflight reports an available exclusive lane. The user-data source image remains untouched. Any future run must use QAC's direct-child admission, one vCPU, paused QMP, no network, and a fresh disposable copy of the accepted data image.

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
| A — S22R35 baseline | Boot, mounts, CPL3, scheduler, fault/cancel, entry ownership, desktop and frame baseline | Prior S22R35 qualification remains historical baseline; not rerun in this candidate |
| B — first file read | User-originated open/read/EOF/close, expected bytes, handle and frame cleanup | Pending managed guest |
| C — two-task isolation | Timer interleave, independent handles, cross-task `-EPERM`, clean close | Pending managed guest |
| D1 — fault cleanup | Open/read victim faults; survivor's handle still reads; stale victim token is `-EBADF`; baseline frames | Implemented in candidate, pending managed guest |
| D2 — cancellation cleanup | Non-cooperative open/read victim is kernel-cancelled; same survivor and cleanup checks | Implemented in candidate, pending managed guest |
| E — whole-system continuation | Desktop/PIT/input/Settings/PacMan/documents and persistence/shutdown checks | Pending managed guest |

No guest serial transcript, QMP trace, QAC launch manifest, or screenshot is attributed to S22R36. The source diagnostics are ready to collect them after authorized QAC admission, but that code is not evidence of a guest pass.

## Candidate identity and next action

The Public Preview diagnostic candidate was built from `cd9edfb8c30f0e76aee209faa91082d5ba3a30ed` (tree `b5275f7b5432a056e83def3ce3b67c8f5c571e0d`) on `codex/s22r36`, build ID `06e5b459-5c90-46b5-9c13-3dd1795d38b8`. ISO size is 90,245,120 bytes; SHA-256 is `44f8869bf0361981834cabb4d322c58a1c70a5d0bdc2c34c0e42edda62ae8343`. Packaged kernel ELF SHA-256 is `e5d7b39a8810ec7af174da74ab47b3195aff41e864b6e611d41711adef5a775a`; UEFI loader SHA-256 is `c526adcb6a7a1c6050720a21977e10b8608d2cb128032f248f71d5bcaf5e1c89`; RAMDISK SHA-256 is `ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05`; generated ESP image SHA-256 is `4a6665effbeb27d7b6eb7119631ed86cc23e8135eb6be6aa1d0df9371e29fa4e`. The accepted resource identity is `/Apps/PacMan/app.json`, 956 bytes, SHA-256 `3f3592e6c76053e323f16d48073e98c67d7f5702b8e47f0b507d6bfb3d126449`.

The full build flags, source tree, toolchain, kernel PE, official release manifest, and QAC preflight are recorded in `D:\CodexArtifacts\S22R36\candidate-manifest.json`. The ISO and exact build inputs are copied to `D:\CodexArtifacts\S22R36\candidate`. It remains isolated under the S22R36 release-profile staging tree and does not overwrite `dist`, release-readiness markers, signing markers, or accepted S22R34/S22R35 artifacts. Live GitHub `main` remained `0ad340eb6e003c589d4de3efc93d2a9bb1f0de88`; no push was made.

Required next step: after QAC reports no conflicting reservation, obtain an exclusive managed acceptance reservation, verify the candidate ISO hash at admission, then run Gates A–E with explicit stop conditions and preserved serial/QMP evidence. Until then, the correct phase result is `QAC_UNAVAILABLE`, not guest verified.
