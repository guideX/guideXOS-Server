# S22R33 Guest Isolation Qualification

**Classification: DIAGNOSTIC — NOT A PUBLIC RELEASE**

## Outcome

**`MULTITASK_FAULT_TERMINATION_ISOLATION_GUEST_VERIFIED`** for the bounded S22R33 diagnostic class: both the task-A #PF isolation scenario and the independent kernel-owned cancellation scenario passed in a QAC-managed AMD64 guest. Each preserved B's original saved context, allowed B to finish its expected workload, reclaimed task resources, returned frame accounting to baseline, and passed a subsequent result-42 CPL3 task.

Desktop rendering was observed. Guest-originated shutdown was not confirmed; shutdown and persistence observations are reported separately from the core isolation result.

## Build and artifact identity

The candidate is `D:\CodexArtifacts\S22R33\candidate-diagnostic-s22r33-20261201\artifacts\guideXOS-S22R33-MULTITASK-ISOLATION-DIAGNOSTIC-NOT-PUBLIC-RELEASE.iso`.

| Artifact | SHA-256 |
| --- | --- |
| S22R33 diagnostic ISO | `d7bd1e6845b321c84c0a2d96ae99474340daffb76ccc13fada9d6cae3bf2358c` |
| Diagnostic kernel ELF | `7867caffd85df75d2858af72f3a17bf6a91661d54793e05a233621cb639effe7` |
| Default-off kernel ELF | `696081c993a3c9c26004a2e4b5c0c8c20059644ae3ce09ac914fbe8e59adeec5` |
| UEFI loader | `ac55ce9ed59f09ab4489b944fab31176b97691f1702c5da4150655fc1455772d` |
| RAMDISK | `ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05` |
| Preserved S22R32 accepted ISO | `c648859bb54d5e8e8f36bc7b77355f54efc04e5756d06cd31cf6aaee345485d8` |

The ISO verification report records a bootable UEFI no-emulation image of 90,245,120 bytes. The S22R33 ISO is diagnostic-only and was not signed, promoted, or published. Source base commit was `f4f48595cd92cacd706e911d9cb56ddbbf49f174`. The implementation source commit is `e5db336f26cfc00f305236992b256d4d8c2b4969`, tree `bceb6d2badb1daba40c9efbe820414750a71c24a`. The ISO was produced before that commit object was created, from identical kernel implementation files; the commit also contains the hosted tests and design documentation. Build identity, compiler/linker/assembler versions, diagnostic flags, kernel hashes, loader, and RAMDISK identities are recorded in the candidate directory.

## QAC admission and run

Final run: `S22R33-ISOLATION-20261202T060601Z-501a8c15`, reservation `49265f3863ab41bca7b1fa96f8bffdbd`.

QAC 2.0 admitted one authorized, verified-owner session for `guideXOSServer` in acceptance mode. QEMU used one vCPU, 2048 MiB, networking disabled, read-only diagnostic ISO, and the `ide-hd` device with serial `GXOS-DATA-V1`. Paused-QMP admission verified the attached firmware, ISO, data image, and one-CPU configuration before the guest resumed.

The accepted source user-data image was `E:\CodexArtifacts\S22R22\persistent-data\guidexos-user-data.img`, SHA-256 `3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148`. QAC attached a fresh disposable 128 MiB copy. The source hash after the run remained identical. The copy's post-run SHA-256 was `4bca4f0a30193d8cf1e65fb60c2950cb1fd72ac44a9c6cb6f196a92a3f13656`.

QAC released the managed reservation cleanly with exit code 0, zero QEMU processes, zero managed sessions, zero reservations, and an empty queue. No unmanaged QEMU instance was used.

## Guest gates and workload evidence

The serial log passed the earlier guest gates: UEFI startup, root FAT32 mount, trusted App Model discovery, `GXOS-DATA-V1` detection, `/Documents` and `/AppData` readiness, three normal CPL3 cycles, S22R30 timer preemption, S22R31 single-task termination, S22R32 A/B switching, cleanup, and the S22R32 post-task result 42.

The S22R32 in-runner regression completed the `A,B,A,B` sequence over nine task switches and reported separate CR3 roots. Each of its two 100,000,000-iteration tasks produced the expected result and returned frame accounting to baseline.

### Scenario F — processor-generated page fault

Task A was `0x00523500`, generation 10, CR3 `0x7CD00000`; survivor B was `0x00523501`, generation 11, CR3 `0x7CD07000`. B was selected first and had made 29,141,282 iterations when A faulted. The CPU delivered vector 14 (`#PF`), user error code `4`, and CR2 `0x7F8000002000` from CPL3.

A alone was marked faulted, removed from scheduling, and reaped after switching to kernel CR3 and the isolated lifecycle stack. The serial record showed B's task-owned saved context remained valid, its saved progress was unchanged during A's cleanup, and its code/data/stack frames remained owned. B later reached 100,000,000 iterations with expected checksum `0x0011C3793ADB7080`; its progress increased after resume and the guest reported `context-continued=1 restarted=0`. Both tasks were reaped and frame accounting returned to baseline.

### Scenario T — kernel-owned cancellation

Task A was `0x00523510`, generation 13, CR3 `0x7CD00000`; survivor B was `0x00523511`, generation 14, CR3 `0x7CD07000`. A ran a non-cooperative CPL3 loop. After two eligible IRQ0 deliveries, the kernel canceled A. The log records `voluntary-exit=0`, `observed-A-exits=0`, `IRETQ-to-A=0`, and completed EOI handling.

A was reaped off-stack with kernel CR3 active. B retained its saved context and owned frames, resumed with progress `22,072,928`, and completed 100,000,000 iterations with expected checksum `0x0011C3793ADB7080`. Its continued progress was verified and it was not restarted. Task and frame accounting returned to baseline.

The guest ended with:

```text
[S22R33] status=PASS fault=#PF cancellation=kernel-owned survivor-checksum=verified frames=baseline post-task=42
```

The separate fault and cancellation acceptance markers both passed. No #UD or #GP fault scenario was run.

## Desktop, filesystem, shutdown, and durability

After both scenarios, the desktop rendered with the wallpaper, taskbar, Trash, and File Explorer icons. The desktop screenshot is under the run's `output\screenshots` directory. This confirms the desktop remained present; this run did not launch PacMan or open/close Settings, and it does not claim those interactive paths were newly qualified.

The user-data volume mounted as FAT32 with stable identifier `GXOS-DATA-V1`; the guest reported `/Documents` and `/AppData` ready. After QEMU exited, a read-only PyFatFS inventory found matching paths and file contents between the accepted source and disposable copy. The accepted source image's cryptographic hash remained unchanged. No new known-content document was created in this run, so this inventory is not evidence of a newly saved document or power-loss durability.

The desktop power menu and its shutdown confirmation dialog were displayed. No guest-originated shutdown serial marker was observed. The final QMP shutdown event was `guest=false`, reason `host-qmp-quit`, after which QAC released the VM cleanly. Therefore guest shutdown and write-durability qualification remain incomplete.

## Additional hosted subsystem regressions

These requested regressions passed on 2026-12-02. Their executables and transcript are under `D:\CodexArtifacts\S22R33\candidate-diagnostic-s22r33-20261201\hosted-tests\requested-regressions-20261202`.

| Area | Result |
| --- | --- |
| Native ELF security policy | PASS, zero failures |
| RAMDISK integrity diagnostic | PASS |
| Release RAMDISK mount, root VFS, `/Apps`, and approved PacMan package | PASS, 9/9 checks |
| VFS mount-table integrity | PASS, 19/19 checks |
| Hosted VFS reads | PASS, 4/4 checks |
| UserDataVolume policy | PASS |
| FAT/VFS persistence using a disposable copy of the accepted data image | PASS, 44/44 checks |
| Settings Default Apps model and interactions | PASS, 39/39 model, 9/9 interaction checks; 100 lifecycle cycles |
| Settings Center | PASS, 89/89 checks |
| Settings Users | PASS, 11/11 model, 8/8 navigation, 13/13 interaction/layout checks |
| Settings inventory | PASS, 21/21 device and 24/24 storage checks |
| Settings S6 | PASS, 42/42 checks |
| Settings S7 | PASS, 21/21 Accessibility, 23/23 Developer, 14/14 navigation/search checks |

The FAT/VFS test copied the supplied accepted image before writing and ran against that copy. The accepted image hash remained `3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148`. Hosted builds emitted warnings in unchanged sources: an unused FAT root-sector writer, an always-false ext4 name-length comparison, and an unused desktop-config trim lambda. They did not fail the tests. The S22R33 diagnostic task translation-unit stack report and its measured frame costs are documented in `RELEASE_S22R33_FAULT_AND_CANCELLATION_IMPLEMENTATION.md`.

## Regression coverage and limits

Hosted checks passed on 2026-12-02: exception recovery, runnable-queue/selective-retirement, task-state/termination, protected-task, timer-preemption, S22R33 continuation assembly invariants, S22R31 handoff/source audit, QAC runner Python syntax, and `git diff --check`. These are hosted logic and source checks, not substitutes for the guest evidence above. The default-off kernel and diagnostic kernel were both built; the symbol audit found no ELF relocations, dynamic imports, or PE imports in the audited image.

The desktop startup smoke script was not run because it launches unmanaged QEMU; the guest in this qualification ran only under QAC's managed reservation. Desktop rendering was observed, but no in-guest Settings or PacMan interaction was attempted. The qualification is limited to one vCPU and the fixed integer-only diagnostic task class. It does not establish SMP safety, arbitrary application isolation, full floating-point/vector-state handling, whole-program stack bounds, cancellation by user code, or other fault classes. Follow-up work should qualify #UD/#GP only after focused coverage, add race and descriptor-reuse guest cases, establish a whole-program stack bound, and repeat guest-originated shutdown plus a known-content disposable-volume save/readback.
