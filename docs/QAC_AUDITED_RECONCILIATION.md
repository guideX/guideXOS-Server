# QAC historical launch investigation and reconciliation

This handoff covers reservation `a8fb667bd6e2476f83511e107fa0e64f`. The owner was `LEON2_RDT\guideX`, PID 11064, with recorded start `2026-12-19T20:50:33.3729531Z`. QAC recorded launch intent at `20:50:33.9315388Z` and lost contact at `20:50:41.5520869Z`. The journal has no child identity. The outcome remains unknown.

## Collect records

An operator authorized to read the Security log can run the following in PowerShell from the Server repository. Choose a new directory in an access-controlled location. The collector reads the log and writes only to the specified directory.

```powershell
.\scripts\collect-qac-process-audit.ps1 -OutputDirectory D:\CodexArtifacts\QAC_AUDIT_OWNER\security-live
```

For a Security EVTX export supplied by the machine or endpoint owner, use the following command with the actual export path.

```powershell
.\scripts\collect-qac-process-audit.ps1 -SecurityEvtx D:\Evidence\Security.evtx -OutputDirectory D:\CodexArtifacts\QAC_AUDIT_OWNER\security-export
```

The collector searches process creation and termination events 4688 and 4689 from `2026-12-19T20:49:30Z` through collection time. It includes candidate owner and direct-child records and searches candidate PIDs for reuse and exits. It saves event XML, a structured index, source information, errors and SHA-256 hashes. The index is an aid to review. An empty result, an access error, missing audit policy, log rollover or an incomplete export cannot establish that no child was created. Exit code 2 indicates collection failed. Check the source host and retention coverage before interpreting results.

Ask the endpoint owner for retained process creation and termination telemetry, including Sysmon events 1 and 5 if collected, or equivalent EDR records with stable process identifiers. Obtain the original client launch result and any launcher logs. Preserve original exports, collection times, machine identity, query bounds, collector identity, retention gaps and hashes in restricted storage. Record who transferred and reviewed each item. Command lines and audit logs can contain sensitive data, so keep raw records out of Git.

## Review the outcome

1. Match the owner creation to the recorded start time, host, account and executable. Account for timestamp precision and PID reuse. Establish the owner's lifetime using its termination record or equivalent independent telemetry.
2. Examine direct children created during that lifetime. Match each candidate using the parent identity and creation time, then correlate its termination to the same process lifetime. Obtain the original launch result to resolve any ambiguity about the intended child.
3. Record one of three findings in a signed review. `NoChildCreated` requires affirmative evidence of a failed or unattempted launch. `ChildExited` requires the exact child identity and affirmative exit evidence. Otherwise record `Unresolved` and retain quarantine. Absence of a current process or a missing event is insufficient.
4. Have the owner and QAC maintainer review the evidence and record their identities, authority, timestamps, decision, source hashes and rationale. Preserve contradictory records and gaps. Do not infer a successful guest run from reconciliation.

## Maintainer reconciliation procedure

The installed QAC exposes no operation that accepts historical evidence for an unknown child. `cancel`, `release` and `abortLaunch` cannot resolve this state. A maintainer must approve and deliver a supported coordinator operation before any state change. The following specifies the required behavior for that operation and its review.

1. Preserve the coordinator journal and logs, their hashes, current status and process census. Confirm the reservation ID, owner PID and start time, recovery state, absent child identity and launch uncertainty. Preserve unrelated sessions.
2. Require an authorized maintainer identity and an independently reviewed evidence package. Bind the approval to the reservation, owner identity, evidence hashes, finding and any proven child identity. Reject missing, stale, conflicting or untrusted approvals. `Unresolved` must never authorize release.
3. Serialize the operation with coordinator scheduling. Recheck the durable reservation and current process census under the coordinator's state controls. Reject changed state, uncertain ownership or a surviving child. Never synthesize child registration or exit events. Record a distinct administrative reconciliation event referencing the real evidence and approver.
4. Persist the terminal transition and audit reference durably before acknowledging success or reopening admission. Fail closed on write errors. Preserve the original record and evidence. Review crash recovery, duplicate requests and audit storage failures in hosted tests before deployment.
5. Have the maintainer record the approved version, deployment authorization, exact invocation, result and before/after state. Verify durable state after restart using the approved deployment procedure. Run hosted regressions and one managed smoke test only after the quarantine is legitimately resolved. Verify child identity, exit and release. Record the final census.

This is a proposed procedure for maintainer approval. No live reconciliation command is available or executed by this handoff. If the historical evidence or approved operation is unavailable, retain quarantine and record the blocker.

## Review record

Copy this template into the restricted evidence package. Leave unverified fields empty and set the finding to `Unresolved` until review is complete.

```text
Reservation: a8fb667bd6e2476f83511e107fa0e64f
Owner host and account:
Owner PID and start time:
Owner executable and lifetime evidence:
Source exports, SHA-256 hashes and coverage:
Original client launch result and source:
Child PID, start, executable, parent and exit evidence, if any:
Finding: Unresolved
Reviewer identity, authority, time and rationale:
Owner authorization and time:
Maintainer approval, procedure version and time:
Operation, audit reference and before/after state:
```

The local collection attempt returned an unauthorized-operation error when reading Security. No candidate records were obtained. The local Sysmon channel was also absent. The collector passed PowerShell parsing and its XPath was accepted by the Windows event query engine on an accessible log. Collection against a real authorized Security export remains unverified.
