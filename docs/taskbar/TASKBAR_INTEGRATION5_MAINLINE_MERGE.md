# TASKBAR-INTEGRATION5 - Final Mainline Merge, Current-Main Reconciliation & Post-Merge Qualification

**Outcome:** TASKBAR_INTEGRATION5_READY_PENDING_DELIVERY. All technical gates passed; GitHub main still needs the report-bearing fast-forward. No release promotion is included.

- Repository: guideX/guideXOS-Server
- Remote: origin (git@github.com:guideX/guideXOS-Server.git)
- Staging branch: integration/taskbar-integration5-current-main-0d073-20261201
- Source merge: 89033d252de35efc5f9c20aaece707ccf9c42cee

## 1. Starting state and preservation

GitHub API reads during final qualification reported:

| Ref | Commit | Note |
| --- | --- | --- |
| main | 0d07384131e7f032b161ac707a8aab6518c421cd | S22R32: record expanded hosted regressions, authored 2026-12-01 04:03:11Z. |
| integration/taskbar-integration4 | 348e04c70705d9ccc25dcb4e5e09e22ca4c701af | Final Integration4 documentation commit. |

The Integration4 qualified product source is 5392312c213d1e946959ae127a0dfdb8dbfeb9a6; it and the current Integration4 remote tip are ancestors of this candidate. Their merge base is ab212fd4363324e62f588f4d718270b77782c44f.

The user's push attempt from the older ...current-main-817e-20261130 branch was correctly rejected because main had advanced to 0d073. The new candidate reconciles onto that exact head. No force push or history rewrite was used.

The protected checkout D:\dev\guideXOSServer remains clean on main at local-only commit f4f48595cd92cacd706e911d9cb56ddbbf49f174, one commit ahead of its recorded origin/main at preflight. That S22R32 work is intentionally not included in this taskbar merge. The checkout was not reset, switched, or synced. After GitHub delivery, preserve f4f48595 and review it on a branch based on the new origin/main before integrating it.

The existing D:\dev\guideXOSServer_TASKBAR_INTEGRATION5 checkout and branch were inspected previously and left untouched. The pinned PacMan checkout path D:\dev\pacman\guidexos already exists; there is no need to recreate it. Its repository working tree is clean, with a local-only repository commit preserved.

## 2. Mainline reconciliation and ancestry

The staging merge 89033d252de35efc5f9c20aaece707ccf9c42cee is a normal two-parent merge:

1. First parent: current GitHub main, 0d07384131e7f032b161ac707a8aab6518c421cd.
2. Second parent: the previously qualified taskbar candidate, d6f54dbdc67aa4996e0e61abe586da9be83b3d31.

The merge base of those parents is 817e5958b7ddfff81523612cae2c558e86e0e4ce, which explains the rejected old push and the newer reconciliation. Integration4 source merge 8d5858b4090ea236ff617fd9facb2de1eabb61d1, final remote tip 348e04c7, and RF fix 5392312c all remain in the candidate's ancestry. No squash was performed.

The Integration5 source corrections retained in the candidate are:

- d77c21ad moves taskbar settings and pin persistence to the supported /AppData VFS paths.
- 4f005111 guards the S22R31-only diagnostic state when that opt-in feature is disabled.
- The later mainline commits through 0d073841 remain reachable and unchanged. The update from the old 817e5958 base adds current S22R32 qualification records; no additional product-source correction was needed during this final reconciliation.

git diff --check passed on the staging tree. No product source was edited after the qualified builds and guest runs.

## 3. CPL3 compatibility and fault recovery

Integration4 diagnosed the earlier task=0 #PF recovery rejection: the processor-saved RFLAGS included the architectural Resume Flag (RF), which the validator rejected. Commit 5392312c accepts RF where appropriate while retaining task ownership, selector, frame-shape, fault-class, and recovery-context validation. Eligibility was not broadened to arbitrary kernel exceptions, and CPL0/unclassified fatal faults remain fatal.

The exact merged source passed the hosted CPL3 exception-recovery, protected-task, task-termination, and diagnostic-gate contracts. The QAC diagnostic guest at D:\dev\I5_MAIN_0D073_PP_BUILD\out\qac-taskbar-integration5\diagnostic-89033-r4-20261201 exercised genuine CPL3 faults after the S22R31/S22R32 nonfaulting workloads:

| Stage | Record | Result |
| --- | --- | --- |
| #PF | Task 0x522900, vector 14, error 0x4, CR2=0x7F8000002000, saved RFLAGS=0x10002. | Correct task attribution, kernel continuation, cleanup/reap, frame accounting baseline. |
| #UD | Task 0x522902, vector 6. | Recovered and reaped; baseline accounting. |
| #GP | Task 0x522904, vector 13, error 0x40A. | Recovered and reaped; baseline accounting. |
| Repeated #PF | Task 0x522906, vector 14, error 0x4. | Recovered and reaped; baseline accounting. |

All four stages recorded kernel continuation, normal-after-fault=1, and the fault gate completed PASS. The heartbeat continued. S22R31 termination and S22R32 round-robin A/B workloads passed before fault injection.

R4's helper summary records guestShutdownObserved=false; this diagnostic run is not used as evidence for S5. Its guest fault results, QAC exit 0, release, and empty final inventory are preserved separately. The persistence guest C below independently demonstrated the normal UI S5 path.

## 4. Persistent-data architecture and native taskbar flows

The merged external-data profile keeps / on the read-only release RAMDISK and /Apps on the trusted release image. The device with stable identity GXOS-DATA-V1 supplies writable /Documents and /AppData; AppData is the supported alias for /Documents/APPDATA. Taskbar settings use /AppData/desktop.cfg and pins use /AppData/taskbar.pin through the existing Settings/VFS/FAT path. Writable data is not treated as a trusted executable package root.

### Production guest A

QAC acceptance reservation 9ac318edf83f44b19e175cb37f3daed9, QEMU PID 8136, booted the exact production ServerV03PacManOnly ISO. The real File Explorer launched from Start and appeared as a running taskbar entry. Minimize/restore, app context menu, pin, and clean close were exercised. Settings were changed in the GUI to top/expanded/icons-only/auto-hide-on; the pin was saved to /AppData/taskbar.pin. Shutdown serial recorded normal desktop shutdown, ATA flush status 0x00, VFS sync, and ACPI S5. QAC reported exit 0 and Released.

### Public Preview split-volume guests B and C

B and C used the same 128 MiB disposable FAT32 image with QEMU TCG, one vCPU, networking disabled, and ide-hd,serial=GXOS-DATA-V1. The accepted source image remained read-only and unchanged.

- **Guest B:** QAC reservation ece4b92fe3e94c169d2e25aba29f0e75, PID 11456. Cold boot restored Guest A's saved settings and File Explorer pin through the split-volume /AppData alias. The GUI changed settings to bottom/standard/icons-and-labels/auto-hide-off; File Explorer was unpinned and closed. Serial recorded the save through /APPDATA/desktop.cfg and an empty pin set. Normal UI shutdown flushed and synced the data before ACPI S5; QAC exit 0 and Released.
- **Guest C:** QAC reservation ff88e4898d2540cfbb1ed1b788677ade, PID 8700. Cold boot of the same image restored bottom/standard/icons-and-labels/auto-hide-off, and the desktop taskbar showed no pinned or running Files entry. The taskbar context menu visibly confirmed bottom, standard, auto-hide off, and application labels on. S22R31 and S22R32 diagnostic workloads also passed. Normal UI shutdown recorded ATA flush status 0x00, VFS sync on /Documents, and poweroff_request ... method=acpi-s5. The QEMU command used -no-shutdown, so QMP quit was sent only after the guest S5 marker. QAC recorded child exit 0, Released, and the final coordinator inventory was empty.

The Integration-specific Guest D condition was not triggered by the final current-main merge: the newer 817e5958-to-0d073841 reconciliation introduced no application-lifecycle, memory-ownership, or settings-source changes. The actual /AppData correction is covered by the native B-to-C cold-boot, setting-restore, and unpin checks above.

## 5. Builds and hosted regression suites

All listed builds use source merge 89033d252de35efc5f9c20aaece707ccf9c42cee and isolated D: worktrees:

| Profile | Build identity | ISO |
| --- | --- | --- |
| Production ServerV03PacManOnly | Build 281b385b-79ec-4639-8bff-0deb5a808ac0. | 90,245,120 bytes; SHA-256 c912d35454311d97b3bb6170aaeb914496e0b7f6c91fb0bdfe9b1c248327a0e8. |
| Public Preview with S22R31/S22R32/CPL3 and storage diagnostics | Build 56378224-e6c4-408d-b92e-74b40d8c1052. | SHA-256 888001e41a41dc792bb618bcbefecf125406b6848a05febd4cd37a0cda51ce13. |
| Combined CPL3 diagnostic variant | Build fc01d589-09ce-4717-8121-99c5fe748576. | SHA-256 3274c0eeee847823ac4a9d7e471237fdb4be567575921df77fa0f85bc998ad96. |

The production package profile uses pinned Mbed TLS 4.1.0 / TF-PSA-Crypto 1.1.0 (profile SHA-256 960888bc747745d97fe104e0552c2602eeb57ef32b4f79f2d7bfa6121a945055) and the pinned PacMan source revision. The UEFI firmware hash used by the native guests was 33090cc07675baa5190d9f1e84bf5176b33bcbfa9bacac522961150cdb6dbb2a.

Hosted regressions executed against the exact source merge all passed:

- test-amd64-multitask-scheduler-contract.ps1
- test-amd64-protected-task-contract.ps1
- test-amd64-task-termination-contract.ps1
- test-amd64-exception-recovery-contract.ps1
- test-cpl3-fault-recovery-diagnostic-gate.ps1
- test-amd64-memory-foundation.ps1
- test-kernel-make-shells.ps1: Git POSIX shell and Windows cmd both passed.
- test-native-elf-security-policy.ps1: 29 policy cases, zero failures.

git diff --check passed. These tests were run before this documentation-only update; no source or build input changed afterward.

## 6. Read-only FAT32 audit

The post-Guest-C disposable image is D:\dev\I5_MAIN_0D073_CPL3_BUILD\out\qac-s22r32-guest\TASKBAR-I5-PERSISTENCE-89033-20261201\user-data-disposable.img. Its final SHA-256 is a7c2a5ebb18102902aecb19f25af4fc98c4eee80d3e9caf80992d9bc03155cb7. It began at accepted source hash 3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148; the accepted source image retained that same hash after all runs.

A read-only raw-image FAT32 audit after Guest C found:

- FAT32 volume label GXOSDATA; two matching FAT copies.
- 37 allocated clusters, all reachable; no orphan clusters, invalid links, or bad clusters.
- APPDATA/DESKTOP.CFG contains taskbarPosition=bottom, taskbarSize=standard, taskbarPresentation=icons-labels, and taskbarAutoHide=0.
- APPDATA/TASKBAR.PIN contains only the format header version=1 and zero app entries, the expected empty pin set.

The audit script and JSON result are in D:\dev\I5_MAIN_0D073_PP_BUILD\out\qac-taskbar-integration5\production-persistence-89033-C-publicpreview-20261201 (audit-fat32-readonly.py and fat32-readonly-audit.json). No mount or write was performed by the audit.

## 7. QAC completion and remaining limits

QAC CLI D:\dev\QAC\src\GuideXOS.QAC.Cli\bin\Debug\net10.0-windows\GuideXOS.QAC.Cli.exe reported an online coordinator before and after the guests. The exact task-owned production A, split-volume B, split-volume C, and R4 diagnostic sessions were all released. Final status/list/queue: zero QEMU processes, reservations, managed sessions, queued entries, or blocked entries. The unrelated session that appeared after Guest B was left untouched; it cleared before Guest C was admitted.

The following taskbar areas remain partial, consistent with the prior accepted Integration4 boundaries: full hover-preview popup behavior, same-AppID multiwindow grouping, overflow/pagination, and genuine File Explorer copy-progress display. No serious new taskbar, kernel-safety, trusted-app, persistence, or shutdown regression was found. These are bounded follow-up qualifications.

## 8. Acceptance matrix

| Gate | Status | Evidence |
| --- | --- | --- |
| M1 - Current remote main and Integration4 verified | **PASS** | GitHub API read confirmed main=0d073841 and Integration4=348e04c7. |
| M2 - Existing local work preserved | **PASS** | Protected D: main remains clean at local-only f4f48595; other worktrees and PacMan checkout were not modified. |
| M3 - Isolated merge ancestry | **PASS** | 89033d25 has current 0d073841 first parent and prior candidate d6f54dbd second parent; Integration4 ancestry is retained. |
| M4 - Current CPL3 source reconciled | **PASS** | RF-frame fix retained; safety validators and fatal-fault policy were not weakened. |
| M5 - Required diagnostic recovery | **PASS** | Exact-source QAC guest recovered #PF, #UD, #GP, and repeated #PF with correct identity and cleanup. |
| M6 - Persistent-data architecture | **PASS** | Stable GXOS-DATA-V1; read-only /Apps; VFS-backed /AppData settings/pins. |
| M7 - Native ELF/taskbar lifecycle | **PASS** | Real Explorer activation, taskbar entry, minimize/restore, context menu, pin/unpin, close, and relaunch observed. |
| M8 - RAMDISK and paging checks | **PASS** | Memory foundation and fault-readiness suites pass; guest verified read-only release root and /Apps. |
| M9 - Production AMD64 build | **PASS** | Canonical clean production ISO build succeeded and hash was verified. |
| M10 - Hosted regressions | **PASS** | Eight exact-source suites listed above passed; Native ELF policy 29/29. |
| M11 - Native desktop/taskbar | **PASS** | Production Guest A and split-volume Guest B native GUI flows passed. |
| M12 - Native CPL3 recovery | **PASS** | Four genuine QAC guest faults recovered; kernel continued and accounting returned to baseline. |
| M13 - Settings/pin persistence | **PASS** | A-to-B restores settings/pin; B-to-C restores updated settings and empty pin set. |
| M14 - FAT integrity and clean S5 | **PASS** | B and C completed flush/VFS sync/S5; final read-only FAT audit clean. |
| M15 - No serious integration regression | **PASS** | No serious new correctness, storage, executable-trust, or kernel-safety regression observed. |
| M16 - QAC fully released | **PASS** | Exact owned sessions Released; final coordinator inventory empty. |
| M17 - Remote main stable during qualification | **PASS** | Last GitHub API read returned the same 0d073841 base; recheck immediately before push. |
| M18 - Final source/evidence committed | **PASS after report commit** | This report is committed on the staging branch before delivery. |

## 9. Delivery and post-merge verification

GitHub main has not been updated. The final GitHub API read still reports main=0d073841; it is unprotected, and the staging tip is a fast-forward descendant. A standard git push was attempted, but SSH requested the local github_leon2 key passphrase. The tool session could not unlock it and was cancelled before any remote update. A GitHub update_ref request with expected head 0d073841 and force=false returned not_found because the staging commit object has not been uploaded. Neither attempt moved a ref. This is Outcome B: TASKBAR_INTEGRATION5_READY_PENDING_DELIVERY.

Run this in PowerShell and enter the SSH key passphrase locally if prompted:

    Set-Location 'D:\dev\guideXOSServer_TASKBAR_INTEGRATION5_CURRENT_MAIN_0D073_20261201'
    git status --short --branch
    git push origin integration/taskbar-integration5-current-main-0d073-20261201:main
    git ls-remote origin refs/heads/main

After the push, provide the git push output and git ls-remote result for final verification. Confirm that GitHub main points at the report-bearing branch tip; source merge 89033d25 remains its ancestor with the parents listed in Section 2; Integration4's RF fix and the current-main S22R32 changes remain present; and no unrelated refs changed.

Do not automatically sync protected local D:\dev\guideXOSServer after delivery. Its f4f48595 S22R32 commit remains local and must be reviewed on a branch based on the new origin/main before merge. Do not promote a release ISO as part of this milestone.
