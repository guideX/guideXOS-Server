# S22R29R1R2 — Persistent Data Device Discovery and Prefault Readiness Closure

**Outcome: `DATA_DEVICE_OR_RECOVERY_BLOCKER`.** The missing data volume was a QEMU launch identity mismatch, not an ATA or FAT defect. The existing qualified QAC profile made the volume visible, and the diagnostic readiness gate passed. The first real CPL3 page fault then failed closed because the exception dispatcher rejected recovery (`task=0`); no further fault class or post-fault operation was attempted.

This record is a diagnostic qualification result. It does not change release status or promote the diagnostic ISO.

## 1. Starting provenance and preservation

- Starting branch: `main`; full starting HEAD: `ab212fd4363324e62f588f4d718270b77782c44f` (`ab212fd4`). The index and worktree were clean before investigation; upstream was `origin/main`.
- The four commits after the reported synchronized source commit `b4c6ca90` were ancestry checked and contained only the S22R29R1 acceptance record: `88e9ce46`, `499657bb`, `20c9d1ff`, and `ab212fd4`. They are present in the current remote `main` history as observed through the connected GitHub source. The local tracking ref also resolved to `ab212fd4` at preflight.
- The separate starting backup is `E:\CodexArtifacts\S22R29R1R2\backups\guideXOSServer-main-ab212fd4.bundle`, SHA-256 `A470E7B947A6C41B353BDD2042583EE9E32C9410388E5C7D05BF2732DAF6836F`.
- `git ls-remote origin refs/heads/main` failed with `git@github.com: Permission denied (publickey). fatal: Could not read from remote repository.` No remote configuration or history was changed. A normal push of the first qualification commit was attempted after commit; its disposition is recorded in the appended section of the S22R29R1 acceptance report.
- `assets\Backgrounds\NEW`, accepted ISO artifacts, the accepted persistent-data source image, and previous guest evidence remain intact.

## 2. S22R29R1 launch and earliest failure

The previous run was `guest-run-20261128T200254Z` under `E:\CodexArtifacts\S22R29R1\candidate-diagnostic-b4c6ca90`.

- Its actual QEMU arguments used `-drive file=...\disposable-user-data.img,format=raw,if=ide,index=0,media=disk`. The QMP `query-block` record showed QEMU had opened the 128 MiB raw image read/write as `ide0-hd0`, with `io-status=ok` and matching virtual/actual sizes. The image was therefore attached and opened by QEMU.
- The disk was presented as the primary IDE master (`ata0m`). The command supplied no `serial=GXOS-DATA-V1`, while the user-data selector requires that stable ATA identity. The guest discovered an ATA disk but selected no eligible data device. Its first failed stage was identity selection, before data-volume FAT identification or VFS mounting.
- The old serial log did not capture raw ATA IDENTIFY bytes or the observed serial string, so the value presented in that run cannot be stated. The conclusion is based on the actual command, QMP inventory, ATA enumeration, and the selector's stable-identity contract.
- The old `prelaunch-identity.json` named a disposable image in a different, now absent `guest-run-20261128T182100Z` directory. The actual QEMU command and QMP inventory named the `200254Z` directory. The recorded prelaunch hash therefore cannot independently be tied to the exact attached path. This is a provenance limitation, not proof of image corruption.

The smallest demonstrated correction was to use the already qualified QAC persistence profile, which connects a named `if=none` drive as an IDE hard disk and supplies `serial=GXOS-DATA-V1`. No kernel storage code, selector policy, or readiness condition was changed.

The comparison covered `scripts/prepare-qac-s22r22-persistent-preview.ps1`, its shared `scripts/qac-s22r10-uefi.psm1` argument builder, and the retained S22R22/S22R23 persistence run records. Those qualified configurations use the same separate-drive plus `ide-hd` attachment and stable serial. The failed R1 launch differed in both attachment style (`if=ide,index=0`) and identity (no ATA serial). The correction therefore restores an established test topology rather than changing guest enumeration to fit an unqualified launch.

## 3. Diagnostic ISO and corrected QAC run

The existing diagnostic ISO was reused unchanged:

| Artifact | Identity |
| --- | --- |
| ISO | `E:\CodexArtifacts\S22R29R1\candidate-diagnostic-b4c6ca90\artifacts\guideXOS-S22R29R1-CPL3-FAULT-RECOVERY-DIAGNOSTIC-NOT-PUBLIC-RELEASE.iso` |
| ISO SHA-256 | `16f99627e0d816d4703498e33fda78c6a45f07087f789b3a783f118bda7184e0` |
| ESP image SHA-256 | `eefeb6577b3c5142ff9789236764db450b1a2464a1ffdaae5610550f5dc56a81` |
| Loader SHA-256 | `ac55ce9ed59f09ab4489b944fab31176b97691f1702c5da4150655fc1455772d` |
| Kernel ELF SHA-256 | `d02ae2b61e98a1fb4aca37b57dba893740a90665c30ea64b9e74ce5a20eecb65` |
| Embedded RAMDISK SHA-256 | `ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05` |
| OVMF code image SHA-256 | `33090cc07675baa5190d9f1e84bf5176b33bcbfa9bacac522961150cdb6dbb2a` |

The manifest, ESP, loader, kernel, and RAMDISK verification receipts matched those identities. The ISO was mounted read-only by QEMU, and `canonicalArtifactsUnchangedAfterRun=true` was recorded by the managed run.

The fresh disposable data copy was `E:\CodexArtifacts\S22R22\persistent-data\guidexos-user-data-S22R29R1R2-20261129T002337Z.img`, 134,217,728 bytes. Its prelaunch SHA-256 was `3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148`, matching the accepted source.

Corrected run identity:

- QAC run: `S22R29R1R2-data-discovery-20261129T0023Z-f26f0a7123834db8be05d04f1d861991`
- Reservation: `f97959675c434f39aa2617a20984999e`
- QEMU child PID: `6260`; QMP endpoint: `127.0.0.1:57831`
- Run evidence directory: `E:\CodexArtifacts\S22R29R1R2\guest-run\S22R29R1R2-data-discovery-20261129T0023Z-f26f0a7123834db8be05d04f1d861991`
- The QEMU command line attached the exact ISO read-only and the fresh raw data copy through `-drive if=none,id=userdata,...` plus `-device ide-hd,drive=userdata,serial=GXOS-DATA-V1`; the guest network and host filesystem integration were disabled.

The corrected-run QMP transcript contains QMP status, screenshot, keyboard, and shutdown records, but it does not contain a `query-block` snapshot. The exact child command line, QAC prelaunch manifest, and successful in-guest stable-ID selection and marker read independently establish that this volume was made available to the guest. Preserve this QMP inventory gap in any later requalification record.

## 4. Device discovery and filesystem readiness

The earliest storage stages now succeed:

- The ATA driver found one disk on the secondary channel's slave position, registered as `ata1s`. The device reported `stableId=GXOS-DATA-V1`, sector size 512 bytes, and 262,144 sectors (128 MiB). This matches the configured QEMU serial and the expected image geometry.
- FAT mount diagnostics reported a successful sector-zero read, valid `0xAA55` signature, readable FAT32 BPB, 512-byte sectors, one sector per cluster, two FATs, and final stage `MOUNTED`. The selected volume label was `GXOSDATA`, with partition offset 0.
- The kernel mounted the read-only release RAMDISK at `/` and resolved `/Apps` from that trusted root. The approved PacMan package manifest and executable resolved successfully.
- The kernel mounted the writable volume at `/Documents`. `user_data_volume.cpp` reads and validates the contents of `/Documents/GXOSDAT.ID` against `guideXOS-user-data-v1\n`; the serial `Opened` record and `mount=ready` result confirm that this existing volume identity file was readable and valid. `/AppData` resolved as an alias to `/Documents/APPDATA` on the same device and generation.
- The diagnostic gate reported `/`, `/Apps`, `/Documents`, `/AppData`, PacMan package paths, and executable discovery as `PASS`, then `readiness result=READY` and `trigger=CTRL+ALT+D state=ARMED`. The pre-execution recheck also reported `READY` immediately before the fault sequence.
- Boot was through UEFI BootInfo; the verified diagnostic artifact contains the established BootInfo v3 loader/kernel contract. A 64 MiB RAMDISK was loaded and its root FAT32 mount completed. The guest log does not print a numeric BootInfo version, so the version identity is established by artifact provenance rather than a separate guest serial field.
- Three nonfaulting CPL3 cycles passed, with `[CPL3] status=passed cycles=3` and the fault gate's `normalCpl3Baseline=PASS`. The first two full per-task records show result 42 and verified reaping. The third detailed output line was interleaved by a PIT IRQ, but the cycle loop only emits the overall pass after the task's expected result and cleanup checks succeed. This diagnostic checks frame accounting against its pre-task baseline during cleanup.
- PIT heartbeat advanced throughout the ready desktop period. No unrelated hardware warning was promoted into the readiness criteria. No kernel fault occurred before the intentional #PF.

The captured readiness screenshot is `output\screenshots\gate-a-ready.png` inside the run evidence directory.

## 5. Bounded fault recovery and continuation

After Gate A passed, the authorized `ctrl-alt-d` QMP key combination triggered the existing bounded diagnostic. The first injected fault was a processor-generated page fault:

```text
[CPL3] entry task=0x00522900 scenario=page-fault ... CS=0x23
[USER-FAULT] task=0x00000000 vector=0x0E error=0x4 RIP=0x00007F800000000A
  CS=0x23 RSP=0x00007F8000003FF0 SS=0x1B
  CR2=0x00007F8000002000 task-CR3=0x000000007CCFE000
  policy=unsafe-recovery-rejected
```

The vector, CPL3 selectors, guard-page address, error code, and task CR3 identify the intended page-fault experiment. However, `gxos_amd64_record_user_fault` returned task ID 0, so the dispatcher did not accept and preserve the fault record, did not mark a task `Faulted`, and did not restore the saved kernel CR3 through the recovery continuation. The dispatcher entered its fail-closed halt. The fault-time task identity was therefore **not** verified by recovery.

No `recovered` record, off-stack reap, post-fault CPL3 result 42, or completed diagnostic marker followed. The PIT heartbeat stopped after the exception. No #UD, #GP, or repeated #PF was attempted. Gate C was not attempted: no settings window, PacMan lifecycle, post-fault data access, or normal guest shutdown was observed. The QEMU `SHUTDOWN` event was `guest=false, reason=host-qmp-quit`; it was host cleanup, not in-kernel recovery or normal desktop shutdown.

This proves a recovery blocker in the current diagnostic image. The serial output does not identify which clause of `can_recover_diagnostic_fault` rejected the record. The narrow next step is to add reason-coded, nonmutating diagnostics to the recovery eligibility checks in a separately identified diagnostic build, then fix only the first proven mismatch. Do not proceed to additional fault classes until that first #PF path captures the task identity, restores kernel CR3, reaps off-stack, and returns frame accounting to baseline.

## 6. Disposable data-image mutation analysis

The accepted source image remains unchanged at SHA-256 `3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148`. The corrected run's disposable copy ended at `5c2d91b9bc38a427f5b11a6741ec01f7c21522c9929aafe74a616383dbf4c40e`.

Read-only sector comparison found exactly one differing sector: LBA 4098, the root directory sector. Only the `/NvVars` entry's access and write timestamps changed (four bytes at sector offsets 146, 150–152). The file remains 10,241 bytes on the same cluster chain (clusters 5–25); its content and both FAT copies are unchanged. No user document, APPDATA file, directory name, allocation, or filesystem geometry changed.

In the prior R1 disposable copy, the 22 changed sectors were LBA 4098 and 4101–4121; the latter cover `/NvVars` contents. Its final hash was `09947f24003a0d857a9a6251c81fee020ae7760e1e36323a0a971a84e2164120`. That run's copy also had the path provenance mismatch noted above.

The new run's mutation is consistent with OVMF touching the `NvVars` file on a writable FAT volume. The corrected launch manifest attaches read-only OVMF code without a separate writable variable store, and the only changed entry is `NvVars`; however, no QEMU block-write trace identified the writer, so firmware attribution remains an evidence-based inference. Neither hash difference alone indicates corruption. Both guest-used disposable copies are preserved and must not be reused as clean images.

## 7. Focused hosted verification

All of the following used the current source tree and completed successfully:

- QAC launcher contract: 167/167 checks.
- S22R22 persistent QAC profile: 8/8 checks, including stable ATA serial and single writable disk.
- UserDataVolume selection policy: pass, including missing identity, duplicate identity, source-volume exclusion, flush support, geometry, and controller cases.
- Hosted FAT/VFS persistence against a separate copy of the accepted data image: 44 checks, 0 failures. Existing Notepad document bytes survived AppData settings writes; settings reloaded after restart; document create/read/overwrite/append and flush-failure paths passed.
- CPL3 task lifecycle contract, AMD64 exception-recovery contract, and AMD64 memory/frame-ownership foundation: pass. These hosted tests do not qualify hardware recovery; the guest #PF evidence above controls that result.
- Native ELF authorization policy: pass, including writable-volume exclusion and pinned PacMan resource checks.
- Settings native runtime: 908/908 checks. Navigator local-document tests: 19/19.
- Embedded release RAMDISK mount and FAT mount diagnostic tests: 12/12 mount checks, plus diagnostic-on/off FAT mount suites with 15/15 and 7/7 checks. RAMDISK integrity helper tests passed.

The only source changes in this qualification are the QAC operator's permission to send the already defined `ctrl-alt-d` trigger and launcher-test portability/line-ending corrections. No kernel, ATA, block, FAT, VFS, task, or exception-recovery runtime source changed. Consequently no kernel rebuild, symbol audit, diagnostic-on/off kernel pair, or new ISO was produced. The previously validated 16 KiB stack guard and CPL3 artifact identities remain applicable to the unchanged runtime sources; they were not rebuilt for this launcher-only change.

## 8. QAC ownership, cleanup, and remaining limits

QAC 2.0 was online and idle before this run. The run received its own acceptance reservation; no other owner or QEMU child was touched. After recording the failed guest result, QMP quit was acknowledged for the exact owned child. QAC verified child PID 6260 exited with code 0 and released reservation `f97959675c434f39aa2617a20984999e`. Final coordinator status was online with zero QEMU processes, reservations, managed sessions, queued work, or blocked entries.

A later live QAC audit, after this run had completed, found a separate verified acceptance reservation `a501fbd5fd6e454ba9d95cfddaa968a4` owned by `LEON2_RDT\guideX` (owner PID 17468, QEMU child PID 28884), plus a queued development reservation `9270bb28a91749c2bc509de49801fb1f` owned by PID 24796. Both reservations differ from this run's identity. They were left untouched; therefore the coordinator was active and queued at the later audit, even though this run's own release had already completed successfully.

The exact first-failure evidence remains in the run's `output\serial.log`, `output\qemu-debug.log`, `output\qmp-transcript.jsonl`, `output\execution.json`, and root `manifest.json`. The final QAC record confirms `childExitVerified=true`, `reservationReleaseVerified=true`, `guestShutdownObservedAtUtc=null`, and unchanged canonical ISO/firmware identities.

The data device discovery problem is resolved for the qualified QAC profile. `CPL3_FAULT_RECOVERY_GUEST_ACCEPTED` is not achieved: the actual #PF path is blocked before task recovery. Current overall result is `DATA_DEVICE_OR_RECOVERY_BLOCKER`. The next milestone is a reason-coded diagnostic build to isolate the first failed recovery-eligibility predicate, followed by one bounded #PF requalification with the corrected data-device attachment. Continue through #UD, #GP, repeated #PF, and Gate C only after safe #PF recovery and cleanup pass.
