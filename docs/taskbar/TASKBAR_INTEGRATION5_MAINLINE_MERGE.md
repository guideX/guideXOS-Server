# TASKBAR-INTEGRATION5 — Mainline Merge Report

**Outcome:** TASKBAR_INTEGRATION5_BLOCKED (Outcome D)
**Date:** 2026-11-29
**Candidate branch:** integration/taskbar-integration5

## Decision

The Integration4 taskbar source was merged normally onto the cached current-main commit and reconciled with the separate writable AppData model. Hosted contract, storage, and UI checks passed, and both production and diagnostic AMD64 kernels compiled and passed their symbol audits.

Do not update main. The required production release build stopped before compiling because the PacMan source repository at its pinned revision is missing. A release RAMDISK image and ISO for this candidate therefore do not exist, and the required Integration5 QAC guest runs for desktop/taskbar behavior, cold-boot persistence, and native CPL3 recovery were not run. The read-only mount check against the already tracked ESP RAMDISK also failed its PacMan manifest-size assertion. Remote GitHub refs could not be refreshed because SSH authentication returned Permission denied (publickey).

The candidate and evidence are preserved locally. No push, pull request, force update, main checkout synchronization, or release promotion was performed.

## Git state and preservation

The configured origin URL is git@github.com:guideX/guideXOS-Server.git. At preflight, the cached refs were:

| Reference | Commit | Evidence |
|---|---|---|
| Cached origin/main | a367dae4de5810524d87f77237648039e7521f1d | Local tracking ref |
| Integration4 and cached origin/integration/taskbar-integration4 | 348e04c70705d9ccc25dcb4e5e09e22ca4c701af | Local branch and cached tracking ref |
| Integration4 source merge | 8d5858b4090ea236ff617fd9facb2de1eabb61d1 | Integration4 readiness report |
| Integration4 qualified production source | 5392312c213d1e946959ae127a0dfdb8dbfeb9a6 | Integration4 readiness report |
| Integration4 original mainline parent | ab212fd4363324e62f588f4d718270b77782c44f | Merge base |

An explicit read-only remote query for main and Integration4 failed with SSH Permission denied (publickey). The commits above are cached local refs, not a fresh verification of GitHub's current heads.

The main checkout at E:\dev\guideXOSServer was clean at the first preflight. During the final audit, a new local commit appeared on main:

- HEAD: 1135bbb70510b98478b2e6d88bc0bc652e2c6c22, “Add S22R30 CPL3 timer preemption diagnostic”.
- Its parent and cached origin/main are both a367dae4de5810524d87f77237648039e7521f1d.
- The checkout is clean and reports main ahead of cached origin/main by one commit.
- The commit changes kernel/Makefile, protected_task.asm, protected_task.h/.cpp, interrupts.cpp, pit.cpp, a new AMD64 timer-preemption contract, and its contract test.

This S22R30 work was not part of the Integration5 candidate, which was created from a367dae4. It was not copied, rebased, reset, or otherwise changed. Its overlap with protected-task, interrupt, and build code needs explicit reconciliation before any later delivery; remote verification is needed to determine whether GitHub already has it.

Integration4 remained clean. The unrelated E:\dev\guideXOSServer_TASKBAR_IMPROVEMENTS worktree retained its untracked after-explorer-close-bootC.ppm. Existing worktrees and ignored build/release artifacts were left in place. Repository object verification with git fsck reported no errors.

## Mainline CPL3 findings

The cached main source at 0b3b63ed0c154474f9eb4f5c2af61658facb5bd5 had a prior R1R2 diagnostic run that reported task=0 and halted after a CPL3 page fault. The R1R3 report, docs/RELEASE_S22R29R1R3_CPL3_FAULT_TASK_OWNERSHIP_RECOVERY.md, explains that the recorder used zero as a generic rejection result, so the old log did not prove task lookup had failed. A controlled contract replay isolated the exact-RFLAGS predicate: a saved flags value of 0x10002 was rejected where 0x2 passed. The historical R1R2 serial did not capture RFLAGS, so the report does not claim that bit was directly observed in that failed guest.

The corrected R1R3 source preserves task ownership, state, CR3, frame-root ownership, selectors, expected vector/error/CR2, and independent kernel continuation checks. It allows only the architectural Resume Flag difference and preserves the fault frame. A fresh QAC guest on the pre-Integration5 source recovered processor-generated #PF, #UD, #GP, and repeated #PF, logged nonzero task identities and ownership=verified, restored kernel context, reaped tasks, returned frame accounting to baseline, ran a subsequent normal task, and shut down through the guest. Its RFLAGS sample was 0x10002. That is evidence about the pre-Integration5 source, not native qualification of this merged candidate.

## Merge and source reconciliation

The Integration5 worktree E:\dev\guideXOSServer_TASKBAR_INTEGRATION5 was created on integration/taskbar-integration5 at cached main commit a367dae4de5810524d87f77237648039e7521f1d. The merge base with Integration4 was ab212fd4363324e62f588f4d718270b77782c44f.

The normal, non-squashed merge commit is e96bee887815f03aa9c40c9b16e86c28a6d7011e. Its first parent is a367dae4de5810524d87f77237648039e7521f1d and its second parent is 348e04c70705d9ccc25dcb4e5e09e22ca4c701af. It had three textual conflicts:

- kernel/core/include/kernel/amd64_exception_contract.h
- kernel/core/protected_task.cpp
- tests/amd64_exception_recovery_contract_test.cpp

Conflict resolution kept the current-main reason-coded recovery rejection and its task identity/state/CR3/root-owner validation. The effective recovery contract accepts either the sanitized entry flags or that value with RF set, rejects other flag changes, and preserves the frame. A null-frame guard was added before fault logging. The hosted contract fixture covers the RF cases and rejects stale identity/ownership, invalid task or CR3 state, CPL0, mismatched exception fields, and invalid continuations.

The subsequent source-test commit is 99959f17a709266a32c427d1e02e09e8a94da7ac. It adds FAT/VFS tests for AppData settings and taskbar pin read/write and Documents namespace separation. The later local S22R30 main commit is not in this history.

## Persistent storage and Native ELF

The merged source preserves the immutable release root, read-only bundled Apps, writable data volume, Documents namespace, and AppData namespace. Taskbar settings now select a writable AppData mount first, using /AppData/desktop.cfg, /AppData/taskbar.pin, and matching temporary/backup paths. The historical root files remain supported only when the root mount is writable. This preserves Integration4's writable-root arrangement without writing to a read-only release image. If neither supported store is writable, initialization waits for persistent storage rather than treating the immutable root as a settings store.

Reads, atomic replacement, and pin persistence continue through the production VFS. The focused AppData tests exercised FAT/VFS writes and readback on a fresh disposable image and confirmed Documents remains a distinct namespace. The Native ELF authorization policy is unchanged: hosted checks reject writable package storage and AppData masquerading as an executable Apps root.

## Build evidence

The production release command was:

    scripts/create-release-iso.ps1 -Version 0.3.0 -ReleaseProfile ServerV03PacManOnly -BootstrapTools -RequireCleanWorktree

It stopped at package staging before the canonical build. The pinned PacMan source revision is 8fc2aedd603ddc57e492bdc02c99442bb165109b. The configured D:\dev\pacman\guidexos source path and alternate E:\dev\pacman\guidexos path were absent. The tracked Apps/PacMan package files do not contain the source repository. No old ELF was substituted and no integrity check was bypassed. Build ID c12b72a4-4c8c-400a-a4da-d981997eab81 did not produce a final ISO; dist\0.3.0 remained absent. Log: E:\CodexArtifacts\TASKBAR-INTEGRATION5\production-build\create-release-iso.log.

The pinned Mbed TLS 4.1.0 and TF-PSA-Crypto 1.1.0 dependency tree was reconstructed and verified with all three guideXOS patches. Generator dependencies were installed only in the candidate's isolated release virtual environment: jsonschema 3.2.0, Jinja2 2.11.3, and MarkupSafe 2.0.1.

For independent compilation, a fresh detached worktree at source commit 99959f17a709266a32c427d1e02e09e8a94da7ac was used at E:\CodexArtifacts\TASKBAR-INTEGRATION5\kernel-build-source. Its tracked worktree was clean; the verified pinned dependency was copied into that worktree. Existing build outputs were not reused.

| Kernel configuration | Result | Artifact SHA-256 |
|---|---|---|
| Production AMD64, default flags | Build and symbol audit passed; kernel.elf 2,918,072 bytes and kernel.pe 3,043,831 bytes | ELF 2e6a322a0e6011fcded16f50be719173f63694d5f3c5ff662bd07cf3dc94d1aa; PE 7b004ccb905c28efb6f79866f63f01cb71eeb80b3ba7386c1c8b6ffe8a36649e |
| CPL3 diagnostic AMD64 with CPL3_DIAGNOSTIC=1, CPL3_FAULT_RECOVERY_DIAGNOSTIC=1, FAT_MOUNT_DIAGNOSTICS=1, RAMDISK_STAGE_FINGERPRINTS=1, RAMDISK_INTEGRITY_DIAGNOSTICS=1 | Build passed in a separate output directory; symbol audit passed | Diagnostic build log and audit are retained under E:\CodexArtifacts\TASKBAR-INTEGRATION5\kernel-build |

Both symbol audits found no imports or relocations. The diagnostic GCC stack-usage guard passed with 4,096 bytes minimum required headroom. Measured CPL3 entry was 176 bytes, exception dispatch 1,592 bytes, recovery lifecycle worst case 2,744 bytes, and readiness path 3,592 bytes; all guarded paths remained within the 16 KiB stack budget.

The release build is still blocked: these isolated kernel builds do not create a bootable release ISO or qualify loader, RAMDISK packaging, package identities, or guest startup.

## Hosted regression evidence

All reported suites ran against candidate source commit 99959f17a709266a32c427d1e02e09e8a94da7ac. Counts are per suite; they are not summed because the suites use different assertion models.

| Area | Result |
|---|---|
| Taskbar application model | 121 PASS assertions, 0 failures |
| App Model identity | 25/25 |
| File activation | 60/60 |
| Application actions | 55/55 |
| Window UI regression | PASS |
| Compositor pointer buttons | PASS |
| Settings native runtime | 908/908; 100 lifecycle repetitions, 250 provider refreshes, 1,000 notification transitions |
| AMD64 exception recovery contract | PASS; includes 0x10002 and 0x2 acceptance and invalid-frame rejection |
| Protected-task contract | PASS |
| CPL3 fault-recovery diagnostic gate | PASS |
| AMD64 memory foundation | PASS |
| AMD64 context-switch ABI/host fixture | PASS; this does not claim guest preemption or FPU qualification |
| Native ELF security policy | 29 PASS checks, 0 failures; 4 native-entry calls |
| UEFI RAMDISK alias regression | PASS; 16,385 pages mapped with 525 page tables |
| UEFI paging alias validation | PASS, including malformed mapping cases |
| RAMDISK integrity helper | 17 PASS checks |
| User-data volume selection | 9 PASS checks |
| Hosted FAT persistence | 86 checks, 0 failures; includes AppData settings/pin write/read and Documents isolation |
| VFS hosted read | 4/4 |
| VFS mount table integrity | 19/19 |
| FAT mount diagnostics | enabled 15/15; disabled 7/7 |
| ATA cache-flush contract | 80 checks, 0 failures |
| QAC launcher contract | 171/171 |
| S22R18 public-preview QAC policy | 7/7 |
| S22R22 persistent-profile QAC policy | 8/8; its test image is a synthetic fixture, not durability evidence |
| QAC artifact isolation | 36/36 |

The read-only release RAMDISK mount test was also run against the already tracked candidate input ESP/ramdisk.img (SHA-256 5c9b3c5302e72f845448688a4c57da91fd95f111946f5fca4c30e452449555fd). It passed 8 of 9 checks but failed the fixed PacMan manifest-length assertion: the image contains 899 bytes at /Apps/PacMan/app.json, while the test requires 956 bytes. The package identity string is present. This input image is not a RAMDISK produced by an Integration5 release build, so the result does not qualify a fresh candidate package. The mismatch remains recorded and unresolved; the expected result was not changed.

Hosted logs, the disposable FAT data image, build logs, and symbol-audit reports are under E:\CodexArtifacts\TASKBAR-INTEGRATION5. The disposable FAT source image SHA-256 is 152fea5641bcebe9aa7417e13a428791e4d18268ce4fcff2f40e88094142988b. FAT mutation tests used a copy; the source image was preserved.

## Native QAC qualification and taskbar boundaries

The QAC CLI path E:\dev\QAC\src\GuideXOS.QAC.Cli\bin\Debug\net10.0-windows\GuideXOS.QAC.Cli.exe was present. Coordinator health was Online with zero QEMU processes, sessions, reservations, queued jobs, or blocked reservations after hosted testing.

No Integration5 guest was launched because no candidate ISO or fresh candidate RAMDISK was produced. Guests A, B, C, and D remain unqualified for this source. In particular, there is no post-merge native proof of taskbar interaction, AppData/pin cold-boot persistence, S5 plus read-only FAT integrity, or CPL3 recovery. The pre-Integration5 R1R3 guest is not substituted for these gates.

The four already accepted partial taskbar areas remain: full hover-preview popup interaction, same-AppID multiwindow grouping, overflow/pagination, and genuine File Explorer copy-progress display. No support for these is claimed beyond the previously qualified scope.

## Acceptance matrix

| Gate | Status | Evidence |
|---|---|---|
| M1 — Current GitHub main and Integration4 refs verified | BLOCKED | Cached refs are recorded; SSH remote query failed with Permission denied (publickey). |
| M2 — Existing local work preserved | PASS | Mainline and other worktrees were not changed. The later local main commit 1135bbb7 is preserved and excluded from this candidate. |
| M3 — Isolated merge has correct ancestry | PASS for cached base | Normal merge e96bee8 has first parent a367dae4 and second parent 348e04c. The candidate does not include later local main 1135bbb7. |
| M4 — New CPL3 source reconciled | PARTIAL | The a367dae4 CPL3 implementation is reconciled; later local-only S22R30 timer-preemption changes are excluded and need separate review. |
| M5 — Required diagnostic recovery gates pass | BLOCKED | Hosted contracts pass and pre-Integration5 R1R3 guest passed; no Integration5 guest was produced or run. |
| M6 — Persistent-data architecture preserved | PASS | AppData-first writable store, writable-root compatibility fallback, VFS writes, focused hosted FAT tests, and executable-root authorization checks. |
| M7 — Native ELF and taskbar lifecycle compatible | PARTIAL | Hosted policy and lifecycle contracts pass; native taskbar lifecycle on this merged source is untested. |
| M8 — RAMDISK/paging checks preserved | PASS for hosted contracts | Alias, paging, memory, integrity, and symbol checks pass. No guest boot of the candidate occurred. |
| M9 — Production AMD64 build passes | BLOCKED | Kernel builds pass, but the ServerV03PacManOnly release stops at missing pinned PacMan source; no final ISO exists. |
| M10 — Hosted regression suites pass | PARTIAL | Listed suites pass except the tracked-image release RAMDISK check, which is 8/9 due to the 899-vs-956-byte manifest assertion. |
| M11 — Native desktop and taskbar pass | BLOCKED | No Integration5 production guest. |
| M12 — Native CPL3 recovery passes | BLOCKED | No Integration5 diagnostic guest. |
| M13 — Settings/pin cold-boot persistence passes | BLOCKED | Hosted AppData FAT read/write passes; no native cold-boot cycle. |
| M14 — FAT integrity and clean S5 pass | BLOCKED | No Integration5 native shutdown or read-only post-boot image inspection. |
| M15 — No serious new integration regression | PARTIAL | No serious defect found in source review or hosted contracts; release image and guest runtime remain unqualified. |
| M16 — QAC fully released | PASS | Final coordinator census was Online and empty. |
| M17 — Remote main has not advanced since qualification | BLOCKED | Remote state is unknown due SSH authentication failure; cached origin/main is a367dae4. |
| M18 — Final integration source and evidence committed | PASS locally | Merge, focused tests, and this report are committed on the isolated candidate branch. No remote delivery occurred. |

## Required next actions

1. Restore or provide the PacMan source repository at pinned commit 8fc2aedd603ddc57e492bdc02c99442bb165109b at the configured source path. Re-run the clean ServerV03PacManOnly production build and create a fresh release RAMDISK/ISO without using stale binaries.
2. Re-run the release RAMDISK mount and integrity checks against that fresh image. Resolve the manifest-size mismatch if it remains.
3. Rebuild the qualified diagnostic startup profile from the final candidate and run QAC Guests A–D with unique Integration5 evidence directories and disposable data media. Verify AppData/pin cold-boot persistence, clean S5, read-only FAT integrity, and genuine CPL3 recovery.
4. Restore the authorized GitHub SSH identity and fetch current remote refs. Reconcile local main commit 1135bbb70510b98478b2e6d88bc0bc652e2c6c22 before any mainline update. Do not reset or overwrite the main checkout.
5. Only after all mandatory gates pass, assess and deliver the qualified history through the permitted fast-forward or protected PR workflow. Do not force-push or promote v0.3 automatically.

The final report commit is the documentation commit immediately following source candidate 99959f17a709266a32c427d1e02e09e8a94da7ac on integration/taskbar-integration5. Its exact commit is the branch HEAD after this report is committed.
