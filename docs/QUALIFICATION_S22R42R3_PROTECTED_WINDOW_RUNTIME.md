# S22R42R3 protected window runtime qualification

Outcome `S22R42R3_QAC_RECOVERY_BLOCKED`.

## Baseline and provenance

The clean starting branch was `codex/s22r42r2` at
`6edc0c364350fd6ae089ad3298769383f1f47253`. The R42R2 complete bundle
verified and all 51 delivered inventory entries matched their sizes and
SHA-256 values. The R42R1 and R42R2 reports were reviewed. The diagnostic
ISO matches the R42R1 original and the R42R2 delivery. Its source is
`f86a0c53fda027461477f78baeb17bf8d120daeb`, build
`8f1d4ccc-bb20-4517-9898-138eb1853870`. The pinned pilot SHA-256 is
`5523c8dfed4d31b439fb2f8aa575febca13d3a1ad3a8142e2ee9ef042172e5a6`.
The ISO verification confirmed a bootable UEFI no-emulation image and
embedded boot-image SHA-256
`f3fe52579ff892b6cf5d50863c4c5b85633bb0fb7e09e22c483973e2e3ac4d4e`.
No runtime changes or new diagnostic ISO were made.

## QAC recovery investigation

QAC reported Online with coordinator PID 6984, zero QEMU processes,
zero foreign processes, zero queued requests and one blocked reservation.
Reservation `a8fb667bd6e2476f83511e107fa0e64f` belongs to
`LEON2_RDT\guideX`, owner PID 11064, started at
`2026-12-19T20:50:33.3729531Z`. QAC reports the owner exited.
The journal records an acceptance grant, launch intent at
`20:50:33.9315388Z` and Recovery Required at
`20:50:41.5520869Z`. The child PID, start time and executable are absent.
The journal retains `launchMayHaveStarted=true`. The empty process census
does not establish whether a child existed earlier.

The QAC README and QAC2 design describe quarantine for an interrupted
launch with unknown outcome. In `Reservations.cs`, `Release` rejects
recovery with no child identity, `Cancel` accepts only pending requests,
and `FailBeforeLaunch` requires the verified original owner and a Starting
state. The coordinator exposes `abortLaunch` only for a proven failed
launch. The owner has exited and the launch outcome is unproven.
Restarting the coordinator cannot establish that outcome. No force-recovery
command is exposed by the installed CLI or coordinator.

The QAC maintainer must investigate the original owner’s launch using
independent records, establish whether any child was created and whether it
has exited, and supply an authorized, audited coordinator recovery procedure
for this quarantined reservation. If the launch cannot be reconciled,
the maintainer must keep admission blocked until a supported recovery
mechanism is available. No journal edits, fabricated identity, process
termination, coordinator restart or unmanaged launch were performed.
Guest attempts must remain stopped until QAC reports healthy admission
and no unresolved recovery state.

## Guest gates

Neither FXSAVE nor XSAVE was launched in R42R3. R42R2 admission failures
remain historical evidence. No guest screenshots, input traces, serial
markers or accounting observations exist for this run.

| Gate | Required evidence | FXSAVE | XSAVE |
| --- | --- | --- | --- |
| A | Policy launch of protected window | Pending | Pending |
| B | Authenticated CPL3 execution | Pending | Pending |
| C | Visible content, movement and exposure redraw | Pending | Pending |
| D | Focused keyboard delivery | Pending | Pending |
| E | Mouse hit-testing and focus | Pending | Pending |
| F | Two isolated instances | Pending | Pending |
| G | Unauthorized operations denied | Pending | Pending |
| H | Fault removes affected window and resources | Pending | Pending |
| I | Cancellation releases windows and queued events | Pending | Pending |
| J | Normal close and relaunch | Pending | Pending |
| K | Desktop, legacy applications and PIT progress | Pending | Pending |
| L | Resource accounting returns to baseline | Pending | Pending |

After recovery, obtain a fresh exclusive managed reservation, verify the
recorded owned child identity, and capture actual evidence for every gate
on the exact ISO under both profiles. Verify cleanup and release for each
owned reservation. No acceptance transfers from an older binary.

## Offline verification

All 17 hosted checks passed, including protected execution, window,
scheduler, exception, timer, extended-state, resource syscall and native
ELF policy tests. Results are in the evidence directory.

The default-off public-preview kernel and loader built successfully from
clean source `6edc0c364350fd6ae089ad3298769383f1f47253`, build
`12b3a13c-266f-4c17-97f8-bb30cda651db`. The build receipt and log are
retained in the external delivery. The kernel and loader hashes match
the receipt. The final branch changes only documentation and evidence.
The diagnostics flag check is recorded in the build receipt.
The kernel profile flags contain only `GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE`.
The R42R1 diagnostic receipt contains the explicit S22R36, S22R38,
S22R40 and S22R42 gates.
