# TASKBAR-INTEGRATION5R3 — Native Readiness

- **Date:** 2026-12-03
- **Integration branch:** `integration/taskbar-integration5r3`
- **R3 source merge revision:** `532ffb6ee83000ae23d48261eedfa17f162274f6`
- **Outcome:** `TASKBAR_INTEGRATION5R3_REQUALIFICATION_REQUIRED`
- **Mainline action:** No merge to `main`.

## 1. Starting state and ancestry

R3 started from the owner-pushed R2 branch tip `c34a7b6d8f31e8a894b06e1034f90c4ac84041a2`. The owner-provided PowerShell transcript records the successful push and an `ls-remote` match for that SHA. The isolated R3 worktree is `D:/dev/guideXOSServer_TASKBAR_INTEGRATION5R3` on `integration/taskbar-integration5r3`.

The latest mainline fetched for R3 was S22R34 at `079212c87b0809bbab6e1f6cdc89ea8e2371af0f`, whose parent is R1's mainline parent `9634a89dcc377e8f90d260482b4a132e333316f2`. The R3 merge commit is `532ffb6ee83000ae23d48261eedfa17f162274f6`, with parents in this order:

1. R2 candidate `c34a7b6d8f31e8a894b06e1034f90c4ac84041a2`
2. S22R34 mainline `079212c87b0809bbab6e1f6cdc89ea8e2371af0f`

The merge was traceable and had no text conflicts. It retains R2 and adds the newer protected-task/scheduler contracts and qualification material from S22R34. The merge did not modify `main`.

## 2. Historical patch disposition

The bounded recovery records remain at `D:/CodexArtifacts/TASKBAR_INTEGRATION5R2_PATCH_RECOVERY_20261202`. The extracted six-diff record SHA-256 is `8a9de1c09ab689b382b19406c6c6421b9227414aeccc96cf15eb7850e3ba9692`; the source archive SHA-256 is `32806731a1ce80a8b37c83941a6ef23ac054feba714097f9f72462adfa9df587`. The six payloads and R2 recovery report are preserved.

The unidentified seventh edit remains unknown. On 2026-12-03, the owner authorized closing the search and classified it as **unrecoverable and intentionally abandoned for this integration**. It is not classified as exactly recovered or proven superseded. No filename or source contents have been inferred. The authorization resolves only the historical recovery question; it does not waive any acceptance requirement.

## 3. Mainline reconciliation

R3 includes the fetched S22R34 changes involving `protected_task.cpp`, AMD64 protected-task assembly, exception and multitask-scheduler contracts, scheduler/termination behavior, and managed qualification material. The merge retained these changes without conflict or reintroducing the older protected-task implementation. `S22R34_PROCESSOR_STATE_DIAGNOSTIC` remains disabled by default in the production configuration.

The merged source compiled and booted to the desktop under managed QAC. Hosted S22R34 extended-state, exception, protected-task, timer-preemption, termination/reaping, and multitask-scheduler contract tests passed. This is not native S22R34 fault-isolation qualification: the processor-state diagnostic configuration was not enabled in this desktop guest, and no protected-task fault/continuation diagnostic guest was run for R3.

## 4. Dependencies and source-to-binary provenance

The R3 ignored dependency working copy matches the previously qualified R1 dependency state and was reused without replacement:

- PacMan source revision: `a1e4985bc9f08742387e6c55afe1bce6c5930bab`
- Packaged PacMan revision: `8fc2aedd603ddc57e492bdc02c99442bb165109b`
- Mbed TLS source revision: `0fe989b6b514192783c469039edd325fd0989806`
- TF-PSA-Crypto source revision: `29160dd877d29658279fd683b2ae57b320ddcf09`

The canonical PowerShell build and packaging wrappers could not run because both Windows PowerShell 5.1 and the bundled `pwsh.exe` hung on a trivial no-op. A direct MinGW kernel build from R3 source succeeded using the same toolchain and explicit linker path; 330 kernel objects compiled. The full canonical symbol audit was not run. Direct ELF/PE inspection found an ELF64 AMD64 executable with entry `0x100000`, no ELF relocations, and no PE imports.

The validation kernel artifacts are under `out/validation/taskbar-integration5r3-build-20261203/kernel-build/bin/`:

| Artifact | Size | SHA-256 |
| --- | ---: | --- |
| `kernel.elf` | 2,919,592 bytes | `9245b14b359cdfa2acf397c5479ca4a70c093907098e867698aaba1591e1abcb` |
| `kernel.pe` | 3,044,313 bytes | `5f535ce772c46e15fe84cec23b6327909dfac87355ed88627a622d9eeab72ea2` |

The new validation-only ISO is `out/validation/taskbar-integration5r3-iso-20261203/guideXOS-Server-v0.3.0-amd64-r3-validation-retry1.iso`, SHA-256 `80cd37b27bf48a50d92f06e447f0c7deffc18d641f8f539d84540630a924b25c` (90,245,120 bytes). Its EFI FAT image SHA-256 is `579a500fc34b79096978f7164bee0767bfe0010bb934605e5be45c308d8a42cb` (90,177,536 bytes). `release_esp.py` creation and `release_iso.py` creation plus independent verification passed.

This is a validation image, not a canonical production release: it contains the R3-built kernel with the already-qualified R2 ESP payload. The R2-origin identity/audit files and the R3 validation notes are preserved separately. No historical R1 or R2 artifact hash is claimed as a newly qualified R3 artifact.

## 5. Hosted regression results

Tests were compiled and run directly into unique R3 evidence paths because the PowerShell wrappers hang. No test source was changed. Results:

| Area | Result | Executable SHA-256 |
| --- | --- | --- |
| Taskbar model: AppData selection, deferred pin-load retry, pin/unpin model, close cleanup | PASS | `16c674bb55421b4ef4a503141d388a98369eb61df15cb2bca8f9e914cc58953d` |
| FAT/VFS persistence: 88 checks, 0 failures | PASS | `367e94a758690d20a57751cfa2e3e6c70b0c314a72f0991b08badede04b0c417` |
| ATA flush: 80 checks, 0 failures | PASS | `926b9b364e860726738f8c31d6f19463c6f3ef8c4deaa6448c72114c9f942374` |
| User-data volume policy | PASS | `3f0b6a9c2669029f1510f1c51ec6e46599c0004783cf43384ba594bbd602fd68` |
| S22R34 extended-state contract | PASS | `580f639e1b2b785103072ca777315d8c2b0a1695f5a0b2d4c2ce17cbdd4a26a0` |
| Exception recovery / RF frame checks | PASS | `65215bbc51522702da29af39db3aa77f00392f2efdc69c3f3739f624d05beaec` |
| Protected-task fault contract | PASS | `9679ea59704a03f83ab673d9f541b074732fbd5fd16abaae79bf2b65ca6d2914` |
| Timer preemption contract | PASS | `95a57c0b310bcd7bd542d81c2011e78090c354379f02fcb93f8708a42f3328b5` |
| Termination/reaping contract | PASS | `6bec87894a0eb756fd1749cd5ff204bda022e84f5668be23d482ef39dec4b3eb` |
| Multitask scheduler contract | PASS | `583218cc73191a1b9ef0eada6351fd9999242d1f235479ee54c45b05bb3265ae` |

The task-termination continuation assembly text check passed. These hosted results do not substitute for native settings/pin persistence, S5, cold-boot readback, or the S22R34 diagnostic guest.

## 6. Managed native QAC run

The R3 validation ISO was run as `run-R3-GuestB-FullNative-Retry1-20261203` in QAC acceptance mode. The run directory is `out/validation/taskbar-integration5r3-native-20261203/run-R3-GuestB-FullNative-Retry1-20261203/`. QAC preflight recorded 0 QEMU processes, 0 foreign processes, 0 reservations, and 0 queued/blocked sessions. QMP verified the exact R3 ISO attached read-only and one virtual CPU. QEMU and firmware hashes matched the R2 verified tools.

The guest booted through UEFI and reached the production desktop with wallpaper, Trash, File Explorer, and the taskbar. Serial output confirmed a 1280×800 GOP framebuffer, FAT32 root mount, and the read-only `/system` resources. QEMU attached the fresh 128 MiB writable user-data copy as `GXOS-DATA-V1`; the original accepted seed stayed unchanged at SHA-256 `4bca4f0a30193d8cf1e65fbb60c2950cb1fd72ac44a9c6cb6f196a92a3f13656`.

The user-data copy changed from the seed hash during guest boot and ended at SHA-256 `65504b02d4441f5bafff41e44e50da49a9a6eed48d2b158cb25843075eec627f`. QMP/serial evidence showed the ATA device and FAT32 root mount. At early desktop initialization, AppData was not mounted yet; after mount, the guest read `/AppData/desktop.cfg` and found no persisted taskbar position/settings file. A read-only PyFatFS inventory parsed the resulting image: root, `APPDATA`, `DOCS`, and `DESKTOP` directories were readable; `APPDATA` contained `UNTITLED.TXT`, with no `desktop.cfg` or taskbar pin record. This is a read-only inventory, not a full FAT consistency audit. The seed image was not modified.

Five successful `LFPASTE_FLUSH` markers appeared, all with `stage=directory-create` and status `0x00`; those were boot-time user-folder creation and do not qualify a taskbar settings or pin write. No `VFS_SYNC`/`FAT_SYNC` marker was observed. Native settings/pin changes were not saved, so taskbar-specific ATA flush and VFS synchronization remain unverified.

The QEMU UI displayed separate host and guest mouse cursors. Attempts to align them and operate the taskbar resulted in desktop context menus; no taskbar preference or pin change was made. Therefore no native evidence exists for Explorer launch identity, running icon, minimize/restore, pin/unpin, taskbar context menu, close cleanup, or stale-running-state cleanup in R3. This input issue does not establish a product defect.

The guest was stopped with host QMP `quit`; no ACPI S5 event or guest shutdown was observed. No cold restart/readback was performed. QAC then reported `QEMU processes: 0 (0 foreign)`, `Managed sessions: 0`, `Reservations: 0`, and `Queued reservations: 0`; `qacReleasedCleanly` is true.

Key native evidence files include `execution-summary.json`, `output/qmp-transcript.jsonl`, `output/qmp-query-block.json`, `output/serial.log`, `output/qemu-debug.log`, `output/fat-readonly-inventory.json`, and screenshots under the run's `output/screenshots/` directory.

## 7. Persistence and filesystem disposition

The code and hosted tests retain AppData preference, writable-root compatibility, pin path selection, failure reporting, ATA flush behavior, and deferred pin-load coverage. In this R3 guest, `/AppData/desktop.cfg` was absent and no native settings/pin save was performed. The five directory-create flushes do not prove persistence of settings. Cold-boot restoration, `VFS sync`, ACPI S5, taskbar settings readback, pin readback, and post-S5 FAT integrity remain unqualified.

## 8. Kernel, scheduler, and application lifecycle

No S22R34 scheduler, exception-attribution, or kernel-survival defect was reproduced in the R3 build or hosted contract tests. The native desktop boot confirms that the integrated source starts under UEFI. Native CPL3 fault attribution/continuation under the S22R34 diagnostic configuration remains untested. File Explorer was visible on the desktop but not launched during this R3 run. The remaining essential taskbar lifecycle checks are launch and canonical identity, running icon, minimize/restore, pin/unpin, taskbar context menu, close, stale-state cleanup, and responsive desktop after supported fault recovery.

## 9. Outcome and minimum remaining gates

The historical seventh edit is formally closed as unrecoverable and intentionally abandoned for this integration, under the owner's explicit authorization. The candidate is **not ready for mainline** because native acceptance is incomplete and the canonical release build/audit path did not run.

The smallest next qualification is a fresh managed QAC run from the exact final R3 source/release build with controlled taskbar input. It must save one native taskbar setting and one pin change through production VFS APIs; show accurate write errors; record the taskbar write's ATA flush and VFS sync; shut down through ACPI S5; cold boot; verify settings and pins read back; and audit FAT integrity without changing the original seed. The same final build must pass the remaining essential taskbar lifecycle checks. Run the supported S22R34 diagnostic guest separately for protected-task fault attribution, continuation, cancellation, and reaping. Only then can the candidate be reconsidered for a controlled merge to `main`.

## 10. Git delivery

At the time this report was prepared, R3 source merge commit `532ffb6ee83000ae23d48261eedfa17f162274f6` was local on `integration/taskbar-integration5r3`. No changes were made to `main`, R1, or the original Integration5 checkout. QAC was released cleanly. The R2 branch remains at the owner-confirmed pushed SHA documented in the R2 report addendum.

## 11. R3 native persistence continuation

Sections 6–9 above describe the first native attempt (Retry1). The following managed QAC runs add evidence and supersede those sections wherever they say that no native settings write or cold-boot readback was attempted.

The installed tools were QAC CLI at D:/dev/QAC/src/GuideXOS.QAC.Cli/bin/Debug/net10.0-windows/GuideXOS.QAC.Cli.exe (SHA-256 268dfe0a8a315aa2912c67665df77061f51609b65a94a0596024c12b114800f0), QEMU at C:/Program Files/qemu/qemu-system-x86_64.exe (SHA-256 a930e028f93d0fa47e4d58bdad2432f7466dc2b6af0ae376f77ef7a298ffdd02), and firmware at C:/Program Files/qemu/share/edk2-x86_64-code.fd (SHA-256 33090cc07675baa5190d9f1e84bf5176b33bcbfa9bacac522961150cdb6dbb2a). These runs used the same R3 validation ISO SHA-256 80cd37b27bf48a50d92f06e447f0c7deffc18d641f8f539d84540630a924b25c and a disposable GXOS-DATA-V1 image derived from the accepted seed. The original seed remained unchanged at SHA-256 4bca4f0a30193d8cf1e65fbb60c2950cb1fd72ac44a9c6cb6f196a92a3f13656.

### Retry2 — Native setting save

In run-R3-GuestB-NativePersistence-Retry2-20261203, the native taskbar menu changed Application previews from On to Off. The disposable image changed from SHA-256 4bca4f0a30193d8cf1e65fbb60c2950cb1fd72ac44a9c6cb6f196a92a3f13656 to 3765725e80a1a6f175f9eb5b85da39b19cf76c17dae4228eec4dd8d2869f54a6. A read-only FAT inventory found /APPDATA/DESKTOP.CFG (362 bytes) containing taskbarShowPreviews=0, taskbarPosition=bottom, and taskbarSize=standard. Both FAT copies had SHA-256 03e0398d9207e1378b9fa6da1a4c6594713a29b73a37c026fbfb360144a0a541. The accepted seed was unchanged.

The setting value and FAT metadata change are proven on the disposable image. The serial log did not provide an ATA cache-flush or VFS-sync trace attributable to this taskbar write, so the native write's flush and sync remain unproven. QAC released cleanly with no QEMU process, reservation, or managed session remaining.

### Retry3 — Cold-boot storage readback

Run-R3-GuestB-Readback-Retry3-20261203 booted the same disposable image again with the same R3 validation ISO. It reached the desktop. After the guest stopped, the image SHA-256 was 1bfe13152ea53db510656dcf43244614e27e31b6a6d18e82be21a16384d934a9. The read-only inventory at output/readback-fat-inventory.json again found /APPDATA/DESKTOP.CFG with taskbarShowPreviews=0 and identical FAT copies with the same SHA-256. The saved screenshot is output/screenshots/readback-desktop-postboot.png.

This proves storage-level cold-boot readback after a host-managed stop and restart. It does not prove ACPI S5: QMP system_powerdown left the guest running, then the managed runner used host QMP quit. The read-only BPB/FAT-chain inventory is not a full filesystem consistency check. QAC nevertheless released cleanly with zero QEMU processes, foreign processes, reservations, and managed sessions.

### Retry5 — Desktop lifecycle attempt

Run-R3-GuestB-Lifecycle-Retry5-20261203 booted the same image and confirmed the desktop remained responsive. No application launch, pin change, or taskbar setting change was completed. Coordinate attempts opened the desktop context menu instead of the taskbar menu, so they are not lifecycle results and do not establish a product defect. QAC was stopped through host QMP quit and released cleanly. The image ended at SHA-256 cf694fdd1b44af80789f44c3c318583558120d6913bfc63de84507f6308b61c7; a read-only inventory still found taskbarShowPreviews=0 and matching FAT copies.

### Retry6 — Owner-assisted native acceptance

Run-R3-GuestB-NativeAcceptance-ManualAssist-Retry6-20261203 is a QAC-managed acceptance session using the same ISO and disposable image. QAC admission recorded one managed guest and zero foreign guests. The runner's QMP screenshot manual-assist-initial.png shows the desktop and successful startup notification. Its serial log records loaded taskbar position=bottom source=primary, confirming the primary taskbar settings file was read on this boot; the specific taskbarShowPreviews value is not logged there. The QEMU window screenshot API timed out, so the owner was asked to perform the File Explorer launch/minimize/restore/close and pin action, verify Application previews is Off where practical, then use Start → Shut down → Yes and leave the QEMU host window open. This session remains pending until its serial/QMP output and post-shutdown image are captured.

## 12. Updated gate status

| Gate | Current evidence | Status |
| --- | --- | --- |
| Historical seventh edit | Owner explicitly authorized unrecoverable and intentionally abandoned disposition; six recovered diffs and evidence remain preserved | Closed by owner |
| Native taskbar setting save | Application previews changed On → Off; /APPDATA/DESKTOP.CFG records taskbarShowPreviews=0 | Pass, storage write only |
| Cold-boot readback | Same value found in the data image after a separate boot; FAT copies match | Pass, storage-level; not S5 or full fsck |
| Native pin save and readback | No pin change is recorded yet | Pending |
| Taskbar write ATA flush and VFS sync | No taskbar-write-specific ATA/VFS trace was captured | Pending |
| ACPI S5 and shutdown sync | No guest S5 event yet; previous exits used host QMP quit | Pending |
| Explorer lifecycle and cleanup | Desktop is visible; launch/minimize/restore/close and stale-state cleanup remain unverified | Pending |
| S22R34 native protection guest | Hosted contracts pass; diagnostic guest not run | Pending |
| Canonical production build/audit | Direct MinGW build and validation ISO passed; canonical wrapper/symbol audit not run | Pending |
| Mainline compatibility | GitHub API rechecked origin/main on 2026-12-03 and returned 079212c87b0809bbab6e1f6cdc89ea8e2371af0f, the S22R34 merge parent | Pass for the current remote revision; recheck before branch delivery |

The outcome remains TASKBAR_INTEGRATION5R3_REQUALIFICATION_REQUIRED. No source change or merge to main is justified while the acceptance gates above remain open. Reconcile the retry6 user-assisted run into this report before changing the outcome to ready; an interim branch delivery must retain this explicit requalification status.
