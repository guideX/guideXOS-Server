# TASKBAR-INTEGRATION5R3R2 — Fault and lifecycle acceptance

## Result

**TASKBAR_INTEGRATION5R3R2_MAINLINE_RECONCILIATION_REQUIRED**

The R2 source passed the native S22R34 A–D diagnostic and the essential production taskbar lifecycle and graphical shutdown checks. The current mainline has substantial protected-resource and AMD64 task-entry changes. Final integration and native requalification remain necessary. No merge into main was performed.

## Baseline and preservation

The verified R3 branch and GitHub tip were `1cf0def27e1c11e62e39c207ca37f52e43eb840c`. Its S22R34 parent was `079212c87b0809bbab6e1f6cdc89ea8e2371af0f`. The isolated R2 branch is `integration/taskbar-integration5r3r2` in `D:/dev/guideXOSServer_TASKBAR_INTEGRATION5R3R2`. The checkout has an independent Git directory with no alternate object store. Git object integrity passed. The source used for all final artifacts was `b6f3e2893a1ee6a3f4fe6ccae14dbf416d780d57`. The report-only commit follows it.

The primary checkout `D:/dev/guideXOSServer` was inspected read-only at local HEAD `76609b19cb5e89dc07e6ad0dc6c23196e787051e`. The R3 linked worktree uses `E:/dev/guideXOSServer/.git`. Its unusual untracked output files, earlier images, screenshots and reports were preserved. No other checkout was reset or cleaned. The pinned Mbed TLS dependency was copied read-only into the isolated checkout's ignored dependency directory.

## Gate D diagnosis and correction

Native baseline `diagnostic-baseline-package/guest-run/native-7f44af71` reproduced the rejection. The first failed predicate was `survivor-no-progress`. The faulting task was `00523620` generation `13` and the survivor was `00523621` generation `14`, all hexadecimal. The survivor was Ready with zero iterations and observations. Its saved RIP was `0x00007F800000002A` and CR3 was `0x000000007CD0B000`. A timer can switch away before the survivor completes its first loop iteration. The saved instruction address alone cannot establish progress. Recovery correctly rejected this state.

The extended workload also used a bound derived from the integer workload. R2 records the emitted loop bounds and validates them. For the S22R34 fault scenario, the faulting payload waits for a kernel-published observation in its own private data frame. The scheduler publishes only after observing valid survivor progress and checking the faulting task's live identity, Ready queue membership and owned frame. The wait is bounded and traps on timeout. Publication stops after fault acceptance and survivor resume. Existing ownership and exception-frame checks remain fail-closed. An intermediate native run exposed publication after reaping, which was corrected before the final build.

Focused hosted tests cover loop bounds, initialization versus progress, and invalid progress. The final native run `diagnostic-final-package/guest-run/native-18c88099` passed A–D, including task and frame ownership, CR3, kernel continuation, selective off-stack reaping, cancellation, extended-state restoration, survivor checksum and frame accounting. Kernel heartbeat continued. The diagnostic guest was stopped through host QMP after acceptance. This does not establish guest shutdown.

The inherited evidence runner initially counted integer and extended result records together and expected voluntary vector `0x80` for timer-retired tasks. The corrected runner scopes integer records to their scenario and checks the observed timer vector `0x81` with independently validated stack ownership. The original failed runner output and serial log remain under `native-406c1bc7`. The safety checks for identity, CR3, checksum, saved state, reaping and frames remain in force.

## Mainline comparison

GitHub main resolved to `798ba6aa64aa510e293937c2088c6495864942e4` at the final check. It contains 25 commits after the R3 S22R34 parent. The immediate `e094f4b01` change corrects emitted workload bounds and adds scheduler regression coverage. R2 incorporates the relevant correction while retaining taskbar and Native ELF integration.

Exact source comparison found changes in `protected_task.cpp`, `protected_task.asm`, `main.cpp` and the scheduler contract. The compared exception contract and interrupts source were unchanged. Mainline includes S22R35 processor fallback and persistence work, S22R36 protected resource syscalls, and further lifecycle qualification. Commits `ec945ed4a` and `acbf7ddad` synchronize publication with observed progress and live Ready-task ownership for the S22R36 resource diagnostic. This supports the same safety approach. It does not establish acceptance of the R3 S22R34 scenario. R2 verifies that scenario independently.

The R2 correction is consistent with mainline's progress and ownership checks. The protected-resource syscall and task assembly changes still require semantic reconciliation with taskbar and Native ELF integration. No full mainline merge was attempted.

## Builds and hosted checks

Production build `194e6de2-7371-4965-9f31-f79b61fe7eca` used `ServerV03PacManOnly`. Bootloader, kernel, symbol audit, RAMDISK, PacMan and native app package stages passed. Developer Studio was not selected. The production kernel SHA-256 is `9245b14b359cdfa2acf397c5479ca4a70c093907098e867698aaba1591e1abcb`, identical to R3R1. The ISO SHA-256 is `8ea361ac1500eaf78af064674a73c68318dde3540dff2c223eb5a6d8d609ce64`. The embedded EFI image SHA-256 is `a9b721887a542fb8e6f144f917a34274206c141a4238a8d571a915651cc325d6`. The manifest contains 16 files.

The ISO wrapper failed on the installed PowerShell archive overload. Packaging used canonical build outputs and the repository's release ESP and ISO tools with verification and native ship-set and build-identity assertions. The separately enabled S22R34 diagnostic ISO SHA-256 is `3287615752e126fb0894e17852c165481b957294ce7898a104cd3edd35524a07` and its kernel SHA-256 is `e8870f29f0f5dd06a2c3d11265c5fe0fd91e90f6091ac5ece032e4f1cd315b4a`. It ran with one vCPU, WHPX and XSAVE/AVX. Diagnostic macros remain disabled in the production build.

Hosted checks passed for extended state, exception recovery, protected tasks, scheduling, timer preemption, termination and reaping, diagnostic recovery, AMD64 assembly, taskbar and App Model identity/actions, Explorer activation, settings, Native ELF security, FAT/VFS, ATA flush, RAMDISK and paging aliases, and compositor pointer input. Initial harness runs had output-path or seed preparation errors. Corrected runs are retained under `hosted-retry` and `hosted-retry2`. Scheduler and application identity and activation tests were repeated after the diagnostic changes. `git diff --check` passed.

## Native desktop and durability

The production lifecycle run `production-native/lifecycle-e42e6124` launched real File Explorer through Start. The serial LaunchDispatch identifies `gxos.builtin.fileexplorer`. Screenshots 19, 26–29 show the open window, minimize target, minimized desktop with its taskbar entry, taskbar restore target and restored window. The restored window was visible and active.

Screenshots 30–39 show pinning, the pin remaining after close, a taskbar relaunch with a visible Explorer window, unpinning while running, and final close with the taskbar entry gone. Direct taskbar activation calls `AppManager::launchAppById` and records the recent application. This route does not emit a second LaunchDispatch. The visible new window and recent record establish the relaunch. The first lifecycle guest reached its execution bound and was stopped by host QMP. Its later screenshot 42 is ambiguous and is excluded as relaunch evidence.

A fresh run `production-native/pin-durability-ac7504cf` launched through Start, pinned Explorer and closed it. The pin was written to `/AppData/taskbar.pin`. Start → Shut Down → Yes produced the desktop-ui shutdown request, ATA flush status 0, FAT32 VFS sync and ACPI S5. QEMU exited with QAC exit code 0. The read-only audit `fat32-pin-after-s5.json` found 36 of 36 allocated clusters reachable, matching FAT copies and no orphan or cross-linked clusters. The pin contained `appId=gxos.builtin.fileexplorer`.

The cold-boot run `production-native/coldboot-lifecycle-295af7a4` used a disposable copy of that cleanly shut down image. Serial reported pin persistence loaded. Screenshots 01–03 show the pin without an open window, the taskbar target and the new Explorer window. Screenshots 04–07 show unpin, the still-running window and final close with no Files entry. Serial recorded zero pins. Screenshots 08–10 show the Start target and the newly opened Explorer window. LaunchDispatch again identified the canonical AppID. Screenshots 11–13 show Start shutdown, confirmation and the Yes target. Serial recorded the desktop-ui request, ATA flush status 0, FAT32 VFS sync and ACPI S5. QAC exited successfully. The final read-only FAT audit `fat32-coldboot-final.json` found 36 of 36 allocated clusters reachable with no orphans or cross-links and an empty pin list.

The production kernel matches R3R1 byte for byte. Read-only RAMDISK inventories matched all 106 entries and 96 nonempty file hashes despite differing image hashes. The UEFI loader's text section matched R3R1. This preserves the earlier native settings and pin persistence and Shell shutdown evidence. R2 additionally verified pin cold-boot readback, GUI shutdown and FAT integrity. The image and loader metadata differences are recorded in `ramdisk-content-diff.json` and `loader-diff.json`.

## Evidence and ownership

The ignored local evidence directory is `out/validation/taskbar-integration5r3r2-20261220-161835`. It retains serial, QMP, screenshots, QAC records, artifact identities, build logs and hosted results. Original R3R1 artifacts remain intact. All guest runs used QAC-managed admission and disposable data copies. The final inventory in `qac-final-inventory.txt` showed zero reservations, managed sessions, queued reservations and QEMU processes. Task-owned resources were released. No foreign reservation was cancelled.

## Gate matrix

| Gate | Status | Evidence |
|---|---|---|
| R2-G1 | PASS | Verified R3 and remote identity, standalone checkout, Git integrity and preservation |
| R2-G2 | PASS | Native baseline identified `survivor-no-progress` |
| R2-G3 | PASS | Owned frame publication, bounded wait and preserved fail-closed checks |
| R2-G4 | PASS | Final native S22R34 A–D evidence |
| R2-G5 | PASS | Survivor continuation, checksum, reaping, heartbeat and frame baseline |
| R2-G6 | PASS | Lifecycle screenshots 19 and 26–29 |
| R2-G7 | PASS | Visible pinned relaunch and cold-boot screenshots 01–03 |
| R2-G8 | PASS | Cold-boot screenshots 04–07 and zero-pin serial record |
| R2-G9 | PASS | Cold-boot screenshots 11–13 and desktop-ui shutdown serial |
| R2-G10 | PASS | ATA status 0, FAT32 VFS sync and ACPI S5 |
| R2-G11 | PASS | R3R1 settings evidence, R2 pin cold boot and read-only FAT audits |
| R2-G12 | PASS | Canonical builds, identity and symbol audit, focused hosted regressions |
| R2-G13 | PASS | Exact mainline source comparison completed, final integration remains open |
| R2-G14 | PASS | Final QAC inventory contains no task-owned resources |
| R2-G15 | PARTIAL | Source and report committed locally, GitHub authentication prevented delivery |

## Delivery and next action

The report commit follows the artifact source commit listed above. The non-force HTTPS push could not authenticate with interactivity disabled. GitHub still had no R2 integration branch at the pre-push check. The local commits are preserved. Run the following in an interactive PowerShell session with GitHub credentials, then verify the remote tip against local HEAD.

```powershell
git -C 'D:\dev\guideXOSServer_TASKBAR_INTEGRATION5R3R2' push https://github.com/guideX/guideXOS-Server.git HEAD:refs/heads/integration/taskbar-integration5r3r2
git -C 'D:\dev\guideXOSServer_TASKBAR_INTEGRATION5R3R2' ls-remote https://github.com/guideX/guideXOS-Server.git refs/heads/integration/taskbar-integration5r3r2
git -C 'D:\dev\guideXOSServer_TASKBAR_INTEGRATION5R3R2' rev-parse HEAD
```

Reconcile the S22R35/S22R36 protected-task, syscall and assembly changes with this branch's taskbar and Native ELF work in a controlled integration. Repeat native processor and fault recovery, cancellation and resource lifecycle, production taskbar and Start shutdown, persistence and storage qualification on the reconciled source. Keep optional hover previews, same-AppID grouping, overflow and copy progress in their existing separate scope.
