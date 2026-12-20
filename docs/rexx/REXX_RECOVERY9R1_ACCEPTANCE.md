# RECOVERY9R1 acceptance

**Outcome A remains unqualified.** Native guarded-stack delivery passed on the corrected diagnostic under single-CPU QEMU TCG. The exact RECOVERY9 candidate failed its selector assertion. CPL3 compatibility stopped during the second fault. Production REXX remains disabled, shell RC 127, `REXX_INTEGRATION=0`.

## Repository and publication

The requested baseline was `31e89bd094f43b0070a10bebf76818a4a3adf6c8`. The checkout already contained the RECOVERY9R1 offline checkpoint at `4461fce3`. Full Git integrity checking completed successfully with dangling objects. Existing worktrees and commits were preserved.

Git SSH credentials failed in the earlier checkpoint. The authorized GitHub connector reconstructed tree `99cd2b0c2af00c6b42368eaee2a0a37a851e0832` as commit `6256afba30fe57d554cbcc68822640cf78a6d03e` with parent `4e2a1b4386fd701caa7b391d4a8ba08a9d0e1f9c`. GitHub comparison confirmed that parent as the merge base. The new branch is `integration/rexx-recovery9r1`. The original local history remains intact. The connector uses a reconstructed checkpoint commit, so its commit IDs differ from the local history. Mainline was untouched.

The native qualification tree `0b8989a6e40fc1237dbd890214c0669cc4d5a46c` was subsequently published as `7a81482203129943fe4bc9afe6127d154af5430c` by a non-forced fast-forward. The [publication record](evidence/recovery9r1-native/publication-current.json) records the verified remote refs. A status-only follow-up records this publication.

## QAC admission and cleanup

The historical blocked reservation `a8fb667bd6e2476f83511e107fa0e64f` recorded account `LEON2_RDT\guideX`, PID 11064 and its start time. The owner had exited and no child identity was recorded. The documented recovery contract quarantines that uncertain launch. No ownership of a child or authorization to release that reservation was established. No journal edits, forced release, coordinator restart or process termination were performed by this task.

The live coordinator subsequently showed a different PID, no blocked reservations and a verified managed development session. That session was left alone. After it completed, QAC granted fresh exclusive acceptance reservations for the diagnostic guests. The first PF attempt encountered a PowerShell ownership-check timeout. The verified owned child was closed with QMP and its reservation released. The runner now checks the direct child and loopback listener using Windows process APIs and netstat.

All completed runs have individual QAC logs and serial logs in [native evidence](evidence/recovery9r1-native/runs.json). The final coordinator snapshot reports zero QEMU processes, reservations, queued requests and blocked requests. Existing media was preserved. Writable guest media and data disks were private copies.

## Candidate provenance

The original RECOVERY9 source, compiler versions, PE/ELF, maps and media passed the 22-check [offline verification](evidence/recovery9r1/candidate-verification.json). The original native ELF hash is `efecb2bf911775ed27dbd81df6e0196be26591ad72b1af3e12730d1caf670feb`. The inherited loader failed during boot at the RAMDISK virtual alias. A private MinGW UEFI build from the checkout restored boot. The tested loader and the reproducible build have matching PE section contents with differing COFF metadata. See [loader hashes](evidence/recovery9r1-native/bootloader.json).

The original diagnostic reported SS zero and failed its fixed SS=0x10 assertion. The corrected diagnostic captures the interrupted SS before delivery, allows the observed kernel selectors 0 and 0x10, and checks the frame against that captured value. IRQs are masked during the bounded terminal diagnostic and flags are restored if arming or injection returns. The guard trigger captures SS immediately before the read. This change is diagnostic-only.

The [corrected build manifest](evidence/recovery9r1-native/recovery9r1-corrected-manifest.json) records all source hashes, compiler versions, commands, PE/ELF and maps. The corrected native ELF is `7a5f15c975bb063c19d2df9af01abe826e6826b7e1ee0d6d5681b43c1faf0da5`. The [media manifest](evidence/recovery9r1-native/recovery9r1-corrected-media-media-manifest.json) pins every staged file. Default symbol isolation, entry equivalence and trigger opcodes passed. The prior [hosted regressions](evidence/recovery9r1/hosted-tests.json) and bridge passed. The complete normal-stack bound remains unqualified.

## Native evidence

| Scenario | Result | Evidence |
| --- | --- | --- |
| CPL0 guard #PF, IST4 | PASS, corrected | [Serial](evidence/recovery9r1-native/pf-corrected/serial.log) records vector 14, CR2, error 0, exact trigger RIP and saved RSP, CS 0x08, SS 0, terminal halt and no cleanup. |
| #DF, IST5 | PASS, corrected | [Serial](evidence/recovery9r1-native/df-corrected/serial.log) records hardware vector 8, IST match and error 0 after a non-present #PF gate. Saved RIP is architecturally undefined. |
| General #UD, IST3 | PASS, corrected | [Serial](evidence/recovery9r1-native/ud-corrected/serial.log) records UD2 delivery and terminal capture. |
| Nested same IST3 | PASS, corrected | [Serial](evidence/recovery9r1-native/nested-corrected/serial.log) records first #UD and the second UD2 reaching the terminal owner gate. |
| NMI, IST6 | PASS, corrected | [Serial](evidence/recovery9r1-native/nmi-corrected/serial.log) and [run record](evidence/recovery9r1-native/nmi-corrected/run.json) record QMP inject-nmi, vector 2 and clean QAC release. |
| #MC, IST7 | NOT_RUN | No qualified injection mechanism. |
| Different IST, entry/release windows, faulting IRET, NMI blocking, SMP | NOT_RUN | No qualified boundary injection. The design is single CPU. |

The native runs used CPU exceptions or QMP NMI injection. Software INT was not used as evidence of hardware delivery. Each corrected run has a fresh grant and verified child exit. The original candidate's failures remain in the evidence directory.

## Compatibility

A separate public-preview security build used a private read-only USB boot image, the pinned PacMan package in a private RAMDISK and a private FAT32 ATA data disk with serial `GXOS-DATA-V1`. The [compatibility serial](evidence/recovery9r1-native/compat-pinned/serial.log) shows three normal CPL3 exits through 0x80 with verified cleanup, timer IRQ activity, accepted package discovery, read-only release root and writable Documents/AppData mounts. The first user #PF recovered and reaped with baseline accounting, followed by a normal exit. The next user #UD reached the accepted `USER-FAULT` continuation marker and stopped before a recovery or reap marker. The bounded runner closed the owned guest. Subsequent #GP and repeated #PF were not run. Native ELF discovery and rejection of the unpinned package were observed; a full application lifecycle was not qualified.

RSP0, IRQ routing, 0x80 and task/xstate contracts remain covered by hosted tests. Native evidence covers the normal exit, IRQ0 and first fault continuation. Full native xstate and lifecycle qualification remains open.

## Mainline forward port

The [Mainline audit](evidence/recovery9/mainline-audit.json) describes the previously inspected Mainline tree. Reconcile guarded mappings, IST/TSS and entry assembly, diagnostic build selection, and native fault continuation with Mainline's protected-task state transitions, quiescence, reaping, RSP0, IRQ routing, 0x80, selector layout and xstate ownership. Repeat native qualification after reconciliation. No merge was performed.

The inherited synchronous stack estimate is 68,304 of 1,048,576 bytes. The complete normal-stack bound and Mainline reconciliation require independent qualification before production REXX can be enabled.
