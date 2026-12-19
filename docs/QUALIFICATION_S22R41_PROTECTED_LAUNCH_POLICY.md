# S22R41 qualification

Outcome `S22R41_PROTECTED_LAUNCH_POLICY_ACCEPTED`

Qualified source `e6cc1e1cb49e7da9e89e86bcb6e173c6f920ae34`.
Diagnostic ISO SHA-256
`33230a8a468b7a96932de8e0763d07f1773b9532e15867aebc3f1fcb8c1209bc`.

The default-off build ID is `28e5e6af-e9a9-42d1-b831-e5d912769abe`.
The diagnostic build ID is `1fab8670-6c60-4251-ab0d-77aeeb574ef8`.
Both receipts report the qualified source and clean worktrees. The default
kernel omits the pilot launch symbol. The diagnostic kernel contains it.
The ISO and boot image passed the release packaging verification tools.

## Managed guest gates

| Gate | FXSAVE | XSAVE | Evidence |
| --- | --- | --- | --- |
| A | PASS | PASS | Authorized Viewer launch and relaunch |
| B | PASS | PASS | Kernel admission rejects missing and changed identity |
| C | PASS | PASS | Eight service denials with grants removed per profile |
| D | PASS | PASS | Changed manifest digest and unknown declarations rejected |
| E | PASS | PASS | Separate address spaces and handles, four cross-owner rejections |
| F | PASS | PASS | Owner and generation checks reject unauthorized record operations |
| G | PASS | PASS | Kernel cancellation and selective reaping preserve the survivor |
| H | PASS | PASS | Guard fault and normal exit, frame and handle accounting restored |
| I | PASS | PASS | Invalid policy inputs rejected before allocation; launch rollback uses the existing mapper |
| J | PASS | PASS | Eight stale-ID and repeated-cleanup checks per profile |
| K | PASS | PASS | Desktop startup, mapped mouse movement, F12 launch and PIT progress |

The policy rejection checks use kernel-owned mutations of the authenticated
manifest. Hosted tests cover policy limits and denied grants. The guest
exercises admission rejection before mapping. It does not inject allocator
failures into the live mapper.

Each guest used a managed QAC reservation, one vCPU and a disposable data
copy. Both exited with code 0 after owned QMP quit. The source data image
remained unchanged. QAC reported zero managed or foreign sessions afterward.

## Hosted regressions

S22R34 processor state, S22R35 exception recovery, S22R36 protected services,
S22R37 ELF and memory foundation, S22R38 execution, S22R39 service fixture,
S22R40 pilot and S22R41 policy tests passed. The associated scheduler,
termination, timer, context-switch and Native ELF security tests passed.

## Evidence and limits

The ISO, build identities, symbol audits, hosted logs, guest serial logs,
QMP transcripts and summaries are under
`D:/CodexArtifacts/S22R41/qualified-final`. The inventory records hashes
for the retained evidence. Disposable guest data copies are excluded.

The protected launch path remains opt-in and single-CPU. The application
registry currently contains only the pinned Manifest Viewer. The bounded
driver runs two instances and exercises cancellation of the first task.
The kernel-internal owner is the launch authority. No account-specific
protected launch or public process management ABI has been qualified.
The production desktop, account and VFS authorization paths remain in place.
Arbitrary ELF admission, dynamic linking, general TLS, SMP and production
application migration remain unqualified.

The S22R40 recovery bundle and 65 inventory entries verified at preflight.
GitHub SSH authentication failed during the live main check. The local main
branch was left unchanged. Remote publication status is recorded separately.
