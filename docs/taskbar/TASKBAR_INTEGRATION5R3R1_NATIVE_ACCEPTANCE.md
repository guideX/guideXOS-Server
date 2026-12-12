# TASKBAR-INTEGRATION5R3R1 — Native Acceptance

- Date: 2026-12-12 (America/Los_Angeles)
- Outcome: TASKBAR_INTEGRATION5R3R1_NATIVE_PARTIAL
- Candidate branch: integration/taskbar-integration5r3
- Qualified source revision: 12e04a11c2c8e080ae51bf19c2992006a4ce2753
- Mainline action: No merge. The primary main checkout was not modified.

## 1. Result

The canonical production-profile build, focused hosted regression set, native Explorer launch/context-menu/pin/close interactions, settings and pin persistence, guest-originated ACPI S5 shutdown, cold-boot readback, and read-only FAT32 audits produced useful passing evidence.

Acceptance remains partial because the final pinned re-launch/unpin/last-window cleanup sequence and the exact Start → Shut down → Yes path were not completed. The corrected native S22R34 run passed Gates A–C but failed Gate D during the stateful page-fault recovery scenario. GitHub main also advanced by three commits in the protected-task and S22R34 area. The current R3 result must be preserved until that source delta is reconciled and requalified.

## 2. Starting Git state and preservation

The active checkout was D:/dev/guideXOSServer_TASKBAR_INTEGRATION5R3, branch integration/taskbar-integration5r3, HEAD 12e04a11c2c8e080ae51bf19c2992006a4ce2753, upstream origin/integration/taskbar-integration5r3. Its Git directory was E:/dev/guideXOSServer/.git/worktrees/guideXOSServer_TASKBAR_INTEGRATION5R3 and common directory E:/dev/guideXOSServer/.git. The tracked tree was clean before this report; the branch matched its GitHub tip at 12e04a11.

Four untracked artifacts from earlier malformed wrapper invocations were present in the R3 checkout and were not staged or changed:

- "-OutputDirectory out/"
- -OutputDirectory/
- "-OutputPath out/"
- -OutputPath.exe

The read-only command git fsck --full --no-reflogs exited 0. It reported dangling objects and a warning for the worktree refs path. No prune, repair, or cleanup was performed.

The protected primary checkout D:/dev/guideXOSServer was branch main at 0ad340eb6e003c589d4de3efc93d2a9bb1f0de88, equal to GitHub origin/main when checked. It has no local-only commits, but retains user changes: modified kernel/core/include/kernel/amd64_extended_state_contract.h, kernel/core/main.cpp, kernel/core/pit.cpp, kernel/core/protected_task.cpp, tests/amd64_extended_state_contract_test.cpp, and untracked docs/PHYSICAL1.md. The primary checkout has its own Git directory and common directory at D:/dev/guideXOSServer/.git. It was inspected read-only.

No source files were changed for R3R1. This report is the only intended tracked change.

## 3. Retry6 disposition

The owner-assisted session at out/validation/taskbar-integration5r3-native-20261203/run-R3-GuestB-NativeAcceptance-ManualAssist-Retry6-20261203 ended; it was not active or taken over. QAC reservation 1373fab9b104422b9048145a29a7bd47 ran QEMU PID 12488, exited 0, and was released at 2026-12-04T03:29:32.7130566Z.

The execution summary still says GuestRunning, and serial reports pin persistence=unsupported reason=settings-volume-unmounted. There is no guest shutdown, VFS sync, or S5 evidence in that run. Retry6 is therefore reconciled as ended without completing acceptance. Its screenshots, QMP transcript, serial log, summary, and reservation evidence remain preserved.

## 4. Production build and artifact identity

The production candidate was built and packaged from the qualified source revision above with profile ServerV03PacManOnly. The canonical build completed with all selected stages passed: bootloader, kernel, symbol audit, RAMDISK, PacMan, and app packages. Developer Studio was not selected. The package manifest records a clean source tree at build and packaging start, candidate-only status, and canonical-build mode.

- Build ID: ae58ba2a-6485-497b-86c9-a3cd913626e5
- ISO: out/release-profile/ae58ba2a-6485-497b-86c9-a3cd913626e5/artifacts/guideXOS-Server-v0.3.0-amd64-pacman-only-candidate.iso
- ISO size: 90,245,120 bytes
- ISO SHA-256: 7cd125ea127ad45934ea2584070faf64b8e8e3b95dcc7a4123f6ca57b667842d
- Source commit/branch: 12e04a11c2c8e080ae51bf19c2992006a4ce2753 / integration/taskbar-integration5r3
- Kernel ELF SHA-256: 9245b14b359cdfa2acf397c5479ca4a70c093907098e867698aaba1591e1abcb
- Read-only RAMDISK SHA-256: ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05
- UEFI loader SHA-256: 748ac04cb77441f0befa58e1122768b5722f819f87bf8b8d17b158b33c8c6929
- Embedded EFI image SHA-256: 71aea68d1811fcba029344bd347751d26f64484ad604a15fba344612a9ed29e1
- Kernel symbol audit SHA-256: 7a46da16a87bb550097ce85ff96417f48e251e0f9739a806f23757d120334e4e

Toolchain provenance in the manifest is MinGW-W64 GCC/G++ 15.2.0, GNU ld 2.46.0.20260210, and NASM 2.16.03. The ISO is a candidate artifact; it was not published or substituted for the S22R34 diagnostic image. It is the exact ISO used by the native taskbar runs.

## 5. Native input procedure

All QEMU launches were QAC-managed acceptance sessions. The production guest used the canonical ISO read-only and a disposable GXOS-DATA-V1 image. QMP screenshots and real QMP mouse/keyboard events were used to operate the guest; no taskbar state or persistence event was synthesized.

The most reliable procedure was to use QMP relative mouse input and verify the guest cursor in each screenshot. Host and guest cursors did not consistently align, and a few clicks failed to activate the intended control. Retry3 visibly opened the guest Start menu, but the remaining menu navigation and pinned-icon click were not reliable. The exact shutdown confirmation was therefore not claimed.

## 6. Explorer and taskbar lifecycle

The primary lifecycle evidence is under out/validation/taskbar-integration5r3r1-native-20261211/run-production-persistence-retry1/output, with the cold-boot confirmation under run-production-persistence-coldboot1/output.

| Action | Result | Evidence |
| --- | --- | --- |
| Open Start and launch real File Explorer | Pass | start-menu-open.png, file-explorer-launched.png; serial LaunchDispatch target=Files appId=gxos.builtin.fileexplorer and Start menu recent record |
| Show Explorer as a running taskbar entry | Pass | file-explorer-launched.png and taskbar screenshots; Files entry visible while Explorer is open |
| Minimize and restore from taskbar | Not conclusively verified | The paired screenshots do not show the expected minimized-then-restored states: file-explorer-taskbar-only.png still shows the Explorer window, while file-explorer-restored.png shows no Explorer window. Do not count the filenames alone as a pass. |
| Open taskbar context menu | Pass | files-taskbar-menu.png shows Activate, Minimize, Maximize, Close Window, and Pin to Taskbar |
| Pin Explorer | Pass | UI showed pin action; serial says pin persistence=saved path=/AppData/taskbar.pin pins=00000001 |
| Close Explorer while retaining its pin | Pass | serial records accepted Alt+F4 close; post-pin-pointer-check.png shows desktop and the Files taskbar button |
| Restore pin and distinguish pin from running state after cold boot | Pass | coldboot-desktop-confirmed.png and serial pin persistence=loaded; no Explorer window/running state at boot |
| Re-launch from the restored pin | Not verified | Retry3 click produced no LaunchDispatch marker |
| Unpin, close final window, and verify stale running state clears | Not run | No completed unpin or final-window cleanup evidence |

The native UI changed Application previews from On to Off. Minimize/restore still needs a visually unambiguous pass. Completion of the pinned re-launch/unpin/final-close steps remains required; the earlier successful close only verifies close while the pin remains.

## 7. Settings and pin persistence

The accepted source seed was D:/dev/guideXOSServer_TASKBAR_INTEGRATION5R2/out/validation/taskbar-integration5r2-final/s22r33-diagnostic-build/guest-evidence/accepted-data-seed-snapshot.img. Its SHA-256 was 4bca4f0a30193d8cf1e65fbb60c2950cb1fd72ac44a9c6cb6f196a92a3f13656 before and after qualification.

Retry1 changed Application previews to Off and saved the File Explorer pin through guest UI. Its execution summary records:

- /AppData/taskbar.pin: version=1 and appId=gxos.builtin.fileexplorer
- /AppData/desktop.cfg: taskbarShowPreviews=0
- Data image before the run: 4bca4f0a30193d8cf1e65fbb60c2950cb1fd72ac44a9c6cb6f196a92a3f13656
- Data image after clean S5: 0aafdee72b5c3008108f8beef90973b3da3b016e883fb41ff920ed9d01b14ba1

ColdBoot1 re-used that same data image with the same production ISO. The guest reached the desktop and loaded both /AppData/desktop.cfg and /AppData/taskbar.pin. The recorded readback was taskbarShowPreviews=0 and one gxos.builtin.fileexplorer pin. The image after cold boot and its clean S5 was 025d66fae5322f31e39da8725c6dc1232a69f05ef2f077dcef12df54e191b2c1. The visible taskbar showed the saved pin without an Explorer window.

Retry3 cold-booted a continuation copy whose source hash was 160af06a3673a6845df17ec8310049c7c82a8589c3e29b2be4a691cd6db89539. Serial again reported pin persistence=loaded. After its clean S5, the image SHA-256 was 8aafad7f88f0ebcf071c6e8290242cf46f9118b670b411a0152fd49defc34ffa. Its read-only audit also found the expected pin and previews setting.

## 8. Flush, VFS sync, and shutdown

Retry1, ColdBoot1, Retry2, and Retry3 used the built-in guest Shell shutdown command after the Start-menu Shut Down → Yes interaction could not be completed reliably. This is guest-originated shutdown, not host QMP quit. The Retry1 and ColdBoot1 serial traces include:

- [SHUTDOWN] request_received caller=shell action=normal
- [SHUTDOWN] storage_sync_begin
- LFPASTE_FLUSH_END status=0x00 (FAT block::flush returned BLOCK_OK)
- [VFS] sync complete mount=/ fs=FAT32
- [SHUTDOWN] storage_sync_complete
- [SHUTDOWN] poweroff_request method=acpi-s5 pm1a=0x3400

QMP recorded guest shutdown and QAC reported QEMU exit code 0 and reservation release. The native volume flush returned success, and VFS/FAT synchronization completed before S5. The hosted ATA flush test separately passed 80 checks. The exact Start-menu Yes route remains open, as recorded by shutdownStartMenuYes=false in the native execution summaries.

## 9. FAT32 integrity

After QEMU released each writable image, the preserved read-only FAT32 auditor reported:

| Image stage | SHA-256 | Allocated / reachable | FAT mirrors | Orphans / cross-links / chain errors | Result |
| --- | --- | --- | --- | --- | --- |
| Retry1 after S5 | 0aafdee72b5c3008108f8beef90973b3da3b016e883fb41ff920ed9d01b14ba1 | 37 / 37 | Match | 0 / 0 / 0 | Pass |
| ColdBoot1 after S5 | 025d66fae5322f31e39da8725c6dc1232a69f05ef2f077dcef12df54e191b2c1 | 37 / 37 | Match | 0 / 0 / 0 | Pass |
| Retry3 after S5 | 8aafad7f88f0ebcf071c6e8290242cf46f9118b670b411a0152fd49defc34ffa | 37 / 37 | Match | 0 / 0 / 0 | Pass |

The final audit independently read the pin and settings records. No FAT image was edited by the host.

## 10. S22R34 native diagnostic

The corrected diagnostic used the supported public-preview diagnostic profile and flags. Its ISO is diagnostic-only, not the production candidate:

- Diagnostic ISO SHA-256: e3f2f96965001c15ee08074cc3736f4a3cedc07f3bab8c61d25bc81c25be8295
- QAC reservation: 197d1e1cc1384a2799b20491949996e5
- QAC exit: 0; reservation released; no QMP guest shutdown was claimed

The first attempt lacked the public-preview security profile and used the wrong data seed; Gate A rejected that invalid profile. The corrected run passed read-only-root and AppData/Documents mount readiness (Gate A), the S22R33 fault/cancellation baseline, and the S22R34 processor-state scenario (Gate C), including per-task TSS.RSP0, FS/GS, x87/SSE, AVX, kernel-state restoration, and resource reaping.

Gate D failed on the stateful page-fault case. The earliest diagnostic failure is:

    [S22R34-FAULT] scenario=start A=page-fault-stateful B=extended-sum initial=B
    [CPL3-FAULT] recovery-rejected check=multitask-runnable-survivor-or-frame-ownership
    [USER-FAULT] ... policy=unsafe-recovery-rejected

The task-fault/cancellation completion marker was not reached. This is a real diagnostic acceptance failure on the R3 source; it is not treated as a production-ISO failure or as a full kernel-safety pass. Evidence remains under out/validation/taskbar-integration5r3r1-s22r34-r3-20261211/candidate-public-preview/guest-run/R3R1-S22R34-diagnostic-corrected-20261211.

## 11. Focused hosted regressions

The exact-source run is out/validation/taskbar-integration5r3r1-hosted-retry2-20261211/results.json, built from source commit 12e04a11c2c8e080ae51bf19c2992006a4ce2753 using MinGW-W64 GCC 15.2.0. It reports 18 PASS and one FAT/VFS entry that did not run because its image path was mis-pointed to a nonexistent file; that is a harness-path error, not a product failure.

The 18 passing areas were taskbar application model, settings runtime, user-data volume policy, ATA flush, release RAMDISK mount, UEFI page-table alias, UEFI RAMDISK alias, RAMDISK integrity, native ELF authorization, CPL3 exception recovery, S22R30 preemption, S22R31 termination, S22R32 scheduler, protected-task contract, CPL3 diagnostic gate, S22R34 extended-state contract, compositor pointer input, and S22R33 continuation assembly.

The settings runtime result was 908/908 with 100 lifecycle repetitions, 250 provider-refresh cycles, and 1,000 notification/state transitions. FAT/VFS persistence was rerun on a clean seed in out/validation/taskbar-integration5r3r1-hosted-fat-seed-20261211 and passed 88 checks with 0 failures. Its test-source SHA-256 was 9144fae5964b146f56116a697f7b79f423060ad4dbce1a22fe7c4e3478c44fa1; executable SHA-256 was ac8a29152645c2c2afd3139179c960e41e8a4447298a5a340acad662bb02cf45; test-image SHA-256 was 33853a3d9bb9e2ef3ad903041196d84ed117793f3785d9daf0f64b27c4cb9c45. The accepted source seed matched before and after.

The complete source hash inventory for the 19 focused hosted checks is retained in results.json and reproduced here:

| Source | SHA-256 |
| --- | --- |
| taskbar_application_model_test.cpp | 92467c76732233f67d392820f79c9101408b86dcd753fa81ed73253b71ffc323 |
| settings_native_runtime_test.cpp | 56f6c09092746d64be71edcd8914dc96f0868aaf6d2655c18afd43bfa91384bf |
| user_data_volume_policy_test.cpp | 54e8eb6f067201a028c081df7978929565332734e1e5c8f8f23b3e0d51b57b1f |
| fs_fat_persistence_test.cpp | 9144fae5964b146f56116a697f7b79f423060ad4dbce1a22fe7c4e3478c44fa1 |
| ata_pio_flush_test.cpp | 2a04214176ae007ed617b8161f941bbd5a8ae78a1cdbea61d7a0c65ad78aed15 |
| release_ramdisk_mount_test.cpp | 8f4fc6e22fd04f449b8549bfee4d41127b8b06258b6036f0b0186d9431e43167 |
| uefi_paging_alias_test.cpp | ab50f16706a5a5fb0a08043841265689ee2a4f4f77cacf47910814e9b736a3c2 |
| uefi_ramdisk_alias_regression_test.cpp | e34a9b2ed7de8733238956cacefb7eda6eaffe399bb69298a6e24b8657d8b8bc |
| ramdisk_integrity_diagnostic_test.cpp | e050f22588f72d6c98f9580ee7fcf514b779535d0a56a90dcf360cd89d9e7c95 |
| native_elf_security_policy_test.cpp | 376964c340c369a8037a904b5b780fce032c734155acc9d5ed849e4b942a8095 |
| amd64_exception_recovery_contract_test.cpp | d112a179fdbee2cfdc861464641d35b49403e769ea49a846cf0c254ad8c1e7cc |
| amd64_timer_preemption_contract_test.cpp | f893ae181637cc3ea609fb7f956fc9d36e9edab7a1629b45a2350c1aed5b6b73 |
| amd64_task_termination_contract_test.cpp | 7a4a15504c9c92d9a37a459a0f5d2d9026b7ce3796204153cdaf766de33ee3b7 |
| amd64_multitask_scheduler_contract_test.cpp | 2b836d91e4a5307442b79f721c6dfcd72f9ff6f78e8adac111fdd3c76e71ca6c |
| amd64_protected_task_contract_test.cpp | ed72c2328f2d00ab79195d1c70dad29950811b3c888f06547e3b0a922e74e955 |
| cpl3_fault_recovery_diagnostic_gate_test.cpp | d21c53c4dd12bb26dfc1ac6d1271104f8bf4da13a95dac35ad3bf4fd722729c4 |
| amd64_extended_state_contract_test.cpp | c350d64c1478c4904c583e9d55d7c5652e34eb25d6c681f67d64cdd8e8161ac0 |
| compositor_pointer_buttons_test.cpp | 6e7a2bc286680585aff5f5bbfdf356c643ce0b0ddb4f32b5f97987dc3baa6200 |
| amd64_s22r33_continuation_assembly_test.py | a00a24e8608ee51ab9b895e9430ecd06cd8bdc6e8b8634e0e21044f70051f086 |

## 12. QAC cleanup

After Retry3, the QAC CLI reported Online, QEMU processes 0 (0 foreign), managed sessions 0, reservations 0, queued 0, and blocked 0. Retry1, ColdBoot1, Retry2, Retry3, the diagnostic run, and the historical Retry6 reservation each have release records in their own evidence. No QEMU child remained.

## 13. Current mainline comparison

GitHub API reads at report time returned:

- origin/main: 0ad340eb6e003c589d4de3efc93d2a9bb1f0de88
- origin/integration/taskbar-integration5r3: 12e04a11c2c8e080ae51bf19c2992006a4ce2753 before the documentation commit
- Merge base: 079212c87b0809bbab6e1f6cdc89ea8e2371af0f
- Mainline commits since the base: 3
- R3 commits since the base: 60

The branches diverged. The three mainline commits include the S22R34 processor-state isolation handoff qualification and its interactive guest report. GitHub's comparison lists changes to protected_task.cpp, the AMD64 extended-state and multitask-scheduler contracts, and their tests and S22R34 reports. These changes overlap the failed Gate D area. They may address it, but this run does not prove that; requalification against the reconciled source is required.

The local integration checkout's origin/main tracking ref was still at 079212c when inspected, so GitHub API was used for the current remote comparison. Do not rebase or advance the tested R3 candidate silently.

## 14. Separate optional gaps

Preview thumbnails, multi-window grouping, taskbar overflow, and genuine copy progress remain separate bounded taskbar qualifications. They were not required to explain the failures above and were not changed in this milestone.

The unidentified seventh historical edit remains closed by the owner's 2026-12-03 disposition as unrecoverable and intentionally abandoned for this integration. It is not reopened here; the six recovered diffs and their evidence remain preserved.

## 15. Acceptance gate matrix

| Gate | Status | Finding |
| --- | --- | --- |
| Git/workspace protection | Pass | R3 isolated; primary main inspected read-only; no source edits |
| Retry6 | Reconciled, incomplete | Ended with no guest S5 or sync evidence; QAC released |
| Canonical production build | Pass | Canonical ServerV03PacManOnly candidate and package audits passed |
| Start-menu Explorer launch and basic taskbar lifecycle | Partial pass | Launch, running entry, context menu, pin, and close while pinned passed; minimize/restore evidence is ambiguous |
| Pin re-launch, unpin, final close and stale-state cleanup | Open | Not completed |
| Settings and pin persistence | Pass | Native UI writes and exact records survived guest S5 and cold boot |
| Native volume flush, VFS sync and ACPI S5 | Pass for Shell route | Block flush status 0, VFS sync complete, guest ACPI S5 and QAC exit 0 |
| Start → Shut down → Yes | Open | Menu opened, but confirmation path not completed |
| Cold-boot readback | Pass | Pin and previews setting loaded; no Explorer running on boot |
| FAT32 integrity | Pass | Three read-only audits, 37/37 reachable, matching mirrors, no errors |
| S22R34 native diagnostic | Fail at Gate D | Stateful #PF recovery rejected at survivor/frame-ownership check |
| Focused hosted regressions | Pass with corrected rerun | 18/19 initial entries passed; FAT/VFS rerun 88/88 |
| QAC cleanup | Pass | Zero processes, foreign guests, sessions, reservations, queue, and blocked requests |
| Current mainline compatibility | Open | Main is 3 commits ahead and R3 is 60 commits ahead of merge base |

## 16. Final outcome and next action

Final outcome: TASKBAR_INTEGRATION5R3R1_NATIVE_PARTIAL. The release candidate is not ready for mainline delivery and no merge is recommended.

The smallest safe follow-up is an isolated successor qualification that reconciles the three newer mainline commits with the R3 taskbar candidate, then reruns the S22R34 native Gate D and hosted scheduler/extended-state checks against that exact source. On the same final production source and image, visually prove minimize/restore, finish the pinned re-launch, unpin, final-window stale-state sequence, and complete the Start → Shut down → Yes acceptance path. Preserve this tested R3 revision and its evidence as-is while doing that work.

Do not merge to main in R3R1. The only intended commit from this milestone is this report on integration/taskbar-integration5r3; publish it only as a safe fast-forward if the remote tip remains the recorded R3 SHA.
