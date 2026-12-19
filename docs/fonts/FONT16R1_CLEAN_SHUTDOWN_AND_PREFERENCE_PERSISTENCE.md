# FONT16R1 — Clean shutdown and preference persistence

**Outcome: `FONT16R1_QUALIFICATION_BLOCKED`.** Production shutdown has no filesystem-wide synchronization or application quiescence step. Per-file FAT writes request device flushes, but the ATA flush implementation does not check device error bits. No guest was admitted or booted. Cross-process durability remains unqualified.

## Repository and baseline

- Branch `FONT_SUPPORT`, initial HEAD `78a3ecd17826a881aeb11a102d53f527ca5979d1`. Tracked, staged and untracked worktree clean. No ignored entries reported by Git.
- Local `origin/FONT_SUPPORT` matched HEAD, ahead/behind 0/0. Both reported FONT16 commits exist. Candidate production source `ec221271e1d0c2f918202c56ba899b497cb172ae` is an ancestor, with no kernel or bootloader delta to initial HEAD.
- Read-only live `git ls-remote` failed with SSH public-key authentication. Live GitHub ancestry could not be confirmed. No fetch, pull, push or history changes.
- No existing FONT16R1 report or concurrent changes were observed at preflight.
- FONT15 remains `TTF_MINIMUM_SETTINGS_SIZE_ACCEPTED`, including the 560×360 window and 560×336 client. Its implementation and report were preserved.

## Shutdown contract

`kernel/core/desktop.cpp::perform_shutdown` is called from the desktop confirmation handler and `shell.cpp` for shutdown, poweroff and halt. On x86 it prints the final shutdown serial line, writes the QEMU debug-exit port, then attempts the ACPI PM1a port and Bochs port if execution continues. Debug exit requires the corresponding QEMU device. The historical launch plan does not include that device. The port writes have not been observed on this raw image.

The final serial line is printed before the port writes. It proves entry to the function. There is no call here to terminate applications, drain pending writes, synchronize mounted filesystems, flush block devices or shut down controllers. Application-specific shutdown methods exist, but this entry point does not invoke them. No shutdown completion or storage-ordering acknowledgment is emitted.

### Storage ordering

- `system_font_selection.cpp::persistPreference` synchronously writes scratch, verifies it by reading and parsing, writes the inactive slot and verifies it, then attempts scratch deletion.
- `vfs.cpp::write_file` dispatches FAT32 overwrites or creates to `fs_fat.cpp::overwrite_path_status` and `create_file_path_status`. Both flush after data and directory metadata writes. FAT deletion also flushes after directory and cluster changes. Errors map back through VFS. Scratch deletion is best effort.
- `fs_fat.cpp::flush_volume_io` calls `block::flush`. `block_device.cpp` returns success for a device without a flush callback, relying on its synchronous-write contract. `vfs::flush` and FAT writable-handle close also exist, but shutdown does not call them.
- `ata.cpp::ata_pio_flush` issues CACHE FLUSH or CACHE FLUSH EXT and waits for BSY to clear. Its `ata_wait_bsy` checks only BSY and does not check ERR or DF. A device-reported failure can therefore be returned as BLOCK_OK. The function also does not explicitly select the device. No failure was reproduced on target hardware in this run.
- `virtio_block.cpp::BlockDevice::flush` submits a flush when negotiated, otherwise returns success. This differs from the proposed IDE attachment and was not qualified here.

Per-write return and readback provide useful evidence under the backend contract. They do not establish a global shutdown barrier or prove all application data is quiescent. The shutdown path cannot produce the required ordered synchronization evidence today.

### QEMU observation

The historical plan uses `-no-shutdown`. QEMU documents that a guest shutdown produces SHUTDOWN and eventually STOP with that option, and query-status can report shutdown. Record the SHUTDOWN guest flag and reason, plus STOP and status, while retaining the owned QMP connection. These establish the emulator boundary only. QMP `quit` is a host request; the historical runner's `shutdown` sends it directly. Use it for owned cleanup only after independently verified guest synchronization and shutdown. ISA debug-exit may exit the emulator by a different path and requires separate evidence. QMP `system_powerdown` merely requests powerdown and may be ignored.

Reference: [QEMU QMP reference](https://www.qemu.org/docs/master/interop/qemu-qmp-ref.html).

### Smallest engineering handoff

The kernel/storage owners should establish a bounded shutdown barrier that quiesces relevant writers, flushes each mounted writable filesystem through its actual device, propagates device errors, and emits distinct completion/failure diagnostics before poweroff. Verify ATA flush command completion and error status for the selected device. Qualify success, injected failure and ordering before enabling the guest test. The Font Support branch did not change production shutdown or storage semantics.

## Preference record audit

`system_font_selection.cpp` owns serialization, parsing, loading and application. Records `/fontsel0.cfg` and `/fontsel1.cfg` are fixed 1024-byte text with format 1, a 64-bit sequence, kind, pixel size, hex-encoded path/family/style, file length, fingerprint, stable identity and an FNV-1a 32-bit checksum over preceding text. `/fontsel.tmp` is nonauthoritative.

- Parsing checks checksum, format, required fields and identity constraints. Built-in bitmap is 7 px. TrueType accepts 8–48 px and requires a valid canonical path and matching identity data.
- `readBestPreference` chooses the newer valid slot using serial-number arithmetic, including wraparound. One invalid slot leaves the other eligible. Neither valid slot results in bitmap defaults with corrupt/unsupported status where applicable.
- Initialization mounts persistent storage before `SystemFontSelectionInitialize` in `main.cpp`. The loader rechecks catalog identity, source bytes/fingerprint and metrics before setting the manager handle. Missing or stale faces leave bitmap active with a status.
- `applyRecord` stages the manager handle, calls synchronous persistence, then publishes size, sequence and selection generation on success. Failure attempts to restore the old handle and returns PersistenceFailed or RollbackFailed. Settings reports success only on Ok. A no-change already-persisted selection can return Ok without a new write.
- Publication overwrites the inactive slot after scratch verification. A partial overwrite leaves the selected slot untouched. Verification failure attempts to unlink the new slot; failure of that cleanup is not guaranteed to remove a valid newer record. On restart the valid sequence wins. Storage ordering still depends on the backend.
- Settings Cancel copies the active selection into pending UI state. Restore Defaults selects bitmap in pending state and requires Apply to persist it. Bitmap remains selectable after a damaged record.

## Media and candidate

Evidence is under `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT16R1\attempt-001`. The candidate was checked against the authoritative FONT15R4R6R2 preflight manifest, with 24/24 SHA-256 matches and no extra or missing files. Kernel SHA-256 `f53974791a47aa491c3091df8e576e2107ff6dd39cdeaf269355972717bdcc04`. No rebuild was needed.

The two existing images in `FONT16\continuation1` were opened read-only for verification. Both are 536870912 bytes, have a FAT32 boot sector and root cluster 2, volume ID `47584f53`, and exactly 22 expected payload files with matching sizes and hashes. Both whole-image hashes remain `9fa7fe2375c8071d9f799a575ab43130a1f6262acb09e9c416fa15d60d5f3553`, matching the initial manifest. Baseline has the read-only attribute; writable copy does not. No image was modified. Matching hashes establish unchanged bytes, with no evidence of a prior write; they cannot prove no guest ever opened the file.

The writable image contains slot 0 bitmap 7 px sequence 3, slot 1 Roboto Regular 16 px sequence 2, and a scratch copy of sequence 3. Expected initial selection is bitmap 7 px, subject to actual boot and mount. Proposed test choice is Roboto Regular 18 px. The raw image includes EFI/BOOT/BOOTX64.EFI and startup payload. Boot compatibility and root-device selection on this image remain unobserved.

The proposed attachment is raw IDE primary master with no snapshot, following the historical PC/WHPX topology. Kernel `mount_persistent_storage` skips named transient devices and mounts the first writable block filesystem at `/`; the font paths resolve under that root. A guest must confirm the device and mount. The boot ramdisk is separate. With no other writable disk attached, the intended raw image should be selected. Backend writeback and guest mount still require runtime verification.

## Host qualification

- QMP, pointer, QAC and runner suites: **122/122 passed**, rerun in this attempt.
- `scripts/run-system-font-selection-test.ps1`: **420 checks, zero failures**, rerun in this attempt.
- Tests cover valid bitmap and TrueType, size bounds, missing/invalid identities, corrupt and short records, newest-valid selection, partial writes, readback failure, storage-full failure, repeated saves, sequence rollover and reset. Tests use a host file fixture and cannot prove physical writeback. Cancel UI resets pending state; FONT15 covered guest interaction.
- Logs and media verification results are in `host-tests` and `media-manifests`. The existing pointer helper permits an action only after bounded fresh hit-region confirmation. Never retry uncertain movement or click without arrival.

## QAC and proposed two-session procedure

Read-only QAC status/list reported coordinator 2.0.0 online, zero reservations and zero QEMU processes at preflight. CLI SHA-256 `1b0911d84d9adb833e003e72fb373f0770a93fe3e1a5d197e0e090717c50d7ec`. Availability is transient. No reservation was requested because the shutdown prerequisite failed. No ownership, guest input, QEMU PID, screenshots, shutdown event or cleanup is claimed.

Proposed plans are saved in `session-a/proposed-plan.json` and `session-b/proposed-plan.json`. These are preparation records with unreserved endpoint choices. The historical runner is unsafe as a clean-shutdown observer. Qualify a bounded observer and QAC release path before using either plan.

1. Recheck candidate and media hashes, writable attributes, endpoint availability, shutdown barrier and helper tests. Recheck QAC and defer if occupied. Use the existing QAC acceptance coordinator and verify the exact reservation, owner PID, child PID, executable, QMP and display listener ownership before input.
2. Session A attaches the verified writable image directly. Capture initial mount, screen and selected values. Use settled pointer input to choose Roboto Regular 18 px, verify pending state, click Apply once and record UI, serial and slot evidence. Stop on uncertain input.
3. Initiate guest shutdown. Require the qualified barrier's successful filesystem/device results and guest shutdown boundary, then QMP SHUTDOWN with guest reason and stopped state where applicable. Bound the wait. Only then clean up the verified owned process through QAC, verify release and closed endpoints. Preserve the exact image path, record its hash and inspect its slots read-only after exit.
4. Obtain a separate exclusive grant for Session B. Verify a new process and endpoints, the same candidate and the **same writable image**. Do not restore, copy or inject preferences. Capture mounted volume and initial Fonts UI before any selection action. Match provider, family, size and preview to the saved record and production loader diagnostics. Optionally verify Cancel. Repeat the qualified shutdown and release checks.
5. If a prerequisite, ownership check, shutdown observation or Apply fails, preserve media and evidence. Do not start B with an unknown committed state. If B is deferred, retain A's image unchanged. Never terminate a foreign guest.

Sessions A and B were **not run**. No post-write hash or fresh-process readback exists. The original writable image remains at its original path.

## Typography inventory and integration

The [FONT16 inventory](FONT16_SYSTEM_WIDE_TYPOGRAPHY_ARCHITECTURE_AND_PERSISTENCE.md) contains the underlying source findings. Ownership below denotes the responsible workstream, inferred from source boundaries. Cross-workstream ABI decisions require owner review.

| Surface and owner | Production rendering and behavior | Next acceptance and risk |
| --- | --- | --- |
| Desktop icons, desktop | `desktop.cpp::draw_desktop_icon_item` uses bitmap `draw_text` and atlas metrics. Fixed cells and wrapping remain. | Test long labels, clipping, rename and hit boxes before opting into selected metrics. |
| Window titles, desktop/window manager | Desktop title draw uses `draw_shell_text_in_rect` with selected size capped at 13 px and bitmap fallback. Separate `KernelCompositor::drawText` remains bitmap. | Test centering, ellipsis, resize and redraw for both paths. |
| Taskbar, shell | `draw_taskbar_buttons` and clock layout use selected text capped at 12 px with bitmap fallback. Fixed button geometry. | Test dock positions, long names, date and selection at all sizes. |
| Start Menu, shell | `draw_start_menu` uses selected labels and header, capped at 12 px for role labels. Symbols retain bitmap drawing. | Test scroll, search, fixed rows and hit targets. |
| Control Panel, shell | `draw_control_panel` uses selected heading and labels with bitmap fallback. Measurement affects geometry. | Test layout, icon positions and fallback at size extremes. |
| Settings, Settings owner | `kernel_apps.cpp::drawActiveFittedText` and `SystemFontSelectionDrawPreview` use active/preview paths. Other application chrome uses fixed `appDrawText`. | Preserve FONT15 geometry and pending/Apply/Cancel behavior. Test clipping and scrolling. |
| File dialogs, application UI | `kernel_apps.cpp` save/open dialogs use fixed glyphs through `appDrawText`; no selected sizing in that helper. | Introduce measured bounds after layout review; test long paths and buttons. |
| Notifications and shutdown dialog, shell | `draw_notifications` and `draw_shutdown_dialog` use bitmap `draw_text`. Fixed offsets. | Test overflow, dismissal and confirmation hit targets. |
| Compositor, window manager | `KernelCompositor::drawText` and centered variant retain bitmap geometry. | Coordinate a separate adapter and parity tests with desktop. |
| Native apps, App Model | `native_elf_baremetal.cpp::host_draw_text` delegates to the runtime text implementation, which uses manager default at 7 px. Font5 demo has a separate 32 px path. Legacy fallback is limited to specific errors. | Preserve ABI, define size and baseline behavior, test old apps and errors. Developer Studio source calls the host text ABI; candidate binary provenance for that external checkout was not verified. |
| Navigator, Navigator owner | Local adapter uses SystemFont atlas and scaling. | Test wrapping, text measurement and navigation before migration. |
| Boot and diagnostics, kernel | Independent bitmap paths remain necessary before font initialization and on resource failure. | Retain early boot and recovery coverage. |

Selected shell text reads current selection at draw time and uses single-line layout with ellipsis. Size caps, fixed rectangles, fallback and missing glyph behavior affect metrics. Selection changes request desktop redraw; independent application repaint is not established. The existing provider contract remains suitable for the next adapter investigation. Its framebuffer draw is not a general scissor API.

### Dependency-ordered plan

1. FONT17, font/kernel owner, qualify a bounded layout adapter using the existing provider contract. Resolve the conflicting FontSize types, baseline conventions, clipping and fallback advances with host tests.
2. FONT18, desktop/window owner, migrate icon labels and compositor paths with opt-in rollback. Qualify geometry and redraw in guest.
3. FONT19, shell and Settings owners, complete taskbar, Start Menu, Control Panel, notifications and dialogs. Test hit geometry and FONT15 regression.
4. FONT20, App Model and application owners, define opt-in ABI behavior and migrate Navigator and native app surfaces. Verify existing apps and fallback.
5. FONT21, application owners, qualify preference-change invalidation for open windows and repaint behavior.

## Remaining gates and closeout

The first blocker is the production shutdown synchronization contract. Raw-image boot, actual preference write, ordered shutdown and fresh-process readback remain open. General user-data durability, top-level v0.3 build, PacMan audio, combined integration, security/isolation and public preview authorization remain independent gates.

Only documentation changed in this phase. The final commit and worktree status are recorded by Git history and the closeout evidence in the attempt directory.
