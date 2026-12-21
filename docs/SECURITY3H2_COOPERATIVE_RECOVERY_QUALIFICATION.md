# SECURITY3H-2 Cooperative Recovery Qualification

## Outcome

`SECURITY3H2_QAC_DEFERRED`

The implementation, hosted regressions and freestanding builds passed. Exclusive guest admission was unavailable. No guest pass is claimed.

## Implementation

The kernel maintains four request records and four opt-in bindings. Requests identify both the managed execution and scheduler context, plus a request ID, slot and generation. Only the safe-checkpoint action is supported. A request must have a future deadline within 6,000 PIT ticks. The deadline is exclusive. Duplicate live requests are rejected. Terminal records may be recycled, invalidating old tokens.

The kernel uses the existing own/other process management policy for authenticated requesters and ProcessQuery for status visibility. A separate trusted kernel entry supports kernel policy. Protected system executions remain ineligible. An unavailable or ended target is rejected. Unbound targets cannot receive requests. Exhausted binding or record capacity is reported without evicting live requests. Stale tokens and wrong owners cannot acknowledge. Application callbacks derive the owner from the active scheduler context and validate the token. Applications opt in through the appended versioned host calls. Existing host-call offsets remain unchanged.

Acknowledgement records acceptance or decline. Acceptance stays pending recovery until a later successful frame presentation supplies a strictly increasing progress sequence. Timeout, unavailable clocks, reversed clocks and target completion or fault have distinct outcomes. Diagnostic health evaluation remains on the scheduler root path. No recovery work runs in IRQ0. Existing stack ownership and reaping are unchanged.

The fixture is designed to decline one request, accept the next at a safe point, present a new frame and return normally. The diagnostic kernel is designed to report recovery only after the health monitor also observes progress. This sequence still requires a guest run.

## Tested source and artifacts

The built source commit was `b91ed9a3e9675d94b3d4bdee500490760bb88749` on `SECURITY_SETTINGS`. Subsequent changes to the hosted test and qualification runner do not alter the kernel or fixture inputs. The build used the pinned Mbed TLS 4.1.0 and TF-PSA 1.1.0 profile from the preserved SECURITY3H-1 dependency tree.

| Artifact | SHA-256 |
| --- | --- |
| Proof kernel ELF | `82b225e322c4c74fea0d8e87d053cd5a148b3d161b35d7c79ceda341e111817c` |
| Normal kernel ELF | `fccb4e02202bb3836f9c3b7e2051591ec915363408b7c5140e5571c003a0a5f9` |
| Recovery fixture ELF | `d6dd6afab549492c85aeb37a702230214362ff9d9fa11ed9d3cc0a2e08a6593d` |
| Bootloader | `b80db0395234b037c881a0a80bb9a12d9581ed8f112486c4c85dbfaa2c43f0ea` |
| ESP tree | `d86649fa29ccbb78af7bc1ec589946bcf186fefb0a6ebd0de8a1205773c38b5d` |
| Firmware code | `33090cc07675baa5190d9f1e84bf5176b33bcbfa9bacac522961150cdb6dbb2a` |
| VARS template | `5d2ac383371b408398accee7ec27c8c09ea5b74a0de0ceea6513388b15be5d1e` |

The complete manifest and build logs are in `out/validation/security3h2/`. The proof build enabled `GXOS_SECURITY3H2_RECOVERY_DIAGNOSTIC` and `GXOS_NATIVE_SCHEDULER_SELFTEST_ACTIVE`. The final build logs include incremental recompilation after the initial full builds.

## Hosted qualification

| Check | Result |
| --- | --- |
| Cooperative recovery | 57/57 |
| Health monitor | 55/55 |
| Managed lifecycle | 48/48 |
| Native ELF security policy | PASS |
| Native ABI layout | PASS |
| ELF layout | PASS |
| Scheduler pilot PIC contract | PASS |
| Normal and diagnostic freestanding kernels | PASS |

The recovery tests cover authorization, opt-in, ownership, stale tokens, duplicate requests, binding capacity, deadline boundaries, clock reversal, acknowledgement without progress, decline, and completion or fault while pending. The scheduler PIC check is an offline build contract. Scheduler runtime qualification remains a guest gate.

## QAC and outstanding gates

The preflight in `out/validation/security3h2/runs/20261221T002927Z-92ad7f61/qac-preflight.json` showed QAC online with one managed acceptance session, zero queued requests and one QEMU process. Reservation `ffaada90e5d245bc80924c3446c04efd` belonged to verified owner PID 19544 with child PID 16144. That session was left untouched. No reservation was acquired or released by this work.

The positive and negative request transitions, application checkpoint, monitor recovery, normal resource reaping, service and desktop progress, scheduler self-test and QAC release remain unobserved in a guest. There is no guest serial evidence. The staged candidate and `scripts/run-security3h2-guest.py` support a fresh exclusive admission check when QAC is available. The runner verifies the candidate hashes and refuses admission when QAC is occupied.

## Boundaries

Progress currently means a successful frame presentation. Applications without frames need a separately designed progress signal. Native ELF remains kernel-privileged and shared-memory execution provides no isolation. Forced termination, context modification, stack reclamation and automatic destruction remain outside this milestone.

## Synchronization

The SSH fetch failed with public-key authentication denied. The local branch is ahead of its last recorded upstream tracking reference. No push was made.

An initial ABI regression invocation rewrote the default ignored `out/validation/native_abi_layout_test.exe` output. Its prior hash was not recorded. Subsequent runs used phase-specific output paths.
