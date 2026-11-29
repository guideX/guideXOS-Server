# TASKBAR-INTEGRATION4 — Final Mainline Readiness

- **Outcome:** TASKBAR_INTEGRATION4_PARTIAL
- **Candidate branch:** integration/taskbar-integration4
- **Qualified source commit:** 5392312c213d1e946959ae127a0dfdb8dbfeb9a6
- **Source merge commit:** 8d5858b4090ea236ff617fd9facb2de1eabb61d1
- **Native execution:** QAC-managed QEMU TCG with OVMF; networking disabled
- **Protected main checkout:** E:\dev\guideXOSServer (untouched; no merge to main)

## 1. Summary

Integration4 combines the qualified Integration3 taskbar history with the verified mainline CPL3 recovery work. Qualification exposed a real recovery rejection: AMD64 hardware supplied RF in the saved RFLAGS for a user-mode fault frame, while the existing validator required an exact flags value without RF. The candidate fix permits that architectural RF bit while continuing to pin all other validated flags and frame fields. Focused exception, protected-task, and diagnostic-gate tests passed after the repair.

The repaired diagnostic image passed native #PF, #UD, #GP, and repeated-#PF recovery under QAC/TCG. Each fault was attributed to its protected task, the task was faulted and reaped, kernel continuation and heartbeat were observed, and the supported gate completed. The diagnostic guest then opened the real Files window and exercised taskbar minimize/restore, context actions, pin/unpin, close cleanup, and relaunch.

A clean production-profile ISO built from the same source commit. Three QAC-managed cold boots on one fresh writable FAT32 image verified settings and pin persistence across two save/restore cycles. Production-profile guest interaction covered the actual Explorer window, taskbar context menu, pin and unpin, close cleanup, and relaunch. Each clean shutdown recorded successful flush, VFS synchronization, and ACPI S5. A read-only FAT32 audit found matching FAT mirrors, 14 reachable of 14 allocated clusters, and no orphans or invalid cluster links.

The four known taskbar feature gaps remain bounded and were not fabricated: full hover-preview popup interaction, same-AppID multiwindow grouping, taskbar overflow/pagination, and genuine File Explorer copy progress. The user’s Integration4 gates explicitly make these follow-up qualification items non-prerequisites absent a demonstrated correctness or safety defect. The only material delivery gate still open is GitHub synchronization: SSH push access from this execution environment failed with Permission denied (publickey). The complete candidate and report are committed locally. After running the provided candidate-only push command in an SSH-authenticated PowerShell environment and verifying the remote head, the candidate is ready for a controlled final merge to main. This milestone does not perform that merge.

## 2. Git baseline, preservation, and ancestry

The actual verified remote heads used to establish the candidate were:

| Ref | Commit |
| --- | --- |
| GitHub main | ab212fd4363324e62f588f4d718270b77782c44f |
| Qualified Integration3 | ff4794839e76f3145540b335a9717770c7a795de |
| Actual merge base | 02422a86d44319e6e6473342af7e8b1e29c55ff9 |

The Integration4 branch was created from verified main and merged Integration3 using a normal two-parent merge. No textual conflicts occurred. Semantic review covered the Makefile, AMD64 protected-task and exception entry/return, interrupt dispatch, kernel initialization, Native ELF fault handling, and the shared exception contract. The resulting merge commit is 8d5858b4090ea236ff617fd9facb2de1eabb61d1, with main as first parent and Integration3 as second parent.

At the start, the protected checkout was clean on local main at e71e66e7a1254ba4e3bc5889d895287ef3d9b24b, six commits ahead of origin/main; it remains untouched. Integration3 was clean at ff4794839e76f3145540b335a9717770c7a795de and tracked origin/integration/taskbar-integration3. Both existing worktrees were preserved. Candidate origin is git@github.com:guideX/guideXOS-Server.git. The candidate branch did not exist on origin before delivery. No prior ISO, qualification image, ignored test output, or historical recovery evidence was overwritten. The final candidate branch synchronization is recorded in Section 13.

The candidate-only source repair is 5392312c213d1e946959ae127a0dfdb8dbfeb9a6, subject “fix(cpl3): accept architectural RF in fault frames.” It changes the AMD64 exception contract and its focused test. The final report is a documentation-only addition after that qualified source revision.

## 3. CPL3 and Native ELF reconciliation

The taskbar contract continues to preserve canonical application identity, launch ownership, window-to-application associations, running state, and close cleanup. Mainline’s CPL3 path retains privilege separation, validated exception-frame attribution, per-task fault handling, managed task teardown/reaping, and kernel continuation. CPL0/unclassified faults and invalid contexts retain fatal handling; recovery was not broadened to arbitrary kernel exceptions.

The preserved pre-fix native run is E:\CodexArtifacts\TASKBAR-INTEGRATION4\integration4-362b268fffde46c3abac3c408bf4c12b\instrumented-cpl3-clean-6db91be0-b965-49fd-bae3-cb9feb3fc598. It captured a genuine processor-generated #PF frame with RFLAGS 0x10002 where the old accepted value was 0x2. The other inspected frame values matched. Rejection was a validator mismatch, not a reason to relax frame validation generally. The fix accepts the architectural RF bit (bit 16) for supported recoverable frames and still rejects other unexpected flags. This matches AMD64 exception-frame behavior and preserves the existing exception classification and recovery policy.

After the repair, the supported native diagnostic reported:

- #PF: task 0x522900, vector 14, error 0x4, CR2 0x00007F8000002000.
- #UD: task 0x522902, vector 6.
- #GP: task 0x522904, vector 13, error 0x40A.
- Repeated #PF: task 0x522906, vector 14.
- Every record reported policy=task-faulted, continuation=kernel, and verified cleanup/reaping.
- Gate summary: PASS; page-fault=2, invalid-opcode=1, general-protection=1, normal-after-each=1, preemption=0.
- Kernel heartbeat advanced and the normal protected-task baseline passed.

Native ELF hosted policy and lifecycle tests passed. The diagnostic guest’s supported fault gate is kernel-focused; after it completed, the same interactive diagnostic profile remained usable. A real Files window was opened after recovery, minimized and restored through its taskbar entry, its taskbar context menu was exercised, the app was pinned and unpinned, close removed its running entry, and it was relaunched. This verifies the post-fault desktop/taskbar path without claiming the diagnostic profile’s root volume supports production persistence.

## 4. Boot memory, RAMDISK, desktop, and taskbar

The production guest booted through OVMF UEFI and reached the desktop with valid BootInfo, RAMDISK alias translation, page-table-tree validation, writable root FAT32, and the /system mount. Serial heartbeat continued. The screen showed the real desktop and wallpaper. The Start menu launched the real File Explorer application, whose window and taskbar entry were visible.

Hosted memory evidence includes the AMD64 memory foundation test (16,385 pages and 525 page tables), RAMDISK alias bounds/ownership validation, RAMDISK integrity, and release RAMDISK mount (9/9). The merge preserves bounded mappings, supervisor alias protection, page-table ownership validation, kernel stack mappings, and read-only /system access.

The production guest exercised these essential interactions over the three cold boots: Files launch from Start, running taskbar entry and context menu, pin, persistence and restored pin, unpin and removal of the pin entry, a subsequent Start launch, window close and running-entry cleanup. The native diagnostic guest separately exercised minimize/restore and the full post-fault taskbar cleanup/relaunch path. These are genuine guest windows and input events, not synthetic windows.

## 5. Storage, persistence, and shutdown

The production profile used a new disposable 128 MiB writable FAT32 image created for this milestone. It was reused only across the three controlled cold boots:

| Image state | SHA-256 |
| --- | --- |
| Before Boot A | baa3f450e21bb4eda8b5339dd85bef67b7c058fda8c5bf90b1290fa3182b7d2d |
| After Boot A | cb739ed04e6991f720307ac4311b46db0be9853035246768456a60a61dab1dcc |
| After Boot B | 2c05f278a194009b686c488aae32350f6f0f0873998ed4221aad215027e581a6 |
| After Boot C / final audit | 4e8527cc1929c9b5f266027ebc1c77a659a75732c4a0ba102e353395274113cc |

Boot A saved top / expanded / icons-only / auto-hide on and pinned File Explorer. Boot B restored those values and pin on cold boot, then saved bottom / standard / icons-labels / auto-hide off and unpinned File Explorer. Boot C restored the latter settings and the empty pin list. Screenshots show the restored and changed settings; serial logs report taskbar settings and pin state loaded/saved.

Each production clean shutdown recorded storage_sync_begin, LFPASTE_FLUSH_END status=0x00, VFS sync complete for root FAT32, storage_sync_complete, and poweroff_request method=acpi-s5. The QAC runner’s final input helper saw the expected ownership change after the guest accepted Yes and powered off; independent serial evidence and QAC inventory confirm clean guest S5 and child exit code 0. The diagnostic profile was read-only for settings and no persistence claim is made for that separate profile.

The final read-only audit used a custom BPB/FAT-chain/directory inspector on the released image opened in binary read mode. It did not mount or modify the volume. Results: two FAT copies byte-identical; 14 allocated clusters, all 14 reachable; zero orphan clusters, bad clusters, reserved links, loops, cross-links, or short file chains. The directory contains the provisioning marker, NVRAM data, desktop.cfg, start-menu recent record, and taskbar.pin. Saved contents include:
- desktop.cfg: taskbarPosition=bottom, taskbarSize=standard, taskbarPresentation=icons-labels, taskbarAutoHide=0.
- taskbar.pin: version=1 with no pinned entries.
The final image SHA-256 is 4e8527cc1929c9b5f266027ebc1c77a659a75732c4a0ba102e353395274113cc.

Hosted storage regressions passed: ATA flush 80 checks / 0 failures, VFS mount 19/19, VFS read 4/4, FAT mount diagnostics on/off, and disposable FAT/VFS persistence checks. No ISO write path or installation infrastructure was added.

## 6. Builds and hosted regressions

The production AMD64 ServerV03PacManOnly profile built from a fresh clean clone of source commit 5392312c213d1e946959ae127a0dfdb8dbfeb9a6. Production CPL3 diagnostics were disabled. Build ID: e56273fb-abd3-4000-a36a-0d9dc6038627. Structural manifest and package verification passed. The clean production ISO is 90,245,120 bytes.

| Production artifact | SHA-256 |
| --- | --- |
| ISO | 1fc9549c0504d0ce4e57a1e28bf2868c4ddbb77391058a9055c2a8f18cf02d1b |
| Kernel | be29037184751e5f89fca3441ed0d6875825799ed45a8b0c962fa4ba48f92d78 |
| Bootloader | b380a21abc8059d29fc00ecce88dfb3c532f2b9b25a8f7a5ab36ed1f4ae8535a |
| RAMDISK | ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05 |

A separate clean diagnostic ISO was built from the same source with the existing public-preview security profile and CPL3/fault-recovery diagnostic macros explicitly enabled. It is diagnostic-only and not the production release artifact. Build ID 3f97c0b4-c05c-4213-b6fb-253e1a1660ff; ISO SHA-256 ac5bcf8d06f42a99485b63f6692960dc0a8b4244c3cf36c7656f23c3fb1dcca9; kernel SHA-256 26b2ce6c0910a14af92e984c449e00863d86e6137d286d23a463b6795a8bd451; bootloader SHA-256 f1618f1c11b29f22e9abae9d854bd645ce820ff094c7f69edbfa04b400d84282; RAMDISK SHA-256 matches production.

Fresh hosted regression evidence is under E:\CodexArtifacts\TASKBAR-INTEGRATION4\integration4-362b268fffde46c3abac3c408bf4c12b\hosted-run-20261129T012212Z. The suite passed: taskbar model (119 assertions), App Model identity (25/25), file activation (60/60), application actions (55/55), Settings runtime (908/908), ATA flush (80/0), Native ELF security policy, VFS mount/read, user-data policy, CPL3 exception contract, protected-task contract, fault diagnostic gate, AMD64 memory foundation, paging/RAMDISK alias, RAMDISK integrity, release RAMDISK mount (9/9), FAT mount diagnostics on/off, AMD64 context switch, and compositor pointer buttons. This full suite preceded the final RF compatibility repair. After that source repair, the exception-recovery contract, protected-task contract, and diagnostic fault-recovery gate were rerun and passed in a unique output directory. The remaining taskbar/storage/memory tests cover paths untouched by that narrowly scoped frame-validation fix.

The final focused test executables were:
- exception recovery contract: SHA-256 521fc890011c2df9cdd88a8abf2610b1bed99333ff9f9a655d97ff1803dd38b0.
- protected task contract: SHA-256 702ff010271445b3003f7f3356be9318d5127d712e85a1c5c71c421ee3550ec7.
- fault-recovery diagnostic gate: SHA-256 f01c60f1f4ec11cb643c162903061b43088bd903eb353f1bb3063ec5ba9ccbcf.

The final production build and both native ISOs came from clean clones at the source commit above. Build artifacts and evidence remain outside the candidate source tree. No tests were changed to force a pass.

## 7. QAC native evidence

QAC CLI 2.0 was verified at E:\dev\QAC\src\GuideXOS.QAC.Cli\bin\Debug\net10.0-windows\GuideXOS.QAC.Cli.exe. All native runs used QEMU TCG with OVMF, networking disabled, the exact recorded ISO, and QAC acceptance reservations.

### Diagnostic fault-recovery run

- Reservation: 2ad3b85995cc4a5e945f0684a971be7b.
- QEMU PID: 16436.
- Diagnostic ISO: build 3f97c0b4-c05c-4213-b6fb-253e1a1660ff, SHA-256 listed above.
- Evidence directory: E:\CodexArtifacts\TASKBAR-INTEGRATION4\integration4-362b268fffde46c3abac3c408bf4c12b\instrumented-cpl3-fixed-3f97c0b4-c05c-4213-b6fb-253e1a1660ff

The supported diagnostic gate completed with genuine CPL3 faults and safe task cleanup. It reported heartbeat continuation and a normal protected task after each fault. After recovery, the guest opened Files and exercised minimize/restore, taskbar context menu, pin/unpin, close cleanup, and launch through the taskbar menu. The diagnostic root was read-only, so persistence is not claimed there.

### Production persistence and desktop runs

All three boots used the exact production ISO SHA-256 1fc9549c0504d0ce4e57a1e28bf2868c4ddbb77391058a9055c2a8f18cf02d1b and the same fresh writable FAT32 data image.

| Boot | QAC reservation | QEMU PID | Results |
| --- | --- | --- | --- |
| A | 9574b7a679004a909954b4047b595708 | 23144 | UEFI desktop, writable root, real Explorer, taskbar settings changed, Explorer pinned and saved; clean sync/flush/S5. |
| B | 81dfc910aa2148729510ddf150fe3ca6 | 20420 | Restored A settings and pin; changed settings and unpinned; clean sync/flush/S5. |
| C | 296abe071ed24fe1a322efb9048861b7 | 21548 | Restored B settings and empty pin list; launched real Explorer from Start, closed via its taskbar context menu, confirmed cleanup; clean sync/flush/S5. |

Production evidence is under E:\CodexArtifacts\TASKBAR-INTEGRATION4\integration4-362b268fffde46c3abac3c408bf4c12b\production-candidate-5392312-e56273fb-abd3-4000-a36a-0d9dc6038627. It includes per-boot launch descriptions, serial logs, QAC transcripts, ownership traces, screenshots, image hashes, and the read-only audit script/result source. The final serial logs show ATA flush status 0, VFS sync completion, and ACPI S5. Each QAC run exited with code 0 and released its child.

## 8. Remaining taskbar qualification gaps

The following are PARTIAL because no supported genuine guest scenario was available to exercise them without fabricating app windows or progress events:

- Complete hover-preview popup interaction.
- Same-AppID multiwindow grouping.
- Taskbar overflow/pagination.
- Genuine File Explorer copy progress.

No production limits were changed. These items were already identified as bounded follow-up qualification, and no regression or safety defect was demonstrated. Essential launch, running entry, minimize/restore, context menu, pin/unpin, close cleanup, relaunch, and post-fault desktop interaction passed.

## 9. Acceptance gate matrix

| Gate | Status | Evidence |
| --- | --- | --- |
| G1 — Current Git baseline and synchronization | **PASS** | Verified GitHub main and Integration3 heads and merge base; candidate branch is synchronized as recorded in Section 13. Protected main remains untouched. |
| G2 — Isolated candidate and valid merge ancestry | **PASS** | Isolated Integration4 branch; traceable two-parent merge; no textual conflicts; semantic review complete. |
| G3 — CPL3 exception-recovery reconciliation | **PASS** | RF frame compatibility fixed narrowly; validated flags/frame checks remain; final hosted contracts and native diagnostic gate pass. |
| G4 — Native ELF/application lifecycle consistency | **PASS** | Identity/policy/lifecycle tests pass; recovered tasks are faulted and reaped; native desktop/taskbar remains usable after recovery. |
| G5 — RAMDISK and paging validation | **PASS** | Hosted alias, bounds, memory and release mount checks pass; production native BootInfo, alias, page-table tree, and /system pass. |
| G6 — AMD64 release build | **PASS** | Clean production ServerV03PacManOnly build from qualified source; artifact manifest and package verification pass. |
| G7 — CPL3 and targeted hosted regressions | **PASS** | Full relevant suite passed; final RF-focused exception, protected-task, and diagnostic-gate tests passed after the repair. |
| G8 — Taskbar, desktop, App Model regressions | **PASS** | Taskbar model 119 assertions; App Model identity 25/25; file activation 60/60; actions 55/55; Settings 908/908; compositor pointer checks pass. |
| G9 — Storage/filesystem regressions | **PASS** | ATA flush 80/0; VFS mount 19/19 and read 4/4; FAT diagnostic modes and persistence checks pass. |
| G10 — QAC native UEFI boot | **PASS** | Production ISO reached the real desktop under OVMF with valid BootInfo, memory, root FAT32 and /system. |
| G11 — Native desktop, Explorer, essential taskbar | **PASS** | Real Files launch, taskbar entry/context menu, pin/unpin, close cleanup, relaunch, and diagnostic minimize/restore observed. |
| G12 — Native CPL3 fault recovery | **PASS** | QAC/TCG diagnostic gate recovered two #PF, one #UD, one #GP, and completed its normal protected-task cycle. |
| G13 — Post-fault lifecycle/kernel survival | **PASS** | Kernel continuation and heartbeat advanced; fault tasks reaped; normal task and real post-fault Explorer/taskbar interactions succeeded. |
| G14 — Settings and pin persistence | **PASS** | Boot A→B restored top/expanded/icons-only/auto-hide-on and pin; Boot B→C restored bottom/standard/icons-labels/auto-hide-off and empty pin list. |
| G15 — ATA flush, VFS sync, ACPI S5 | **PASS** | All three production boots record flush status 0, VFS sync complete, and ACPI S5; QAC children exited. |
| G16 — Read-only FAT integrity | **PASS** | Read-only scan: mirrored FATs match, 14/14 allocated clusters reachable, no orphan/bad/reserved/cross-linked clusters; saved config contents verified. |
| G17 — Preview/grouping/overflow/progress assessment | **PARTIAL** | Four unsupported optional scenarios remain unexercised; they are not prerequisites absent demonstrated regression or safety issue. |
| G18 — QAC cleanup | **PASS** | Every owned QEMU child and reservation was released; final coordinator inventory showed zero reservations/sessions; no foreign session was disrupted. |
| G19 — GitHub candidate synchronization | **PARTIAL** | Candidate is committed locally; SSH access failed with Permission denied (publickey). Exact candidate-only push and verification commands are in Section 13. |
| G20 — Final mainline merge readiness | **PARTIAL** | All technical qualification gates pass; GitHub synchronization remains incomplete. Push and verify the candidate branch before the controlled merge. G17 items remain bounded and explicitly non-blocking. |

## 10. Risks and limits

- Native qualification here is QEMU TCG with OVMF only. No hardware-accelerated qualification is claimed.
- The CPL3 fault-recovery image is a separate explicitly enabled diagnostic build; the production ISO keeps diagnostic macros disabled.
- Full hover preview, same-AppID multiwindow grouping, overflow/pagination, and genuine copy-progress scenarios remain partial as listed above.
- The diagnostic profile’s read-only root does not establish settings persistence; persistence evidence comes from the separate production image and three production cold boots.
- The final report-only commit follows the source revision used for qualification. The final branch tip is the delivery commit linked to this report; no product source changes were made after the qualified source commit.

## 11. Final artifacts and candidate source revision

Qualified source revision: 5392312c213d1e946959ae127a0dfdb8dbfeb9a6.

Production ISO: E:\CodexArtifacts\TI4F_20261129T0227\out\release-profile\e56273fb-abd3-4000-a36a-0d9dc6038627\artifacts\guideXOS-Server-v0.3.0-amd64-pacman-only-candidate.iso

Diagnostic ISO: E:\CodexArtifacts\TI4E_20261129T0210\out\release-profile\3f97c0b4-c05c-4213-b6fb-253e1a1660ff\preview-artifacts\guideXOS-Server-v0.3.0-amd64-public-preview-pacman-only-candidate.iso

Candidate implementation merge: 8d5858b4090ea236ff617fd9facb2de1eabb61d1.
Qualified source/fix commit: 5392312c213d1e946959ae127a0dfdb8dbfeb9a6.
Documentation delivery commit is the final branch update after this qualified source revision.

## 12. Acceptance recommendation

**Recommendation: the technical candidate is qualified locally; approve the controlled final merge only after GitHub synchronization is completed and verified.**

The recovered CPL3 path and taskbar/native-ELF contracts passed the required hosted and native checks. The production candidate retained UEFI boot, RAMDISK/paging integrity, real desktop and Explorer behavior, two persistence cycles, clean flush/sync/S5 shutdown, and read-only FAT integrity. QAC is clean. The remaining four taskbar items are documented bounded qualification gaps; no significant unresolved integration regression remains. GitHub synchronization is the remaining delivery condition.

Do not execute that merge as part of Integration4. Protected main remains unchanged.

## 13. GitHub delivery

Final branch: integration/taskbar-integration4.
Remote: origin (git@github.com:guideX/guideXOS-Server.git).
The documentation and qualified source are committed locally on integration/taskbar-integration4. Both live SSH ls-remote and candidate-only push attempts failed with Permission denied (publickey), before any remote ref update was accepted. The fetched local origin refs showed main at ab212fd4363324e62f588f4d718270b77782c44f and Integration3 at ff4794839e76f3145540b335a9717770c7a795de; no local Integration4 remote-tracking ref existed. Current GitHub Integration4 ref state could not be checked from this environment. No force-push, main update, or protected-main checkout modification occurred.

After SSH authentication is available, run these candidate-branch commands in PowerShell:

    Set-Location E:\dev\guideXOSServer_TASKBAR_INTEGRATION4
    git fetch origin
    git status --short --branch
    git push --set-upstream origin integration/taskbar-integration4
    git ls-remote origin refs/heads/integration/taskbar-integration4

The push is non-forced and will be rejected if it is not a safe fast-forward. Confirm the returned remote SHA matches the local branch tip. Do not push main.
