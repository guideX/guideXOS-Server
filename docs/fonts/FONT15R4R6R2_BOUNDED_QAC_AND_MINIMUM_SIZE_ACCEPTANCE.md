# FONT15R4R6R2 — Bounded QAC and Minimum-Size Fonts Acceptance

**Current outcome: `TTF_MINIMUM_SETTINGS_SIZE_ACCEPTED`.** See the Retry6 continuation below for guest evidence and cleanup.

**Historical status before Retry6 continuation: `FONT15R4R6R2_QAC_UNAVAILABLE`.** That retry passed Gate 1 (119/119 host tests) and verified the production candidate (24/24 files), but its single bounded QAC request remained queued and was canceled and reconciled by exact ID. No guest was launched in that retry. A prior retry did boot the candidate and reach Settings → Personalization → Fonts, but did not reach the required 560×360 geometry or exercise the minimum-size controls. Broader v0.3 release gates remain open.

## Historical baseline attempt — `FONT15R4R6R2_QAC_UNAVAILABLE`

**Outcome: `FONT15R4R6R2_QAC_UNAVAILABLE`.** Gate 1 passed. The bounded QAC request remained queued behind another managed guest through the 180-second admission window, then was cancelled and reconciled by its exact request ID. No guest was launched, and no minimum-size Fonts controls were exercised. The `TTF_MINIMUM_SETTINGS_SIZE_ACCEPTANCE_OPEN` gate remains open.

## 1. Repository state and scope

- Checkout: `D:\dev\guideXOSServer_FONT_SUPPORT`
- Branch: `FONT_SUPPORT`
- HEAD at task start: `05fdcc925b9cc39ec467186e28586356edfa8ea7`
- Initial working tree: clean; no staged, unstaged, or untracked changes.
- Implementation commit: `198764d19fc5d5b130d0afd9503413a4f9887aa7`
- Production kernel, PS/2, desktop input, compositor, Settings, and TrueType sources were not changed. The production-source delta from the accepted candidate revision is empty; no full OS rebuild was needed.

The historical R6 and R6R1 artifact directories were preserved. The R2 candidate, runner records, and QAC snapshots are under `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT15R4R6R2`.

## 2. Gate 1 — Host acceptance runner

### Bounded QAC admission integration

`tools/fonts/font15r4r6r2_acceptance.py` is the R2 guest acceptance entry point. It starts one QAC `run --project guideXOSServer --mode acceptance -- <QEMU> <arguments>` process, writes the long-lived process output to files, discovers the reservation ID by matching the QAC run owner PID, and delegates the sole admission decision to `wait_for_owned_admission` in `out/font15r1-validation/guest/font15r1_qac_admission.py`.

The entry point has no direct or unmanaged QEMU launch fallback. A request must have an exact reservation ID, matching owner PID, verified owner, and a fresh, non-degraded `Running` child before guest input is authorized. Queued state never authorizes a guest. The controller uses the original monotonic deadline, bounds coordinator calls and polling, cancels only the exact request, and reconciles cancellation against authoritative QAC state. Late or ambiguous ownership blocks input and requires reconciliation. Reservation snapshots now preserve QAC request/grant timestamps, owner and child start times, and child executable identity.

The R6 PowerShell wrapper remains a preserved historical artifact outside the repository. As documented by R1, it could block reading the long-lived QAC run output before deadline cancellation and reconciliation. R2 neither calls nor falls back to that wrapper; its QAC command is launched with file-backed output and its request lifecycle is handled by the bounded controller. Deterministic runner tests exercise QAC launch construction, owner-specific request discovery, late responses, cancellation races, exact-request cleanup, and failure-closed behavior.

### Pointer-settling integration

The R2 interactive path obtains a fresh initial framebuffer and cursor measurement, verifies QMP ownership, then invokes the qualified `settle_pointer` helper. It permits one click or wheel action only when fresh observations place the cursor inside the requested hit region before the deadline. Partial, ambiguous, stale, overshot, timed-out, or disconnected states block the action; failed input is not retried. Session input also requires a currently authorized QAC admission.

The integration tests exercise the runner's click authorization and wheel path, including a settled click, partial and ambiguous movement, delayed completion, loss of QMP ownership, deadline expiry, and prevention of duplicate clicks. Cleanup tests verify QAC release and closed endpoints, and ensure a foreign process reusing an endpoint is not touched.

### Host regression results

Command executed after the final implementation changes:

```text
python -B -m unittest tests.test_font15r2r1_qmp_safety tests.test_font15r1_pointer_settling tests.test_font15r1_qac_admission tests.test_font15r4r6r2_acceptance_runner -v
```

| Suite | Result |
|---|---:|
| Existing QMP safety | 46/46 |
| R1 pointer settling | 18/18 |
| R1 QAC admission | 15/15 |
| R2 runner integration | 31/31 |
| **Total** | **110/110** |

The first three suites reproduce the R1 baseline of 79/79. All 31 new runner integration tests passed. No test was skipped to hide a failure.

Later guest attempts exposed two host-runner gaps. The QMP endpoint verifier now waits, within its existing bound, for an empty listener table to populate while still rejecting a nonempty table owned by another PID. The R2 session now has a bounded `drag_control` path that requires a fresh settled cursor at the resize grip, sends one QMP drag, and uses only fresh read-only observations to confirm the destination. The full documented host suite passed **119/119**, with focused QMP/R2 runner suites at **86/86** and focused drag tests at **7/7**. The final full-suite log is under `retry3\host-tests\full-gate-119-tests-after-fixture-bound.txt`. The silent QMP fixture's timeout was increased from 200 ms to 1 second after a full-suite scheduling flake; the test still asserts timeout and transport closure. No production OS code changed.

## 3. Gate 2A — Production candidate prepared

The candidate was copied from the previously qualified R6 production candidate, not from the instrumented diagnostic kernel:

- Candidate root: `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT15R4R6R2\candidate\candidate`
- Source candidate: `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT15R4R6\run1\candidate\candidate`
- Candidate production-source HEAD: `ec221271e1d0c2f918202c56ba899b497cb172ae`
- Source execution HEAD: `5d4449e92e1e895cca1d60535a3857340af3f156`
- Candidate manifest: 24 files; all 24 hashes matched the source candidate with no missing, extra, or changed files.
- Kernel SHA-256: `f53974791a47aa491c3091df8e576e2107ff6dd39cdeaf269355972717bdcc04`
- Bootloader SHA-256: `598552e5a5c154365667737d81336f54325b35d3206a235c3594ddb0522cf5d0`
- OVMF SHA-256: `2df617a6fd1bae41ec7c0e3bceca96c928a5a88d8dc198468d34733393ab2792` (read-only pflash)
- QEMU: version 11.0.0; SHA-256 `a930e028f93d0fa47e4d58bdad2432f7466dc2b6af0ae376f77ef7a298ffdd02`
- QAC CLI SHA-256: `268dfe0a8a315aa2912c67665df77061f51609b65a94a0596024c12b114800f0`
- Networking disabled; candidate ESP used as a disposable writable copy; initial framebuffer configured to 1280×800.
- Planned QMP endpoint: `127.0.0.1:62897`; planned display endpoint: `127.0.0.1:35697` (TCP 41597).

The launch plan and full file manifest are preserved as `guest\qemu-launch-plan-font15r4r6r2.json` and `guest\candidate-preflight-font15r4r6r2.json` in the R2 artifact directory.

## 4. Gate 2B — QAC unavailable; no guest interaction

The initial QAC preflight was online and idle. Before the R2 request was granted, another managed acceptance guest occupied the coordinator. The R2 runner made one request and did not enqueue replacement requests:

- R2 reservation: `9ea2001777534e4db9e616e5b651cc1c`
- R2 owner: `LEON2_RDT\guideX`, QAC run PID 2292; owner start `2026-11-21T16:03:12.1017734Z`
- QAC `requestedAtUtc`: `2026-11-21T16:03:12.2252294Z`
- Configured admission window: 180 seconds.
- The request remained `Waiting` through the 180-second window. Deadline cancellation and authoritative reconciliation completed at approximately `2026-11-21T16:06:12.527Z`, 180.43 seconds after runner start; the final cancellation/reconciliation work returned about 0.43 seconds after the configured deadline.
- Final exact-ID inspection: `Cancelled`, reason `Cancelled by client`, no `grantedAtUtc`, no child PID, and no child executable identity. Guest input authorization was false.

At final census, the other reservation remained `Running`: reservation `0e67363c4453403ea844834b0c0b176b`, owner PID 21756, QEMU child PID 18436. R2 did not issue reservation-specific inspect/cancel calls, shutdown, or input against it. QAC reported one managed session, zero queued reservations after R2 cancellation, and the R2 QAC owner process had exited.

R2's planned QMP and display ports had no listeners after cleanup (ports 62897 and 41597). Since no R2 child was admitted, the authentic candidate did not boot. There are no R2 guest serial, QMP interaction, framebuffer, cursor-settling, or Fonts-control observations to report. The historical R6 geometry and Roboto results remain preserved evidence; they are not counted as R2 minimum-size interaction acceptance.

## 5. Acceptance status

| Acceptance area | R2 result |
|---|---|
| Bounded QAC integration and runner tests | Passed, 110/110 host tests |
| Exclusive QAC ownership | Not obtained within the configured window; exact request cancelled and reconciled |
| Authentic AMD64 boot and guest pointer preflight | Not run |
| Fonts at 560×360 / 560×336 client area | Not exercised in R2 |
| Roboto render and family selection | Not exercised in R2 |
| Font-size controls and preview scrolling | Not exercised in R2 |
| Back/navigation, Apply, Cancel, bitmap fallback, Restore Defaults | Not exercised in R2 |
| Guest-side hit-testing and final stability check | Not exercised in R2 |
| R2 QAC owner and endpoints | Owner exited; both planned endpoints have no listeners; other managed guest left running |

`TTF_MINIMUM_SETTINGS_SIZE_ACCEPTANCE_OPEN` remains open. R2 confirms no production defect; it also does not qualify the remaining minimum-size guest interactions. Resume those interactions only after a future bounded request obtains exclusive QAC ownership.

## 6. Preserved evidence and changed files

R2 host and coordinator evidence is retained under `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT15R4R6R2\guest`, including the launch plan, candidate manifest, host gate results, runner JSONL events, QAC stdout/stderr, prelaunch and final QAC status/list/queue snapshots, exact-ID terminal inspection, process cleanup census, and endpoint census. No R6 or R6R1 evidence was overwritten.

Implementation commit `198764d19fc5d5b130d0afd9503413a4f9887aa7` contains the reviewed runner, controller/QMP support, and tests. This report is committed separately. Changed repository paths:

- `tools/fonts/font15r4r6r2_acceptance.py`
- `out/font15r1-validation/guest/font15r1_qac_admission.py`
- `out/font15r1-validation/guest/font15r1_qmp.py`
- `tests/test_font15r1_qac_admission.py`
- `tests/test_font15r4r6r2_acceptance_runner.py`
- `docs/fonts/FONT15R4R6R2_BOUNDED_QAC_AND_MINIMUM_SIZE_ACCEPTANCE.md`

## Gate 2 Retry 1 — Production Guest Acceptance

### Attempt and repository preservation

- Attempt: `retry1`, started `2026-11-21 17:19:12 UTC` (`09:19:12 PST`); report closeout followed at `2026-11-21 17:21 UTC`.
- Checkout: `D:\dev\guideXOSServer_FONT_SUPPORT`, branch `FONT_SUPPORT`, starting HEAD `28cd2f3b0cfa138d9e557871208a1838a0126781`.
- The checkout was clean before execution. The mandatory host suites were run with `python -B`, and the checkout remained clean before this report update. No reset, stash, branch switch, worktree, fetch, pull, or push was used.
- The report is the only intended repository change for this retry. Guest, candidate, and test artifacts are isolated under `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT15R4R6R2\retry1`; previous R2 evidence was not overwritten.

### Gate 1 — Host qualification

The documented suites were rerun and passed **110/110**: QMP safety 46/46, pointer settling 18/18, QAC admission 15/15, and R2 runner integration 31/31. The captured output is `host-tests\font15r4r6r2-gate1-110-tests.txt`. No host-runner or production changes were made. Historical typography suites FONT6/FONT10/FONT11/FONT14 (1,052/1,052 combined) are referenced from prior qualification and were not rerun for this retry.

### Production candidate

- Candidate source identity: production-source HEAD `ec221271e1d0c2f918202c56ba899b497cb172ae`; source execution HEAD `5d4449e92e1e895cca1d60535a3857340af3f156`.
- The retry used a separate writable candidate copy at `retry1\candidate\candidate`; read-only OVMF and the qualified AMD64 production kernel remained the previously verified artifacts.
- The prelaunch manifest contained 24 files. All 24 matched with no missing, extra, or changed files. The post-run manifest also contained 24 files with no changes. Kernel SHA-256: `f53974791a47aa491c3091df8e576e2107ff6dd39cdeaf269355972717bdcc04`; bootloader SHA-256: `598552e5a5c154365667737d81336f54325b35d3206a235c3594ddb0522cf5d0`; OVMF SHA-256: `2df617a6fd1bae41ec7c0e3bceca96c928a5a88d8dc198468d34733393ab2792`.
- QEMU was `11.0.0`, SHA-256 `a930e028f93d0fa47e4d58bdad2432f7466dc2b6af0ae376f77ef7a298ffdd02`. QAC CLI SHA-256: `268dfe0a8a315aa2912c67665df77061f51609b65a94a0596024c12b114800f0`.
- The six tracked Roboto package files present in the current checkout after the candidate source revision were compared byte-for-byte with the candidate ESP copies; all six matched. No kernel, Settings, PS/2, compositor, or window-management source change was found, so no OS rebuild was made.
- The candidate ESP was the disposable writable medium; networking was disabled. Planned endpoints were QMP `127.0.0.1:62897` and VNC `127.0.0.1:35697` (TCP 41597).

### QAC admission, launch, and first blocker

The final pre-admission census at `2026-11-21T17:19:00.1695592Z` showed the coordinator online with zero QEMU processes, zero managed sessions, zero queued or blocked requests, and no listeners on either planned port. One bounded 180-second admission attempt was submitted through the qualified R2 runner.

- Reservation `63dbd3db57034956877c4c569ddbfb1c` was granted immediately at `2026-11-21T17:19:12.4382476Z` to verified owner PID 28616 (`LEON2_RDT\guideX`). The authorized direct child was PID 22608, `C:\Program Files\qemu\qemu-system-x86_64.exe`, started at `2026-11-21T17:19:12.5568776Z`.
- The runner failed closed while constructing its QMP session: at `2026-11-21T17:19:12.841700Z`, no listener was present on port 62897 for the expected child PID 22608. The exact error is preserved in `qmp-transcript.jsonl` and `runner-start-outcome.json`. No guest input was authorized.
- The QAC child exited after a reported eight-second lifetime; the serial log is empty (0 bytes), and no screenshots were captured. The runner's QMP connection attempt found no listener; the endpoint was closed in the final census. The desktop, framebuffer, pointer, and kernel-loaded state therefore are **not confirmed**. Do not count this as a successful guest boot.

### Guest acceptance results

No pointer movement or click was sent. No screenshot or cursor measurement was obtained, so no minimum-size geometry, Roboto rendering, family selection, font-size change, preview scrolling, Back, Apply, Cancel, bitmap fallback, Restore Defaults, or final stability result is claimed. The previous minimum-size geometry and Roboto evidence remains historical evidence only and was not repeated or promoted by this retry.

| Requirement | Retry result |
|---|---|
| Authentic kernel and desktop boot | Unconfirmed; QMP endpoint unavailable, serial log empty |
| 560×360 outer / 560×336 client Fonts view | Not exercised |
| Roboto and family/provider selection | Not exercised |
| Font-size increase/decrease and preview update | Not exercised |
| Preview scrolling and bounds | Not exercised |
| Back/navigation, Apply, and Cancel | Not exercised |
| Explicit bitmap fallback and Restore Defaults | Not exercised |
| Pointer settling and visual hit-test agreement | Not run; no input authorized |

### Cleanup, regressions, and outcome

Exact-ID QAC inspection reported the owned reservation `Released` because the registered child exited; QAC reported the owner exited. The QEMU child PID 22608 was absent at cleanup. The owner PID was later reused by an unrelated process, which was left untouched. Final QAC status showed zero managed or foreign QEMU processes, zero managed sessions, zero queued or blocked requests, and no reservations. Both planned endpoints were closed. No QMP quit or process termination was sent by this retry.

No host-runner or production code changed, so the 110-test Gate 1 result remains the only newly executed regression suite; the 1,052 typography result remains historical. No production defect is established. The exact blocking operation is runner QMP ownership verification immediately after timely admission. The retry outcome is **`GUEST_MINIMUM_CONTROLS_INCOMPLETE`**, not QAC unavailable and not minimum-size acceptance. `TTF_MINIMUM_SETTINGS_SIZE_ACCEPTANCE_OPEN` remains open.

Retry evidence includes the launch plan, candidate preflight and post-run manifests, source-font hash comparison, host test log, QAC pre-admission and final census, runner JSONL events, QAC stdout/stderr, serial log, QMP transcript, endpoint census, and start-failure summary, all under `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT15R4R6R2\retry1\guest` (host tests under `retry1\host-tests`).

### Closeout

- Changed repository file: this report only.
- Commit: documentation-only update on `FONT_SUPPORT`; no source, candidate, or generated artifact was committed.
- Top-level Server release build, PacMan audio-link prerequisite, combined integration, persistence/storage, security, public preview, and publication authorization remain separate open release gates.

## Gate 2 Retry 2 — Production Guest Acceptance

### Candidate, host gate, and admission

- Attempt: `retry2`, started `2026-11-21T17:37:59Z`; checkout branch `FONT_SUPPORT`, HEAD `28cd2f3b0cfa138d9e557871208a1838a0126781`.
- The isolated candidate copy matched all 24 authoritative manifest entries before launch. Kernel, bootloader, OVMF, and QEMU hashes matched the qualified R2 artifacts. The candidate ESP was writable and disposable; networking was disabled.
- The listener-start race fix was qualified before guest execution. The focused QMP/R2 runner suites passed 79/79 and the then-current full host gate passed 112/112. Evidence is under `retry2\host-tests`.
- One bounded QAC request, `8a2fa07ff068496095e01709878281c0`, was granted immediately to verified owner PID 29944. QEMU child PID 30380 was registered to that reservation. QMP and VNC listeners were verified as owned by the child before input was authorized.

### Guest observations and resize blocker

The authentic production guest booted to its desktop. A fresh 1280×800 framebuffer was captured and the cursor was measured at `(640,400)`. Using the R2 settled-input path, the guest navigated through Settings → Personalization → Fonts. The Fonts page showed the existing family/provider list, Roboto choices, size display, preview, and Apply/Cancel/Restore Defaults controls at its default 760×500 outer size. No font setting was changed.

The resize grip was safely selected, but the R2 CLI did not yet provide an in-session drag operation. A second QMP client did not receive a QMP greeting; it sent no guest input. The window therefore was not resized to 560×360, and no minimum-size font controls were tested. Movement timeouts were handled only with read-only screenshots and cursor measurements; no movement or click was blindly repeated.

### Cleanup and result

The guest was shut down through the runner. QAC verified the exact reservation as `Released`, the owner and child exited, and the planned QMP/VNC endpoints were closed. A later unrelated managed guest appeared and was left untouched. Retry2 remains **`GUEST_MINIMUM_CONTROLS_INCOMPLETE`**: it confirms real guest boot and Fonts navigation, but does not close `TTF_MINIMUM_SETTINGS_SIZE_ACCEPTANCE_OPEN`.

Retry2 evidence, including the launch plan, 24-file candidate verification, serial log, screenshots, cursor observations, runner/QMP traces, QAC release inspection, and endpoint census, is under `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT15R4R6R2\retry2`.

## Gate 2 Retry 3 — Bounded QAC admission

### Preparation and preflight

- Attempt: `retry3`, prepared `2026-11-21T18:09Z`, on `FONT_SUPPORT` at HEAD `28cd2f3b0cfa138d9e557871208a1838a0126781`.
- The candidate was copied to an isolated writable directory. All 24 authoritative manifest entries matched before and after the attempt, with no missing, extra, or changed files. The full kernel SHA-256 remained `f53974791a47aa491c3091df8e576e2107ff6dd39cdeaf269355972717bdcc04`.
- Preflight at `2026-11-21T18:10:00Z` found QAC online with one unrelated `guideXOSServer_TASKBAR_IMPROVEMENTS` guest running (reservation `c5a032e9fa47441ea330bed507098f32`, owner PID 30184, QEMU PID 24672), no queued work, and no listeners on retry3's planned ports. That guest was not inspected by reservation ID, canceled, shut down, or otherwise touched.
- The former QAC CLI path in the retry2 plan was no longer present. The plan used the available QAC 2.0.0 CLI at `D:\dev\tmp\qac-r2-stage-20261121\bin\GuideXOS.QAC.Cli\Debug\net10.0-windows\GuideXOS.QAC.Cli.exe`, SHA-256 `ce5438d2a7b7e74a19397a9273828cc81adb0ad9f1ad4f6ab2c9b9af52d875a7`. Its status, list, and queue commands reported the same online QAC coordinator before admission.

### Single bounded request and reconciliation

The qualified R2 runner submitted exactly one 180-second request. Reservation `ec8859b37c2d4b37b20507ae9b75b3aa` was owned by verified QAC run PID 12240 and remained `Waiting` at queue position 1 behind the unrelated managed guest. At the deadline, the controller canceled only that exact ID and reconciled the terminal state as `Cancelled`; no grant time or child PID was recorded, and guest input authorization remained false. The decision completed at `2026-11-21T18:13:14.478Z`, 180.47 seconds after runner start.

Final inspection confirmed the exact reservation `Cancelled`, the attempt owner exited, zero queued requests, and the unrelated taskbar guest still running. Both planned endpoints (QMP `127.0.0.1:62897` and VNC TCP port 41597) had no listeners. QEMU was not launched; retry3 has no serial, QMP guest-interaction, screenshot, or Fonts-control evidence. The post-run candidate check still matched 24/24 files.

Retry3 host-test, candidate, QAC pre-admission/final census, runner event, and QAC stdout/stderr evidence is under `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT15R4R6R2\retry3`. The retry outcome is **`FONT15R4R6R2_QAC_UNAVAILABLE`**. No production defect is established; minimum-size Fonts acceptance remains open. No later QAC request was submitted.

## Consolidated Gate 2 status

| Requirement | Latest evidence |
|---|---|
| Host runner and safety gate | Passed, 119/119; no skipped tests |
| Production candidate | Retry3 pre/post checks match 24/24 files |
| Real production guest boot | Confirmed in retry2 |
| Settings → Personalization → Fonts navigation | Confirmed in retry2 at default geometry |
| Authentic 560×360 / 560×336 client geometry | Not confirmed; retry2 stopped before resize |
| Font-family, size increase/decrease, and preview scroll/bounds | Not tested at minimum geometry |
| Back, Apply, Cancel, explicit bitmap fallback, Restore Defaults | Not tested at minimum geometry |
| Latest QAC attempt | One retry3 request remained queued, then exact-ID canceled and reconciled |
| `TTF_MINIMUM_SETTINGS_SIZE_ACCEPTANCE_OPEN` | Remains open |

The R2 runner now supports the bounded in-session drag needed to attempt the minimum-size resize. Resume only with a future single bounded QAC admission; do not submit replacement reservations during one attempt. Keep bitmap fallback available. Top-level Server release, PacMan audio-link, combined integration, persistence/storage, security, preview, and publication gates remain separate.

The current repository diff is limited to the acceptance runner and QMP safety support, their focused tests, and this report: `tools/fonts/font15r4r6r2_acceptance.py`, `out/font15r1-validation/guest/font15r1_qmp.py`, `tests/test_font15r2r1_qmp_safety.py`, `tests/test_font15r4r6r2_acceptance_runner.py`, and `docs/fonts/FONT15R4R6R2_BOUNDED_QAC_AND_MINIMUM_SIZE_ACCEPTANCE.md`. No production font, Settings, PS/2, compositor, or window-management code changed.

## Post-Recovery Retry5 — Minimum-Size Controls Acceptance

**Outcome: `FONT15R4R6R2_QAC_UNAVAILABLE`.** The recovered checkout, mandatory host gate, candidate, and interaction plan passed preflight. The single bounded QAC request remained queued for its 180-second window, was canceled by exact ID, and reconciled to `Cancelled`. QAC never granted Retry5 ownership, so no Retry5 QEMU child or guest input was authorized. `TTF_MINIMUM_SETTINGS_SIZE_ACCEPTANCE_OPEN` remains open.

| # | Required closeout item | Retry5 record |
|---:|---|---|
| 1 | Outcome | `FONT15R4R6R2_QAC_UNAVAILABLE`; no guest run. |
| 2 | Checkout path | `E:\dev\guideXOSServer_FONT_SUPPORT`. |
| 3 | Branch and HEAD | `FONT_SUPPORT`, `7c89d28d743238cb4ccf287178598da095981e33` at the guest-attempt checkpoint. |
| 4 | Git synchronization | At admission, GitHub `FONT_SUPPORT`, local `origin/FONT_SUPPORT`, and HEAD all matched `7c89d28d…`; the worktree was clean and no commits were ahead. This report closeout adds a documentation-only local change after that checkpoint. It is not pushed because publication was not authorized. Before another guest attempt, synchronize the closeout or obtain the user's explicit decision to continue locally with it protected. |
| 5 | Recovery provenance | Recovery continues from `341a4baa30d253509fb07efb56e752e77854ea54`; commits `27746ef202fabe4e319d2f156a9115f96d681046` and `7c89d28d743238cb4ccf287178598da095981e33` are present on the synchronized branch. The artifact-reported Retry4 commit `e2ec18efd9153979665f188a33123dbea0d32465` remains unrecovered and was not recreated. Retry4 findings below come from its surviving artifacts and [the recovery report](FONT_RECOVERY1_NVME_REPOSITORY_AND_ACCEPTANCE_RECOVERY.md). |
| 6 | Host qualification | Newly executed focused gate: **119 passed, 0 failed, 0 skipped**. Log: `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT15R4R6R2\retry5\host-tests\font15_host_retry5.log`. |
| 7 | Candidate verification | Fresh Retry5 copy matched all **24/24** entries in the recovered authoritative manifest with no missing, extra, or changed files. Production source HEAD: `ec221271e1d0c2f918202c56ba899b497cb172ae`; no changes since it under `kernel`, `Apps`, `guideXOSKernel`, `guideXOSBootLoader`, or `third_party`. Kernel SHA-256 `f53974791a47aa491c3091df8e576e2107ff6dd39cdeaf269355972717bdcc04`; BOOTX64.EFI `598552e5a5c154365667737d81336f54325b35d3206a235c3594ddb0522cf5d0`; OVMF `2df617a6fd1bae41ec7c0e3bceca96c928a5a88d8dc198468d34733393ab2792`. The three Roboto TTF faces match the checkout byte-for-byte. The manifest, license, and notice text normalize identically, but their raw bytes are not identical (the license and notice use different newline encodings; the manifest raw byte count differs by one byte). Candidate itself remains exact to its authoritative 24-file manifest. The manifest contains the production AMD64 kernel and BOOTX64 loader, OVMF, ramdisk, Developer Studio and PacMan resources, and Roboto v2.138 files. The build identity records source HEAD `ec221271e1e0c2f918202c56ba899b497cb172ae`; that unchanged kernel source contains TrueType rendering, bitmap fallback, and the Fonts Settings page. QEMU 11.0.0 SHA-256 `a930e028f93d0fa47e4d58bdad2432f7466dc2b6af0ae376f77ef7a298ffdd02`; Retry5 used the R2-qualified QAC CLI at `E:\dev\QAC\src\GuideXOS.QAC.Cli\bin\Debug\net10.0-windows\GuideXOS.QAC.Cli.exe`, SHA-256 `268dfe0a8a315aa2912c67665df77061f51609b65a94a0596024c12b114800f0`. Networking was disabled, OVMF was read-only, Retry5 used a separate writable candidate copy, and the initial framebuffer plan was 1280×800. No OS rebuild was made. |
| 8 | QAC ownership and admission | QAC 2.0.0 was online. Initial preflight showed reservation `33e47f126c334d3bb41012837d972067` running as child PID 19836 with no queued request. By Retry5 admission, another managed acceptance guest was running as reservation `8123c8b07e474b859352460b8c022d0a` / child PID 29300, with existing request `1d74141cebcd4b83a8091ada8c5cd49a` ahead of Retry5. One request was submitted: `3eea153972594d44a728267bbd1bd84e`, owner `LEON2_RDT\guideX` PID 8568, requested `2026-11-29T17:13:13.9790652Z`. It reached queue position 2. No grant time or Retry5 child PID was recorded. At the 180-second deadline, the runner canceled only this reservation; exact inspection reported `Cancelled`, and reconciliation completed. No reservation-specific inspect, cancel, shutdown, or input was sent for them; only status, list, and queue reads occurred. |
| 9 | Guest boot | Not attempted. The runner reported `guest_input_authorized=false`; Retry5 had no QEMU child, QMP session, serial log, or guest framebuffer. The active managed guest was left alone. |
| 10 | Minimum-size geometry | Not repeated in Retry5. The historical Retry4 observation remains 560×360 outer / 560×336 client, but there is no Retry5 geometry evidence. |
| 11 | Pointer movement observations | No Retry5 pointer input. Retry4's blocked Back navigation is analyzed below; its click was not sent. No input-system defect is inferred. |
| 12 | Preview scrolling | Not exercised in Retry5. Retry4's partial lower-bound observation and wheel-up frame do not establish both bounds or complete scroll acceptance. |
| 13 | Back/navigation | Not exercised in Retry5. Retry4's Back click remained blocked because the cursor did not reach the target. |
| 14 | Apply and Cancel | Not exercised in Retry5. No session or cross-process preference behavior is claimed. |
| 15 | Explicit bitmap fallback | Not exercised in Retry5. Candidate presence of bitmap support is not counted as a guest fallback test. |
| 16 | Restore Defaults | Not exercised in Retry5. The recovered `kernel/core/kernel_apps.cpp` implementation routes this control to built-in Bitmap selection at its fixed 7 px size as a pending edit; Apply is required to commit it. This is implementation-derived expected behavior, not a Retry5 observation. |
| 17 | Final hit-testing | Not exercised in Retry5. No minimum-size control hit test is newly claimed. |
| 18 | Regression results | Retry5 focused gate passed 119/119. Recovery1's separate typography results remain historical: FONT6 420/420, FONT10 88/88, FONT11 48/48, FONT14 496/496 (1,052/1,052 total); they were not repeated because production source and candidate remained unchanged. |
| 19 | QAC cleanup | Exact Retry5 request is `Cancelled`; owner PID 8568 exited; no Retry5 child remained; QMP port 62899 and VNC TCP port 41599 had no listeners. Post-run QAC still showed reservation `8123c8b07e474b859352460b8c022d0a` running as child PID 29300 and request `1d74141cebcd4b83a8091ada8c5cd49a` queued. Both were untouched; the shared QAC environment was not required to be empty. Evidence is under `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT15R4R6R2\retry5\guest`. |
| 20 | Remaining gates | `TTF_MINIMUM_SETTINGS_SIZE_ACCEPTANCE_OPEN` remains open. Retry5 did not demonstrate preview scrolling, Back, Apply, Cancel, explicit bitmap fallback, Restore Defaults, or final hit-testing. The separate v0.3 release gates remain outside this Font Support acceptance. |
| 21 | Changed files and commits | The only repository change for this closeout is this acceptance report. No production source or candidate file was changed. Retry5 plans, logs, manifests, QAC snapshots, and pointer analysis are external evidence under the Retry5 artifact directory. The Retry5 report closeout is a local documentation-only commit; no push was made. |

### Retry4 pointer navigation review (historical evidence)

The recovered runner already contains sufficient per-axis tracing and fresh screenshot observations, so Retry5 made no runner change. Its Back attempt began from a fresh 1280×800 framebuffer with the pointer at `(450,340)`. The Back target was `(356,174)` inside `[313,163,401,187]`.

| Time (PST, 2026-11-21) | Observation |
|---|---|
| 15:45:25.833 ack / 15:45:25.892 capture | Fresh initial screenshot; cursor `(450,340)`. |
| 15:45:25–15:45:27 | QMP IDs 210–212 sent X `−35, −35, −24` (total `−94`); IDs 213–217 sent Y `−35, −35, −35, −35, −26` (total `−166`). All eight QMP responses acknowledged the events. No second movement operation was sent. |
| 15:45:27.541 | Fresh observation 1: `(450,340)`. |
| 15:45:27.800 | Fresh observation 2: `(415,340)`. |
| 15:45:28.042, .301, .658, .792, 15:45:29.049, .293 | Fresh observations 3–8: `(415,340)` on every frame. Cursor detection found 108 matching pixels and zero runner-up pixels. |
| Settle bound | Started at monotonic `167055.468`; deadline `167067.406` (11.938 seconds later). The run finished at `167058.875` (3.407 seconds after start) when the eight-screenshot limit was reached, before the deadline. |
| Final classification | `PARTIAL_DISPLACEMENT_SCREENSHOT_LIMIT`; click authorization false and click not attempted. No further input was sent after the single movement operation. From `(415,340)` the remaining vector to `(356,174)` was `(−59,−166)`: X had visibly advanced 35 of 94 requested pixels, while Y had visibly advanced 0 of 166. The observation was fresh and unambiguous; the cause remains unknown. |

The original Retry4 PPMs and QMP transcript remain unchanged. Retry5's derived review images and compact trace are under `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT15R4R6R2\retry5\guest\retry4-pointer-review` and `retry4-pointer-navigation-analysis.json`.

### Retry5 attempt evidence and resume point

- Candidate plan and 24-file prelaunch verification: `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT15R4R6R2\retry5\guest\qemu-launch-plan-font15r4r6r2-retry5.json` and `candidate-verification-prelaunch.json`.
- Interaction plan: `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT15R4R6R2\retry5\guest\retry5-interaction-plan.md`.
- Runner events, exact reservation inspection, QAC preflight/postflight snapshots, and cleanup census: same Retry5 guest directory.
- Retry5 made no production changes and no guest interaction. Keep the minimum-size acceptance open and resume only after the Git closeout synchronization decision and a new single bounded QAC admission can be made safely.

## Retry6 — Minimum-Size Controls and Pointer Navigation Qualification

**Outcome: `FONT15R4R6R2_QAC_UNAVAILABLE` (deferred before requesting a reservation).** The host gate and candidate verification passed, but a different managed QAC run acquired exclusive ownership immediately before Retry6 admission. Following the shared-QAC stopping rule, Retry6 submitted no request and launched no guest. `TTF_MINIMUM_SETTINGS_SIZE_ACCEPTANCE_OPEN` remains open.

| # | Required closeout item | Retry6 record |
|---:|---|---|
| 1 | Outcome | `FONT15R4R6R2_QAC_UNAVAILABLE`; no Retry6 QAC request, QEMU child, or guest input. |
| 2 | Checkout | `D:\dev\guideXOSServer_FONT_SUPPORT`; branch `FONT_SUPPORT`; pre-change HEAD `a55810d32985a7ba907c94262405816aed0344a4`. |
| 3 | Git synchronization | Before Retry6 changes, `HEAD`, local `origin/FONT_SUPPORT`, and GitHub `FONT_SUPPORT` all matched `a55810d3`. Local ahead/behind was 0/0; GitHub compare reported identical with 0 ahead and 0 behind. No fetch, pull, or push was run. |
| 4 | Worktree preservation | Pre-change staged, unstaged, untracked, and ignored status was clean. `git fsck --full --no-reflogs` passed with exit 0. No other Codex agents were active. Retry4 and Retry5 artifacts were read-only; Retry6 uses a new artifact directory. |
| 5 | Host qualification | Newly executed full FONT15 gate: **122 passed, 0 failed, 0 skipped**. Command: `python -B -m unittest tests.test_font15r2r1_qmp_safety tests.test_font15r1_pointer_settling tests.test_font15r1_qac_admission tests.test_font15r4r6r2_acceptance_runner -v`. Log: `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT15R4R6R2\retry6\host-tests\font15_host_retry6.log`. The prior 119-test baseline was extended with three deterministic settling cases. |
| 6 | Production candidate and hashes | The surviving candidate at `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT15R4R6R2\candidate\candidate` and a separate Retry6 copy both match all **24/24** entries, including full SHA-256 values, in the qualified Retry5 manifest. Full per-file hashes: `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT15R4R6R2\retry6\guest\candidate-copy-verification-prelaunch.json`. Key hashes: kernel.elf `f53974791a47aa491c3091df8e576e2107ff6dd39cdeaf269355972717bdcc04`; BOOTX64.EFI `598552e5a5c154365667737d81336f54325b35d3206a235c3594ddb0522cf5d0`; OVMF.fd `2df617a6fd1bae41ec7c0e3bceca96c928a5a88d8dc198468d34733393ab2792`; Roboto Regular `1078dedd79c55859b102e3ea141d8a74e5fb1f8f28a15d155bf7fc9b5b628346`. The candidate includes the AMD64 BOOTX64 loader and kernel, read-only OVMF pflash, the approved-font manifest and three Roboto faces. Its production source HEAD is `ec221271e1d0c2f918202c56ba899b497cb172ae`, an ancestor of this checkout; no production-source changes exist since it under `kernel`, `Apps`, `guideXOSKernel`, `guideXOSBootLoader`, or `third_party`. Source inspection at that revision confirms TrueType validation/rasterization, Fonts Settings layout/UI, and the built-in bitmap fallback. The launch plan specifies a 1280×800 initial framebuffer, not guest-verified in Retry6. Retry6 prepared only a disposable candidate copy with a writable `fat:rw` ESP. No OS rebuild was needed. |
| 7 | QAC admission | The 13:36 UTC census was clear. The immediate 13:39 UTC prelaunch census found one other managed guest: reservation `310a851d1be644fbac6e0bc855f1bf29`, state Running, owner PID 16324 verified, child PID 4892, project `guideXOSServer`. Queue and blocked counts were 0. This was not a Retry6 reservation. Retry6 did not enter a queue or cancel, inspect, stop, or send input to that run. Census evidence: `qac-immediate-prelaunch-snapshot.json`. |
| 8 | Guest boot | Not attempted. No Retry6 QEMU child, serial log, QMP session, or framebuffer was created. |
| 9 | Minimum-size geometry | Not remeasured in Retry6. Earlier Retry4 evidence remains 560×360 outer / 560×336 client; the Retry6 Fonts page was not opened. |
| 10 | Pointer settling | Retry4's blocked Back move is reconstructed below. The Retry6 host runner now defaults to 32 fresh observations, the helper's existing hard ceiling. One relative movement is still sent once; settling then uses read-only screenshots. The absolute monotonic deadline, ownership checks, fresh-screenshot checks, per-axis validation, fail-closed click authorization, and no-retry behavior are unchanged. This host adjustment was not exercised against a guest in Retry6. |
| 11 | Screenshot budget | Retry4 exhausted 8/8 screenshots after 3.407 seconds of a 11.938-second monotonic window, leaving 8.531 seconds before deadline. The budget ended while the pointer remained short of target. The adjusted 32-frame limit remains bounded by the caller-supplied absolute deadline; the deadline itself was not extended. |
| 12 | Preview scrolling | Not exercised in Retry6. Retry4's lower-bound observations and one wheel-up frame remain partial evidence; both bounds, overscroll, clipping, and post-size-change scroll validity remain open. |
| 13 | Back/navigation | Not exercised in Retry6. Retry4 measured partial movement toward Back and blocked the click; no page transition was observed. |
| 14 | Apply and Cancel | Not exercised in Retry6. No pending or committed preference state was changed. |
| 15 | Explicit bitmap fallback | Not exercised in Retry6. Candidate presence is not counted as fallback acceptance. |
| 16 | Restore Defaults | Not exercised in Retry6. Source inspection still indicates that Restore Defaults selects the built-in Bitmap provider at fixed 7 px as a pending edit; this is not guest evidence. |
| 17 | Final hit-testing | No Retry6 controls were hit-tested. The matrix below preserves the last available historical results and marks each Retry6 result separately. |
| 18 | QAC cleanup | Retry6 created no reservation, owner, child, or endpoint, so there was nothing to cancel or release. The final status/list/queue census still showed only the other run, no queued or blocked requests, and no Retry6 request. Its listener was 127.0.0.1:65032 (PID 4892); planned Retry6 QMP 62899 and VNC TCP 41599 had no listeners. Evidence: `qac-final-census.json` and `qac-foreign-endpoint-ownership-census.json`. The other guest was left untouched. |
| 19 | Remaining gates | Keep `TTF_MINIMUM_SETTINGS_SIZE_ACCEPTANCE_OPEN` open. Preview bounds, Back, Apply, Cancel, explicit bitmap fallback, Restore Defaults, and minimum-size hit-testing are not accepted. The Server v0.3 build, PacMan audio-link prerequisite, combined integration, user-data persistence, security qualification, and publication authorization remain separate open gates. |
| 20 | Changed files and commit | Intentional source changes are limited to `tools/fonts/font15r4r6r2_acceptance.py`, `tests/test_font15r1_pointer_settling.py`, and `tests/test_font15r4r6r2_acceptance_runner.py`; this report is the fourth change. No production font, Settings, PS/2, compositor, or window-management code changed. The four explicit paths are closed out in one local commit; no push is made. |

### Retry4 pointer-navigation reconstruction

The Back attempt began from a fresh 1280×800 screenshot with an unambiguous cursor at `(450,340)`: 108 matching pixels and zero runner-up pixels. Back's target was `(356,174)`, inside `[313,163,401,187]`. The initial screenshot request was 2026-11-21 23:45:25.822904 UTC, QMP acknowledged at 25.833902, and the artifact was verified fresh at 25.892903.

The runner sent one logical move. QMP acknowledged each separate relative event in this exact order:

| QMP ID | Axis and delta | Request UTC | Acknowledgment UTC |
|---:|---|---|---|
| 210 | X −35 | 23:45:25.898904 | 23:45:25.900904 |
| 211 | X −35 | 23:45:26.101470 | 23:45:26.103475 |
| 212 | X −24 | 23:45:26.303990 | 23:45:26.305998 |
| 213 | Y −35 | 23:45:26.507516 | 23:45:26.509516 |
| 214 | Y −35 | 23:45:26.710761 | 23:45:26.712767 |
| 215 | Y −35 | 23:45:26.914287 | 23:45:26.916286 |
| 216 | Y −35 | 23:45:27.117881 | 23:45:27.119880 |
| 217 | Y −26 | 23:45:27.321398 | 23:45:27.322398 |

Each settling screenshot was fresh and unambiguous:

| Frame | QMP request UTC | QMP acknowledgment UTC | Artifact verified UTC | Cursor |
|---:|---|---|---|---|
| 1 | 23:45:27.524702 | 23:45:27.536700 | 23:45:27.541700 | (450,340) |
| 2 | 23:45:27.783215 | 23:45:27.794214 | 23:45:27.800215 | (415,340) |
| 3 | 23:45:28.026801 | 23:45:28.037800 | 23:45:28.042800 | (415,340) |
| 4 | 23:45:28.283950 | 23:45:28.294954 | 23:45:28.300954 | (415,340) |
| 5 | 23:45:28.527472 | 23:45:28.538472 | 23:45:28.658474 | (415,340) |
| 6 | 23:45:28.774981 | 23:45:28.785981 | 23:45:28.792980 | (415,340) |
| 7 | 23:45:29.032565 | 23:45:29.044570 | 23:45:29.049569 | (415,340) |
| 8 | 23:45:29.276085 | 23:45:29.288108 | 23:45:29.293090 | (415,340) |

From `(450,340)`, the requested displacement was `(−94,−166)`. The screenshot trace showed `(−35,0)`: 35/94 pixels on X and 0/166 on Y, leaving `(−59,−166)`. The observation sequence lasted 1.766 seconds from its first screenshot request to its last verified artifact; the whole settle operation lasted 3.407 seconds from monotonic start 167055.468 to finish 167058.875. Its deadline was 167067.406, so the screenshot cap stopped observation 8.531 seconds early. Every frame reported 108 cursor pixels and zero runner-up pixels. No stale or ambiguous cursor measurement was indicated.

The blocked result had `click_authorized=false`, `click_attempted=false`, and no input result. No click or corrective movement followed. The preceding drag and wheel actions had acknowledged button releases, so there was no unresolved held button or drag state. The evidence shows incomplete observed movement, not a confirmed production input defect. The earlier instrumented diagnostic guest's decoded packets and eventual full movement in a different run remain separate evidence; the intermittent behavior is still unexplained.

### Minimum-size hit-testing matrix

Retry6 itself did not reach the guest. The historical column records prior Retry4 evidence only; it does not substitute for Retry6 acceptance.

| Control | Historical target rectangle | Settled pointer | Authorized input and observed state | Latest status |
|---|---|---|---|---|
| Back | [313,163,401,187] | Last observed (415,340); target (356,174) not reached | Click blocked; no page transition | PARTIAL (Retry4); NOT TESTED (Retry6) |
| Roboto Regular family row | [470,253,619,269] | (525,260) | One click; Roboto Regular selection was observed | PASS (Retry4); NOT TESTED (Retry6) |
| Font size increase | [396,288,420,310] | (407,300) | One click; 16→17 px was observed | PASS (Retry4); NOT TESTED (Retry6) |
| Font size decrease | [366,288,390,310] | (377,300) | One click; 17→16 px was observed | PASS (Retry4); NOT TESTED (Retry6) |
| Preview wheel down | [313,324,619,357] | (450,340) | Wheel-down released; partial lower-bound movement only | PARTIAL (Retry4); NOT TESTED (Retry6) |
| Preview wheel up | [313,324,619,357] | (450,340) | Wheel-up released; one frame only | PARTIAL (Retry4); NOT TESTED (Retry6) |
| Apply | Historical guide [314,378,374,400] | — | No input; no preference state observed | NOT TESTED |
| Cancel | Historical guide [380,378,440,400] | — | No input; no preference state observed | NOT TESTED |
| Built-in Bitmap fallback | No Retry6 rectangle measured | — | No input; fallback rendering not observed | NOT TESTED |
| Restore Defaults | Historical guide [446,378,548,400] | — | No input; default state not observed | NOT TESTED |

The pointer default and deterministic coverage changes passed the host gate, but Retry6 produced no new guest evidence. Resume the guest sequence only after QAC can be admitted safely; do not close the acceptance marker from this result.

Retry6 plans, host results, candidate hash manifest, QAC census, and endpoint evidence are under `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT15R4R6R2\retry6`. No screenshots, guest logs, or generated binaries were staged.

## Retry6 — Minimum-Size Controls and Pointer Navigation Qualification

**Continuation outcome: `TTF_MINIMUM_SETTINGS_SIZE_ACCEPTED`.** The production AMD64 guest demonstrated the remaining controls at 560×360. The Fonts minimum-size gate is closed. Apply was verified through the Current preference and active rendering in the running guest. Persistence across a fresh QEMU process was not tested.

### Checkout and qualification

- Checkout `D:\dev\guideXOSServer_FONT_SUPPORT`, branch `FONT_SUPPORT`, starting HEAD `0ebe653fe2c18bf30dc70513b113de027f52e04d`. GitHub's live branch, local tracking ref and HEAD matched, with 0 ahead and 0 behind. HTTPS read-only remote verification succeeded. No fetch, pull or push was performed.
- Staged, unstaged, untracked and relevant ignored status was clean. Full Git object integrity checks passed, with one dangling blob reported. The three historical baseline commits were ancestors. No competing process modifying this checkout was identified. The existing Retry6 closeout above was a deferred run. All historical artifacts were preserved.
- The full host gate was newly run with the four unittest modules documented above. **122/122 passed**, zero skipped. The earlier 119/119 and 1,052/1,052 typography results remain historical. Production source and the runner were unchanged during this continuation.
- All 24 original candidate files and the disposable launch copy matched the qualified Retry5 manifest by full SHA-256 and size before launch. The production kernel hash was `f53974791a47aa491c3091df8e576e2107ff6dd39cdeaf269355972717bdcc04`. The candidate includes the AMD64 loader, read-only OVMF, Roboto faces, TrueType support, bitmap fallback and Fonts resources. The launch used a disposable writable ESP. Afterward the original remained identical. Only the three expected `fontsel` files changed in the disposable copy.

### Admission and guest

- An initial bounded grant ended before admission because the generated plan duplicated a directory suffix in the firmware path. QEMU exited with code 1, and the exact reservation was released. No guest input occurred. Its evidence is preserved in `retry6-resume1-resume1\guest` and the plan in `retry6-resume1\guest`.
- The corrected plan was validated. Admission was deferred while other managed guests owned QAC. Once the census was clear, one corrected bounded request obtained a timely exclusive grant. Request `f25ce7d986054768bbc654a26b7ed3ac`, owner PID 14244 and child PID 14208 were verified. The runner verified QMP ownership before input.
- The serial log identifies AMD64, the canonical 1280×800 framebuffer and the opened Roboto resources. The desktop and Settings were visible in fresh captures. The actual Settings → Personalization → Fonts route was used. A bounded drag from (849,565) to (649,425) produced window bounds [95,70,655,430], 560×360 outer and 560×336 client with the 24 px title bar.
- The click helper sent one logical movement per target and observed fresh screenshots before one authorized click or wheel detent. Every result had a unique cursor and confirmed target arrival. Button releases were acknowledged. No corrective movement or speculative click was sent.

### Pointer and scrolling observations

- The existing 32-frame hard limit and absolute 25-second caller deadline were retained. The largest observed settling count was 9 frames, and the longest settle took 4.094 seconds. No observation budget or deadline was exhausted.
- For the Back move, the pointer started at (377,299), requested (−21,−125), and was observed at (356,299) before reaching (356,174) on frame 7. One movement was sent. This demonstrates delayed visible Y movement in this run. It does not establish the cause of Retry4's incomplete observation.
- Preview at 16 px showed the first sample, uppercase and lowercase/digits as wheel-down advanced. A further down detent at the lower bound left the preview unchanged. Wheel-up returned through the samples to the upper bound, where a further up detent left it unchanged. Text remained clipped to the preview. After 16→17 px, scrolling still moved the preview, and 17→16 px retained a valid clipped state. The bound is computed from sample size and preview height.

### Final hit-testing matrix

Evidence is under `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT15R4R6R2\retry6-resume2\guest`. `hit-test-matrix.json` records the rectangles, settled positions, authorized input and observation counts in order. `frame-index.json` maps the numbered fresh frames to their original PPM paths. The review sheets are derived views of those frames. Numbers below refer to those indices.

| Control | Rectangle | Settled pointer | Authorized input and observed state | Result |
|---|---|---|---|---|
| Start | [5,766,102,795] | (53,780) | One click opened menu, frame 1 | PASS |
| Settings | [271,506,416,527] | (319,516) | One click opened Settings, frame 2 | PASS |
| Personalization | [106,244,268,283] | (160,265) | One click opened page, frame 3 | PASS |
| Fonts | [318,241,817,292] | (450,265) | One click opened Fonts, frame 4 | PASS |
| Resize grip | [844,558,855,569] | (849,565) → (649,425) | One click to position, one bounded drag; minimum geometry, frame 6 | PASS |
| Roboto Regular | [470,253,619,269] | (520,261) | One click selected Regular and rendered 16 px, frame 7 | PASS |
| Preview down | [314,325,617,355] | (500,340) | Four released detents, sample movement and lower bound, frames 8–11 | PASS |
| Preview up | [314,325,617,355] | (500,340) | Four released detents, return to first sample and upper bound, frames 12–15 | PASS |
| Increase | [395,288,418,309] | (407,299) | One click changed 16→17 px, frame 16 | PASS |
| Preview after size change | [314,325,617,355] | (500,340) | One down detent moved preview at 17 px, frame 17 | PASS |
| Decrease | [365,288,389,309] | (377,299) | One click changed 17→16 px, frame 19 | PASS |
| Back | [313,163,401,187] | (356,174) | One click returned to Personalization, frame 21 | PASS |
| Fonts return | [318,241,632,292] | (450,265) | One click reopened Fonts, frame 23 | PASS |
| Regular pending | [470,253,619,269] | (520,261) | One click selected Regular 16 px, frame 25 | PASS |
| Apply | [313,378,372,400] | (342,389) | One click reported applied and saved; Current became Roboto Regular 16 px, frame 27 | PASS |
| Bold pending | [470,232,619,248] | (520,240) | One click selected Bold while Current stayed Regular, frame 29 | PASS |
| Cancel | [378,378,438,400] | (408,389) | One click discarded pending Bold; Current and selection remained Regular 16 px, frame 31 | PASS |
| Built-in Bitmap | [313,232,462,248] | (384,240) | One click selected bitmap 7 px fixed, readable bitmap preview, frame 33 | PASS |
| Apply bitmap | [313,378,372,400] | (342,389) | One click committed bitmap; active Settings and desktop text switched to bitmap, frame 37 | PASS |
| Regular and Apply | [470,253,619,269] / [313,378,372,400] | (520,261) / (342,389) | One click each established committed Roboto Regular 16 px, frames 38–39 | PASS |
| Restore Defaults | [445,378,546,400] | (495,389) | One click selected pending built-in bitmap 7 px, matching production defaults, frame 40 | PASS |
| Apply defaults | [313,378,372,400] | (342,389) | One click committed bitmap 7 px; rendering and layout remained valid, frame 41 | PASS |

### Cleanup and remaining gates

- The runner returned `QAC_RELEASE_VERIFIED`. The exact reservation was Released, the owned child and owner exited, and the QMP and display listeners were closed. The final census showed no pending requests for this attempt. Other managed guests were left untouched. Cleanup evidence is in `cleanup-verification.json`.
- All mandatory minimum-size interactions passed. Close `TTF_MINIMUM_SETTINGS_SIZE_ACCEPTANCE_OPEN`. The Server v0.3 build, PacMan audio-link prerequisite, combined integration, user-data persistence, security qualification and public technical preview authorization remain separate open gates. Bitmap fallback remains available.
- This continuation changes only this report. No production code, historical evidence, guest binaries or generated logs were committed. No push or merge was performed.
