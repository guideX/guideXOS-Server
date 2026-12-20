# QAC Recovery 2

Outcome: **QAC_RECOVERY2_MAINTAINER_ACTION_REQUIRED**.

S22R42 qualification: **pending**. QAC admission has not been restored; no managed smoke test, guest launch, FXSAVE or XSAVE qualification, gates A–L, graphical interaction, isolation, or guest cleanup was performed in this recovery. S22R43 was not started.

## Current evidence

At approximately 2026-12-20 14:29–14:30 UTC, the live coordinator reported one managed reservation, one blocked recovery state, no queued requests and zero QEMU processes. The only reservation was `a8fb667bd6e2476f83511e107fa0e64f`, in `Recovery Required`, with owner `LEON2_RDT\guideX`, PID 11064, start time `2026-12-19T20:50:33.3729531Z`, and owner liveness `Exited`. The scoped durable journal still has `child: null` and `launchMayHaveStarted: true`. The process census found the QAC coordinator PID 13268 and GUI PID 33380, both owned by `LEON2_RDT\guideX`; it found no matching QEMU or PID 11064 at that moment. The census does not establish the historical launch outcome.

The journal records a grant at `2026-12-19T20:50:33.516Z`, launch intent at `20:50:33.9315388Z`, and loss of contact during launch at `20:50:41.5520869Z`, without a child identity or completion event. Recording intent precedes process creation and does not prove whether it was attempted or succeeded. The retained Recovery 1 inquiry found Security log access denied, no Sysmon log, and no independent original launch or exit record. The same missing evidence remains unresolved. The current snapshots and scoped journal are in [the evidence directory](evidence/qac-recovery2/); the previous retained coordinator logs and journal are in `D:\CodexArtifacts\QAC_RECOVERY1_20261220\preflight`.

## Required owner and maintainer action

An authorized operator with access to historical Windows Security process-audit records or retained endpoint telemetry must locate the original client launch result and process creation and exit records tied to owner PID 11064 **and its recorded start time**, including the identity and exit of any direct child. The evidence must establish either that no child was created or that the exact child exited. If it cannot, maintain quarantine.

An authorized QAC maintainer must then supply and audit a supported, reservation-specific reconciliation procedure using that evidence. **No such force-recovery operation is currently documented or exposed.** The existing `cancel` is for pending requests; `release` rejects a recovery-required reservation with no recorded child; `abortLaunch` requires the original verified owner in `Starting` and a proven failed process start. The owner has exited and the reservation is in recovery. A coordinator restart preserves uncertainty. Thus there is no truthful existing command to provide or execute for this case, even if the historical evidence is later found. Do not edit the journal or fabricate a child or completion event.

The correction at QAC commit `172364169dc01836b09a1b3f66b0f608d6120e06` guards failed journal writes and permits bounded retry of the same verified registration. It is not installed into the live coordinator and cannot prove this historical launch outcome. Recovery 1 recorded a successful build and 96 hosted checks; these are prior results, not a fresh post-reconciliation run.

## Artifact verification and next gate

Both Recovery 1 Git bundles passed `git bundle verify` and expose the recorded QAC and Server commits. Both Recovery 1 inventories were independently checked for file size and SHA-256: 36/36 artifact entries and 17/17 repository entries matched. The existing bare bundle validation repositories were also checked with `git fsck --full`; see this recovery's verification evidence. The original Recovery 1 ISO hash is retained as provenance; the ISO was not requalified in this blocked recovery.

No reconciliation, reservation mutation, process termination, coordinator restart, fresh admission attempt, or guest launch was performed. Once the missing evidence and supported audited procedure are supplied and reconciliation completes, verify durable coordinator state and the absence of blocking recovery, run hosted coordinator regressions, and perform one managed smoke test proving identity recording, termination, release, and final census. Only after QAC passes should the preserved R42R1 ISO and inventory be freshly verified and both managed qualification profiles and all requested gates be run. Existing main branches remain unchanged; all other sessions and artifacts were preserved.
