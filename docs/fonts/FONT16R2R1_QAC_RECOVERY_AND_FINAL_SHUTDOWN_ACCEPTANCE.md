# FONT16R2R1 QAC recovery and final shutdown acceptance

## Outcome

**`FONT16R2R1_QAC_RECOVERY_BLOCKED`**. The final candidate remains guest-unqualified. QAC still quarantines the previous launch with no recorded child identity. No new reservation or guest was launched.

## Repository and preservation

- Checkout `D:\dev\guideXOSServer_FONT_SUPPORT`, branch `FONT_SUPPORT`, initial HEAD `66cb5645eb9421e3cbd82857b35edec27a34851c`. The reported FONT16R2 commit is present and is HEAD.
- The local `origin/FONT_SUPPORT` tracking reference matched HEAD, ahead/behind 0/0. Read-only `git ls-remote` failed with GitHub SSH public-key authentication. Live remote state could not be verified. No fetch, pull, push, branch change or history operation was performed.
- Initial staged, unstaged and untracked sets were clean. Ignored build and mbedTLS dependency trees were present. Existing FONT16R2 evidence and images were retained. Test-generated Python bytecode was removed or restored to its original tracked content after testing.
- The protected `FONT16/continuation1/baseline.img` and `writable.img` were read only for hashing. Both remain SHA-256 `9fa7fe2375c8071d9f799a575ab43130a1f6262acb09e9c416fa15d60d5f3553`. Neither was booted or mounted writable.

## QAC census and recovery decision

The live read-only status, list, queue and inspect commands reported QAC 2.0.0 Online, coordinator PID 6984, zero QEMU processes, zero foreign QEMU processes, one managed/blocked acceptance reservation and zero queued requests. No conflicting live guest or acceptance owner was observed. The quarantined reservation is `a8fb667bd6e2476f83511e107fa0e64f`, project guideXOSServer, owner PID 11064, owner liveness Exited. Its child PID, start time and executable identity are null. Its reason is “Coordinator lost contact during launch; process identity was never recorded.”

The GUI and coordinator processes were present. The planned QMP and display ports 62898 and 41598 had no listeners. The prior launch intent is recorded in the coordinator log; absence of a process or listener cannot establish the outcome of an unrecorded launch. No recovery operation was in progress according to the exposed status.

The QAC README and `Reservations.cs` document quarantine for uncertain launch outcomes. `Release` rejects a recovery-required entry without a child identity. `abortLaunch` requires the same owner and the Starting state and applies only to a proven pre-child failure. The recorded owner has exited and the reservation is already Recovery Required. No supported caller recovery for this state was exposed by the CLI or implementation.

**Handoff:** The QAC owner must reconcile reservation `a8fb667bd6e2476f83511e107fa0e64f` against the launch evidence and resolve it through an authorized QAC recovery procedure. Provide a healthy admission-capable status and consistent reservation/process census before resuming. Preserve the coordinator journal and logs. No state edits, service restarts, forced releases or process termination were attempted.

## Candidate provenance

| Property | Earlier guest candidate | Final corrected candidate |
|---|---|---|
| Identity | FONT16R2-121635 | FONT16R2-v2-1219 |
| Source | `1f6ec63d` plus then-staged changes | `1f6ec63d` plus patch SHA-256 `dfafacbfa60184bd0f1317a0229fc3e31537f6514397e80b36b37c2ec6b7341e`, committed as `988609086bdeb1c9c0c6fd8f0c4935aaa2d6166f` |
| Kernel ELF SHA-256 | `4ec09bd323dc7b84b5b41915afb3a5d161c95b6ffaa5c27f49fc8d79d96d3fec` | `08bd90705b1a3926b85758c0119a3fa6e801496d07c700e9634107a5a49b9ec6` |
| Shutdown barrier | Present and observed in guest | Present in committed source; guest pending |
| ATA handling | Before stricter PIO write polling | Status and error checks included |
| VFS flush | Before unsupported-filesystem correction | Explicit unsupported failure included |
| Authentic shutdown | Observed, QAC release verified | Not observed |

The final AMD64 build used one CPU, raw IDE writeback and `-no-shutdown` in the planned QEMU configuration. The PE SHA-256 is `599daf78852f7262de8a7f6de78f188191777de3109e43d2cc2c25610e96e5ca`. Manifest SHA-256 is `629f60870af5ad2faef7b00266596c2b7dfce90110aac258881d0bfa12f5f056`. Bootloader SHA-256 is `598552e5a5c154365667737d81336f54325b35d3206a235c3594ddb0522cf5d0` and ramdisk SHA-256 is `0b21c7d4691b4b2cca9da530e5a0e5699c85ab5ca0c918f0dfc981cac646b960`.

All 26 launch-plan artifact hashes matched. All 23 manifest files were verified, including 22 ESP files read directly from the existing disposable FAT32 image. Its SHA-256 remains `cc3ac29817930babb1c6e1ff257b75052da32e68485ff230ae3f41d390f82e1d`. The saved source patch passed reverse applicability checking against the committed source. The final candidate was not rebuilt or substituted.

## Host qualification

Fresh storage tests passed with ATA 21/21 and shutdown success 16/16, multiple volumes 20/20, prior write failure 13/13, timeout 16/16, unsupported 10/10 and stale device 15/15. These exercise production storage code with simulated devices and include failure ordering and flush propagation. Fresh font selection passed 420/420, block generation 5/5, and hosted VFS reads 4/4. QAC admission passed 15 tests, QMP safety 49 tests and the shutdown observer 6 tests. The prior FONT16R2 host safety log records 122 tests passing. Fresh compiler warnings about unused FAT code and an ext4 comparison remain.

## Guest and cleanup

Gate 1 failed. No exclusive grant was requested, and no guest boot, controlled write, guest shutdown, ATA completion or post-shutdown readback occurred in this phase. The existing disposable image was inspected read only and retained. No new shutdown-test media was needed while admission was blocked. There was no phase-owned process or reservation to release. The census showed no QEMU or planned endpoint listeners. The prior candidate's successful shutdown evidence remains specific to that candidate.

After authorized recovery, obtain a fresh exclusive grant, verify the owner, child and endpoints, and boot the exact final candidate using separate disposable media. Exercise a real guest filesystem write, request production shutdown, require ordered barrier and device completion markers plus guest SHUTDOWN, STOP and shutdown status, then perform owned cleanup and read-only file-content verification. QMP quit is cleanup only. Preserve the resulting image and evidence.

## Persistence readiness and open gates

`FONT16R3_PERSISTENCE_GUEST_READY` is withheld until final-candidate shutdown acceptance and cleanup pass. The production preference writer uses VFS and the shutdown barrier covers writable FAT mounts in the audited single-CPU configuration. Separate exclusive grants and preservation of the same writable image will be required for the later two-session test. Cross-process preference durability remains unqualified. FONT16R3 was not started.

The FONT15 minimum-size Fonts Settings gate remains closed. The top-level v0.3 build, PacMan/audio-link prerequisites, combined integration, general persistent user data, security and isolation, and public technical preview authorization remain open. No TrueType migration was started.

## Evidence and closeout

Evidence is under `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT16R2R1`, with QAC census, candidate hashes and host logs in separate directories. The guest, screenshots, disposable-storage and readback directories have no new guest results. This phase changes only this report. The final documentation commit SHA and worktree status are recorded in the external closeout file.
