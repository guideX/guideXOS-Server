# TASKBAR-INTEGRATION5R2 — Patch Closure and Native Readiness

**Date:** 2026-12-03
**Candidate source revision:** 2cf6732706495fb8e944d8b4932f27547ad80db8
**Final outcome:** TASKBAR_INTEGRATION5R2_REQUALIFICATION_REQUIRED
**Mainline action:** None. R2 did not merge into or push to main.

## 1. Starting state and preservation

The R1 candidate began at D:/dev/guideXOSServer_TASKBAR_INTEGRATION5R1_F4_20261201 on branch integration/taskbar-integration5r1-f4f48595-20261201, HEAD 2d8e2b1b56c683b7bdacd2884f1b44babad79cd6. The remote is git@github.com:guideX/guideXOS-Server.git. The R1 worktree was clean in the final audit, and GitHub's branches API reported the same R1 SHA.

GitHub's branches API reported main at 9634a89dcc377e8f90d260482b4a132e333316f2 during R2. The R2 worktree is isolated at D:/dev/guideXOSServer_TASKBAR_INTEGRATION5R2 on integration/taskbar-integration5r2. Its merge commit is 09b1895f377ee91380e12655d8d39dac7d99f9a7, with first parent 9634a89dcc377e8f90d260482b4a132e333316f2 and second parent 2d8e2b1b56c683b7bdacd2884f1b44babad79cd6. The R2 code commit 2cf6732706495fb8e944d8b4932f27547ad80db8 adds writable-root persistence fallback. At the pre-delivery audit, GitHub had no R2 branch.

The original interrupted Integration5 checkout at D:/dev/guideXOSServer_TASKBAR_INTEGRATION5 was clean. The recovery bundle at D:/dev/guideXOSServer_TASKBAR_INTEGRATION5R1_CHECKPOINT_20261201/integration5-all-refs.bundle was not modified; its verified SHA-256 is 41620a23a66bce77f71ece97b7916e9d9debfb58724bb7510c35113c15eaf28c. The historical R1 ISO and diagnostic-kernel hashes were not reused as R2 outputs. All R2 builds and QAC evidence are under D:/dev/guideXOSServer_TASKBAR_INTEGRATION5R2/out/validation/taskbar-integration5r2-final or the R2 release-profile directory.

The separate TASKBAR_IMPROVEMENTS workspace was not used for R2 changes. Its final audit showed one untracked screenshot, after-explorer-close-bootC.ppm; it was left intact.

## 2. Bounded seven-file patch investigation

A bounded archived-session review recovered the original raw apply_patch records from D:/CodexArtifacts/TASKBAR_INTEGRATION5R2_PATCH_RECOVERY_20261202. The preserved extracted record file is archived-apply-patch-records.jsonl, SHA-256 8a9de1c09ab689b382b19406c6c6421b9227414aeccc96cf15eb7850e3ba9692. The source archive JSONL SHA-256 is 32806731a1ce80a8b37c83941a6ef23ac054feba714097f9f72462adfa9df587. Nine patch-tool records identify six file paths. These are exact recorded diff payloads; they are not a recovered final post-edit worktree snapshot.

| File identity | Recorded patch | Current evidence and disposition |
| --- | --- | --- |
| kernel/core/protected_task.cpp | Record 164 adds a null-frame rejection before diagnostic logging and validation. | The current merged implementation validates frame presence before dereferencing it and rejects with null-frame. Hosted exception and S22R33 fault checks pass. The behavior is functionally accounted for in the later implementation; the recorded diff remains preserved. |
| kernel/core/include/kernel/taskbar_persistence_policy.h | Record 248 adds Unavailable, WritableRoot, and AppData selection plus paths for settings, temporary/backup files, legacy settings, and pins. | Present in R2. Hosted model tests verify AppData preference and writable-root compatibility. |
| kernel/core/desktop.cpp | Records 257, 271, and 292 add AppData-first display settings, writable-root-only migration, and selected-path temporary/backup/write handling. | Present in R2 with an additional R2 writable-root fallback. Hosted tests pass. Native save and cold-boot readback remain unqualified. |
| kernel/core/kernel_compositor.cpp | Records 306 and 315 add AppData-first pin storage, root compatibility, and legacy pin loading. | Present in R2. Hosted model/VFS checks pass. Native pin/unpin and persistence remain unqualified. |
| tests/taskbar_application_model_test.cpp | Record 320 adds store-selection and path assertions. | The recovered diff is exact and the updated hosted test passes. |
| tests/fs_fat_persistence_test.cpp | Record 452 adds AppData settings and pin write/readback checks, separate from Documents. | The recovered diff is exact and the FAT/VFS persistence test passes. |
| Seventh file, identity unavailable | No filename or diff payload survived the bounded search. | Unknown. It is not inferred from the other six records or from functional test coverage. Owner disposition is required. |

The exact source bytes after all seven editor changes were not recovered. No uncertain patch was applied over the qualified source. The six known diffs and their present behavior are separated above from the unidentified seventh edit.

## 3. Surviving AppData and diagnostic implementation

R2 contains the R1 taskbar settings/pins implementation from d77c21ad4f38b7793805d50855a7255eba68e95f and diagnostic-state guard from 4f005111668329e2ac0ef1037256bdeaa3899edb; both commits are ancestors of the R2 candidate. Source inspection confirms that R2 prefers writable /AppData and retains the qualified writable-root fallback. When neither is writable, persistence reports unavailable. The release root and /Apps remain read-only; the release RAMDISK mount test passed all 12 checks.

## 4. S22R33 reconciliation

The Integration5 mainline merge report, Integration4 readiness report, and S22R33 architecture, implementation, and guest-qualification reports were reviewed. The R2 merge uses latest verified main as first parent and qualified R1 as second parent. It preserves S22R33 protected-task, exception, scheduler, cancellation, and reaping changes. The R2 code commit changes taskbar settings/pins and their tests; it does not revert or replace the S22R33 scheduler or protected-task implementation.

The fresh S22R33 diagnostic build used the R2 source with the supported diagnostic flags. Managed QAC Guest C accepted an isolated #PF fault, kernel-owned cancellation, survivor continuation to result 42, and task reaping. The faulting and surviving tasks had separate IDs, generations, and CR3s. The survivor checksum was 5000000050000000; the scheduler recorded 9 switches. After retiring a task, accounting reported one data frame, one code frame, one stack frame, four page-table frames, and free frames changing from 4096 to 4089. Guest C's S22R33 report remains limited to #PF and kernel-owned cancellation; it does not establish #UD/#GP coverage or a complete stack guarantee. QAC was released cleanly, but the diagnostic guest was stopped by host QMP quit, so guest shutdown was not observed.

## 5. Build and artifact provenance

The production ISO was freshly built from clean source revision 2cf6732706495fb8e944d8b4932f27547ad80db8 using ServerV03PacManOnly:

- ISO: D:/dev/guideXOSServer_TASKBAR_INTEGRATION5R2/out/release-profile/98ce33eb-707c-4945-8e4c-dbab0339f80f/artifacts/guideXOS-Server-v0.3.0-amd64-pacman-only-candidate.iso
- Size: 90,245,120 bytes
- ISO SHA-256: 1e89e49a2738e72b631bf56e0a357296a916e960ccdc99e7a04eb1dbdfc298a3
- Kernel SHA-256: 26550df1dded420e873122aa6502b05a41ffb7cc1824a8fa8b475581a3cb4b05
- RAMDISK SHA-256: ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05
- Bootloader SHA-256: e678dc151ed13e4db8d1820467bd1021d222e2bafdcbf91a5021ec9a3b60c146
- EFI boot image SHA-256: cf5376fcd34389882920e6cda17492e098a1c618ed40d0ef5015eeedb983a290

The production RAMDISK mount test passed its 12 checks, including read-only root ownership, VFS root mounting, /Apps, and PacMan manifest identity.

The separate S22R33 diagnostic ISO was built for qualification only and is not a public production image. Its SHA-256 is 710c31e0b23a796c18597ed18356486f3e43409abb3ed15427f84a2f8fe82812. Its diagnostic kernel SHA-256 is c9a536c3ede6f1b5cfab38326f4fc57f4472c3119b727ddf8610688ac4ec820d. The diagnostic build used unique R2 output directories and did not replace production artifacts.

PacMan source revision a1e4985bc9f08742387e6c55afe1bce6c5930bab and packaged revision 8fc2aedd603ddc57e492bdc02c99442bb165109b were verified. The pinned Mbed TLS and TF-PSA-Crypto dependencies were reused from the verified R1 dependency state without replacement.

## 6. Hosted regression results

Hosted qualification on the R2 candidate passed for taskbar model and App Model, settings, VFS mount table, FAT/VFS persistence, ATA flush, native ELF authorization, RAMDISK/page-table validation, exception-frame/RF validation, protected-task fault recovery, scheduling, timer preemption, cancellation, termination/reaping, and S22R30–S22R33 continuation/isolation contracts. The FAT/VFS persistence run recorded 88 checks and 0 failures; ATA flush recorded 80 checks and 0 failures. The taskbar model run includes the recovered AppData preference and writable-root compatibility assertions. Tests were not modified to force a pass.

Evidence and build outputs are under D:/dev/guideXOSServer_TASKBAR_INTEGRATION5R2/out/validation/taskbar-integration5r2-final. The production release RAMDISK evidence is under release-ramdisk-mount; S22R33 guest evidence is under s22r33-diagnostic-build/guest-evidence/run-R2-S22R33-20261203.

## 7. Native QAC evidence

The current QAC CLI was found at D:/dev/QAC/src/GuideXOS.QAC.Cli/bin/Debug/net10.0-windows/GuideXOS.QAC.Cli.exe. QEMU is C:/Program Files/qemu/qemu-system-x86_64.exe, SHA-256 a930e028f93d0fa47e4d58bdad2432f7466dc2b6af0ae376f77ef7a298ffdd02. Firmware is C:/Program Files/qemu/share/edk2-x86_64-code.fd, SHA-256 33090cc07675baa5190d9f1e84bf5176b33bcbfa9bacac522961150cdb6dbb2a. All guest sessions were admitted through QAC acceptance mode; no unmanaged QEMU was started.

| Guest | Observed result | Unverified gate |
| --- | --- | --- |
| A — production desktop | UEFI boot reached the desktop with wallpaper, Trash, File Explorer, and taskbar. The real File Explorer launched and displayed /Apps, /certs, /config, and /wall. QAC reservation 6eb9de6b978440a085eb7fe23c0631e8 exited 0 and released cleanly. | Minimize/restore, pin/unpin, context menu, close cleanup, and stale-running-state cleanup were not completed. Guest A ended by host QMP quit; no ACPI S5 was observed. |
| B — persistence | Used a fresh 128 MiB disposable copy of GXOS-DATA-V1. Seed SHA-256 was 4bca4f0a30193d8cf1e65fbb60c2950cb1fd72ac44a9c6cb6f196a92a3f13656 before and after. The guest mounted writable FAT32 /AppData and created default user folders. Read-only PyFatFS inventory after exit found no desktop settings or taskbar pin record. The disposable copy SHA-256 changed from 4bca4f0a30193d8cf1e65fbb60c2950cb1fd72ac44a9c6cb6f196a92a3f13656 to 64ce76a5b52aa2f04988d1fe226d519358f2f6ec65baaafd2dd62b6b7effb5dd. QAC reservation c4e84e582446407ab312df16956c9ff5 exited 0 and released cleanly. | A native settings or pin change was not saved. ATA flush, VFS sync, ACPI S5, cold restart, and restored settings/pins were not demonstrated. The host stopped the guest with QMP quit. |
| C — CPL3/scheduling | Managed QAC accepted the S22R33 #PF, kernel-owned cancellation, survivor continuation, scheduler progress, and resource accounting described above. QAC reservation 7caca04ff0fb4ad082065b42a3b762f7 exited 0 and released cleanly. | Diagnostic guest shutdown was not observed; this does not qualify Guest B persistence or the full native desktop lifecycle. |

The production ISO itself has a read-only optical attachment in the QAC admission record. The disposable persistence image was read back after Guest B with PyFatFS without writing to either the seed snapshot or the image.

## 8. CPL3 and scheduler safety findings

The merged protected-task path validates a non-null normalized exception frame, the active running task, task ownership, CR3, continuation state, owned page-table root, and fault-record preservation before transitioning a recoverable task to Faulted and restoring kernel CR3. S22R33 guest evidence showed the unrelated survivor continuing after the fault and cancellation paths, with task resource accounting preserved. Hosted exception-frame tests include RF-bit validation. No S22R33 scheduler regression or isolation defect was reproduced.

## 9. Partially qualified taskbar behavior

R2 source and hosted tests cover AppData selection, writable-root fallback, settings and pin path selection, and VFS readback. Production Guest A confirms the desktop and real Explorer launch. Guest B confirms a writable user-data volume and /AppData mount. The native taskbar settings UI did not produce a saved settings or pin file in this run. Minimize/restore, context menus, pin/unpin, close cleanup, running-state cleanup, native ATA/VFS flush, ACPI S5, and cold-boot persistence remain partially qualified. No product defect was inferred from the guest input attempt; those acceptance steps simply remain unverified.

## 10. QAC cleanup and preservation

Guest A, Guest B, and Guest C each ended with QAC reporting 0 QEMU processes, 0 foreign processes, 0 reservations, and 0 managed sessions. The read-only R2 FAT inventory helper and outputs are retained under the ignored Guest B evidence directory. The recovery bundle, R1 checkout, original Integration5 checkout, and prior qualification artifacts were preserved.

## 11. Owner disposition and next action

The seventh file identity and contents remain unknown. On 2026-12-03, the owner authorized closing the recovery search and classified it as unrecoverable and intentionally abandoned for this integration. This is not exact recovery or proof of supersession. The six recovered diff payloads and all available evidence remain preserved. That authorization removes only the historical patch-recovery blocker; it does not waive functional, kernel-safety, filesystem, or native qualification gates.

Final outcome is TASKBAR_INTEGRATION5R2_REQUALIFICATION_REQUIRED because R2 changes persistence source and integrates newer mainline while native settings/pin save, flush/sync, ACPI S5, cold-restart readback, and essential taskbar lifecycle checks remain incomplete. The smallest next qualification is a fresh managed Guest B run that saves one settings change and one pin change through the native UI, verifies write/readback and flush/sync markers, shuts down through ACPI S5, cold boots, then confirms restored values and FAT integrity. Complete the remaining Guest A taskbar lifecycle checks in that managed production guest. Do not merge into main until native gates pass and the owner has disposed of the unknown seventh edit.


## 12. Git delivery

The report and R2 source are committed locally on integration/taskbar-integration5r2. After commit, the remote branches API still reported main at 9634a89dcc377e8f90d260482b4a132e333316f2, R1 at 2d8e2b1b56c683b7bdacd2884f1b44babad79cd6, and no R2 branch. Immediately before this delivery note was added, the working tree was clean. The non-interactive R2 push did not complete; SSH returned “Permission denied (publickey).” No remote branch was created or updated, and no force push was attempted.

After GitHub SSH authentication is available in an interactive PowerShell session, these commands publish only R2 and verify the remote SHA:

    Set-Location D:\dev\guideXOSServer_TASKBAR_INTEGRATION5R2
    git status --short --branch
    git fetch origin
    git push --set-upstream origin integration/taskbar-integration5r2
    git rev-parse HEAD
    git ls-remote origin refs/heads/integration/taskbar-integration5r2

## 13. Post-report update (2026-12-03)

After the R2 report was written, the owner supplied the interactive PowerShell transcript showing that `integration/taskbar-integration5r2` was pushed successfully at `c34a7b6d8f31e8a894b06e1034f90c4ac84041a2`; `git ls-remote` returned the same SHA. The earlier section 12 records the state before that later push and is not the current remote state.

The owner also authorized closing the unidentified seventh edit as **unrecoverable and intentionally abandoned for this integration**. Its identity and contents remain unknown. This is not exact recovery or proof of supersession. The six recovered diffs, recovery artifacts, and historical report remain preserved. This disposition removes only the historical patch blocker and does not waive any functional, kernel-safety, filesystem, or native qualification gate.

The R3 worktree then fetched current `origin/main` at S22R34 revision `079212c87b0809bbab6e1f6cdc89ea8e2371af0f` and incorporated it into an isolated R3 candidate. See `TASKBAR_INTEGRATION5R3_NATIVE_READINESS.md` for the build, hosted evidence, managed QAC run, and remaining acceptance gates.
