# QAC Recovery 1

Outcome `QAC_RECOVERY1_MAINTAINER_ACTION_REQUIRED`.

S22R42 acceptance remains pending. Neither FXSAVE nor XSAVE was launched. Gates A–L, graphical input, isolation and guest cleanup remain unverified on the preserved ISO. S22R43 was not started.

## Coordinator and ownership

The live coordinator is online, with one blocked reservation, zero queued requests and zero QEMU processes. No unrelated active or queued session was observed. Reservation `a8fb667bd6e2476f83511e107fa0e64f` belongs to `LEON2_RDT\guideX`, PID 11064, started `2026-12-19T20:50:33.3729531Z`. QAC reports the owner exited. The journal contains no child PID, start time or executable and retains `launchMayHaveStarted=true`.

The journal records the acceptance grant at `20:50:33.516Z`, launch intent at `20:50:33.9315388Z` and recovery at `20:50:41.5520869Z`. The coordinator recorded intent before the client would call `Process.Start`. The record establishes the intent request. It does not establish that process creation was attempted or succeeded. No child registration or completion event exists for this reservation. The reason for the missing registration is unproven beyond the loss of contact during launch. The owner executable and its exit cause are unverified.

The retained coordinator log identifies the requesting PID and records the request. It contains no matching child registration. The R3 journal snapshot and event history preserve the original recovery reason. The running coordinator was already restarted before this investigation, and its restored reason is now “Coordinator restarted while reservation ownership was uncertain.” The launch flag and missing child identity remain unchanged. No restart was performed here.

The current empty QEMU census cannot establish historical process ownership. The Security log query was denied and Sysmon was unavailable. Other accessible event logs in the 30-second investigation window yielded no matching process evidence. No independent original client launch or exit record was found in the retained qualification artifacts.

## Supported recovery and required action

`cancel` applies to pending requests. `release` rejects a recovery-required reservation without a child identity. `abortLaunch` requires the verified original owner in the Starting state and a proven failed launch. The original owner has exited. Restarting the coordinator preserves uncertainty. The installed CLI and coordinator expose no force-recovery operation.

An authorized QAC maintainer must obtain independent process creation and exit records for owner PID 11064 at its recorded start time, including the original client launch result and any direct child identity and exit. An authorized operator may need access to Windows Security process-audit records or retained endpoint telemetry. The maintainer must establish either that no child was created or that the exact child exited, then supply an audited, supported reconciliation procedure for this reservation. If the evidence cannot establish the outcome, quarantine must remain. No state file was edited and no process was terminated.

## Recurrence correction

The process creation to registration interval remains a real crash window. QAC already quarantines an unknown launch. Review also found that a journal write failure could return successful launch authorization. The isolated QAC branch `codex/qac-recovery1` at `172364169dc01836b09a1b3f66b0f608d6120e06` now rejects grants and launch authorization on journal failure, retains observed child identity on a failed identity write, and permits bounded retries of the same verified registration. Ownership and identity checks remain in force. The correction cannot prove a child outcome after an owner crash.

The QAC solution built with zero warnings and errors. All 96 hosted checks passed, including write failures, duplicate registration, conflicting identities and restart quarantine. The corrected build was not installed into the live coordinator. No unrelated reservations were changed.

## Qualification and evidence

The preserved ISO was read and its SHA-256 verified as `6dfa1937f16568069977b6829d2457411ae340e8ab6f12afb3a8f2b155938e2f`. The R3 evidence records 17 hosted OS checks and successful default-off builds. No fresh exclusive reservation or managed smoke test was possible while admission remained blocked. No guest launch was attempted.

The [evidence directory](evidence/qac-recovery1/) contains the scoped journal record, original R3 transitions, current and final coordinator snapshots, process census, event-log query results, ISO verification and QAC build and hosted-test logs. Full journal and coordinator log copies are preserved under `D:\CodexArtifacts\QAC_RECOVERY1_20261220\preflight`. Recovery bundles and their verification records are in that artifact directory. Existing main branches were preserved. No push was attempted.

After authorized reconciliation, confirm no blocking quarantine or unrelated session, run an established managed smoke test with a fresh exclusive reservation, and verify child identity, exit and release. Then run both profiles on the pinned ISO and retain evidence for each gate and cleanup. Until then, admission and S22R42 acceptance remain unverified.
