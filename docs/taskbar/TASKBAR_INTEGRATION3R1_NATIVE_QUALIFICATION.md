# TASKBAR-INTEGRATION3R1 — Native Qualification

**Outcome A — `TASKBAR_INTEGRATION3R1_NATIVE_QUALIFIED`.** The exact mainline-reconciled Integration3 candidate booted under QAC-managed AMD64 QEMU/OVMF. RAMDISK alias and page-table ownership validation remained active and passed; root and `/system` mounted; desktop, Start Menu, and real File Explorer worked. Essential taskbar controls, settings and pin updates, two save/shutdown/restart cycles, ATA flush, FAT32 synchronization, ACPI S5, and read-only FAT checks passed. No significant Integration3 regression was reproduced.

The full preview-hover interaction and the previously partial grouping, overflow, and copy-progress behaviors remain bounded qualification gaps. Current mainline has advanced since this candidate was reconciled; reconcile its newer CPL3 exception-recovery work in TASKBAR-INTEGRATION4 before merging. R1 did not modify or merge to `main`.

Recorded: 2026-11-28 (America/Los_Angeles)

Candidate branch: `integration/taskbar-integration3`

Source merge commit: `c334d04f3c2dd7ccc57807ee513741b268218327`

## 1. Git identity and source verification

Expected working checkout: `E:\dev\guideXOSServer_TASKBAR_INTEGRATION3`

Remote: `git@github.com:guideX/guideXOS-Server.git`

At R1 start the actual branch was `integration/taskbar-integration3`, HEAD `dac6144da10b4510304bfaaefa41a35d0256f68d`, clean and equal to `origin/integration/taskbar-integration3` (0 ahead / 0 behind). This was newer than the earlier reported `3b67e0b` because two documentation-only R1 status commits already existed. `c334d04` is an ancestor of the branch and has parents `02422a86d44319e6e6473342af7e8b1e29c55ff9` (mainline) and `15e16d8c15038717741eb8135eb897a2b792acf0` (Recovery2). `git fsck --full --no-reflogs` exited 0; it reported dangling objects but no object-integrity errors.

The source comparison from `c334d04` to the R1 start contains documentation additions only. No production source changed after Integration3. The tested ISO manifest identifies `c334d04` and the packaging worktree was clean, so the hosted Integration3 regressions below remain source-matched.

### Current mainline, read-only

The protected checkout `E:\dev\guideXOSServer` was left untouched. It is on `main` at local HEAD `b52d6791786bff1d7cc3caa08d14d030289d5d2c`, with a clean worktree and one local documentation commit ahead of `origin/main` at `a61fc6ec6b5e4b2d33fb7e74c78901f891f31394`. That local commit updates the S22R29R1 acceptance report; R1 did not modify it.

Since the candidate's mainline parent `02422a86`, remote `main` added `ce4d4a98` and three documentation/status commits through `a61fc6ec`. The code commit adds CPL3 exception-recovery changes in shared files including `kernel/core/main.cpp`, `kernel/core/native_elf_baremetal.cpp`, interrupt/protected-task code, `kernel/Makefile`, and new contract/tests. The inspected diff did not show direct edits to taskbar, RAMDISK alias, UEFI paging, App Model, FAT/VFS, ATA flush, or shutdown implementation, but shared kernel and native-ELF paths make a controlled three-way reconciliation and targeted requalification necessary before final merge. Preserve the protected checkout's local documentation commit and separately owned files.

## 2. QAC discovery, admission, and cleanup

The coordinator was already loaded and healthy: QAC 2.0.0, PID `20468`. `GUIDEXOS_QAC_CLI` was unset and `qac.exe` was not on `PATH`, but the established executable worked by its actual path:

`E:\dev\QAC\src\GuideXOS.QAC.Cli\bin\Debug\net10.0-windows\GuideXOS.QAC.Cli.exe`

This was a PATH-resolution issue, not a coordinator or QAC infrastructure failure. No package, wrapper, coordinator, or production code was installed or changed. Before each request, health/list/queue checks showed no foreign QEMU and no other acceptance owner. Each guest ran as the QAC-registered direct QEMU child under an exclusive `guideXOSServer` acceptance reservation:

| Session | Reservation | QEMU child | Result and cleanup |
|---|---|---:|---|
| ISO-only | `11ae7e833afa4a0d84551f4a978ced4a` | 25524 | UEFI boot reached kernel/desktop; bounded runner deadline expired; child exited 0 and reservation released. |
| FAT Boot A | `82e2d132fa854ffe8b3bf025b08326e4` | 26948 | Native interactions and UI S5 completed; QAC inspect showed Released. Initial non-TTY runner input ended while QEMU remained managed; the same reserved child was driven through its loopback QMP endpoint and then released. |
| FAT Boot B | `04e1a02631f54e0e8b41dac70d4e00ad` | 28384 | UI S5 and QAC release confirmed. Runner later received `VM not running` while sending a click after guest shutdown. |
| FAT Boot C | `9b1ffef9484447a59586d06e3a5159ed` | 24872 | UI S5 and QAC release confirmed. Runner likewise received `VM not running` at the post-shutdown click step. |

The ISO-only runner classifies its time limit as `FAIL`. For Boot B and C the generic runner's `result` is also `FAIL`: this `ServerV03PacManOnly` manifest has `kernelProfileFlags=none` and `publicPreviewSecurityPolicy=not_enabled`, so it does not emit the `[PACMAN-SMOKE]` marker expected by that runner's generic pass classifier. These are harness/profile classification limitations, not fabricated guest PASS markers. Native results below are based on actual serial output, QAC reservation records, read-only disk inspection, and screenshots.

After Boot C, QAC `inspect` showed reservation `9b1ffef...` **Released** because its registered child exited. `status`, `list`, and `queue` showed coordinator Online, zero managed QEMU, zero foreign QEMU, zero reservations/sessions, zero queued or blocked requests. The same released state was independently confirmed for the other sessions. No QAC resources remain allocated.

## 3. Candidate artifact and build provenance

The existing Integration3 artifact was reused after manifest, source, ISO, and extracted payload identities were checked; no rebuild or overwrite was needed.

| Item | Verified identity |
|---|---|
| Profile / source | `ServerV03PacManOnly`; `c334d04f3c2dd7ccc57807ee513741b268218327` |
| Build ID | `545ed247-9f12-4973-8df3-0cf11da8178e` (success; clean source at build start) |
| ISO | `out\release-profile\545ed247-9f12-4973-8df3-0cf11da8178e\artifacts\guideXOS-Server-v0.3.0-amd64-pacman-only-candidate.iso`; 90,245,120 bytes; SHA-256 `139cce7c95517c97ff92dfb310440a8ce1ca24a76348202d809ea95d332ea0bf` |
| UEFI boot image | `UEFI_BOOT.IMG`; 90,177,536 bytes; SHA-256 `310fc90f2e970fd04c262d803519d0f61941b1bf704c7ee4e4d5d4cf30db6892` |
| EFI loader | `EFI/BOOT/BOOTX64.EFI`; SHA-256 `0d14b5a166fcc788bf681da965257f7923e06c7f0547c757100adc795fc8d68a` |
| Production kernel | `kernel.elf`; SHA-256 `55342060360b18cfedd092edeabdb90f1c6e9edcc4893ad2510e8df93bf931c7` |
| System RAMDISK | `ramdisk.img`; SHA-256 `ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05` |
| Packaged native application | PacMan manifest SHA-256 `3f3592e6c76053e323f16d48073e98c67d7f5702b8e47f0b507d6bfb3d126449`; AMD64 ELF SHA-256 `eeb544bbb2e2574eeaed7bb7f0bad61ea24f6945231b7757223a225b30b8e1cc` |
| Toolchain | MinGW-W64 GCC 15.2.0; GNU ld 2.46.0.20260210; NASM 2.16.03; Python 3.12.10; PyFatFS 1.1.0; PyCdlib 1.16.0 |
| QEMU / OVMF | QEMU 11.0.0, `C:\Program Files\qemu\qemu-system-x86_64.exe`, SHA-256 `a930e028f93d0fa47e4d58bdad2432f7466dc2b6af0ae376f7f7a298ffdd02`; `C:\Program Files\qemu\share\edk2-x86_64-code.fd`, SHA-256 `33090cc07675baa5190d9f1e84bf5176b33bcbfa9bacac522961150cdb6dbb2a` |

The QAC manifest and release manifest agree on the ISO and OVMF hashes. The extracted EFI image and `/Apps` payload were checked against the candidate manifest before the FAT32 test image was staged. No stale output was substituted. The previous Taskbar Review ISO, Recovery2 bundles, and pre-existing FAT32 artifacts were preserved.

## 4. ISO-only UEFI boot and memory validation

The ISO-only guest used the exact read-only candidate ISO and OVMF code image under QAC. Serial evidence records OVMF's UEFI DVD entry, UEFI bootloader, kernel entry, BootInfo handoff, memory validation, root and `/system` initialization, and desktop loop. Its runner ended at the configured bounded runtime and therefore does not supply an automated guest PASS marker; the same exact ISO is also the boot media for the three writable-volume runs below.

On FAT Boots A, B, and C, serial output records:

- OVMF UEFI entry, bootloader, kernel entry, and `Boot method: UEFI BootInfo`.
- Successful pre-handoff mappings for kernel entry, BootInfo, stack, PML4, framebuffer, and trampoline.
- RAMDISK alias mapping `0x0000400000000000 -> 0x00000000554B9000`, size `67108864` bytes.
- Kernel page-table ownership validation `page-table-tree=valid`; observed page counts `0x281` on A and `0x280` on C, both below the `0x400` limit.
- No disabled or weakened page-table, permission, address, or memory-ownership validation.
- Writable root mounted as FAT32 from ATA block device 0 and `/system` available from the read-only release media. The Navigator marker reports `vfs.root_fs_type=FAT32`, `vfs.root_block_device=0`, and `vfs.system_mount=/system`.
- Wallpaper/desktop initialization, PS/2 keyboard and mouse initialization, `mouse_available=true`, `keyboard_available=true`, and real pointer/keyboard UI input.

The ISO-only guest also received real QMP keyboard events (`ctrl-esc`, arrow navigation, and `esc`); mouse operation was exercised repeatedly through the taskbar, menus, desktop items, and Explorer window controls.

No alias collision, overlap, panic, or memory-validation failure was observed. The recovered alias operated alongside the existing page-table ownership checks.

## 5. Enhanced taskbar and native UI interaction

Boot A opened Start and launched the real File Explorer window. Its taskbar entry appeared while running, and the app's context menu identified File Explorer and offered the correct pin action. Minimize displayed the supported title/state fallback card; moving into the card and activating it restored the same Explorer window. Closing the window removed its running state while the pinned entry remained, and activating the pin relaunched Explorer. Start Menu, Explorer, activation, minimize/restore, close, right-click menus, taskbar settings, and focus were exercised through guest input.

Boot A changed settings through the native taskbar menu and production save path to `top`, `expanded`, `icons-only`, and auto-hide enabled; previews and activity indicators remained enabled. Pointer movement away hid the top bar, moving to the configured edge revealed it, and movement between the bar and open UI was exercised. Boot B displayed those settings after cold boot. Boot B then saved `bottom`, `standard`, `icons-labels`, and auto-hide disabled; Boot C cold boot showed these restored values. Supported label/presentation and size choices were changed through the guest UI.

The minimized File Explorer fallback card was visible and interactive, but a full thumbnail/preview-popup flow was not established: hovering an active Explorer entry did not produce a thumbnail. Do not treat the single fallback-card rendering as complete preview qualification. Auto-hide/docking behavior passed; complete preview popup behavior remains partial.

Boot B used the Explorer taskbar context menu to unpin the real app; serial records `pins=00000000`. After closing the running Explorer window, the taskbar contained no stale application entry. Boot C loaded `/taskbar.pin` and had no File Explorer taskbar pin; Explorer launched normally from its desktop icon, appeared as a running taskbar entry, and that running entry disappeared after closing. No duplicate pins or stale previews were observed.

Screenshots and serial logs are under `out\taskbar\TASKBAR-INTEGRATION3R1-20261128\qac-iso`, `qac-fatA`, `qac-fatB`, and `qac-fatC`. Representative images include Boot A `fatA-taskbar-context.png`, `fatA-settings-after-autohide.png`, `fatA-preview-activated.png`, and `fatA-explorer-closed.png`; Boot B `fatB-settings-restored.png`, `fatB-second-cycle-settings.png`, and `fatB-unpinned-closed.png`; Boot C `desktop-coldboot.ppm`, `taskbar-context-restored.ppm`, `explorer-window-unpinned.ppm`, and `explorer-closed-unpinned-final.ppm`. PPM frames remain intact; companion BMP previews are derived copies.

## 6. FAT32 settings, pin persistence, and shutdown

The fresh 128 MiB disposable FAT32 image was `E:\CodexArtifacts\S22R22\persistent-data\guidexos-taskbar-integration3r1-20261128-fresh.img`, label `GXOSDATA`, marker `GXOSDAT.ID`, and `/APPDATA`. The candidate `/Apps` package tree was staged before boot so real App Model discovery could run. No desktop settings or taskbar pin file was pre-seeded. The image was attached only as the intended writable ATA data volume; ISO and firmware remained read-only, networking was disabled, and no host filesystem integration was attached.

| Cycle | Guest operation and result | Image SHA-256 after clean exit |
|---|---|---|
| Before Boot A | Staged candidate package tree; image was fresh with no saved settings/pins. | `a738fe7df3bdaf818807d6b711a3734b86cc062ea7d36f7cab889d58ea945c29` |
| Boot A → Boot B | Saved `top / expanded / icons-only / auto-hide on`; pinned File Explorer. UI shutdown synced and requested S5. | `b10c4aca66380a6ef20bd0aa17d183220e9e55ba9a23a2e33e0f799d34943183` |
| Boot B → Boot C | Restored Boot A values and pin, saved `bottom / standard / icons-labels / auto-hide off`, then unpinned Explorer. UI shutdown synced and requested S5. | `3549be9ec000e04c432a4f6ecb9454a495d3013bf01cf94e259ad0252bf69c00` |
| Boot C final | Restored Boot B values and empty pin list, launched/closed unpinned Explorer, then UI shutdown synced and requested S5. | `97aed4d2dffa0c6ce66befed0ddf196503ae9373f3ef0cf3493c69e7a6324f8c` |

Each FAT guest log shows the UI shutdown request, storage sync start, `LFPASTE_FLUSH_END status=0x00`, `[VFS] sync complete mount=/ fs=FAT32`, storage sync complete, and `poweroff_request method=acpi-s5 pm1a=0x3400`. No flush or sync failure was logged. QAC observed each registered QEMU child exit and released the reservation. Boot B/C runner QMP errors occurred after the guest had entered S5 and are documented as harness shutdown races; serial and independent QAC inspect establish the guest and resource outcomes.

Read-only FAT32 inspection after each boot found matching FAT mirrors, 2,951 allocated and reachable clusters, zero orphan clusters, and the expected directory entries. Final `/DESKTOP.CFG` contains `taskbarPosition=bottom`, `taskbarSize=standard`, `taskbarPresentation=icons-labels`, `taskbarAutoHide=0`, `taskbarShowPreviews=1`, and `taskbarShowActivity=1`. Final `/TASKBAR.PIN` is exactly `version=1\n`, representing no pins. There are no duplicate pins, unexpected saved-value losses, orphan clusters, or observed FAT inconsistencies. The final image SHA-256 is `97aed4d2dffa0c6ce66befed0ddf196503ae9373f3ef0cf3493c69e7a6324f8c`.

## 7. Previously partial behavior

Unpin, close, relaunch, and stale running-icon cleanup received real native checks and passed. Complete hover-preview interaction remains partial as described above. Same-AppID grouping, overflow pagination, and real File Explorer copy progress were not demonstrated. The release provides one packaged native application and the bounded guest run did not create artificial windows or progress events to manufacture those gates. No claim is made for those behaviors; they remain follow-up qualification work and were not required to establish the essential taskbar path.

## 8. Hosted regression evidence

No production source changed after the source tested in Integration3, and the exact existing ISO/kernel/payload hashes were verified, so the Integration3 hosted results are reused rather than rerun:

| Regression | Reported result |
|---|---:|
| Taskbar model | 119 `check()` assertions reported passing (count derived from test source) |
| App Model identity | 25/25 |
| App Model file activation | 60/60 |
| Settings native-runtime logic | 908/908 |
| ATA PIO flush | 80 checks, 0 failures |
| FAT/VFS persistence and FAT32 growth | 82 checks, 0 failures |
| Release RAMDISK mount/profile | 9/9 |
| AMD64 memory foundation | Hosted validation passed; no CPL3/page-fault claim inferred |

The source report also records the applicable compositor/window-manager and RAMDISK alias checks. Hosted results support—but do not replace—the native serial, input, shutdown, or FAT evidence in this report.

## 9. Evidence preservation note

An R1 handling mistake overwrote one ignored historical output file: `E:\dev\guideXOSServer_TASKBAR_INTEGRATION_RECOVERY2\out\taskbar\RECOVERY2R1\native-fat32-bootA-20261127\fat32-host-inspection.txt`. The Recovery2 inspector writes beside itself; it was invoked there once before the issue was noticed. No version-controlled copy or accessible shadow copy of that detailed output was available. The file is now a clearly labelled reconstructed historical summary from the Recovery2 report/preflight, not the original byte-for-byte inspection. Other Recovery2 Boot B/C outputs and all reviewed ISO/image artifacts were preserved. All later R1 inspections used copies of the inspector inside the R1 evidence tree. The separate R1 image with duplicate `/APPS` staging was never attached to QEMU and was preserved. No existing FAT32 image was overwritten.

## 10. Gate matrix

| Gate | Status | Evidence / reason |
|---|---|---|
| G1 — Git identity and synchronization | **PASS** | Actual start HEAD `dac6144`; clean and synchronized with origin. Candidate merge parents and integrity checked. R1 report is committed and its integration-branch synchronization is recorded below. |
| G2 — QAC coordinator/CLI access | **PASS** | QAC 2.0.0 online; supported CLI found and invoked by actual path. Cause was missing PATH resolution, not unavailable infrastructure. |
| G3 — Exclusive QAC admission | **PASS** | ISO-only plus three writable boots received exclusive QAC acceptance reservations; no foreign or competing owner was displaced. |
| G4 — Integrated AMD64 UEFI boot | **PASS** | Exact candidate entered through OVMF UEFI, bootloader, kernel, BootInfo handoff, and desktop on ISO-only and writable boots. ISO-only runner ended at its bounded deadline; writable boots independently exercised the same candidate media. |
| G5 — RAMDISK alias/page-table validation | **PASS** | Alias mapped to the 64 MiB RAMDISK; kernel page-table ownership remained valid below limit; no weakened checks or collision observed. |
| G6 — Root and `/system` mounts | **PASS** | Root FAT32 device 0 and release `/system` available; serial markers recorded. |
| G7 — Desktop, Start Menu, real Explorer | **PASS** | Desktop and Start UI opened; real File Explorer launched from Start and desktop. |
| G8 — Essential taskbar interaction | **PASS** | Running icon, pin/unpin, activation, minimize/restore, close, context menu, and settings actions exercised with real UI windows. |
| G9 — Hover preview and auto-hide | **PARTIAL** | Docking and edge reveal/hide passed. Interactive minimized-state fallback card passed; active-window thumbnail/full preview-popup behavior was not established. |
| G10 — Native settings and pin changes | **PASS** | Guest UI changed size, position, labels, auto-hide and pin state; save records and later reloads verified. |
| G11 — VFS sync and ACPI S5 | **PASS** | All writable boots logged successful flush, FAT32 sync, S5 request, registered QEMU exit, and QAC release. |
| G12 — Cold-restart persistence | **PASS** | Two successive save/S5/cold-boot cycles restored the expected setting values and pin list. |
| G13 — Host-side FAT integrity | **PASS** | Read-only inspections: mirrored FATs equal, all allocated clusters reachable, zero orphans, expected final config/pin content. |
| G14 — Grouping, overflow, progress, cleanup | **PARTIAL** | Unpin/close/running-icon cleanup passed. Same-AppID grouping, overflow pagination, and real copy progress were not demonstrated. |
| G15 — Relevant builds and regressions | **PASS** | Verified source-matched release artifacts; Integration3 hosted regression report remains applicable because production source is unchanged. |
| G16 — Current mainline compatibility | **PARTIAL** | Assessed; current main has newer CPL3 exception-recovery changes in shared kernel/native-ELF paths. Reconcile and target-test in Integration4 before merge. |
| G17 — QAC cleanup and resource release | **PASS** | All four reservation inspections are Released; final QAC inventory is zero sessions, reservations, foreign QEMU, queue, and blocked requests. |
| G18 — Documentation and delivery | **PASS** | This report committed and safely synchronized to `integration/taskbar-integration3`; no main ref or protected checkout changed. |

## 11. Outcome and next action

**Outcome A — `TASKBAR_INTEGRATION3R1_NATIVE_QUALIFIED`.** The actual Integration3 candidate has native AMD64 acceptance for boot/memory, filesystems, desktop, Start/Explorer, essential taskbar behavior, saved settings and pins, clean flush/sync/S5, and cold-restart persistence. The remaining behavior gaps are bounded and were already partial; no serious taskbar integration defect was reproduced.

**Next action:** proceed to **TASKBAR-INTEGRATION4 — Final Mainline Merge preparation**. Reconcile the candidate against current remote `main` at `a61fc6ec` and preserve the separately owned protected-checkout documentation commit. Specifically review shared kernel entry, interrupt/protected-task, native ELF, and build paths touched by the newer CPL3 recovery work, then repeat targeted regressions and native qualification on the reconciled source. Keep grouping, overflow, complete preview interaction, and copy progress visible as follow-up gates. Do not merge into `main` in R1.

## 12. Git delivery

R1 changed documentation only. Before delivery, `git diff --check` passed. The completion report was committed on `integration/taskbar-integration3`; its exact SHA is recorded in the final delivery summary. Before push, the connected GitHub compare of `integration/taskbar-integration3` against `dac6144da10b4510304bfaaefa41a35d0256f68d` returned `identical` (0 ahead / 0 behind), confirming that the remote branch had not advanced. The safe fast-forward push targeted only `refs/heads/integration/taskbar-integration3`; the resulting branch comparison and exact HEAD are recorded in the final delivery summary. No force update or push to `main` was used. Final local status is clean and synchronized at the report commit; the protected `main` checkout was left untouched.
