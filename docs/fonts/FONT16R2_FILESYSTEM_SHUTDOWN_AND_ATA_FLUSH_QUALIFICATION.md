# FONT16R2 filesystem shutdown and ATA flush qualification

## Outcome

**`FONT16R2_HOST_QUALIFIED_GUEST_PENDING`**. The implementation, host tests, AMD64 build and candidate verification passed. The final candidate has not booted. QAC entered Recovery Required during an earlier launch attempt and still blocked admission at closeout.

An earlier candidate completed an authentic guest shutdown under an exclusive grant. Two subsequent corrections changed the production binary. Its guest evidence therefore applies only to the earlier candidate. Cross-process font preference persistence remains unqualified.

## Repository and preservation

- Checkout `D:\dev\guideXOSServer_FONT_SUPPORT`, branch `FONT_SUPPORT`.
- Initial HEAD `1f6ec63d224a71d93dc465333cf44edafdf3baf4`. The FONT16R1 report and commit were present, and the commit was an ancestor of HEAD.
- Initial staged, unstaged and untracked sets were clean. No concurrent source changes or superseding FONT16R2 implementation were found. The ignored build dependency tree was inspected.
- Local `origin/FONT_SUPPORT` matched HEAD with ahead/behind 0/0. Read-only `git ls-remote` failed SSH public-key authentication, so live GitHub state could not be verified. No fetch, pull, push or history rewriting was performed.
- The checkout lacked the ignored mbedTLS source dependency. Its profile was verified after copying the dependency from the local Server checkout into this checkout's ignored dependency directory. The source checkout was left unchanged. The dependency is not part of the commit.
- The original 512 MiB `FONT16/continuation1/baseline.img` and `writable.img` both retained SHA-256 `9fa7fe2375c8071d9f799a575ab43130a1f6262acb09e9c416fa15d60d5f3553`. All guest writes used a separately created disposable image. Earlier FONT15 and FONT16 evidence remains intact.

## Findings and ownership

FONT16R1 found no shutdown-wide filesystem barrier and an ATA flush that accepted BSY clearance without checking ERR or DF. The existing per-file FAT paths already submitted sector writes synchronously and requested a device flush at commit points. Their readbacks did not establish shutdown-wide quiescence.

The owning modules are the kernel desktop and main loop, VFS, FAT, block-device layer and ATA PIO driver. These production implementations reside in this checkout. Changes affect shutdown and storage behavior across the OS. No other storage implementation was duplicated. RAM disk receives an explicit volatile-memory completion callback. Other devices without a flush callback now fail explicitly.

## Production shutdown sequence

| Stage | Source and execution context | Completion, failure and timing evidence |
|---|---|---|
| Request | `desktop.cpp` confirmation handler or `shell.cpp` shutdown/poweroff/halt calls `perform_shutdown` on the desktop stack | Records one request and emits `requested`. Repeated requests coalesce. No power-off occurs in the callback. |
| Application and settings work | `system_font_selection.cpp::persistPreference` writes and verifies the scratch record and inactive slot through VFS during Apply | The existing shutdown entry point has no general application notification or unsaved-document policy. Completed Apply calls have already returned. Unsaved application edits are not automatically saved. |
| Safe point | `main.cpp` calls `desktop::service_shutdown_request` after input callbacks unwind, before the next desktop tick | Runs on the cooperative kernel loop. `shutdown::Barrier::run` invokes the operations once and retains its terminal result. |
| Quiescence | `vfs.cpp::shutdown_quiesce` freezes the VFS mutation gate and blocks direct block writes | An active mutation prevents acceptance. New mutation scopes fail. The gate is intended for the audited single-stack, single-CPU configuration. |
| Filesystem synchronization | `shutdown_sync_filesystems` checks every active writable mount, its device generation and FAT volume, then calls `fs_fat::sync_metadata` | FAT sector and metadata writes are synchronous. The check reports latched block errors. Unsupported writable filesystems or stale devices fail. No separate dirty cache is drained. |
| Finalization | `vfs.cpp` mount and FAT implementations | No unmount is performed. The audited FAT path has no deferred metadata cache to finalize. Existing unmount is not used as a substitute for synchronization. |
| Device completion | `shutdown_flush_devices` calls `block::flush` once per distinct writable device | A missing callback, prior failed write, failed flush or timeout fails the barrier. ATA PIO polls with a finite limit. Aliases do not duplicate device flushes. |
| Acceptance | `shutdown_barrier.h::Barrier` and `desktop.cpp::ShutdownOps` | `accepted` follows successful filesystem and device stages. Failure emits `failed` with the status, then enters the stopped diagnostic halt loop. There is no automatic retry or power-off on failure. |
| Power-off | `desktop.cpp::power_off_after_sync` | Emits `power-off`, then the existing x86 debug-exit, ACPI and Bochs port sequence. The tested QEMU configuration has no debug-exit device. The final legacy shutdown message follows the barrier. |
| Emulator | QMP observer and QAC runner | With `-no-shutdown`, the guest reaches SHUTDOWN and STOP and `query-status` reports `shutdown`. Host QMP quit is used only for the owned process after the observed boundary. |

## Synchronization and error propagation

The VFS gate covers mount changes, write/create opens, file writes, directory changes, deletion, rename and path-based writes. The block layer also rejects direct writes after quiescence. The gate counts nested synchronous mutations. A freeze with an active writer fails closed.

Keyboard interrupts queue input for the main loop. Shutdown is serviced after the input handler returns, without holding a filesystem lock or disabling interrupts. The audited path does not wait for a stopped worker. The gate uses ordinary counters and flags and has no SMP locking. A preemptive or multi-CPU writer model needs a separately reviewed synchronization primitive before this contract can be extended.

FAT writes data, allocation tables and directory metadata through synchronous sector calls. `sync_metadata` validates the mounted volume and checks the device error latch. The subsequent device flush supplies the cache-completion boundary. All writable mounts are examined, including aliases. Read-only mounts are skipped. Unsupported writable filesystem types fail the shutdown barrier. This does not qualify ext4, NVMe, AHCI or other untested transports. RAM disk completion remains volatile.

`block_device.cpp` latches the first transport write or flush failure until device registration is replaced. A missing flush callback returns `BLOCK_ERR_UNSUPPORTED`. FAT flush returns the block status through its output parameter. VFS maps timeout to `VFS_ERR_IO_TIMEOUT` and other I/O failures to `VFS_ERR_IO`. VFS flush rejects unsupported filesystem types and handles FAT32 and exFAT through the FAT driver. The tested shutdown path returns block statuses directly.

The barrier is bounded by the finite mount count and the available backend operations. ATA limits polling to 500,000 iterations per phase. This is an iteration bound, not a calibrated wall-clock deadline. Unsupported transports do not get an assumed successful flush. A failed barrier stops further desktop dispatch and leaves diagnostics on serial.

## ATA command and completion contract

`ata.cpp::ata_pio_flush` uses legacy port I/O on the selected PIO channel. IDENTIFY word 83 must have valid command-set bits and advertise FLUSH CACHE. Bit 13 selects FLUSH CACHE EXT when supported, otherwise command `0xE7` is used. The driver selects the requested master or slave and performs the existing 400 ns settling delay. It issues one command.

Polling treats BSY as dominant. Once clear, ERR and DF fail the operation, ERR captures the error register, and unexpected DRQ or absent DRDY fails completion. Zero and `0xFF` are unavailable states. A busy timeout returns `BLOCK_ERR_TIMEOUT`. No command is replayed. The block layer preserves failures for subsequent flushes.

The PIO write path also checks BSY, DRQ, ERR, DF, DRDY and unavailable status during the data and completion phases. This closes a prior false-success case for status zero after a write. The existing PIO read and device detection paths remain unchanged.

## Diagnostics and fault injection

The ordered serial stages are `requested`, `quiesced`, `filesystem-start`, `filesystem-complete`, `device-start`, `device-complete`, `accepted` and `power-off`. A failure emits `failed` and `stopped` without `accepted` or `power-off`.

The host tests compile the same ATA polling contract used by the driver. Fake status sequences cover success, busy transitions, ERR, DF, timeout, unavailable and ambiguous status, unsupported IDENTIFY capabilities, device selection and no replay. The real VFS, FAT and block implementations run against deterministic memory-backed sector fixtures. Tests cover multiple volumes and aliases, writes and readback, active writers, rejected new mutations, stale devices, prior write errors, unsupported flushes, timeouts, repeated requests and marker ordering. No physical disk was used.

| Fresh suite | Result |
|---|---:|
| FONT15 host safety | 122/122 |
| Font selection | 420/420 |
| Block-device generation | 5/5 |
| Hosted VFS reads | 4/4 |
| ATA write and flush contract | 21/21 |
| Shutdown success | 16/16 |
| Shutdown multiple volumes | 20/20 |
| Shutdown prior write error | 13/13 |
| Shutdown timeout | 16/16 |
| Shutdown unsupported | 10/10 |
| Shutdown stale device | 15/15 |
| Guest observer | 6/6 |

The shutdown tests exercise the production barrier and storage code with fake devices. The ATA tests exercise the shared polling implementation with fake port status. They do not establish physical hardware behavior. `scripts/run-font16r2-storage-tests.ps1` runs the storage suites. The other regression commands and exit codes are retained in the evidence logs.

## AMD64 candidate

`mingw32-make -C kernel ARCH=amd64 BUILD_DIR=build/font16r2-v2-1219 SHELL=cmd.exe -j6 all` completed successfully. The final ELF is AMD64 with entry address `0x100000` and no dynamic section. The intermediate PE import, bound import and delay import directories are zero. Required shutdown and ATA symbols are present. The toolchain retains some COFF-derived undefined symbol entries in the converted symbol table, so the import check and successful final link are the dependency evidence.

The final identity is `FONT16R2-v2-1219`. SHA-256 values follow.

| Artifact | SHA-256 |
|---|---|
| Kernel ELF | `08bd90705b1a3926b85758c0119a3fa6e801496d07c700e9634107a5a49b9ec6` |
| Kernel PE | `599daf78852f7262de8a7f6de78f188191777de3109e43d2cc2c25610e96e5ca` |
| Candidate manifest | `629f60870af5ad2faef7b00266596c2b7dfce90110aac258881d0bfa12f5f056` |
| Staged source patch | `dfafacbfa60184bd0f1317a0229fc3e31537f6514397e80b36b37c2ec6b7341e` |
| Fresh disposable image | `cc3ac29817930babb1c6e1ff257b75052da32e68485ff230ae3f41d390f82e1d` |

All 23 candidate files and all 22 ESP payloads in the new FAT32 image passed hash verification. The image was copied from the immutable baseline and only its kernel chain, directory entry, FAT mirrors and valid FSInfo hints were updated. The candidate's inherited ESP build-identity text describes the historical payload. The external candidate manifest and QEMU name identify this build.

## Guest evidence and QAC admission

The earlier `FONT16R2-121635` candidate, ELF SHA-256 `4ec09bd323dc7b84b5b41915afb3a5d161c95b6ffaa5c27f49fc8d79d96d3fec`, booted under exclusive reservation `69a69d2200554726b41f233879ffe4c9`. QAC verified owner PID 12420, child PID 33720 and both endpoints. The desktop mounted `ata0m`. A Fonts Apply produced a successful 1024-byte VFS write to `/fontsel1.cfg`. The shell shutdown produced every ordered barrier marker with status zero. QMP reported guest-shutdown, STOP and shutdown status. Only then was QMP quit used for cleanup. QAC release and endpoint closure were verified.

That candidate preceded the stricter PIO write polling and unsupported VFS flush corrections. The next candidate, `FONT16R2-final-1219`, passed its host and build gates. Its QAC request `a8fb667bd6e2476f83511e107fa0e64f` reached a grant, then the coordinator operation timed out during launch preparation. QAC reported Recovery Required with no recorded child identity and an exited owner. The host census showed zero QEMU processes and no listeners on the planned endpoints. The candidate's image hash remained unchanged. No guest input was authorized.

The final v2 candidate was built after correcting the VFS flush contract. No new QAC request was made while recovery was required. The prior reservation remains quarantined at the recorded closeout. QAC's documented protocol prevents release of an uncertain launch without a recorded child identity. Its owner must resolve the quarantine using the QAC owner's supported recovery process. No coordinator journal edits, service restarts or foreign process termination were attempted.

## Evidence locations

The final evidence root is `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT16R2\final-v2-20261219`. It contains `host-tests`, `build`, `candidate`, `guest`, `qac` and `fault-injection`. The build directory includes the staged source patch and binary checks. Guest verification is read-only after image preparation.

The authentic earlier guest evidence is under `FONT16R2\attempt-20261219-121635`, including `guest/serial.log`, `guest/qmp.jsonl`, `guest/cleanup.json` and the earlier manifest. The blocked launch evidence is under `FONT16R2\final-20261219`, including `guest/runner.jsonl`, `guest/qac-run.stderr.txt` and the QAC inspection saved with v2. These directories represent different binaries.

## Next qualification and release gates

After QAC recovery, verify the coordinator is healthy and obtain a fresh exclusive grant for the v2 candidate. Confirm the reservation, direct child identity, QMP and display ownership before input. Boot the prepared v2 disposable image, confirm the `ata0m` mount, apply a distinctive font through Settings and verify the successful VFS write. Request shutdown through the guest shell. Require the ordered serial stages, guest SHUTDOWN, STOP and shutdown status before owned cleanup. Preserve the resulting media and verify QAC release and endpoint closure. QMP quit alone supplies no storage evidence.

The tested backend configuration is raw IDE with QEMU `cache=writeback`, one virtual CPU and `-no-shutdown`. The evidence covers the guest ATA contract and emulator boundary. It does not establish physical power-loss behavior of the host storage stack.

Once v2 shutdown is accepted, **FONT16R3 — Fresh-Process Font Preference Persistence Acceptance** should use a fresh disposable image. Session A applies a distinctive preference and completes the qualified shutdown. Preserve that exact writable image. Session B uses a new QEMU process and a separate exclusive reservation, then reads the preference through production initialization. Confirm the same FAT32 volume and record the slot and sequence. No two-session test was launched in this phase.

The FONT15 minimum-size acceptance remains preserved. The top-level release build, PacMan audio-link prerequisites, combined subsystem integration, general user-data persistence, security and process isolation, and public technical preview authorization remain open. Full system-wide TrueType migration is outside this phase.

## Changed files and Git closeout

Production changes cover `kernel/core/ata.cpp`, `block_device.cpp`, `desktop.cpp`, `fs_fat.cpp`, `main.cpp`, `ramdisk.cpp` and `vfs.cpp`. Headers in `kernel/core/include/kernel` are `ata.h`, `ata_flush_contract.h`, `block_device.h`, `desktop.h`, `fs_fat.h`, `shutdown_barrier.h` and `vfs.h`.

Qualification changes cover `scripts/run-font16r2-storage-tests.ps1`, `tests/font16r2_ata_flush_test.cpp`, `tests/font16r2_shutdown_test.cpp`, `tests/font16r2_serial_stub.h`, `tests/test_font16r2_observer.py`, `tools/fonts/font16r2_guest.py` and `tools/fonts/font16r2_prepare_media.py`.

Implementation commit `988609086bdeb1c9c0c6fd8f0c4935aaa2d6166f` precedes this report. The final documentation commit and its exact SHA are recorded in the external `build/git-closeout.json` evidence. The branch is locally ahead of its tracking reference. No push or merge was performed.
