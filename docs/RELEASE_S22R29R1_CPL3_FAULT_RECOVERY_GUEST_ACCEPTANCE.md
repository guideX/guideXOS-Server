# S22R29R1 CPL3 Fault Recovery Guest Acceptance

**Classification:** diagnostic engineering evidence; not a public release.
**Outcome D — `QAC_UNAVAILABLE`.** The S22R29R1 guest was not launched because another verified owner held the exclusive `guideXOSServer` acceptance reservation at the final live QAC check. No fault class is guest-qualified by this record.

## 1. Source and artifact provenance

The reviewed repository is `E:\dev\guideXOSServer`. The diagnostic ISO remains at `E:\CodexArtifacts\S22R29\candidate-diagnostic-ce4d4a987c64\artifacts\guideXOS-S22R29-CPL3-FAULT-RECOVERY-DIAGNOSTIC-NOT-PUBLIC-RELEASE.iso`. It was not rebuilt or modified.

The artifact manifest is `E:\CodexArtifacts\S22R29\candidate-diagnostic-ce4d4a987c64\artifact-manifest.json` (SHA-256 `780214f2b849a9e155b072959f4b4e00d780f35028f5978af53640e4c7e97f01`). The manifest's source commit `ce4d4a987c649dd87abaf9f1d61d809e9b05d534` is an ancestor of the current repository HEAD, and its tree is `bef5c1010f5e3e7e812a60efa715a0922122d062`.

The actual file hashes checked against the manifest are:

| Component | SHA-256 | Result |
| --- | --- | --- |
| Diagnostic ISO | `329d2f59ed44eb1c8f98e0fc1226803ca0d9b518e014e771203fee7bce122a31` | Match |
| ESP image (`artifacts/EFI-BOOT.IMG`) | `f430b888fd3171246a66a4bded3ba39e9bb9dcf61001c8cc70ef2564d4ab8cc4` | Match |
| Kernel ELF in packaged ESP | `354963d1688a1c8b392820709a020c1b52f2e5d8aebcdd2d43b09ea463670677` | Match |
| EFI loader (`EFI/BOOT/BOOTX64.EFI`) | `ac55ce9ed59f09ab4489b944fab31176b97691f1702c5da4150655fc1455772d` | Match |
| RAMDISK in packaged ESP | `ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05` | Match |

The manifest records a 90,245,120-byte ISO and 90,177,536-byte ESP, a UEFI El Torito boot image (platform `0xEF`, no emulation), and the corrected RAMDISK mapping. The packaged `build-identity.txt` identifies BootInfo v3, the supervisor RAMDISK alias `0x0000400000000000`, corrected RAMDISK permissions, and the loader/kernel identities above. The ESP retains the FAT32/VFS content, S22R27 frame ownership, S22R28 protected-task execution, and S22R29 fault recovery.

Diagnostic build flags are `GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE=1`, `CPL3_DIAGNOSTIC=1`, and `CPL3_FAULT_RECOVERY_DIAGNOSTIC=1`; the kernel flags are `-DGXOS_PUBLIC_PREVIEW_SECURITY_PROFILE -DGXOS_ENABLE_CPL3_DIAGNOSTIC -DGXOS_ENABLE_CPL3_FAULT_RECOVERY_DIAGNOSTIC`. The artifact is explicitly marked **DIAGNOSTIC — NOT PUBLIC RELEASE**.

The bounded boot sequence first runs the existing normal CPL3 diagnostic, then the fault sequence encoded in the manifest and `kernel/core/protected_task.cpp`: user #PF (vector 14), normal vector `0x80` exit with result 42, user #UD (vector 6), normal result-42 task, user #GP (vector 13), normal result-42 task, a repeated user #PF, and a final normal result-42 task. This is verified artifact intent, not guest execution evidence.

## 2. Git synchronization

- Branch: `main`.
- Local HEAD: `7e5d3f563a9771c59e3301de8202b8ec02c6a709`.
- Worktree was clean before this acceptance report was added.
- Upstream: `origin/main`; local ahead/behind: `0/0`.
- A live GitHub API read of `guideX/guideXOS-Server` branch `main` returned the same commit SHA. Direct SSH `git ls-remote` was unavailable because this environment has no accepted SSH public key; the API branch read independently confirmed the live remote SHA.

## 3. QAC admission and owner

The final read-only QAC check was made on 2026-11-28 at approximately 01:09 UTC. QAC 2.0.0 was online (coordinator PID 20468) and reported one managed QEMU, zero foreign QEMU processes, zero queued or blocked reservations, and one running acceptance reservation:

- Reservation: `41bdd9d6effd409893e43190f46b654c`
- Project/mode: `guideXOSServer` / `acceptance`
- Owner: `LEON2_RDT\guideX (PID 21468)`, liveness `Verified`
- Managed QEMU child: PID `20428`, started `2026-11-28T00:25:18.2229689Z`
- Reservation state: `Running`

This is the other owner's active session, not this qualification run. No reservation was requested, queued, canceled, cleared, attached to, or signaled. No unmanaged QEMU was launched. Because exclusive authorized ownership was unavailable, execution stopped before booting the ISO.

## 4. Guest gates A–E

| Gate | Result | Evidence/status |
| --- | --- | --- |
| A — normal CPL3 baseline | **Not run** | No guest was admitted. BootInfo v3, RAMDISK/FAT32 mount, desktop, CS `0x23`, vector `0x80`, result 42, CR3 restoration, teardown, and baseline frame accounting were not observed in this phase. |
| B — first recoverable #PF | **Not run** | No processor exception was triggered. There is no guest exception frame, vector/CS/RIP/CR2/error-code capture, task transition, continuation, CR3 restoration, reaping, or runtime frame-accounting evidence. |
| C — normal task after #PF | **Not run** | No post-fault task was created or executed. Continued protected execution and result 42 remain unproven. |
| D — #UD, #GP, repeated #PF | **Not run** | The bounded diagnostics are present in the image, but vectors 6, 13, and 14 were not observed in a guest. No subsequent task or repeated-fault cleanup was observed. |
| E — whole-system continuation | **Not run** | No same-boot heartbeat, desktop loop, real keyboard/mouse, Settings, `/` or `/Apps`, PacMan CPL0 lifecycle, or user-data-volume checks were performed. |

There is no serial output, QMP transcript, screenshot, guest process exit status, guest shutdown event, or run-owned reservation release for S22R29R1. No fault recovery or continued desktop operation is claimed.

## 5. Data preservation and persistence

No guest or writable user-data volume was started. The accepted user-data source image was not opened or modified during this phase; no disposable guest copy, before/after persistence comparison, or `/Documents` and `/AppData` observation was produced. Existing source code, evidence, images, and wallpapers under `assets\Backgrounds\NEW` were preserved.

## 6. Shutdown and QAC cleanup

No S22R29R1 QEMU child or QAC reservation exists, so this run has no shutdown, child exit status, or reservation release to report. The active reservation listed above remains owned by the verified other session and was left untouched. There is no unresolved managed session attributable to S22R29R1.

## 7. Remaining limitations

Actual processor delivery and recovery of #PF, #UD, and #GP; safe off-stack task teardown; post-fault task usability; frame-accounting stability; kernel continuation; desktop/input responsiveness; and filesystem/persistence survival all remain unqualified. Hosted and freestanding qualification documented for S22R29 does not replace these guest gates.

Even a later pass of this bounded guest sequence would qualify only the named diagnostic exceptions in the tested QEMU configuration. It would not establish kernel-fault containment, nested-fault recovery, arbitrary Native ELF memory safety, infinite-loop recovery, preemptive scheduling, general scheduler fairness, crash/power-loss data durability, or protected PacMan execution. Production Native ELF applications remain CPL0 and the PacMan-only trusted execution policy remains in force.

## 8. Recommended S22R30 scope

After exclusive QAC acceptance ownership is available and S22R29R1 is rerun, S22R30 should address timer delivery from CPL3, complete interrupted-context ownership, FPU/SIMD state policy, runnable selection on an independent kernel context, safe cancellation, bounded CPU-time accounting, and desktop responsiveness. It should separately test a bounded infinite-loop task. This recommendation does not authorize PacMan CPL3 migration.

## Original attempt outcome (preserved)

**Outcome D — `QAC_UNAVAILABLE`.** The exact diagnostic artifact and its provenance are preserved and match the manifest. The live QAC coordinator confirms that another verified owner held the exclusive acceptance reservation, so no guest test was started and no CPL3 fault-recovery guest acceptance is claimed.

## 9. 2026-11-28 follow-up prelaunch review

**Current disposition: `PRELAUNCH_HOLD — FAULT_SEQUENCE_PRECEDES_REQUIRED_FILESYSTEM_BASELINE`.** This follow-up supersedes the original attempt only as the latest readiness assessment. It preserves the historical Outcome D above. QAC was available, but no guest was launched because the exact diagnostic image's boot-time sequence conflicts with the required Gate A order.

### Repository synchronization

- Local repository: `E:\dev\guideXOSServer`; branch `main`; HEAD `a61fc6ec6b5e4b2d33fb7e74c78901f891f31394`.
- Worktree: clean. Upstream: `origin/main`; ahead/behind: `0/0`.
- A live GitHub API read of `guideX/guideXOS-Server` branch `main` returned the same SHA. Its parent is the previously reported `7e5d3f563a9771c59e3301de8202b8ec02c6a709`. Direct `git ls-remote` over SSH failed with `Permission denied (publickey)`; the connected GitHub API supplied the live branch value.

### Artifact verification

The existing artifact manifest SHA-256 is `780214f2b849a9e155b072959f4b4e00d780f35028f5978af53640e4c7e97f01`. No ISO was rebuilt. On-disk hashes match its receipt:

| Component | SHA-256 | Verification |
| --- | --- | --- |
| Diagnostic ISO | `329d2f59ed44eb1c8f98e0fc1226803ca0d9b518e014e771203fee7bce122a31` | Match |
| Embedded FAT32 ESP | `f430b888fd3171246a66a4bded3ba39e9bb9dcf61001c8cc70ef2564d4ab8cc4` | SHA-256 streamed from ISO LBA 32 for the receipt's 90,177,536 bytes; matches `EFI-BOOT.IMG` |
| Kernel ELF | `354963d1688a1c8b392820709a020c1b52f2e5d8aebcdd2d43b09ea463670677` | Match |
| UEFI loader | `ac55ce9ed59f09ab4489b944fab31176b97691f1702c5da4150655fc1455772d` | Match |
| RAMDISK | `ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05` | Match |

The receipt identifies BootInfo v3, the corrected RAMDISK alias `0x0000400000000000`, unchanged supervisor mapping permissions, and flags `CPL3_DIAGNOSTIC=1` and `CPL3_FAULT_RECOVERY_DIAGNOSTIC=1`. Its finite expected sequence contains #PF, result-42 normal task, #UD, result-42 normal task, #GP, result-42 normal task, repeated #PF, and a final result-42 task. The ISO and receipt identities are intact; the issue is the invocation order described below.

### QAC admission recheck

At `2026-11-28 17:02:09 UTC`, QAC 2.0.0 was online (coordinator PID `20468`) with zero QEMU processes, zero foreign QEMU processes, zero managed sessions, zero queued or blocked requests, and zero reservations. No reservation identity exists for this follow-up because no request was made. No QEMU process was launched, and no other owner's session was contacted or controlled.

### Gate-order conflict and guest gates

In `kernel/core/main.cpp`, the normal bounded CPL3 diagnostic is called at line 1159 and the fault-recovery diagnostic at line 1164. The first protected task is followed by the deliberately faulting #PF task in that diagnostic. FAT32 driver initialization follows at line 1218, VFS initialization at line 1253, persistent storage mounting at line 1260, and Native ELF `/Apps` discovery at line 1285. Therefore `/`, `/Apps`, and the writable data-volume mounts cannot be verified before the automatic first fault on this image.

This conflicts with the explicit Gate A prerequisite to establish the filesystem baseline before exercising an exception. The ISO has no normal boot-time pause or operator command between its result-42 CPL3 baseline and its automatic fault sequence. The guest was held before launch rather than deliberately triggering #PF before the required baseline.

| Gate/evidence | Follow-up status |
| --- | --- |
| Gate A BootInfo, RAMDISK/FAT32, `/`, `/Apps`, desktop, normal CPL3 baseline and accounting before the first fault | Not guest-run. Source order shows the normal CPL3 tasks precede the first fault, but the required FAT32/VFS and `/Apps` baseline follows the fault sequence. |
| First real #PF and its frame, CR2, task/address-space IDs, CR3 restoration, continuation, reaping and accounting | Not run; no exception evidence exists. |
| #UD, #GP, repeated #PF and result-42 tasks after each class | Not run. |
| Same-boot kernel, desktop, PIT, real input, Settings, `/`, `/Apps`, PacMan CPL0 and data-volume operation | Not run. |
| Shutdown, child exit, reservation release | Not applicable; no run-owned reservation or child was created. |

No serial output, QMP transcript, guest screenshot, processor exception, persistence comparison, or shutdown event was produced. The accepted user-data source image remains unchanged; its identity was read as SHA-256 `3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148`, and it was not copied or mounted for this follow-up. Source code, prior evidence, and wallpapers under `assets\Backgrounds\NEW` were preserved.

### Required next step and limits

The exact ISO remains preserved for its intended bounded diagnostic, but it cannot satisfy this acceptance's required pre-fault storage baseline in its current boot order. Proceeding requires either an owner-approved change to the gate order or a separately identified diagnostic image that invokes fault recovery after filesystem initialization and `/Apps` discovery. No source change, new ISO, or guest recovery claim is made here.

The original recommendation for S22R30 remains: address timer preemption, interrupted-context ownership, FPU/SIMD state policy, runnable selection on an independent kernel context, safe cancellation, bounded CPU-time accounting, and desktop responsiveness, with a separate bounded non-cooperative task test. This does not authorize PacMan CPL3 migration or arbitrary Native ELF execution.
