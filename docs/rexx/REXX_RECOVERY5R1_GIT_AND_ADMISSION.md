# REXX RECOVERY5R1 Git Integrity and Admission

Audit date: 2026-12-04

## Decision

Outcome B — Conditional. No commit loss was identified. RECOVERY5 and the Mainline-only commit have exact local preservation refs and verified complete-history bundles. Mainline’s local-only commit is not yet on a remote backup branch: pushing it failed because GitHub SSH returned Permission denied (publickey). No Mainline remote ref was changed. RECOVERY6 may proceed on the published RECOVERY5 integration branch; Mainline integration remains held until remote backup publication or an explicitly retained, independently stored bundle is confirmed.

## Checkout and publication identities

| Checkout | Branch and HEAD | Index and worktree | Remote result |
| --- | --- | --- | --- |
| Integration clone at D:/dev/guideXOSServer_REXX_INTEGRATION | integration/rexx-recovery5, 327824351276515d83a7254bd1ba459e6cb57dd4 | Clean; no untracked paths | GitHub branch is exactly 327824351276515d83a7254bd1ba459e6cb57dd4. Tree 8df5ec09c4a9d217167b31b0f69fc86bf26961f0. The user-designated E:/dev/guideXOSServer_REXX_INTEGRATION path is absent. |
| Original REXX at D:/dev/guideXOSServer_REXX | REXX_SUPPORT, f2877f322dc391eb5677e5ec80c8653b1b3542cd | Index and tracked files clean; 8,243 untracked paths preserved | Live GitHub REXX_SUPPORT is the same SHA. |
| Mainline at D:/dev/guideXOSServer | main, 36b396fcc834a5dd976439c19a4c1f2e9d360776 | Index and worktree clean; no untracked paths | GitHub main is 079212c87b0809bbab6e1f6cdc89ea8e2371af0f. The local commit’s exact parent is that SHA, so this is a one-commit local-only descendant, with no divergence or superseding remote commit. GitHub has no commit object for 36b396fc. |

The integration clone’s inactive local main ref is 1135bbb70510b98478b2e6d88bc0bc652e2c6c22, an ancestor of live GitHub main by 19 commits. Its origin/main tracking ref is stale at a367dae4de5810524d87f77237648039e7521f1d; this is not a divergent local commit. The integration clone has no upstream configured for its checked-out RECOVERY5 branch; its live identity was independently verified.

## RECOVERY5 source and evidence

GitHub’s recursive tree for the published branch contains 6,672 entries and is not truncated. The full source tree includes the REXX C modules, kernel/shell REXX adapters, and existing REXX tests. Relative to base 5647d5c78168ff3b13aed298cd31f2d4806c52aa, the three published commits are 5e126eb522856be082dc9e52b18f3e42358c9a6e, 713be549be6a66834899af3c6e73fe6da48845ed, and 327824351276515d83a7254bd1ba459e6cb57dd4; their changes are reports and evidence.

Read docs/rexx/REXX_RECOVERY5_SCORECARD.json and docs/rexx/evidence/recovery5/README.md (the evidence index), plus the sanitizer, call-graph, reentrancy, and stack-protection reports. They accurately record:

- kernel/Makefile defaults REXX_INTEGRATION to 0; the shell command returns RC 127 before interpreter entry. No Mainline merge, QAC, guest qualification, or release ISO is claimed.
- The private 1 MiB heap stack has only an after-return low canary and high-water scan: no guard page, remaining-capacity check, or preventive overflow protection. Current same-CPL exception entry writes its frame and saves registers on the interrupted stack before switching; the present page-fault path has no dedicated emergency IST.
- ASan and UBSan each built 36 targets; rx1_runtime passed first, then rx1_cli.exe --help exited 1 with empty stdout/stderr. Replays reproduced it, with no sanitizer diagnostic or source finding. The failure cause remains unclassified.
- Indirect-call records are 44 in RECOVERY4, 37 in the integration report, and 36 in the current REXX_SUPPORT C cross-check. RECOVERY5 identifies 27 source expressions and duplicated compiler graph records, but leaves the seven-record discrepancy and target closure unresolved.
- Callback families are inventoried, but concrete target stacks and callback-induced reentry are not closed. Production reentrant and concurrent execution remain unqualified.

## Preserved refs, bundles, and untracked files

RECOVERY4’s local REXX branch integration/rexx-recovery3 is 6b31764dc12b6bb8cdf38e0d5bd5a6da160409ee, three commits ahead of published integration/rexx-recovery3 at 5647d5c78168ff3b13aed298cd31f2d4806c52aa. The exact ref refs/heads/recovery/preserved-recovery4-local-6b31764 points to the same commit. Its complete ancestry includes bce8ce51983d3d51a082b587b967e785b575186f and ffd9435b9ff399e50061cbab7827504cb54c4c16. The tip tree equals the published base tree; the local ancestry remains preserved.

RECOVERY5 local refs refs/heads/recovery/preserved-recovery5-local-f07f854 = f07f8546d1b4ad0e2c461615534ed3e02901ecd3 and refs/heads/recovery/preserved-recovery5-local-scorecard-0f1049e = 0f1049e3491da07f6be3969776e80b93e6d2b0db are retained. Their trees equal published trees 7f2d8b6537428f410d597bfa6410138ef957fa93 (commit 5e126eb) and 8df5ec09c4a9d217167b31b0f69fc86bf26961f0 (commit 32782435), respectively.

Mainline commit 36b396fcc834a5dd976439c19a4c1f2e9d360776 is now held at refs/recovery/mainline/pre-admission-20261204. The REXX checkpoint refs are preserved in E:/CodexArtifacts/RECOVERY5R1-preservation/rexx-integration-preserved-checkpoints-20261204.bundle (SHA-256 6a7648d17f54b0f7d8c8b09e88d30e5737a88ace6c0d849681796bb084a14ce2); Mainline is preserved in mainline-36b396fcc834a5dd976439c19a4c1f2e9d360776-verified.bundle (SHA-256 4f8d012122af77f9905c02e03e61f0640f93e31d89692279f97025ff450408d0). Git bundle verification reports complete history for both.

All 8,243 untracked paths in the D-drive REXX_SUPPORT checkout remain in place (5,718 under build/rexx and 2,525 under docs/rexx/evidence). Exact path inventory: E:/CodexArtifacts/RECOVERY5R1-preservation/rexx-support-untracked-paths.txt, SHA-256 097a38b0b26d42292e103f9fc912af1d6f0e8ffc264923e7c7f268299afaa47f. An additional clean-tracked E:/dev/guideXOSServer_REXX clone at the same HEAD has 7,130 preserved untracked paths; its inventory is rexx-support-e-drive-untracked-paths.txt, SHA-256 993be3bcc871776b6be4d925743ca57eeef6aef775ea8c9fb073393c6a858d94.

GitHub open-PR search returned no open PRs. The Mainline worktree list shows a clean detached taskbar kernel-build source at 99959f17a709266a32c427d1e02e09e8a94da7ac and a clean SQL recovery worktree; older taskbar paths are marked prunable. No Mainline remote ref was changed.

## RECOVERY6 scope

1. Classify rx1_cli.exe --help exit 1 with an unsanitized control and explicit process startup, argv, stdout/stderr initialization, and output evidence. Do not infer a sanitizer defect from empty logs.
2. Reconcile 44 versus 37/36 by mapping compiler graph records to source expressions and identifying duplicated contexts; preserve raw .ci/.su inputs.
3. Close concrete callback targets and stack paths. Define and enforce a pre-entry policy that rejects unsupported nested or concurrent callback-driven interpreter reentry.
4. Design the smallest safe kernel stack-protection boundary. Account for same-CPL exception-frame writes before stack switching, emergency exception handling, page alignment, and current paging contracts. Keep shared interrupt, paging, TSS, scheduler, and Mainline code out of scope.

Keep REXX_INTEGRATION=0 and shell RC 127. Do not broaden REXX language behavior, enable the shell, run QAC, or build a release ISO.