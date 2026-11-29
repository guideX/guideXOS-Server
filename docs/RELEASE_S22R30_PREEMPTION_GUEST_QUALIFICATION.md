# S22R30 Preemption Guest Qualification

**Artifact status:** **DIAGNOSTIC — NOT PUBLIC RELEASE**

**Scheduler outcome:** `CPL3_TIMER_PREEMPTION_GUEST_VERIFIED` (Outcome A) for the bounded CPL3 diagnostic workload.

**Controlled non-cooperative task termination:** pending; not attempted.

## Provenance and tested artifacts

Qualification started from accepted source `a367dae4de5810524d87f77237648039e7521f1d`. The S22R30 source is commit `1135bbb70510b98478b2e6d88bc0bc652e2c6c22`, tree `24427cc8520c816c80ce7afaf0533a7344a54c66`. The opt-in diagnostic ISO is `E:\CodexArtifacts\S22R30\candidate-diagnostic-1135bbb7\artifacts\guideXOS-S22R30-TIMER-PREEMPTION-DIAGNOSTIC-NOT-PUBLIC-RELEASE.iso`, SHA-256 `4ac47c8276950ffa36d3cf5d49228e8c100ae9e0aed2c57279371bbd6f2ebf9c`.

The isolated ESP SHA-256 is `dc2507f1926c87c991eb493838e81823e14f9919e56e5117f3b8b79e56757ec9`. The diagnostic ELF and PE hashes are `662a1a5668b2e209ae84b1586253d34b173a2e4048d4948506cf27bf05845307` and `cc303378360559c3e9d8f6411bf4ff64f51c02cc29ef30018435ed5aa0d1a593`. The independent default-off ELF and PE hashes are `e3cd6f20885c2cca165fc5c49bf9dbdad22783e7f4bb8b37eb0b891717d2195e` and `31f65fad8e95e9724453c55d6eae1bcbf1457c627cd5383c9bfb1ace8177d08a`. The loader SHA-256 is `ac55ce9ed59f09ab4489b944fab31176b97691f1702c5da4150655fc1455772d`; the 64 MiB RAMDISK is `ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05`; the qualified OVMF firmware is `33090cc07675baa5190d9f1e84bf5176b33bcbfa9bacac522961150cdb6dbb2a`.

The ISO was independently built and verified with the repository release tools. It has a separate diagnostic label and README. It does not replace the accepted public-preview ISO or historical S22R29 images. `dist` and release-readiness markers were not changed.

## QAC admission and guest configuration

The guest was launched through the exclusive QAC acceptance lane. QAC CLI 2.0.0 owned the QEMU child for the full run; QMP was used only through that managed session. QEMU was 11.0.0 on `pc,accel=whpx`, 2 vCPUs, 2048 MiB, with networking disabled. The OVMF code image and diagnostic ISO were read-only. A fresh copy of the accepted 128 MiB data image was attached read/write as `ide-hd` with serial `GXOS-DATA-V1`; QMP `query-block` confirmed all four block nodes and the expected ISO/data image paths before QEMU was resumed.

The accepted data image at `E:\CodexArtifacts\S22R22\persistent-data\guidexos-user-data.img` had SHA-256 `3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148` before and after the guest runs. Each guest used its own disposable copy. The copies' hashes changed during guest operation; the hash difference alone does not establish corruption or identify a writer. The accepted source was never attached writable.

## Guest observations

### Gate A — boot, mounts, and protected-task baseline

The UEFI guest loaded the S22R30 diagnostic kernel and release RAMDISK. The root FAT32 volume mounted read-only at `/`, `/Apps` resolved from the release volume, and the disposable ATA device was discovered as `ata1s` with stable ID `GXOS-DATA-V1`. `/Documents` mounted writable and `/AppData` resolved on that volume. The PacMan manifest and executable were discovered through the existing trusted app policy. The readiness gate reported the required root, app, data-mount, VFS path, and package checks as `PASS` before arming the one-shot page-fault diagnostic.

The existing three-cycle CPL3 baseline passed. It reported `[CPL3] status=passed cycles=3 nonfaulting=1 preemption=verified`; normal tasks use the existing result-42 exit path and off-stack cleanup. The fault-recovery baseline remained behind its post-discovery readiness gate.

### Gate B and Gate C — IRQ0 and non-yielding preemption

The guest's fixed `integer-xor-100m` CPL3 task entered with CS `0x23`, SS `0x1B`, and IF enabled. It executed without yielding or entering the kernel during the measured interval. The successful run recorded:

| Signal | Guest evidence |
| --- | --- |
| PIT and PIC IRQ0 | PIT count 6 to 13; IRQ0 dispatch count 6 to 13; both deltas 7 |
| User-origin IRQ0 | 4 timer interrupts while the workload was active |
| Scheduler eligibility and progress | 4 eligible decisions, 4 scheduler entries, 4 context switches, 4 kernel-progress increments, 4 resume commits |
| Task progress after resume | 3 observed progress samples after resumption |
| Saved context | vector `0x20`, error `0`, CS `0x23`, SS `0x1B`, IF set in RFLAGS `0x287`; RIP in the workload loop; RAX `0x05A9841E`, RBX `0x05A9841F` |
| Safety counters | 0 restore failures; expected PIC masks master `0xFE`, slave `0xFF` |
| Workload completion | 100,000,000 iterations; checksum `0x05F5E100`; `status=PASS` |

The increasing RAX/RBX values from the saved CPL3 frame and the later final checksum show that user execution resumed and completed. The guest then left CPL3 through the existing exit gate, reaped the task after returning to kernel CR3, reported inactive task resources, and recorded one reaping event with zero termination requests. The task was finite and exited normally; this is not evidence of killing a task that refuses to exit.

### Existing page-fault recovery regression

After preemption passed and the desktop readiness gate was armed, QMP sent `Ctrl+Alt+D` only after the runner observed `[KERNEL] Entering main loop (waiting for input)...`. The guest recovered a processor-generated CPL3 #PF for task `0x522900`: vector 14, error `0x4`, CR2 `0x00007F8000002000`, CS `0x23`, SS `0x1B`, task CR3 `0x7CCFE000`, and kernel CR3 `0x7DD20000`. The serial record reported kernel continuation, verified cleanup, reaped state, and frame accounting returned to baseline. A following normal CPL3 task passed; the gate reported `[CPL3-FAULT] status=passed normal-after-fault=1 preemption=0`. The QMP screenshot captured immediately after that marker shows the desktop wallpaper, icons, taskbar, and welcome toast. This confirms the existing S22R29 recovery path still works in the S22R30 build and that the desktop was still displayed after recovery.

## Preserved first-run evidence and runner correction

The first QAC run passed preemption and Gate A, but the runner sent the page-fault chord as soon as app discovery completed. Serial showed that startup work continued before the kernel entered its desktop input loop. The marker timeout was therefore a premature input action, not evidence of a timer, context, or fault-handler failure. That first run was preserved without rebuilding the ISO or repeating an unbounded workload.

The corrected runner waited for the explicit desktop main-loop serial marker before sending the same authorized QMP key. The next QAC session then observed the page-fault recovery and following normal CPL3 task pass. This run's generic summary was marked incomplete because the runner passed an unsupported `timeout` argument to its own `guest_cmd` helper before requesting guest powerdown. QAC closed the owned QEMU child with host QMP quit and verified reservation release. That host action is not recorded as a guest shutdown.

A final runner with the helper correction and a post-fault PIT-heartbeat check entered QAC queue position 1 as reservation `9cc6b1efe0c8455dba3e085e1757e3f3`, behind active reservation `0c5822be6c654c01ae4d3dab8c5fde2f`. It waited 900 seconds, timed out before receiving QMP, and exited with QAC code 130. QAC never started QEMU for that request; its queue is now empty and the other owner's managed guest remains active. No guest shutdown was requested or observed for S22R30. No foreign session was interrupted.

## Hosted and freestanding verification

Both fresh AMD64 builds passed. The diagnostic-on PE/ELF audit found no relocations or imports and no unexplained required unresolved dependency; the default-off profile was audited independently. Stack-usage output for the new IRQ/scheduler path remained within the dedicated stack sizes and configured warnings. The whole build reports the same pre-existing high-stack warnings in unrelated code in both profiles, including up to 10,272 bytes in `display_configuration_service.cpp`; S22R30 does not qualify those paths.

The focused timer-frame/eligibility test, protected-task contract, exception recovery contract, context-switch ABI, AMD64 memory foundation, CPL3 fault-recovery gate, Native ELF security policy, RAMDISK integrity and mount checks, FAT mount diagnostics, VFS mount/read, user-data volume policy, FAT persistence, Settings runtime, presentation, and native layout regressions passed. The FAT persistence run passed 44 checks and remounted the copied volume successfully. These hosted checks do not substitute for the real guest IRQ0 and IRET evidence above.

## Termination, limits, and next scope

Controlled termination of a non-cooperative task was not attempted. The scheduler always returns the single eligible task to `Running`, and the diagnostic exits through its existing syscall after its fixed workload. The counter remains `termination-requests=0`. No forced-kill path was added.

This qualification does not establish arbitrary x87/SSE/AVX state handling, general application contexts, task-to-task scheduling, fair scheduling, kernel preemption, SMP dispatch, or asynchronous task destruction. The diagnostic does not write a user document or verify durable writes after shutdown; it verifies volume discovery, identity, mount availability, and VFS paths. S22R31 should define extended processor-state save/restore, a multi-task runnable queue, and safe cancellation/reaping ownership before expanding the scheduler.

## Evidence locations

Candidate artifacts, both builds, audits, and ISO verification reports are under `E:\CodexArtifacts\S22R30\candidate-diagnostic-1135bbb7`. QAC serial logs, QMP transcripts/block inventory, QEMU logs, runner summaries, screenshots, and final coordinator censuses are under the matching `guest-run` subdirectories. The initial failed-trigger and corrected recovery records are retained side-by-side.
