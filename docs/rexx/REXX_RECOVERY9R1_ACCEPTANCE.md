# RECOVERY9R1 acceptance

**Outcome A is not achieved. Offline verification passed. Native qualification is blocked.**

The requested checkout was clean at `31e89bd094f43b0070a10bebf76818a4a3adf6c8`. Git fsck completed with exit 0. All worktrees and existing commits were preserved. The work is on `codex/rexx-recovery9r1`. The live HTTPS ref listing showed Mainline at `798ba6aa64aa510e293937c2088c6495864942e4` and integration/rexx-recovery8 at `4e2a1b4386fd701caa7b391d4a8ba08a9d0e1f9c`. The latter descends from the previously reported `edde2c1e` and is an ancestor of the requested checkout. SSH authentication failed. Publication status is recorded in [the publication record](evidence/recovery9r1/publication.json).

## QAC admission

The live coordinator was online with zero QEMU processes, zero queued requests and one blocked acceptance reservation. [The snapshot](evidence/recovery9r1/qac-preflight.json) identifies the recorded owner as LEON2_RDT\guideX, PID 11064, start 2026-12-19 20:50:33.3729531 UTC. QAC reports the owner exited. The journal records launch intent and loss of contact without a child PID, start time or executable. A process-creation audit query found no matching events in the relevant window.

The [QAC recovery design](../../../QAC/docs/QAC2-design.md) quarantines an uncertain launch. The coordinator release implementation rejects a recovery-required reservation without a child identity. The recorded account and exited owner do not establish whether a child was launched or authorize a recovery of that session. No release, journal edit, coordinator restart or process termination was attempted. No fresh grant was acquired and no guest was launched. Recovery requires authoritative launch evidence and a supported coordinator recovery path. A zero current QEMU census alone cannot establish the launch outcome.

## Candidate and compatibility

[Candidate verification](evidence/recovery9r1/candidate-verification.json) passed 22 checks against the retained RECOVERY9 build and media manifests. It checks the complete source inventory and hashes, compiler versions and executable hashes, default and diagnostic PE/ELF and map hashes, AMD64 headers, all staged media files, and linked diagnostic symbols and trigger instructions. The retained reproduction outputs match the pinned native PE and ELF hashes. Compiler executable hashes describe this host. The original bootloader and ramdisk provenance remains inherited from RECOVERY9.

[Hosted test results](evidence/recovery9r1/hosted-tests.json) cover context switching, exception recovery, memory, protected tasks, timer contracts, stack probes and entry ownership. The Native ELF policy test and [bridge test](evidence/recovery9r1/bridge.txt) were rebuilt and passed. The bridge observed RC 127 for the disabled production path. Default `REXX_INTEGRATION=0` and production execution remain disabled. Hosted contracts do not establish hardware delivery.

## Native coverage

Every scenario in the [scorecard](REXX_RECOVERY9R1_SCORECARD.json) is NOT_RUN. There are no serial logs because no guest was launched. The separate planned guests cover guard #PF through IST4 with frame and terminal-policy checks, #DF through IST5, hardware #UD through IST3, nested same-IST entry, NMI through IST6 and CPL3 compatibility. #MC through IST7 has no qualified injection mechanism. Different-IST interleaving, entry/release windows, faulting IRET, NMI blocking and SMP remain unqualified. Software INT is not evidence of hardware exception delivery.

After QAC recovery, each guest requires a fresh exclusive grant and private media. Retain the serial log, exact QAC reservation and child identity, release evidence and candidate hashes. The RECOVERY9 runner is available for bounded individual scenarios. Its live guest path has not been qualified here. NMI requires QMP injection provenance. Review cleanup and actual frame evidence before assigning a pass.

## Mainline forward port

The [Mainline audit](evidence/recovery9/mainline-audit.json) applies to the same live Mainline commit. Reconcile the guarded stack mappings, IST entry and TSS setup, diagnostic build selection and native fault continuation with Mainline's interrupt and protected-task implementation. Preserve RSP0, IRQ routing, the 0x80 exit gate, selector layout, task termination/quiescence, reaping, and xstate ownership. Repeat native qualification after reconciliation. No Mainline merge was performed.

The inherited R5 synchronous stack estimate is 68,304 bytes of 1,048,576. The complete normal-stack bound remains unqualified. Production REXX stays disabled until that bound and Mainline reconciliation are independently qualified.

## Cleanup

No task-owned QEMU child or reservation was created. The [final coordinator snapshot](evidence/recovery9r1/qac-final.json) confirms the remaining blocked reservation and current QEMU census. Existing media and foreign sessions were preserved.
