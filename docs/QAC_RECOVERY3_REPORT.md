# QAC Recovery 3

**QAC_RECOVERY3_EVIDENCE_INSUFFICIENT**

S22R42 acceptance remains pending. No managed smoke test or guest qualification ran.

## Evidence review

The collector and procedure match commit `c06ff372dfb5eceb537ae63ad3d19fc32774574b`. The collector's Git blob matched the committed blob. The available artifact locations contained the earlier local collection, which recorded an unauthorized Security log read and zero records. Its `collection.json` SHA-256 is `1C3699F153902124F0C5660E7B5D4A37CA7B4150E06454431E80BCB54CAC6C0A`. No operator Security export, independent launch result, or signed maintainer approval was found in the inspected locations.

The retained coordinator journal and logs record launch intent and loss of contact for reservation `a8fb667bd6e2476f83511e107fa0e64f`. They contain no child identity or completion. The owner was PID 11064 with recorded start `2026-12-19T20:50:33.3729531Z`. A current process using PID 11064 was `msedgewebview2.exe` with a later start on December 20. This is a reused PID and supplies no historical launch evidence. The current QAC status showed one blocked reservation, zero queued requests and zero QEMU processes. The original launch remains unproven.

## Isolated implementation

QAC branch `codex/qac-recovery3` at `6b9cfca5b1e0080941310c9480a0a432b0eed19c` contains a candidate `reconcile-historical` operation and its [maintainer procedure](D:/dev/QAC_RECOVERY3_WORKTREE/docs/QAC-HISTORICAL-RECONCILIATION.md). It requires a signed, time-limited review bound to the host, reservation, owner identity and evidence hash. The coordinator checks the owner has exited and the QEMU census is reliably empty. It stores the signed audit record before persisting the reconciliation event and release. Audit and journal write failures retain quarantine.

The solution built without warnings or errors. The 96 hosted checks passed, along with the new isolated signature, scope, failure and persistence checks. Logs are in `D:\CodexArtifacts\QAC_RECOVERY3_20261220`. The tests use simulated identities and isolated journals. The signing authority, deployment, real evidence review and live operation remain unapproved. The candidate relies on a trusted reviewer to establish the historical facts and on protected administrator key provisioning.

## Required action

An authorized endpoint operator must supply the original process creation and termination records and client launch result, or equivalent retained telemetry. Review them against the owner start time and any direct child lifetime. The QAC maintainer must approve the evidence, candidate and deployment before signing a reconciliation approval. If the evidence cannot establish the outcome, keep quarantine.

The live coordinator was not changed or restarted. No reconciliation, admission attempt, process termination or guest launch occurred. Both main branches remain unchanged.
