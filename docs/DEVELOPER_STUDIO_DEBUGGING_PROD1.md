# DBG-PROD1 — Developer Studio debugging production integration audit

**Date:** 2026-12-07

**Outcome C — `DBG_PROD1_BLOCKED`**
**Production guest:** NO-GO; formal Phase30B remains **0/5**

A reproducible AMD64/ARM64 host-built package exists for the recovered IDE source and the Server v0.5 SDK. The debugger backend matches the historical debugging closeout. This is not a trustworthy guest candidate yet: the current Server entrypoint permits Phase28Q without QAC admission, and the Phase30B retained-session owner-runner is absent from the active source. The older hosted simulation and staging reports do not fill those gaps.

No source integration was made in this phase. This report is the only change intended for the isolated candidate branch. No QEMU was launched, no QAC admission was requested, and no guest was deployed.

## Repository preflight and preservation

| Repository | Checkout and identity | State and decision |
|---|---|---|
| IDE | `D:/dev/DeveloperStudio_DEBUG`, `DEVELOPER_STUDIO_DEBUGGING`, `c1acdb975984f4c0d0c7c3bbcb87d710debfc966`, equal to cached `origin/DEVELOPER_STUDIO_DEBUGGING` | RECOVERY1R2 environment fix is present. The three untracked RECOVERY1, RECOVERY1R1, and RECOVERY1R2 reports were preserved. |
| Active Server | `D:/dev/guideXOSServer`, `main`, `0ad340eb6e003c589d4de3efc93d2a9bb1f0de88`, equal to cached `origin/main` | Existing modified kernel/test files and untracked PHYSICAL1 evidence were left untouched. |
| Versioned Server | `D:/dev/guideXOSServer_DEVELOPER_STUDIO`, `v0.5_DEVELOPER_STUDIO`, `801b4763aa09ddd6cab06bf726610063ca0389de`, equal to cached upstream | Clean before this audit. Its manifest requires guideXOS `0.5.0`. |
| Main diagnostic worktree | `D:/dev/guideXOSServer_DBG_PROD1`, `codex/dbg-prod1-integration`, base `0ad340eb` | Clean diagnostic copy; no production changes. |
| Selected candidate worktree | `D:/dev/guideXOSServer_DBG_PROD1_V05`, `codex/dbg-prod1-v05-integration`, base `801b4763` | Isolated from active checkouts. The requested audit report is the only intended change. |
| QAC | `D:/dev/QAC`, `main`, `1ea193258690f9e7b39390b101a117166ef8bbdd`, equal to cached `origin/main` | Existing untracked `.vs/` files were preserved. Active coordinator and GUI were left running. |

The IDE recovery reports identify historical recovered IDE root `90aa7646e8b81dbe81c24e904c6c22481adccbbc` and the accepted environment correction at `c1acdb9`. The correction is present in the current IDE checkout.

The QAC read-only census at 2026-12-07 16:19 Pacific reported coordinator v2.0.0 online (PID 13956), zero QEMU processes, zero managed sessions, zero queued or blocked work, and zero reservations. The GUI (PID 16572) was also still running. A separate process census found no QEMU process. These are point-in-time observations, not a reservation or a future-lane guarantee.

The .NET Support checkout is `D:/dev/guideXOSServer_DOTNET_SUPPORT`, branch `dotnet-recovery2`, local HEAD `c5f62932736ea1ea6e162f19fe356e0ad18a6b95`, two commits behind cached `origin/dotnet-recovery2` at `e085164ed4270e64509d9b84d246db83de52730a`. That latest cached closeout still names RECOVERY3-R3A-G guest qualification as a separate next step and records no guest evidence. Historical QAC Phase3–Phase4R2 reports assign .NET Support first QEMU priority. Today's empty QAC census does not show an active reservation, but no current priority-release evidence was found; treat the handoff as unresolved rather than claiming the lane is free.

## Baseline and integration decisions

The recovered IDE reports and QAC Phase3 through Phase4R2 coordination reports were read. Recovery1R2 records fresh hosted acceptance for IDE CTest 34/34, the GXSM Server-root regression 6/6, GXSM exit/relaunch 1/1, Phase15 source stepping, native debugger runtime plus six focused contracts, DWARF/source mapping, and both architecture packages. Those results are historical hosted evidence; they are not guest qualification.

The newest Server snapshot available is `main` at `0ad340eb`, but it is not compatible with this IDE source/SDK. A fresh package build against its SDK fails on missing debugger ABI declarations, including `GX_DEVELOPMENT_DEBUG_MAX_SOURCE_BREAKPOINTS`, the expression/call-stack/variables/breakpoint structures, and `bare_metal_file_stat` / `bare_metal_file_read_workspace` host calls. No change was made to main to bridge that ABI.

The v0.5 Server branch at `801b4763` is the compatible versioned target: its SDK supports this IDE and its application manifest has `minGuideXOSVersion: 0.5.0`. Comparison with historical debugging closeout `e16a00267413ac676c3adc58244c65412acf9e3a` shows the debugger implementation files (`native_app_debugger.cpp/.h`, `development_run_service.cpp`, and `sdk/include/guidexos/development_debug.h`) are byte-identical. The branches diverged after their merge base; the current v0.5 compiler-bootstrap script has 92 additional lines, and the runtime test has changed. The v0.5 SDK is therefore the package target; historical patches were not replayed onto a changed script without their source commits.

The QAC integration commit objects are not present in the current IDE, QAC, or either Server object database:

| Historical component | Commit | Current source finding |
|---|---|---|
| Task Manager retained-session runners | `1ccd715a5644f75f956b2e7402426887e8faa888` | No equivalent integration in the current Developer Studio/Server candidate. |
| Phase30B owner-runner | `c2dada8520c58f7ebb9d80f35477cb81211a4256` | Not present in active source; the historical 9/9 simulation was staged hosted evidence. |
| C176 retained-session client | `79070db55997cd867ee79134ee505b39ea5df35d` | Not present in the current source. |
| Phase28Q fail-closed admission correction | `a7b78a527b85fb30f810c414fa6c21e15fba1895` | Not present in the current source. |

Current QAC source does contain retained-session protocol operations such as prepare, child registration, child finish, and release. Its hosted-only test binary passed 86/86 checks without launching a coordinator or QEMU child. That validates QAC's in-memory protocol coverage; it does not prove that the current Server launcher or a Phase30B owner uses the protocol.

### Phase28Q and owner-runner status

In current `scripts/smoke-compiler-bootstrap.ps1`, `-QacDeveloperStudioAcceptance` is optional. `$qacAcceptanceEnabled` defaults to false and the code resolves the QAC CLI only when that switch is supplied. The `-Phase28QOnly` path does not reject a missing switch, so direct Phase28Q launch remains possible without admission. The staged Phase4R2 fail-closed correction is absent. Current fake-QMP acceptance-helper tests pass, but they do not cover or repair this entrypoint bypass.

The following Phase30B source paths are absent from the candidate:

- `scripts/Invoke-DeveloperStudioPhase30BOwner.ps1`
- `scripts/DeveloperStudio.QacRetainedSession.psm1`
- `tests/test-phase30b-qac-owner.ps1`

Consequently the five-boot contract cannot be verified in current source: one retained QAC session across all boots, per-attempt evidence, established waiter use, admission denial, stale/forged owner rejection, no premature release, and safe failure/cancellation handling. QAC is cooperative. Historical source review found that C176 uses a project-scoped process census and Task Manager's `run_matrix.py` launches QEMU directly; neither provides a shared atomic reservation held across five boots. The historical Phase30B attempt 08 overlapped with C176/Task Manager QEMU activity and ended `FAIL_QEMU_ISOLATION`, one launched failed boot, and **0/5 accepted**. It did not qualify this candidate.

Phase4R2's Phase28Q and Phase30B tests used staged source plus fake QAC/process objects; its owner simulation passed 9/9 and the helper report records 25 actual assertions. Those are historical hosted results, not evidence that those staged changes reached today's target branch, build, deployment, or guest. Because the old patch objects are absent and the current compiler-bootstrap script has materially evolved, reconstruct or recover the authoritative changes before adapting them; do not transplant a patch by guesswork.

## Production workflow coverage

| Workflow step | Evidence | Boundary |
|---|---|---|
| Load project/workspace and preserve successful build request | Recovery1R2 hosted IDE/build-model and project checks; some model/project tests were skipped in this package invocation | No current guest run with this package. |
| Load symbols and source mappings | Fresh DebugSymbols build, DWARF locals/source-map checks, and package audit passed | The packaged ELFs are sectionless; the ELF hash identifies the packaged bytes. This does not prove a guest loads/uses the expected symbol metadata. |
| Ready/Running, source breakpoints, Step Into/Over/Out, stack/locals, Watch, Continue/Stop | Recovery1R2 hosted Phase15 stepping and native runtime evidence; current archived historical runtime test passes | Hosted only for the current candidate. |
| Restart and persistent breakpoint rebinding; GXSM exit/relaunch | Recovery1R2 hosted lifecycle and 1/1 GXSM gate | Not requalified on a production guest. |
| QAC ownership, per-boot evidence, and clean release | Current QAC protocol has hosted tests; no current Developer Studio owner-runner or Phase28Q admission guard | Not integrated or guest-verified. |

Thus the debugger feature workflow has substantial hosted coverage, but the real guideXOS launch path, current package's symbol/runtime behavior, and retained QAC ownership remain guest gates.

## Build, package, and hosted checks

All new outputs were isolated under `C:/Users/guideX/AppData/Local/Temp/DBG-PROD1-20261207-*`. The package was built from IDE `c1acdb975984f4c0d0c7c3bbcb87d710debfc966` against the v0.5 SDK from Server `801b4763aa09ddd6cab06bf726610063ca0389de`. Toolchains: GNU g++ 15.2.0; CMake 4.3.1; Clang/LLD 22.1.8. The architecture builds used DebugSymbols, then passed package audit. The package command skipped the separate model and project tests; those are not claimed as fresh results here.

| Package file | Size | SHA-256 |
|---|---:|---|
| `Apps/DeveloperStudio/app.json` | 2,217 | `47A9C855AE32A372CC7674350A9E7255BB58927FF943798CC929F6EDFCBCF1BE` |
| `Apps/DeveloperStudio/bin/amd64/developerstudio.elf` | 1,158,692 | `F38F9A714B2127413F000F8E50C3050E5FF88ED73FCBEE184A4639441E270F06` |
| `Apps/DeveloperStudio/bin/arm64/developerstudio.elf` | 1,323,380 | `7754F3F83D0423D188968F650F381518F80BA427CB7B5C51E8F4BA57A9ACD822` |

The manifest installs to `Apps/DeveloperStudio/app.json` and its architecture-specific `bin/<arch>/developerstudio.elf`. Both are ELF64 little-endian ET_EXEC packages. The current hashes differ from historical DBG2 AMD64 `97F6B011507C4A1F85C48C5A270355F3EFE4200E9BCF78AFF9DF9A6218CCD4C2` and the later Phase30B artifact `C5433205239735622C027A6EEE880E3B2F81340DFAC9304EE0A0A205D0ED78F4`; this build uses the recovered IDE source and current v0.5 SDK/toolchain, and no bit-for-bit reproduction is claimed. The manifest hash matches RECOVERY1R2.

Fresh checks in this audit:

- IDE CTest: **34/34** from an isolated archive of current IDE source after building the four missing phase8/9/10 ELF fixtures in the temporary tree. The first run was 30/34 solely because those generated fixtures were absent.
- AMD64 and ARM64 IDE package: both builds, relevant source stepping/stack/DWARF/watch/conditional-breakpoint checks, and package audit passed against the v0.5 SDK. Package model and project tests were skipped.
- Current QAC hosted-only tests: **86/86**, explicitly no coordinator or QEMU child launched.
- Current Server Developer Studio QAC helper tests: passed using fake QMP/process fixtures; no real admission was requested.
- Historical e16 debugger runtime compiled and passed from an isolated archive. The current v0.5 runtime test fails at the immediate shared-code-byte assertion `user source-step from a breakpoint restores the original byte`. The v0.5 test reads the byte immediately after an asynchronous step request; the historical e16 test removes that timing-sensitive assertion because the target may execute/rebind before the observer reads shared code memory. Debugger implementation files are byte-identical, so this failure identifies a stale/racy test check, not a demonstrated debugger regression. It remains a candidate validation issue to reconcile explicitly.
- Historical Phase4R2: QAC Debug/Release 86/86 each, Phase30B simulation 9/9, and Phase28Q fake-launch regression passed on staged source. These were not rerun against current source because the owner and corrected entrypoint are absent.

## Guest readiness gate

| Gate | Status |
|---|---|
| Reproducible production package | **Pass**, host-built for AMD64 and ARM64; isolated output only |
| Debugger backend compatibility | **Pass** for the v0.5 SDK; **fail** for current Server main ABI |
| Current Phase30B owner-runner | **Fail**; required source files absent |
| Required launchers use retained QAC ownership | **Fail/unknown**; Phase28Q bypass remains and current owner/client integration is absent |
| Admission denial fails closed | **Fail** for direct `-Phase28QOnly` path without the optional QAC switch |
| QEMU/OVMF dependencies | **Present**: `C:/Program Files/qemu/qemu-system-x86_64.exe`, v0.5 `OVMF.fd`, and `OVMF_VARS.fd` |
| Matching production guest image/assets | **Not established**. The active main Server checkout has an unrelated MC7 proof ESP; it was not reused or changed. |
| Five-boot evidence and safe cleanup | Historical procedure exists, but no current owner-runner can enforce or record it |
| QAC ownership/release procedure | Protocol exists in QAC; Developer Studio integration is absent |
| Higher-priority QEMU handoff | **Unresolved**. Live QAC census was empty, while the latest .NET Support report still has separately authorized guest work outstanding. |

**Go/no-go:** **NO-GO** for production guest qualification. Do not advance the formal count: Phase30B is **0/5 accepted**. The QEMU executable and OVMF are installed, but that does not resolve the missing owner, bypass, absent matching staged guest image, or QEMU priority handoff.

## Exact next step

Recover the authoritative Phase4R2 owner, client, and Phase28Q correction source (or reconstruct them from reviewed source and tests) into this isolated v0.5 candidate. Adapt the admission guard to the current compiler-bootstrap script, implement the single retained-session five-boot owner and per-attempt evidence/waiter integration, and identify every launcher that must honor the same reservation. Add hosted regressions for direct Phase28Q bypass, denied admission, ownership lifetime, failure/cancellation, and competing launchers; reconcile the v0.5 runtime test's asynchronous byte assertion. Then rerun only the affected IDE, Server, QAC-client, Phase28Q, and Phase30B simulation suites and rebuild/hash the package. Resolve the .NET Support QEMU handoff and matching guest-image provenance before requesting separate authorization for any real admission or guest run. Do not begin the guest run as part of this next source-integration step.
