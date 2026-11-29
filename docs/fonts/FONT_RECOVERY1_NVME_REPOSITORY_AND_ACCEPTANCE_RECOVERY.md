# FONT_RECOVERY1 — NVMe Repository and Acceptance Recovery

Recovery date: 2026-11-29

**Recovery classification: `FONT_SUPPORT_RECOVERY_PARTIAL`.** The E: checkout is a clean, integrity-checked copy of the current GitHub `FONT_SUPPORT` branch. The Retry4 production candidate and acceptance evidence survive, and all focused host and typography suites passed again. The artifact closeout reports a later documentation-only commit (`e2ec18ef…`), but its Git object and tree are absent from the surviving checkouts and GitHub. This report preserves the Retry4 result from its structured outcome artifact; it does not recreate the missing commit or claim exact recovery of its full document diff.

**Retry5 status:** the recovered source, candidate, and safety gates are sufficient to continue the remaining guest checks. Recovery remains partial because the reported documentation commit is not in the recovered history. Keep `TTF_MINIMUM_SETTINGS_SIZE_ACCEPTANCE_OPEN` open.

## 1. Recovered checkout

- Checkout: `E:\dev\guideXOSServer_FONT_SUPPORT`
- Branch: `FONT_SUPPORT`
- HEAD at recovery start: `341a4baa30d253509fb07efb56e752e77854ea54` (`codex: qualify bounded fonts guest retry`, 2026-11-21 18:50:41 UTC)
- Remote: `origin` → `git@github.com:guideX/guideXOS-Server.git`
- GitHub `FONT_SUPPORT` branch HEAD, read through the GitHub repository API: `341a4baa30d253509fb07efb56e752e77854ea54`
- Local versus `origin/FONT_SUPPORT`: `0 0` commits ahead/behind at recovery start.
- Worktree at recovery start: clean.
- `git fsck --full --no-progress`: exit 0, no integrity errors reported.
- The `FONT_SUPPORT` reflog contains the checkout clone entry; no earlier local branch movement is recorded.

The D: checkout path `D:\dev\guideXOSServer_FONT_SUPPORT` is absent. D: currently contains boot/media files at its root, not a Font Support repository. The recovered checkout above is the only named E: Font Support checkout. The sibling `E:\dev\guideXOSServer` is a separate `main` checkout (`main...origin/main [ahead 1]`); it was not used or modified. The top-level E: Server workstream checkouts and the shallow named backup indexes contained no copy of the reported `e2ec18ef…` commit. No broad scan of archival storage was performed.

## 2. Git history and remote coverage

| Historical reference | Recovery finding |
|---|---|
| `198764d19fc5d5b130d0afd9503413a4f9887aa7` — bounded acceptance runner integration | Commit object present in the recovered history. |
| `05fdcc925b9cc39ec467186e28586356edfa8ea7` — FONT15R4R6R1 host hardening closeout | Commit object present in the recovered history. |
| `341a4baa30d253509fb07efb56e752e77854ea54` — bounded guest retry qualification | Present locally and at the current GitHub `FONT_SUPPORT` tip. |
| `e2ec18efd9153979665f188a33123dbea0d32465` — Retry4 report commit, as recorded in an artifact | **Not found as a local commit object or on GitHub.** GitHub returned “No commit found”; it is not reachable from the recovered branch. |

`retry4\guest\git-closeout.json` records `e2ec18ef…` as the clean-worktree commit after `341a4baa…`, with subject `docs(fonts): record FONT15R4R6R2 retry4 results` and only `docs/fonts/FONT15R4R6R2_BOUNDED_QAC_AND_MINIMUM_SIZE_ACCEPTANCE.md` in its file list. The commit object/tree and full 46-insertion/10-deletion document change are not present in the recovered checkout, the sibling `main` clone, the checked Server workstream clones, or the remote branch. Treat the hash as an **artifact-reported, unverified commit**, not as recovered Git history. The Retry4 structured outcome and evidence remain available separately, as described below.

No reset, clean, stash, prune, garbage collection, rebase, merge, fetch, or history rewrite was performed. No remote branch was changed. No push was made because the artifact-reported `e2ec18ef…` commit leaves the intended local history gap unresolved; this recovery documentation remains local-only pending safe reconciliation.

## 3. Recovered source inventory

The required acceptance sources and tests are present:

- Runner: `tools/fonts/font15r4r6r2_acceptance.py`
- Runner tests: `tests/test_font15r4r6r2_acceptance_runner.py`
- QMP safety tests: `tests/test_font15r2r1_qmp_safety.py`
- Pointer settling and QAC admission helpers under `out/font15r1-validation/guest/`, including `font15r1_qmp.py`
- Reports for `FONT15R4R6R2`, `FONT15R4R6R1`, `FONT15R4R6`, and `FONT15R4R5R1`
- Earlier FONT6, FONT10, FONT11, and FONT14 implementation and qualification documentation

The production implementation inventory is intact: TrueType loading/rasterization and glyph cache sources under `kernel/core/`, system-font selection and bitmap fallback sources, Settings font layout and presentation sources, and the Fonts layout tests. Roboto v2.138 faces, the approved-font manifest, license, and notice are present under `assets/Fonts/Roboto-v2.138-package/`; legacy Roboto resources and `assets/Fonts/roboto/OFL.txt` also remain. No production font, Settings, compositor, PS/2, or pointer behavior was changed during recovery.

## 4. Surviving Retry4 result and artifacts

Retry4 is the latest surviving acceptance checkpoint. No `retry5` artifact directory or completed Retry5 result was found.

The structured outcome is `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT15R4R6R2\retry4\guest\acceptance-outcome.json`. It records `GUEST_MINIMUM_CONTROLS_INCOMPLETE` and keeps `TTF_MINIMUM_SETTINGS_SIZE_ACCEPTANCE_OPEN`.

Retry4 evidence records:

- Production AMD64 guest boot and desktop readiness.
- Fonts view at 560×360 outer / 560×336 client geometry with all named controls visible and no observed overlap.
- Roboto Regular selection at minimum size.
- Font size 16→17→16 px.
- Preview wheel-down movement; lower-bound behavior was only partly observed. Wheel-up was sent but produced no visible change from the preceding lower-state frame.
- Back target `(356,174)`. After one movement and eight fresh observations, the cursor was at `(415,340)`; the movement remained partial, so the click was blocked and no click was sent.
- Apply, Cancel, explicit bitmap fallback, Restore Defaults, and final stability were not exercised.

The Retry4 artifact directory remains in place with 83 screenshots, serial output, QMP transcript, runner events, QAC snapshots, launch plan, acceptance outcome, and candidate copies. Its candidate verification reports 24 expected/actual files and zero missing, extra, or changed entries both before and after the guest run. I independently hashed all 24 entries in the authoritative Retry4 preflight manifest; all matched. The kernel SHA-256 is `f53974791a47aa491c3091df8e576e2107ff6dd39cdeaf269355972717bdcc04`; bootloader SHA-256 is `598552e5a5c154365667737d81336f54325b35d3206a235c3594ddb0522cf5d0`; OVMF SHA-256 is `2df617a6fd1bae41ec7c0e3bceca96c928a5a88d8dc198468d34733393ab2792`.

The candidate records production source HEAD `ec221271e1d0c2f918202c56ba899b497cb172ae`; the Retry4 execution HEAD is `5d4449e92e1e895cca1d60535a3857340af3f156`. Both commit objects are present and ancestors of `341a4baa…`. The Retry4 preflight recorded an empty production-source delta from that candidate. The separate `FONT15R4R6` evidence and committed reports retain the prior 561×361 boundary and delivered 480×300 minimum-clamp observations; Retry4 did not repeat those geometry checks.

Retry4's own QAC reservation was recorded as released, its child exit verified, and its planned endpoints closed. A separate managed guest was present at the final Retry4 census and was left untouched. **No current QAC census or QEMU launch was performed during this recovery.**

## 5. Newly executed qualification

The recovered source passed the documented focused host gate:

```text
python -B -m unittest tests.test_font15r2r1_qmp_safety tests.test_font15r1_pointer_settling tests.test_font15r1_qac_admission tests.test_font15r4r6r2_acceptance_runner -v
```

Result: **119 passed, 0 failed, 0 skipped**. A second clean run was captured at `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT_RECOVERY1\host-tests\font15_host-recovery1.log`.

The prior typography suites were rebuilt with MinGW g++ 15.2.0 and passed:

| Suite | Result | Recovery log |
|---|---:|---|
| FONT6 system-font selection | 420/420 | `host-tests\font6-recovery1.log` |
| FONT10 shell typography | 88/88 | `host-tests\font10-recovery1.log` |
| FONT11 cache workload | 48/48 | `host-tests\font11-recovery1.log` |
| FONT14 Settings layout/package typography | 496/496 | `host-tests\font14-recovery1.log` |
| **Total** | **1,052/1,052** | |

All new test logs and test executables are under `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT_RECOVERY1\host-tests\`. Python 3.12.10 and g++ 15.2.0 were available. No full production build was required or run because the preserved Retry4 candidate is verified and the production source delta is empty. No QAC reservation was requested and no QEMU guest was launched.

## 6. Recovery changes and remaining gaps

- Repository checkout and existing Retry4 artifacts were preserved in place.
- Added this recovery report and created a new `FONT_RECOVERY1` test-evidence folder; no source code or prior artifacts were overwritten.
- The full original `e2ec18ef…` commit/tree and exact acceptance-report diff remain unrecovered. The surviving JSON captures the Retry4 result, but it is not a substitute for that commit object.
- No Retry5 guest result exists. Do not claim Retry5 ran or that the open acceptance gate passed.

## 7. Resume decision

**Outcome: `FONT_SUPPORT_RECOVERY_PARTIAL`.** The `341a4baa…` repository baseline is trustworthy and matches the GitHub branch. Required source and tests are present, focused and typography qualification passed, and the production candidate and Retry4 evidence are verified. Exact recovery of the artifact-reported documentation commit remains unresolved.

Retry5 can continue from this checkout without rebuilding or restarting earlier Font Support phases. The remaining acceptance work is preview scrolling at both bounds, Back/navigation, Apply, Cancel, explicit bitmap fallback, Restore Defaults, and final minimum-size hit-testing/stability. Preserve the already observed 560×360/560×336, 561×361, 480×300 clamp, Roboto Regular, and 16→17→16 evidence. Keep the fail-closed pointer behavior; do not infer a cause for Retry4's partial movement.

Next action: prepare a fresh Retry5 candidate copy and isolated endpoint plan from the verified candidate, then—when the guest run is genuinely ready—use the documented runner entry point:

```text
python -B tools/fonts/font15r4r6r2_acceptance.py <fresh-retry5-plan.json>
```

Perform the live QAC census and exact exclusive admission at that later guest-run stage. Do not reuse Retry4 endpoints or touch another managed guest. The existing acceptance report on the recovered branch ends at Retry3; use this recovery report and the Retry4 outcome JSON as the latest surviving checkpoint until a reviewed follow-up reconciles that historical report.

Initial recovery report commit SHA: `27746ef202fabe4e319d2f156a9115f96d681046` (the commit that created this report; this hash was recorded in a follow-up documentation commit).
