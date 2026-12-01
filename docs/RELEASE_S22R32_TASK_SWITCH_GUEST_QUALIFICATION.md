# S22R32 Task-Switch Guest Qualification

## Candidate and outcome

The diagnostic candidate is `D:\CodexArtifacts\S22R32\candidate-diagnostic-s22r32-multitask-20261130`. Its ISO is labeled **DIAGNOSTIC — NOT PUBLIC RELEASE** and has SHA-256 `c648859bb54d5e8e8f36bc7b77355f54efc04e5756d06cd31cf6aaee345485d8`. It uses the accepted S22R31 ESP contents, bootloader, and read-only RAMDISK with a separately built S22R32 diagnostic kernel. The ISO was reused as built; it was not rebuilt or modified. Build identity and manifests remain in the candidate's `artifacts` directory.

**Outcome A — S22R32 guest scheduling acceptance PASS.** On 2026-12-01, two bounded, managed QAC 2.0 acceptance sessions booted this exact ISO with one vCPU. The first session completed the full scheduler gate, context and cleanup checks, and subsequent result-42 run. A second accepted boot supplied additional desktop evidence. Neither session observed a guest-originated shutdown; each QEMU process was then safely stopped by the runner and released by QAC. No S22R33 work was started.

## QAC discovery and admission

The earlier `QAC_UNAVAILABLE` assessment was caused by CLI discovery, not an offline coordinator. `qac.exe` was not on this shell's `PATH`, and `GUIDEXOS_QAC_CLI` was unset. The existing CLI apphost was at `D:\dev\QAC\src\GuideXOS.QAC.Cli\bin\Debug\net10.0-windows\GuideXOS.QAC.Cli.exe`. The repository fallback in `scripts/qac-managed-qemu.psm1` and `scripts/run-qac-s22r10-uefi.ps1` incorrectly looked for the sibling directory `guideXOS_QAC`; the actual checkout is the sibling `QAC`. The S22R31 guest runner accepts its CLI path from `manifest-preflight.json` rather than discovering it itself. The stale fallback and its contract-test fixture were corrected to `QAC`; no system environment setting was changed.

Calling the existing apphost directly showed QAC 2.0.0 online (coordinator PID 15260). Before both runs, status/list/queue showed zero reservations, managed sessions, queued requests, and QEMU processes, with zero foreign QEMU owners. During each run QAC identified the runner as the verified owner of its single managed QEMU child. Both sessions released cleanly. Final QAC status was online with zero QEMU processes, reservations, sessions, and queued requests. QAC was not restarted and no competing coordinator or unmanaged QEMU was launched.

## Managed guest acceptance

Primary run `S22R32-MULTITASK-20261201T132002Z-634f15c0` used reservation `997562684e7b473a8102ecbe1ea1c5ff`. QMP confirmed the expected QEMU name, one configured CPU, the exact ISO attached read-only, the disposable data image, and disabled networking. QEMU exited with code 0 after host QMP cleanup; QAC confirmed a clean reservation release.

Serial and structured evidence show the S22R31 startup/storage/app-discovery gate, normal CPL3 result-42 work, timer preemption and termination gates all passing before S22R32 began. S22R32 observed the actual initial task sequence A → B → A → B and ten task-identity switches overall. The tasks used distinct CR3 roots and generations:

| Task | Progress | Saved / resumed contexts | Observed / expected checksum | Result |
| --- | ---: | ---: | ---: | --- |
| A `0x00523300`, generation 7, CR3 `0x7CD00000` | 100,000,000 iterations | 6 / 5 | `100000000` / `100000000` | PASS |
| B `0x00523301`, generation 8, CR3 `0x7CD07000` | 100,000,000 iterations | 5 / 4 | `5000000050000000` / `5000000050000000` | PASS |

Both task slots were reaped off-stack after completion, the saved kernel CR3 was restored, frame accounting returned to baseline, and the subsequent normal CPL3 task returned 42. The serial log reports `[S22R32] status=PASS` and `[S22R32] post-task result-42=PASS`.

The supplemental run `S22R32-MULTITASK-20261201T132640Z-0a65c15f`, reservation `76084081f56b4c35b9972e8ab7461c63`, independently passed the same guest acceptance gate with five timer-driven switches and clean cleanup. Its desktop interaction window captured the desktop and the open Start menu, including the shutdown control. No shutdown action completed before that bounded window expired.

## Storage, desktop, and shutdown

Both guests mounted the attached `GXOS-DATA-V1` FAT32 volume as `/Documents` and `/AppData`. The accepted source image at `E:\CodexArtifacts\S22R22\persistent-data\guidexos-user-data.img` had SHA-256 `3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148` before and after the runs. Each guest used a disposable 128 MiB copy. A read-only FAT32 inventory after QEMU exit found matching file paths and contents between the accepted source and the primary run's disposable copy; the guest changed the disposable image's raw hash, while the accepted source remained unchanged.

The desktop screenshot shows the guideXOS wallpaper, Trash and File Explorer icons, taskbar, and startup notification. The supplemental screenshots show the Start menu and its shutdown control. Shutdown is **not qualified**: no guest serial shutdown marker or guest-originated QMP `SHUTDOWN` event was observed. The final QMP shutdown event explicitly records `guest=false` and `reason=host-qmp-quit`, which is host cleanup, not guest shutdown.

## Evidence and remaining limits

All run evidence is preserved under the ignored workspace directory `out/qac-s22r32-guest/`:

- Primary scheduling run: `S22R32-MULTITASK-20261201T132002Z-634f15c0/`
- Supplemental desktop run: `S22R32-MULTITASK-20261201T132640Z-0a65c15f/`
- Each run contains `execution-summary.json`, serial and QEMU logs, QMP transcript and device/CPU evidence, QAC preflight/active/final snapshots, screenshots, and its disposable data image.

The primary run's `execution-summary.json`, `output/serial.log`, and `output/qmp-transcript.jsonl` contain the switch sequence, context results, checksums, reaping, post-task result 42, and clean QAC release. Its desktop screenshot is `output/screenshots/desktop-after-s22r32.png` (the original QMP PPM capture is preserved beside it). The supplemental run preserves `output/screenshots/start.png` and the Start-menu captures.

The diagnostic remains a fixed two-task, integer-only scheduler test. Fault/cancellation isolation with another runnable task, general Native ELF scheduling, per-task kernel entry stacks/RSP0, blocking and wakeup, extended CPU state, and SMP synchronization remain unqualified. The shutdown control was reached visually but guest shutdown was not observed. These results do not authorize a public release or S22R33 advancement.
