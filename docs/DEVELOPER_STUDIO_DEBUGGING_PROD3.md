# Developer Studio Debugging PROD3 — QAC Admission and Phase30B Owner

Date: 2026-12-24  
Outcome: **A — `DBG_PROD3_LAUNCHERS_HOSTED_VERIFIED`**  
Execution policy: hosted-only. No QEMU process was launched, no live QAC reservation was requested, no coordinator was contacted for status, and no service or guest image was changed.

## 1. Repository and commit ledger

All source changes are in the isolated Server v0.5 candidate.

| Checkout | Branch | Starting HEAD | Ending source/test HEAD | State |
|---|---|---|---|---|
| `D:\dev\guideXOSServer_DBG_PROD1_V05` | `codex/dbg-prod1-v05-integration` | `118961b461aa745d87dfa52c1305ce34ade9d2b5` | `dd486166ddc9d66c97c50b228d6855920e48f977` | Launcher and actual-entrypoint fake-test commits; this report is committed separately. |
| `D:\dev\DeveloperStudio_DEBUG` | `DEVELOPER_STUDIO_DEBUGGING` | `c1acdb975984f4c0d0c7c3bbcb87d710debfc966` | same | Read-only. Three pre-existing recovery reports remain untouched. |
| Requested `D:\dev\guideXOS_QAC` | — | — | — | Path absent. Read-only source reference was `D:\dev\QAC`, `main` at `e645cc557b0fbb556b6e18ec1ab6499395063094`; its pre-existing untracked `.vs/` was preserved. |
| `D:\dev\guideXOSServer` | `codex/s22r43r2` | final audit: `76609b19cb5e89dc07e6ad0dc6c23196e787051e` | same | Clean; not edited. |
| `D:\dev\DeveloperStudio_TOOLS` | `DEVELOPER_STUDIO_TOOLS` | final audit: `025b4f0fbd60953363891ab3440cb489941ffde8` | same | Not edited by PROD3. Two local modifications were present at final audit: `scripts/DeveloperStudio.QacAcceptance.psm1` and `scripts/run-tools13r1h-guest-acceptance.ps1`; both preserved. |
| `D:\dev\DeveloperStudio_MAIN` | `main` | final audit: `058c83fe1ae270a103eadc7caca961328e8abe2a` | same | Clean; not edited. |
| `D:\dev\guideXOSServer_DOTNET_SUPPORT` | `dotnet-recovery2` | final audit: `90b9fc0a3de030dd72c68fe302167f479ba37213` | same | Clean; not edited. |
| Task Manager worktrees | — | — | — | Not edited. |

No reset, stash, rebase, clean, force checkout, or push was performed. Launcher and owner-sequence implementation is committed as `61bcdb11f7ae735c4f33a3a2613ed2217b667dbd`; the actual Phase28Q entrypoint fake checks are committed as `dd486166ddc9d66c97c50b228d6855920e48f977`. The final documentation update is the candidate branch tip reported in the task closeout.

## 2. QAC protocol and installed compatibility

The current QAC source at `D:\dev\QAC` implements protocol **v1**, pipe `guidexos-qac-v1`. It supports retained acceptance reservations and the `request`, `list`, `get`, `wait`, `cancel`, `prepareLaunch`, `registerChild`, `finishChild`, `abortLaunch`, `release`, and `complete` commands. The v1 request contract has no request ID field. The isolated QAC v2 work at `33a4ba768d4e048dddd1e4a12de8435839b12ab1` is not the protocol in the installed artifacts and is not used by this integration.

Read-only artifact evidence from the running host:

| Artifact | Product version | SHA-256 |
|---|---|---|
| Running `D:\CodexArtifacts\QAC_RECOVERY4\candidate-coordinator\GuideXOS.QAC.Coordinator.exe` | `1.0.0+e645cc557b0fbb556b6e18ec1ab6499395063094` | `B9D77A227A4AA51AF467D41B0E0A9C65C538700CAF9795CAFAA62ADF9A677855` |
| Matching `D:\CodexArtifacts\QAC_RECOVERY4\candidate-cli\GuideXOS.QAC.Cli.exe` | same | `582E58E278289500EF30BE0CF7E4B434C4A48CF666605F3C5207739997928AB5` |

`qac.exe` is not on PATH. The new PowerShell client speaks the verified v1 named-pipe protocol directly, so it does not depend on a CLI wrapper. The matching coordinator and CLI artifacts make the selected protocol operationally compatible on this host. No live pipe request was made in this phase.

## 3. Phase28Q mandatory admission

`scripts/smoke-compiler-bootstrap.ps1 -Phase28QOnly` now always uses the retained-session module. The legacy optional `-QacDeveloperStudioAcceptance` switch cannot disable QAC admission for Phase28Q. A standalone run obtains a retained `DeveloperStudio` / `acceptance` reservation before managed QEMU creation. A child run accepts `-QacRetainedSessionId` only with Phase28Q and validates that QAC reports the current PowerShell process as owner.

The launcher passes the existing QEMU argument list to a direct `qemu-system-*.exe` child, adds loopback QMP for graceful shutdown, and preserves the Phase28Q serial acceptance marker. Invalid, denied, unavailable, stale, or unresolved ownership fails before process creation. Child completion calls `finishChild`; child invocations do not release the owner's session. A standalone owner releases only after verified child cleanup. If shutdown, registration, finish, or release cannot be verified, it preserves recovery state and does not kill the process or release an uncertain reservation.

## 4. Phase30B retained-session owner-runner

`scripts/Invoke-DeveloperStudioPhase30BOwner.ps1` obtains one retained reservation in its own PowerShell process and invokes the established Phase28Q script five times with `-BootCount 1` and the same reservation ID. Each attempt has its own evidence directory, `qualification-output.log`, and `boot-evidence` tree. The accepted marker remains `DEVELOPER_STUDIO_PHASE28Q_PASS`; an exit code alone cannot pass an attempt. The sequence summary records the five attempt results, ownership transitions, reservation ID, release result, and outcome in `phase30b-owner-summary.json`.

The owner aborts on admission failure, ambiguous ownership, child launch failure, missing marker/nonzero child exit, cleanup failure, or cancellation. It releases only at the final boundary after the child is finished and the retained reservation is verified childless and granted. Cleanup uncertainty leaves ownership held for recovery. Outcome categories are `AdmissionFailure`, `AmbiguousReservation`, `GuestLaunchFailure`, `GuestQualificationFailure`, `GuestCleanupFailure`, `Cancelled`, and `FullAcceptance`.

## 5. Timeout and response-loss behavior

Because v1 has no request ID, the client never retries a lost `request`. It makes a read-only `list` call and accepts a reconciliation only when exactly one reservation matches the current owner PID and process start time, verified owner liveness, project, mode, and retained-session flag. Zero or multiple matches remain ambiguous and prevent launch.

Queued admission uses bounded `wait` calls and cancels on deadline or cancellation. A late grant is reconciled against the existing reservation and is not obtained by sending another request. Child launch is serialized as `prepareLaunch`, direct process start, and `registerChild`; a lost registration response is checked with `get` for the same reservation and child PID. Failed startup is aborted only when the client can prove no child was created. An ambiguous child start or registration is not retried.

## 6. Retained-ownership safety invariants

- QAC v1 is the single ownership authority; there is no local competing reservation system.
- The reservation ID is not treated as a bearer token. The server-reported owner PID and start time, project, mode, verified liveness, and retention flag must match the current process.
- One process owns the Phase30B reservation across all five child launches; each QEMU child is registered and finished separately.
- The QAC state must be `Granted` and childless before launch. Only the exact direct QEMU executable is accepted.
- QMP is used for graceful child shutdown. The launcher does not call `.Kill()` or `Stop-Process` for managed children.
- Final release happens once, after all required cleanup. Unresolved ownership or child state prevents release.
- The tests use an in-memory protocol fixture and fake process factory. They do not connect to the named pipe or start QEMU.

## 7. Fresh hosted qualification

All listed PowerShell runs used Windows PowerShell 5.1.

| Check and invocation | Result |
|---|---:|
| `powershell.exe -ExecutionPolicy Bypass -File tests\test-phase28q-qac-admission.ps1` | **15/15 assertions passed** |
| `powershell.exe -ExecutionPolicy Bypass -File tests\test-phase30b-qac-owner.ps1` | **16/16 assertions passed** |
| `powershell.exe -ExecutionPolicy Bypass -File tests\test-developer-studio-qac-acceptance.ps1` | **35/35 assertions passed** |
| `System.Management.Automation.Language.Parser::ParseFile` on the retained-session module, owner-runner, modified bootstrap, and both new test files | **5/5 parsed with zero errors** |
| `dotnet run --project C:\Users\guideX\AppData\Local\Temp\dbg-prod3-qac-hosted-913e2f30f6d945d1acf905024c8727a0\tests\GuideXOS.QAC.Tests\GuideXOS.QAC.Tests.csproj -- --hosted-only` from source HEAD `e645cc557b0fbb556b6e18ec1ab6499395063094` | **86/86 hosted checks passed**; suite reported no coordinator or QEMU child launch |
| `powershell.exe -ExecutionPolicy Bypass -File scripts\run-native-debugger-runtime-test.ps1 -OutputPath <temporary exe>`, then the same executable four more times | **5/5 runtime invocations passed** |
| Six focused scripts: `run-native-debug-policy-contract-test.ps1`, `run-native-breakpoint-manager-contract-test.ps1`, `run-native-debug-output-contract-test.ps1`, `run-native-debug-watches-test.ps1`, `run-native-call-stack-controller-test.ps1`, `run-native-source-step-controller-test.ps1` (each with a unique temporary `-OutputPath`) | **6/6 passed** |

The native runtime compile emitted two warnings in unchanged source (`strncpy` truncation and misleading indentation); the build and all five executions succeeded. Test executables were placed under `%TEMP%`, not in the candidate checkout.

The Phase28Q test invokes the real `smoke-compiler-bootstrap.ps1 -Phase28QOnly` entrypoint with fake QAC denial and stale retained ownership, and asserts that neither path reaches the fake process factory. It also calls the production shared launch helper for valid, failure, and cleanup cases. The Phase30B test calls the production owner-sequence code used by `Invoke-DeveloperStudioPhase30BOwner.ps1`; source assertions verify both entrypoints call those functions. The full image staging/build workflow is not executed. Phase28Q fixtures cover denial, unavailable coordinator, ambiguous admission without retry, late-response reconciliation, stale identity, valid child registration/finish while retaining the owner, queued cancellation, proven startup failure, cleanup failure, and foreign-process safety. Phase30B fixtures cover one reservation across five attempts, independent evidence, competing managed admission rejection, failure on attempts 1/3/5, nonzero child exit, cancellation, stale owner, ambiguous admission, late response, launch failure, cleanup failure, and one safe terminal release.

## 8. Debugger regression evidence

The following are fresh **DBG-PROD2** results from the unchanged IDE/debugger source baseline, not rerun in PROD3 because this change touches only the Server PowerShell launchers and their hosted fixtures:

| Regression | Fresh PROD2 result |
|---|---:|
| Developer Studio IDE CTest | **34/34 passed** |
| GXSM fixture Server-root regression | **6/6 passed** |
| Native debugger focused contracts | **6/6 passed** |
| Native debugger runtime | **5/5 passed** |
| Hosted Phase15 stepping lifecycle | **Passed** |
| Positive GXSM two-session lifecycle | **Passed** |
| QAC Debug and Release hosted suites | **86/86 each** |

No production debugger runtime, IDE source, or SDK source was changed. Phase15/GXSM UI lifecycles and DWARF/source mapping were not re-executed in PROD3; they remain hosted evidence from the prior reports, not new qualification. Formal guest acceptance is still separate.

## 9. Package and SDK compatibility

The Developer Studio manifest still requires guideXOS `0.5.0`, supports `amd64` and `arm64`, and names `bin/amd64/developerstudio.elf` and `bin/arm64/developerstudio.elf` under the app package. The manifest hash matches the recorded Server v0.5 identity. The current files are valid ELF64 little-endian executables with machine types AMD64 (62) and AArch64 (183).

| Existing candidate file (not rebuilt) | Bytes | SHA-256 |
|---|---:|---|
| `Apps/DeveloperStudio/app.json` | 2,217 | `47A9C855AE32A372CC7674350A9E7255BB58927FF943798CC929F6EDFCBCF1BE` |
| `Apps/DeveloperStudio/bin/amd64/developerstudio.elf` | 1,128,572 | `1387CB09F2026252E4A277E96256C2BB59D06AE70ACFAA56A84EFEFF2F9CF845` |
| `Apps/DeveloperStudio/bin/arm64/developerstudio.elf` | 1,286,380 | `AB0F3BDF55F8660F6542392DE4D9740FC1ADF91327892FFAC5B00847967A804F` |

Historical release identities recorded for the v0.5 package are AMD64 `F38F9A714B2127413F000F8E50C3050E5FF88ED73FCBEE184A4639441E270F06` and ARM64 `7754F3F83D0423D188968F650F381518F80BA427CB7B5C51E8F4BA57A9ACD822`. The existing candidate ELFs do not match those identities. They were not rebuilt or overwritten in this launcher task, so this report does not claim that the current candidate binaries are the historical release package. The PROD2 temporary package build matched the recorded release identities; that is prior hosted evidence.

## 10. Guest-image provenance

A bounded read-only inventory found only test-sized data images: `disks/test-ext4.img` and `disks/test-fat32.img` (64 MiB each), plus `ESP/ramdisk.img` (64 MiB). Their SHA-256 values are respectively `FE583642A0E82967E4FADFF706BE2D9D147EBCBACC9CDC56E8E9AA4F748621A1`, `566F8936D0E9F3351043D7A7C56ED2CD27EB4AE7343E491470167D0FE11B0FEA`, and `7E93E34732526DBFFEE097912F776467B0DD03C989CBDA06F4AA24B0945A969B`. No ISO, QCOW2, VHD, or VHDX guest image or manifest binding the kernel, UEFI firmware, Developer Studio package, writable volumes, and symbols was found.

The manifest establishes the expected app ABI/version and architecture package paths, but there is no authenticated image source commit, matching kernel/UEFI build record, installation-path proof, guest debug-symbol inventory, or GXSM provenance for a production image. The missing dependency is an authenticated Server v0.5 guest image and manifest tying those inputs to the exact app hashes. No image was created or launched.

## 11. External launcher coordination risks

This source integration covers the Phase28Q bootstrap and the Phase30B owner-runner. It does not establish machine-wide coordination for other direct QEMU paths. The PROD2 inventory includes QAC native managed launches; C176; Task Manager R2/R3; Server launchers `build-uefi.ps1`, `smoke-appmodel-launchshadow.ps1`, `smoke-desktop-startup-sync.ps1`, `smoke-imageviewer-baremetal-runtime.ps1`, `smoke-live-directory-desktop-runtime.ps1`, and `smoke-navigator-kernel.ps1`; and .NET Support runs c107, c108, c120, and c156. Their deployment and shared scheduling behavior remain a separate coordination task.

## 12. QAC rollout and deployment steps

1. Review and deploy the exact launcher commit and its module as one candidate into the authorized Server v0.5 launch environment.
2. Confirm the deployed coordinator still advertises v1 and supports retained `acceptance`, `prepareLaunch`, `registerChild`, `finishChild`, and `release` behavior.
3. Coordinate each participating launcher before claiming global QEMU serialization. If the rollout selects v2, deploy compatible CLI and coordinator versions together; this source does not implement v2 request-ID reconciliation.
4. Separately authorize the guest-image handoff, authenticate its source and manifest, then run formal guest qualification and preserve each boot's evidence.

No deployment or coordinator restart was performed. The source is not deployed to production paths.

## 13. Production readiness decision

| State | Result |
|---|---|
| Source integrated | **Yes** — Phase28Q and Phase30B implementations are tracked in the isolated candidate. |
| Hosted verified | **Yes** — fake QAC/fake-process tests and applicable PowerShell/QAC/debugger hosted checks passed. |
| Operationally compatible | **Yes for observed QAC v1 artifacts** — running coordinator and matching CLI artifacts have the same v1 product version. |
| Deployed | **No** — production launch paths were not changed. |
| Guest accepted | **No** — formal Phase30B remains **0/5**. |

Production guest verification is **NO-GO** until the authenticated matching image and broader launcher coordination are available. This does not block Outcome A for source integration and hosted verification.

## 14. Recommended next phase

Proceed only as a separately authorized QAC deployment and guest-image qualification handoff. Authenticate the Server v0.5 guest image and package provenance, coordinate all shared QEMU launchers, deploy the reviewed source, then collect five independent Phase30B guest results. Do not treat the hosted five-attempt fake run as guest acceptance.
