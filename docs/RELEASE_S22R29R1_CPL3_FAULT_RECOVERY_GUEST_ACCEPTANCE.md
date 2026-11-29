# S22R29R1 CPL3 Fault Recovery Guest Acceptance

**Classification:** diagnostic engineering evidence; not a public release.
**Historical S22R29R1 result: `PREFAULT_FILESYSTEM_READINESS_BLOCKED`. Latest S22R29R1R2 result: `DATA_DEVICE_OR_RECOVERY_BLOCKER`.** The historical Outcome D (`QAC_UNAVAILABLE`) and prelaunch hold are retained in §§1–9. The S22R29R1 managed guest run is recorded in §10; the corrected data-device run and first-fault recovery blocker are recorded separately in §11 and in the companion report.

## 1. Source and artifact provenance

The reviewed repository is `E:\dev\guideXOSServer`. The diagnostic ISO remains at `E:\CodexArtifacts\S22R29\candidate-diagnostic-ce4d4a987c64\artifacts\guideXOS-S22R29-CPL3-FAULT-RECOVERY-DIAGNOSTIC-NOT-PUBLIC-RELEASE.iso`. It was not rebuilt or modified.

The artifact manifest is `E:\CodexArtifacts\S22R29\candidate-diagnostic-ce4d4a987c64\artifact-manifest.json` (SHA-256 `780214f2b849a9e155b072959f4b4e00d780f35028f5978af53640e4c7e97f01`). The manifest's source commit `ce4d4a987c649dd87abaf9f1d61d809e9b05d534` is an ancestor of the current repository HEAD, and its tree is `bef5c1010f5e3e7e812a60efa715a0922122d062`.

The actual file hashes checked against the manifest are:

| Component | SHA-256 | Result |
| --- | --- | --- |
| Diagnostic ISO | `329d2f59ed44eb1c8f98e0fc1226803ca0d9b518e014e771203fee7bce122a31` | Match |
| ESP image (`artifacts/EFI-BOOT.IMG`) | `f430b888fd3171246a66a4bded3ba39e9bb9dcf61001c8cc70ef2564d4ab8cc4` | Match |
| Kernel ELF in packaged ESP | `354963d1688a1c8b392820709a020c1b52f2e5d8aebcdd2d43b09ea463670677` | Match |
| EFI loader (`EFI/BOOT/BOOTX64.EFI`) | `ac55ce9ed59f09ab4489b944fab31176b97691f1702c5da4150655fc1455772d` | Match |
| RAMDISK in packaged ESP | `ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05` | Match |

The manifest records a 90,245,120-byte ISO and 90,177,536-byte ESP, a UEFI El Torito boot image (platform `0xEF`, no emulation), and the corrected RAMDISK mapping. The packaged `build-identity.txt` identifies BootInfo v3, the supervisor RAMDISK alias `0x0000400000000000`, corrected RAMDISK permissions, and the loader/kernel identities above. The ESP retains the FAT32/VFS content, S22R27 frame ownership, S22R28 protected-task execution, and S22R29 fault recovery.

Diagnostic build flags are `GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE=1`, `CPL3_DIAGNOSTIC=1`, and `CPL3_FAULT_RECOVERY_DIAGNOSTIC=1`; the kernel flags are `-DGXOS_PUBLIC_PREVIEW_SECURITY_PROFILE -DGXOS_ENABLE_CPL3_DIAGNOSTIC -DGXOS_ENABLE_CPL3_FAULT_RECOVERY_DIAGNOSTIC`. The artifact is explicitly marked **DIAGNOSTIC — NOT PUBLIC RELEASE**.

The bounded boot sequence first runs the existing normal CPL3 diagnostic, then the fault sequence encoded in the manifest and `kernel/core/protected_task.cpp`: user #PF (vector 14), normal vector `0x80` exit with result 42, user #UD (vector 6), normal result-42 task, user #GP (vector 13), normal result-42 task, a repeated user #PF, and a final normal result-42 task. This is verified artifact intent, not guest execution evidence.

## 2. Git synchronization

- Branch: `main`.
- Local HEAD: `7e5d3f563a9771c59e3301de8202b8ec02c6a709`.
- Worktree was clean before this acceptance report was added.
- Upstream: `origin/main`; local ahead/behind: `0/0`.
- A live GitHub API read of `guideX/guideXOS-Server` branch `main` returned the same commit SHA. Direct SSH `git ls-remote` was unavailable because this environment has no accepted SSH public key; the API branch read independently confirmed the live remote SHA.

## 3. QAC admission and owner

The final read-only QAC check was made on 2026-11-28 at approximately 01:09 UTC. QAC 2.0.0 was online (coordinator PID 20468) and reported one managed QEMU, zero foreign QEMU processes, zero queued or blocked reservations, and one running acceptance reservation:

- Reservation: `41bdd9d6effd409893e43190f46b654c`
- Project/mode: `guideXOSServer` / `acceptance`
- Owner: `LEON2_RDT\guideX (PID 21468)`, liveness `Verified`
- Managed QEMU child: PID `20428`, started `2026-11-28T00:25:18.2229689Z`
- Reservation state: `Running`

This is the other owner's active session, not this qualification run. No reservation was requested, queued, canceled, cleared, attached to, or signaled. No unmanaged QEMU was launched. Because exclusive authorized ownership was unavailable, execution stopped before booting the ISO.

## 4. Guest gates A–E

| Gate | Result | Evidence/status |
| --- | --- | --- |
| A — normal CPL3 baseline | **Not run** | No guest was admitted. BootInfo v3, RAMDISK/FAT32 mount, desktop, CS `0x23`, vector `0x80`, result 42, CR3 restoration, teardown, and baseline frame accounting were not observed in this phase. |
| B — first recoverable #PF | **Not run** | No processor exception was triggered. There is no guest exception frame, vector/CS/RIP/CR2/error-code capture, task transition, continuation, CR3 restoration, reaping, or runtime frame-accounting evidence. |
| C — normal task after #PF | **Not run** | No post-fault task was created or executed. Continued protected execution and result 42 remain unproven. |
| D — #UD, #GP, repeated #PF | **Not run** | The bounded diagnostics are present in the image, but vectors 6, 13, and 14 were not observed in a guest. No subsequent task or repeated-fault cleanup was observed. |
| E — whole-system continuation | **Not run** | No same-boot heartbeat, desktop loop, real keyboard/mouse, Settings, `/` or `/Apps`, PacMan CPL0 lifecycle, or user-data-volume checks were performed. |

There is no serial output, QMP transcript, screenshot, guest process exit status, guest shutdown event, or run-owned reservation release for S22R29R1. No fault recovery or continued desktop operation is claimed.

## 5. Data preservation and persistence

No guest or writable user-data volume was started. The accepted user-data source image was not opened or modified during this phase; no disposable guest copy, before/after persistence comparison, or `/Documents` and `/AppData` observation was produced. Existing source code, evidence, images, and wallpapers under `assets\Backgrounds\NEW` were preserved.

## 6. Shutdown and QAC cleanup

No S22R29R1 QEMU child or QAC reservation exists, so this run has no shutdown, child exit status, or reservation release to report. The active reservation listed above remains owned by the verified other session and was left untouched. There is no unresolved managed session attributable to S22R29R1.

## 7. Remaining limitations

Actual processor delivery and recovery of #PF, #UD, and #GP; safe off-stack task teardown; post-fault task usability; frame-accounting stability; kernel continuation; desktop/input responsiveness; and filesystem/persistence survival all remain unqualified. Hosted and freestanding qualification documented for S22R29 does not replace these guest gates.

Even a later pass of this bounded guest sequence would qualify only the named diagnostic exceptions in the tested QEMU configuration. It would not establish kernel-fault containment, nested-fault recovery, arbitrary Native ELF memory safety, infinite-loop recovery, preemptive scheduling, general scheduler fairness, crash/power-loss data durability, or protected PacMan execution. Production Native ELF applications remain CPL0 and the PacMan-only trusted execution policy remains in force.

## 8. Recommended S22R30 scope

After exclusive QAC acceptance ownership is available and S22R29R1 is rerun, S22R30 should address timer delivery from CPL3, complete interrupted-context ownership, FPU/SIMD state policy, runnable selection on an independent kernel context, safe cancellation, bounded CPU-time accounting, and desktop responsiveness. It should separately test a bounded infinite-loop task. This recommendation does not authorize PacMan CPL3 migration.

## Original attempt outcome (preserved)

**Outcome D — `QAC_UNAVAILABLE`.** The exact diagnostic artifact and its provenance are preserved and match the manifest. The live QAC coordinator confirms that another verified owner held the exclusive acceptance reservation, so no guest test was started and no CPL3 fault-recovery guest acceptance is claimed.

## 9. 2026-11-28 follow-up prelaunch review

**Current disposition: `PRELAUNCH_HOLD — FAULT_SEQUENCE_PRECEDES_REQUIRED_FILESYSTEM_BASELINE`.** This follow-up supersedes the original attempt only as the latest readiness assessment. It preserves the historical Outcome D above. QAC was available, but no guest was launched because the exact diagnostic image's boot-time sequence conflicts with the required Gate A order.

### Repository synchronization

- Local repository: `E:\dev\guideXOSServer`; branch `main`; HEAD `a61fc6ec6b5e4b2d33fb7e74c78901f891f31394`.
- Worktree: clean. Upstream: `origin/main`; ahead/behind: `0/0`.
- A live GitHub API read of `guideX/guideXOS-Server` branch `main` returned the same SHA. Its parent is the previously reported `7e5d3f563a9771c59e3301de8202b8ec02c6a709`. Direct `git ls-remote` over SSH failed with `Permission denied (publickey)`; the connected GitHub API supplied the live branch value.

### Artifact verification

The existing artifact manifest SHA-256 is `780214f2b849a9e155b072959f4b4e00d780f35028f5978af53640e4c7e97f01`. No ISO was rebuilt. On-disk hashes match its receipt:

| Component | SHA-256 | Verification |
| --- | --- | --- |
| Diagnostic ISO | `329d2f59ed44eb1c8f98e0fc1226803ca0d9b518e014e771203fee7bce122a31` | Match |
| Embedded FAT32 ESP | `f430b888fd3171246a66a4bded3ba39e9bb9dcf61001c8cc70ef2564d4ab8cc4` | SHA-256 streamed from ISO LBA 32 for the receipt's 90,177,536 bytes; matches `EFI-BOOT.IMG` |
| Kernel ELF | `354963d1688a1c8b392820709a020c1b52f2e5d8aebcdd2d43b09ea463670677` | Match |
| UEFI loader | `ac55ce9ed59f09ab4489b944fab31176b97691f1702c5da4150655fc1455772d` | Match |
| RAMDISK | `ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05` | Match |

The receipt identifies BootInfo v3, the corrected RAMDISK alias `0x0000400000000000`, unchanged supervisor mapping permissions, and flags `CPL3_DIAGNOSTIC=1` and `CPL3_FAULT_RECOVERY_DIAGNOSTIC=1`. Its finite expected sequence contains #PF, result-42 normal task, #UD, result-42 normal task, #GP, result-42 normal task, repeated #PF, and a final result-42 task. The ISO and receipt identities are intact; the issue is the invocation order described below.

### QAC admission recheck

At `2026-11-28 17:02:09 UTC`, QAC 2.0.0 was online (coordinator PID `20468`) with zero QEMU processes, zero foreign QEMU processes, zero managed sessions, zero queued or blocked requests, and zero reservations. No reservation identity exists for this follow-up because no request was made. No QEMU process was launched, and no other owner's session was contacted or controlled.

### Gate-order conflict and guest gates

In `kernel/core/main.cpp`, the normal bounded CPL3 diagnostic is called at line 1159 and the fault-recovery diagnostic at line 1164. The first protected task is followed by the deliberately faulting #PF task in that diagnostic. FAT32 driver initialization follows at line 1218, VFS initialization at line 1253, persistent storage mounting at line 1260, and Native ELF `/Apps` discovery at line 1285. Therefore `/`, `/Apps`, and the writable data-volume mounts cannot be verified before the automatic first fault on this image.

This conflicts with the explicit Gate A prerequisite to establish the filesystem baseline before exercising an exception. The ISO has no normal boot-time pause or operator command between its result-42 CPL3 baseline and its automatic fault sequence. The guest was held before launch rather than deliberately triggering #PF before the required baseline.

| Gate/evidence | Follow-up status |
| --- | --- |
| Gate A BootInfo, RAMDISK/FAT32, `/`, `/Apps`, desktop, normal CPL3 baseline and accounting before the first fault | Not guest-run. Source order shows the normal CPL3 tasks precede the first fault, but the required FAT32/VFS and `/Apps` baseline follows the fault sequence. |
| First real #PF and its frame, CR2, task/address-space IDs, CR3 restoration, continuation, reaping and accounting | Not run; no exception evidence exists. |
| #UD, #GP, repeated #PF and result-42 tasks after each class | Not run. |
| Same-boot kernel, desktop, PIT, real input, Settings, `/`, `/Apps`, PacMan CPL0 and data-volume operation | Not run. |
| Shutdown, child exit, reservation release | Not applicable; no run-owned reservation or child was created. |

No serial output, QMP transcript, guest screenshot, processor exception, persistence comparison, or shutdown event was produced. The accepted user-data source image remains unchanged; its identity was read as SHA-256 `3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148`, and it was not copied or mounted for this follow-up. Source code, prior evidence, and wallpapers under `assets\Backgrounds\NEW` were preserved.

### Required next step and limits

The exact ISO remains preserved for its intended bounded diagnostic, but it cannot satisfy this acceptance's required pre-fault storage baseline in its current boot order. Proceeding requires either an owner-approved change to the gate order or a separately identified diagnostic image that invokes fault recovery after filesystem initialization and `/Apps` discovery. No source change, new ISO, or guest recovery claim is made here.

The original recommendation for S22R30 remains: address timer preemption, interrupted-context ownership, FPU/SIMD state policy, runnable selection on an independent kernel context, safe cancellation, bounded CPU-time accounting, and desktop responsiveness, with a separate bounded non-cooperative task test. This does not authorize PacMan CPL3 migration or arbitrary Native ELF execution.

## 10. S22R29R1 sequencing correction and actual guest attempt — 2026-11-28

**Latest run result: `PREFAULT_FILESYSTEM_READINESS_BLOCKED`. Fault recovery is not accepted.** This section supersedes the prelaunch hold in §9 as the latest run record. The earlier Outcome D and prelaunch history remain preserved above. QAC was available and this run received its own exclusive acceptance reservation; the guest reached the new readiness gate, which blocked injection because the writable user-data device was missing from the guest VFS.

### 10.1 Source and artifact provenance

The correction source is commit `b4c6ca901f0ea64e02efad302a22f39fc1a6b441` (tree `2d17ddd16cdfd062f29a1c44fbb0a771b7fad4b6`). It moves the opt-in, bounded fault sequence behind FAT32/VFS initialization and `/Apps` discovery, keeps the normal protected-task baseline ahead of deliberate injection, adds explicit mount/discovery readiness checks, and arms a one-shot `Ctrl+Alt+D` trigger consumed only from the serialized kernel desktop loop after readiness succeeds. A failed readiness check blocks injection. The normal diagnostic-off kernel is byte-identical to its S22R29 reference, and neither the exception handler nor recovery logic was changed.

The new artifact is separately identified as **DIAGNOSTIC — NOT PUBLIC RELEASE**:

| Component | SHA-256 |
| --- | --- |
| S22R29R1 diagnostic ISO (90,245,120 bytes) | `16f99627e0d816d4703498e33fda78c6a45f07087f789b3a783f118bda7184e0` |
| Embedded FAT32 ESP (90,177,536 bytes; El Torito LBA 32, platform `0xEF`, no emulation) | `eefeb6577b3c5142ff9789236764db450b1a2464a1ffdaae5610550f5dc56a81` |
| UEFI loader | `ac55ce9ed59f09ab4489b944fab31176b97691f1702c5da4150655fc1455772d` |
| Diagnostic kernel ELF | `d02ae2b61e98a1fb4aca37b57dba893740a90665c30ea64b9e74ce5a20eecb65` |
| Diagnostic kernel PE | `cf3ec35b5ec09e4ff6bce4b6561ae62f2c9aea90a6f8f75247fc2f2c7d44300a` |
| Embedded RAMDISK (64 MiB) | `ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05` |
| Packaged build identity | `b1289c81db2fd02966f9a748d4ef2990e272de56c439b7f554209c2c4d2eecf7` |
| Default-off kernel ELF | `9be967ef2521b585991eb05095362a815a59c614d882da6b2b966333051c14f6` |

The build identity and ISO verification receipts confirm BootInfo v3, corrected RAMDISK alias `0x0000400000000000`, the embedded loader/kernel/RAMDISK identities, and diagnostic flags `CPL3_DIAGNOSTIC=1`, `CPL3_FAULT_RECOVERY_DIAGNOSTIC=1`, `FAT_MOUNT_DIAGNOSTICS=1`, `KERNEL_RAMDISK_STAGE_FINGERPRINTS=1`, and `KERNEL_RAMDISK_INTEGRITY_DIAGNOSTICS=1`. The fault diagnostics remain bounded in the existing #PF, result-42 task, #UD, result-42 task, #GP, result-42 task, repeated-#PF, result-42 task order. The previous S22R29 ISO was preserved unchanged at `E:\CodexArtifacts\S22R29\candidate-diagnostic-ce4d4a987c64\artifacts\guideXOS-S22R29-CPL3-FAULT-RECOVERY-DIAGNOSTIC-NOT-PUBLIC-RELEASE.iso`, SHA-256 `329d2f59ed44eb1c8f98e0fc1226803ca0d9b518e014e771203fee7bce122a31`.

The artifact receipt is `E:\CodexArtifacts\S22R29R1\candidate-diagnostic-b4c6ca90\artifact-manifest.json`; its post-shutdown SHA-256 is `fc09e733025e2c068106d4adddeb594b6f5a5e816f9ef3d5649a0b1082d11ace`. The post-guest hash recheck is `post-guest-artifact-hash-verification.txt`; the prior S22R29 ISO and all listed S22R29R1 package components still match their recorded identities. Offline qualification passed the focused hosted regressions, default-off and diagnostic freestanding AMD64 builds, symbol audits, stack guards, and requested mount/persistence contracts before this guest run.

### 10.2 Actual Git synchronization state

At guest launch, the repository was on `main` at `b4c6ca901f0ea64e02efad302a22f39fc1a6b441`, with a clean worktree. `origin/main` and the live GitHub `main` matched that commit, so the correction source was synchronized before guest launch. The report commits already on local `main` were `88e9ce46c0de48465c4665fcac352c50d0bc8cd3`, `499657bb`, and `20c9d1ff`; before this final shutdown addendum, local `main` was three commits ahead of `origin/main`. A live GitHub commits read still showed `b4c6ca901f0ea64e02efad302a22f39fc1a6b441` as the remote head. One normal `git push origin main` was attempted, but its SSH `git-receive-pack` session remained open without updating the remote ref, so only that exact push process tree was stopped. No force-push or GitHub API write was used. This final report update is committed locally as another fast-forward descendant; afterward local `main` is four commits ahead of `origin/main`. The remote remains at the synchronized source commit because the SSH push did not complete.

### 10.3 QAC reservation identity

QAC 2.0.0 was online and healthy (coordinator PID `20468`). It granted this run the exclusive managed acceptance reservation `6cda1bfb94c948cca47d7009a0425547` for project `guideXOSServer`, mode `acceptance`. The verified owner was `LEON2_RDT\guideX (PID 17836)`. Managed QEMU child PID `19748` (`C:\Program Files\qemu\qemu-system-x86_64.exe`) started at `2026-11-28T20:04:01.7187048Z`. QAC reported one managed guest, zero foreign guests, no queued or blocked request, and no degraded state. The ISO was mounted read-only; the writable user-data device was a disposable copy, not the source image.

### 10.4 Guest Gate A — normal CPL3 baseline and readiness

The exact S22R29R1 ISO booted through UEFI and entered the kernel through BootInfo v3. Serial evidence confirms the corrected RAMDISK virtual alias and successful read-only FAT32 mount at `/`. `/Apps` resolved from that trusted root, discovery registered the PacMan manifest and executable, and the desktop rendered.

Before any fault trigger, three normal CPL3 tasks entered with CS `0x23`, exited through vector `0x80`, returned `0x2A` (42), restored kernel CR3, and logged `cleanup=verified state=reaped`. The normal diagnostic reported `cycles=3 nonfaulting=1 preemption=0`. This proves the protected-task baseline portion of Gate A. The captured serial does not include a separate numerical free-frame counter comparison; only each task's verified cleanup/reaped status is recorded.

The post-discovery readiness gate reported `/` and `/Apps` **PASS**, and `/Documents` and `/AppData` **FAIL**. The kernel recorded `[USERDATA] mount=failed reason=data-device-missing`, then `[CPL3-FAULT-GATE] readiness result=BLOCKED; no fault injection` and `trigger=CTRL+ALT+D state=BLOCKED`. QMP `query-block` showed the ISO read-only and the disposable raw image attached with `io-status=ok`; the actual guest still reported no eligible data device. No cause beyond that observed mismatch is inferred here. Evidence is in `serial.log`, `qmp-readiness-transcript.jsonl`, `qmp-before-shutdown-transcript.jsonl`, and `prefault-baseline-and-blocker.txt` under `E:\CodexArtifacts\S22R29R1\candidate-diagnostic-b4c6ca90\guest-run-20261128T200254Z\`.

### 10.5 First recoverable page fault — #PF

**Not run.** Readiness blocked the one-shot trigger. No processor-generated vector 14, user CS/RIP, CR2, page-fault error code, task/address-space identity, kernel stack capture, `Faulted` transition, CR3 restoration after an exception, off-stack teardown, or post-exception continuation was observed. The task did not resume at a faulting instruction because no faulting task was started.

### 10.6 Invalid opcode — #UD

**Not run.** No vector 6 delivery, no-error-code frame observation, user-origin classification, cleanup, continuation, or following result-42 task was observed.

### 10.7 General protection — #GP

**Not run.** No vector 13 delivery, error-code frame observation, user-origin classification, cleanup, continuation, or following result-42 task was observed.

### 10.8 Repeated page faults

**Not run.** No repeated-fault sequence or per-fault reclamation was attempted. No conclusion about repeated-fault leaks is available.

### 10.9 Successful normal tasks after faults

**Not run.** The three result-42 CPL3 tasks in §10.4 ran before fault injection. There was no post-fault protected task because the fault sequence never began.

### 10.10 Kernel continuation

PIT heartbeat records continued after the readiness gate, and the guest stayed in the desktop loop without rebooting during the captured session. This is continuation after a deliberately blocked diagnostic, not continuation after a processor exception. The serial search found no unexpected exception or panic marker during the captured run.

### 10.11 Task teardown and memory accounting

All three pre-fault baseline tasks reported verified cleanup and `state=reaped`. No faulted task was created, so fault-path teardown and off-stack reaping remain unqualified. The run did not produce a numeric frame-count baseline/after comparison, and no frame-accounting conclusion is made beyond the per-task cleanup records.

### 10.12 Desktop and filesystem status

The visible guest screenshot `guest-desktop-before-shutdown.png` shows the guideXOS desktop, wallpaper, taskbar, Trash, and File Explorer icons. A QMP-injected guideXOS launcher key opened the Start menu in a later guest screenshot (`guest-desktop-send-key-launcher.png`), confirming a guest keyboard event reached the desktop. Later, the built-in guideXOS Shell opened in the desktop and displayed the entered `shutdown` command before submission; QMP input transcripts preserve the key requests. A PIT heartbeat advanced after initialization. Mouse responsiveness, Settings open/close, PacMan CPL0 launch/input/exit, and physical keyboard/mouse input remain unqualified.

The guest mounted `/` and discovered `/Apps/PacMan`, but `/Documents` and `/AppData` were absent. Those failures blocked the diagnostic readiness gate. No VFS corruption was observed in the captured serial; user-data operation was not tested. The screenshots, serial log, and every QMP exchange (including input transcripts) are preserved in the run evidence directory named in §10.4.

### 10.13 Persistence observations

The source image `E:\CodexArtifacts\S22R22\persistent-data\guidexos-user-data.img` still has SHA-256 `3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148`; it was not attached or modified. The writable disposable copy had that same pre-guest hash and, after QEMU exited, SHA-256 `09947f24003a0d857a9a6251c81fee020ae7760e1e36323a0a971a84e2164120`. The copy changed during the guest session, but the guest reported `data-device-missing`, `/Documents` and `/AppData` did not mount, and no file read/write scenario ran. The cause of the copy's byte changes is undetermined; they do not establish successful application-level persistence.

### 10.14 Guest shutdown and QAC cleanup

Normal guest shutdown completed through the built-in guideXOS Shell: after visually verifying the typed `shutdown` command at its guest prompt, Return submitted it. The guest serial log recorded `[SHUTDOWN] final reason=system-shutdown exitCode=0 caller=desktop expected=1 runtime=none app=none`. QAC reported managed child PID `19748` exited with code `0` at `2026-11-28T21:07:48.3352942Z` and released reservation `6cda1bfb94c948cca47d7009a0425547`. A subsequent live QAC `status` and `list` reported zero QEMU processes (zero foreign), zero managed sessions, zero queued/blocked requests, and zero reservations; no unresolved managed session remains for this run. No QEMU Quit command, external process termination, reservation clearing, or other-owner session control was used. The source data image hash remained unchanged; the disposable copy's after-run hash is recorded in §10.13. Final QAC and shutdown records are `qac-final-state.txt` and `qac-child-exit-release.txt` in the run evidence directory.

### 10.15 Remaining limitations

No actual #PF, #UD, #GP, or repeated #PF was exercised. Therefore this run does not qualify exception delivery/recovery, faulted-task reaping, post-fault task usability, or exception-time frame reclamation. Data-volume readiness failed; `/Documents` and `/AppData`, data persistence, Settings, PacMan CPL0 lifecycle, and full keyboard/mouse responsiveness remain unqualified. The run is neither `CPL3_FAULT_RECOVERY_GUEST_ACCEPTED` nor an exception-recovery runtime blocker: it stopped before injecting any fault. The first causal observation is the actual guest failure `data-device-missing`.

### 10.16 Recommended S22R30 scope

First resolve and qualify the guest data-device discovery/mount path, then rerun this bounded acceptance under an exclusive QAC reservation. Keep S22R30 scope separate: timer delivery/preemption from CPL3, interrupted-context and FPU/SIMD ownership, runnable selection on an independent kernel context, safe cancellation, bounded CPU-time accounting, and a separately bounded non-cooperative task. Do not migrate PacMan to CPL3 as part of this work. Preserve the PacMan-only trusted execution policy and existing fault-recovery limitations.

**S22R29R1 disposition at its closeout:** the sequencing correction and separately identified diagnostic ISO are built and offline-qualified. The guest passed its pre-fault normal CPL3 baseline, then correctly withheld fault injection when `/Documents` and `/AppData` readiness failed with `data-device-missing`. No actual #PF, #UD, #GP, or repeated #PF was executed, so fault recovery is not accepted and this was not yet an exception-recovery runtime blocker. The desktop and PIT continued until a normal guest shutdown; QEMU exited with code 0 and QAC released the exclusive reservation. The source data image was unchanged; the disposable copy changed without a successful mount or persistence test. The S22R29R1 acceptance record was committed locally; GitHub `main` already contained the synchronized source commit when checked in this follow-up.

## 11. S22R29R1R2 corrected storage and first-fault result

This section records new evidence from 2026-11-29. It does not revise the observations or shutdown evidence in §10.

The cause of §10's `data-device-missing` result was the actual QEMU launch configuration: the disk was attached as `if=ide,index=0` without the required `GXOS-DATA-V1` ATA serial. QMP had shown that the 128 MiB image was attached and opened, but it appeared as primary master `ata0m` without the stable identity required by UserDataVolume selection. The earliest failure was device identity selection, before FAT probing. Raw ATA IDENTIFY bytes and the exact observed serial were not present in that run's log. The old prelaunch identity file also named a different disposable-image path from the QEMU command line, so its recorded prelaunch hash cannot be independently bound to the attached file.

The corrected run used the existing qualified QAC storage profile with a named raw `if=none` drive and `-device ide-hd,drive=userdata,serial=GXOS-DATA-V1`. It reused the S22R29R1 diagnostic ISO unchanged (SHA-256 `16f99627e0d816d4703498e33fda78c6a45f07087f789b3a783f118bda7184e0`) and a fresh 128 MiB copy of the accepted data source. The guest discovered `ata1s`, stable ID `GXOS-DATA-V1`, 512-byte sectors, and 262,144 sectors. FAT32 mounted at `/Documents`; `/AppData` mapped to `/Documents/APPDATA`; the existing `/Documents/GXOSDAT.ID` marker was read and validated. `/` and `/Apps` were ready from the read-only release RAMDISK. The diagnostic gate passed readiness and its pre-execution recheck. Three normal CPL3 task cycles passed, including the expected task-result and cleanup checks.

After readiness passed, the first real CPL3 page fault was delivered with vector 14, error code 4, CS `0x23`, CR2 `0x00007F8000002000`, and task CR3 `0x000000007CCFE000`. The exception dispatcher logged `task=0x00000000` and `policy=unsafe-recovery-rejected`; no accepted fault record, `Faulted` task transition, kernel-CR3 continuation, off-stack reap, or subsequent normal task was observed. The kernel stopped heartbeating after this exception. The sequence stopped at this first #PF; #UD, #GP, and repeated #PF were not attempted. Gate C, Settings, PacMan, post-fault file access, and normal guest shutdown were not attempted or observed.

QAC run `S22R29R1R2-data-discovery-20261129T0023Z-f26f0a7123834db8be05d04f1d861991` had reservation `f97959675c434f39aa2617a20984999e`, QEMU PID `6260`, and QMP endpoint `127.0.0.1:57831`. After recording the failed result, QMP `quit` was acknowledged for the owned child; QAC verified exit code 0 and reservation release. Its QMP event was `SHUTDOWN guest=false reason=host-qmp-quit`; normal guest shutdown was not observed. Final QAC status had no QEMU processes, reservations, sessions, queued requests, or blocked requests. Complete logs, manifest, and execution record remain under `E:\CodexArtifacts\S22R29R1R2\guest-run\S22R29R1R2-data-discovery-20261129T0023Z-f26f0a7123834db8be05d04f1d861991`.

The fresh disposable copy started at SHA-256 `3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148` and ended at `5c2d91b9bc38a427f5b11a6741ec01f7c21522c9929aafe74a616383dbf4c40e`. Offline read-only comparison found one changed sector (LBA 4098): four `/NvVars` directory-entry timestamp bytes. The file content, FAT copies, and user data were unchanged. In the previous R1 copy, LBA 4098 and 4101–4121 changed; the latter are `/NvVars` file contents. The accepted source image still hashes to `3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148`. Firmware contact with `NvVars` is the likely explanation, but no block-write trace identified the writer. Both mutated disposable copies are preserved and excluded from future clean runs.

Focused hosted checks passed: QAC launcher 167/167; persistent QAC profile 8/8; UserDataVolume policy; FAT/VFS persistence 44 checks with 0 failures; CPL3 task and exception contracts; AMD64 memory ownership; Native ELF authorization; Settings runtime 908/908; Navigator local documents 19/19; embedded RAMDISK mount 12/12; RAMDISK integrity helper; and FAT mount diagnostics 15/15 enabled plus 7/7 disabled. No runtime or kernel source changed, so no new kernel pair, symbol audit, or ISO was built. The companion report `RELEASE_S22R29R1R2_DATA_DEVICE_DISCOVERY_AND_FAULT_READINESS.md` contains the detailed attachment, filesystem, hash, mutation, and verification record.

**Latest disposition:** the persistent data device is discovered and mounted when launched through the qualified profile; the pre-fault filesystem readiness gate is satisfied. Overall acceptance remains `DATA_DEVICE_OR_RECOVERY_BLOCKER` because the first processor-generated #PF was rejected before recovery and reaping. No other fault class is qualified. The next milestone is to identify the first failing recovery-eligibility predicate in a separate diagnostic build, then requalify only the bounded #PF path before continuing the remaining fault and desktop gates.

### 11.1 Git synchronization after qualification

The connected GitHub history confirmed remote `main` at `ab212fd4363324e62f588f4d718270b77782c44f` before the qualification commit, so the local `be449b58` change was a fast-forward candidate. An ordinary `git push origin main` produced no output for 35 seconds and was interrupted; a bounded noninteractive retry using the same SSH transport then returned:

```text
git@github.com: Permission denied (publickey).
fatal: Could not read from remote repository.
Please make sure you have the correct access rights
and the repository exists.
```

No remote ref update was reported. Remote configuration and local history were not rewritten. The push attempt targeted `be449b589bcbe474df9ec667ff5047e6cf4a8add` while it was the only qualification commit above remote `ab212fd4`. Four documentation-only follow-ups were added afterward: `4f58f7ff479acfe87babb6bb3692de8464b91785`, `1045c1c27526affca12d95564b360b11da5280ff`, `c4ffa05b582cff5f89aeb4b3b84a1362fc8c3eeb`, and `a876cca25a4f16420a0f951787a72db2a7f43d5b`. This final synchronization note is another documentation-only commit; together with the qualification commit, the resulting local `main` contains six commits above the observed remote. No retry was made after the unchanged SSH authentication failure. The owner can push the resulting fast-forward `main` interactively through PowerShell after authenticating.
