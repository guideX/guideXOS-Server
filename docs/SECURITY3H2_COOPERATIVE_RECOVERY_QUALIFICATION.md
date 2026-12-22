# SECURITY3H-2 Cooperative Recovery Qualification

## Outcome

`SECURITY3H2_COOPERATIVE_RECOVERY_ACCEPTED`

The hosted checks, freestanding builds and an exclusive AMD64 guest run passed.
The guest declined the first request, accepted the second, presented a later
frame, and reached the recovered health state. It returned zero and released its
resources and scheduler stack normally.

## Implementation

Four fixed request records and four opt-in bindings hold generation-checked
managed and scheduler identities. Safe checkpoint is the only supported action.
Deadlines are exclusive and limited to 6,000 PIT ticks. Duplicate live requests,
stale tokens, unavailable targets and exhausted capacity return errors. Terminal
records can be reused with a new generation. Clock failures and reversal produce
an indeterminate outcome. Target completion or fault ends a pending request.

Request authorization uses the managed execution ownership policy. Status uses
the existing ProcessQuery authorization. Trusted kernel policy has a separate
request entry. Application acknowledgements derive identity from the active
scheduler context. The optional versioned host calls are appended to the ABI.
Applications must explicitly enable recovery. Acknowledgement alone leaves the
request awaiting progress. A later successful frame with an increasing sequence
records recovery. The health monitor retains its diagnostic deadlines.

Recovery processing runs at safe host boundaries and on the scheduler root path.
IRQ0, IST configuration, timer context restoration and stack ownership are
unchanged. Native applications remain kernel-privileged and share memory. Frame
presentation is the progress signal in this implementation. Applications without
frames need another signal. Forced termination and resource destruction remain
outside this milestone.

## Source and builds

- Branch `SECURITY_SETTINGS`, tested source
  `b91ed9a3e9675d94b3d4bdee500490760bb88749`.
- Starting accepted checkpoint `41e3124e753d32952c7a326aca0942b8dc5712b1`.
- The proof build enabled `GXOS_SECURITY3H2_RECOVERY_DIAGNOSTIC` and
  `GXOS_NATIVE_SCHEDULER_SELFTEST_ACTIVE`. The normal build also passed.
- The builds used the pinned Mbed TLS 4.1.0 and TF-PSA 1.1.0 profile.
  The later commits changed tests, evidence, documentation and supervision scripts.

| Artifact | SHA-256 |
| --- | --- |
| Proof kernel ELF | `82b225e322c4c74fea0d8e87d053cd5a148b3d161b35d7c79ceda341e111817c` |
| Normal kernel ELF | `fccb4e02202bb3836f9c3b7e2051591ec915363408b7c5140e5571c003a0a5f9` |
| Recovery fixture ELF | `d6dd6afab549492c85aeb37a702230214362ff9d9fa11ed9d3cc0a2e08a6593d` |
| Bootloader | `b80db0395234b037c881a0a80bb9a12d9581ed8f112486c4c85dbfaa2c43f0ea` |
| ESP tree | `d86649fa29ccbb78af7bc1ec589946bcf186fefb0a6ebd0de8a1205773c38b5d` |
| Guest serial | `35ed162ddaf418d13ecd20b6a87be5c5a8ee279654246dd3126199ae6641fb60` |
| Desktop capture | `7f81fcb1f8fa2c39005d8aec7212a46eeca5f194c40ee09044e0136bb6cafab1` |

The complete candidate manifest and build logs are in
`out/validation/security3h2/`. The manifest records firmware and QEMU hashes.

## Hosted qualification

| Check | Result |
| --- | --- |
| Cooperative recovery | 83/83 |
| Health monitor | 55/55 |
| Managed lifecycle | 48/48 |
| Native ELF security policy | PASS |
| Native ABI and ELF layout | PASS |
| Scheduler pilot PIC contract | PASS |
| Normal and proof freestanding builds | PASS |

Fresh regression logs are in `out/validation/security3h2/requalification/`.
The recovery tests cover ownership, stale tokens, opt-in, duplicate requests,
binding capacity, repeated terminal-record reuse, deadlines, clock reversal,
decline, missing progress, completion, fault and authorization failures. The
managed registry allows one active execution at a time, limiting live request
capacity testing to the available execution model.

## Guest qualification

The accepted run is
`out/validation/security3h2/runs/20261222T224128Z-5f438551/`.
Both preflights showed zero reservations, queued requests and QEMU processes.
QAC granted acceptance reservation `a47b3ae64a6e4bf08d57cfe8aa9b46fe` to
owner PID 29140 and registered child PID 14044. Ownership, executable identity,
parent PID and the loopback listener were verified before QMP commands. QEMU
exited with code zero. QAC reported Released with no degradation. The final
snapshot showed zero managed, foreign, queued or blocked sessions.

Serial recorded the negative request and decline, the positive request and
acceptance, subsequent progress and monitor recovery, terminal stage 3, and
fixture launch PASS. The scheduler self-test passed. Trusted service dispatches
occurred during application suspension. The application returned zero with
`stackReleased=yes`, `resourcesReleased=yes` and `schedulerStackReaped=yes`.
The desktop entered its main loop and was captured after completion.

The automatic QMP handshake timed out. A separate supervision step verified
the owned reservation and completed the screenshot and QMP quit. The original
runner result remains PARTIAL. The released run's `qualification-result.json`,
`qac-owned.json`, `qmp-transcript.jsonl`, `qac-run.log`, `serial.log` and
`desktop.png` establish the guest result. Verify the saved evidence with
`py -3 scripts/verify-security3h2-evidence.py <run-directory>`.
The runner's project-name matching and listener lookup were corrected after
an earlier attempt. That attempt had a QAC census warning and is excluded from
acceptance. Its evidence is retained locally.

## Synchronization

The SSH check failed with public-key authentication denied. An HTTPS read
verified remote `SECURITY_SETTINGS` at
`41e3124e753d32952c7a326aca0942b8dc5712b1`. A normal HTTPS push failed because
no noninteractive credentials were available. The local branch retains the
implementation and qualification commits. No force push was attempted.
