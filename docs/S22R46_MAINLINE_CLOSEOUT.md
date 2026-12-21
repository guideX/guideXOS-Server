# S22R46 mainline closeout

Outcome `S22R46_MAINLINE_INTEGRATED_LOCAL_ONLY`

## Integration

Local main fast-forwarded from eba2a1a53247e5d52aeb40a85d0033b8bd9a4957
to 363b56a3155229bc0f06241b9cf9122329f4de1c. The six S22R45 commits
were preserved. The complete diff contains opt-in kernel instrumentation,
runner and verifier changes, documentation and captured evidence. No
concurrent main changes or reconciliation were required. The final
documentation commit after dd4603fd6c5584f2287dbbb60fbc349479ba396d
contains no executable source changes. The exact qualified diagnostic ISO
and Viewer ELF evidence remain applicable.

The S22R45 delivery inventory verified all 189 entries and the recovery
bundle verified as complete history. Existing worktrees, branches, ISOs
and evidence were retained.

## Qualification scope

The pinned Manifest Viewer displayed its fixed read-only PacMan app.json
956 B summary on both FXSAVE and XSAVE. The managed runs passed launch,
focus, input, movement, overlap, independent instances, fault isolation,
close, relaunch and bounded cleanup checks. The shared window boundary
retains its S22R43R2 Tally Counter qualification and passed the Viewer
ownership and resource accounting gates.

The kernel drove the negative window and resource grant probes and
invalid upload buffer probe against the live Viewer caller. The Viewer
binary did not issue those negative requests itself. Cross-owner checks
also ran in the kernel. Cleanup comparisons cover the recorded resource
baselines, including the legacy desktop's live allocations. These claims
apply to the pinned diagnostic fixtures on one CPU and the qualified ISO
SHA-256 ee75d4211b36993c5dbe79e35b429f5f085e6ecbf76c1a298394d6e3a137980b.
See QUALIFICATION_S22R45_MANIFEST_VIEWER.md and S22R44_QUALIFICATION.md.

Production diagnostics remain off. The Public Preview PacMan-only
profile remains unchanged. General protected Native ELF readiness is
unqualified. Arbitrary ELF admission, dynamic linking, general TLS, SMP
and wholesale production application migration remain outside the
qualified contract.

## Local verification

The default-off AMD64 Public Preview kernel and loader built successfully
from 363b56a3155229bc0f06241b9cf9122329f4de1c with a clean worktree.
The build receipt records only GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE.
The kernel SHA-256 is 0878946d5f2b82c1c04e74745a3d4052d2101cf694bd881f257c31587d3fb873.
The loader SHA-256 is 106b20485f90fa44cac31c7669fcb2886d971bbde9a6e84f792c35d20b66de72.

All 18 hosted checks passed, including protected ELF, execution, services,
launch policy, window contract and runtime, processor state and Viewer
ELF identity. Eight focused checks passed, including VFS reads and mount
table integrity. The desktop window UI regression and pinned Tally Counter
build and emulation passed. The first desktop test compilation used an
include path that shadowed the system process header. The corrected
quote-only include path passed without source changes.

## Synchronization

The existing SSH remote was retained. The live GitHub API reported
798ba6aa64aa510e293937c2088c6495864942e4, an ancestor of local main.
The ordinary SSH push failed with exit 128 and Permission denied
(publickey). The API reported the same SHA after the attempt. No
credentials, remote URLs or published history were changed.

After restoring SSH authentication, the owner can run `git push origin main`
from the repository. The final commit identity, recovery bundle and
delivery inventory are recorded in D:/CodexArtifacts/S22R46/delivery.
No S22R47 work was started.
