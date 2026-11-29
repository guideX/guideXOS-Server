# REXX RECOVERY2 — RX38 Requalification

**Assessment:** 2026-11-28 (America/Los_Angeles)
**Outcome:** **B — Conditional**
**Checkout:** `E:\dev\guideXOSServer_REXX` (`REXX_SUPPORT`)
**Starting HEAD:** `139e07456fba8362d5928f9804565901fad80d9c`

## Result

The recovered RX38 source is source-current and passed the fresh hosted RX37 suite, AddressSanitizer, UndefinedBehaviorSanitizer, and isolated freestanding AMD64 compile/link. This establishes a trustworthy interpreter foundation. Server integration remains conditional because current Mainline has a failed S22R29R1 user-data-volume readiness gate and now has uncommitted Mainline changes whose owner is not identifiable from the checkout. RECOVERY2 did not implement or guest-test the integration.

## Repository and source checks

- At preflight, `REXX_SUPPORT` was clean at the starting HEAD, upstream was `origin/REXX_SUPPORT`, and local ahead/behind was `0/0`. The configured remote is `git@github.com:guideX/guideXOS-Server.git`. GitHub API reads independently confirmed `REXX_SUPPORT` at the starting SHA and `main` at `ab212fd4363324e62f588f4d718270b77782c44f` before this work.
- RECOVERY1 preservation refs remain present, including `refs/recovery1/pre-fetch/REXX_SUPPORT` at `911abeea1dcecbbc6af01e7f4c54227723265f6d`. The historical D: checkout is unavailable; qualification evidence and newly written files use the E: checkout. E: had approximately 5.57 TB free during preflight.
- The recovered production sources are identical to RX38 commit `911abeea1dcecbbc6af01e7f4c54227723265f6d`. A source-only comparison of RX37 `4906677df9818f6c241d4c233bde1a65e68f5741` to RX38 found no C, header, or assembly production-source changes.
- The RX38 scorecard reports 75 built-ins: 61 implemented, 7 not implemented, 5 partial, 1 not assessed, and 1 deliberately not implemented. No interpreter feature was reimplemented in this phase.
- The AMD64 Makefile names ten interpreter C units. The hosted-only `rexx_main.c` is not among them. The source set and eleven headers are listed in [the reconstruction plan](REXX_RECOVERY2_RECONSTRUCTION_PLAN.md).

## Fresh qualification

| Qualification | Result | Notes |
| --- | --- | --- |
| Hosted RX37 runner | **PASS** | CLI 28/28; RX9 24/24; RX10 19/19; RX12 31/31; RX13 33/33; RX14 29/29; RX15 3/3; RX16 10/10; RX17 10/10; RX3–RX8 compatibility fixtures 13/13, 11/11, 13/13, 25/25, 33/33, 26/26; RX22/26/27/28/32/33/34/35 focused CLI fixtures passed. RX30 external stack: 10,000 operations and 181,417 assertions; queue-language and RX31 host-input suites passed. RX32 VALUE, RX33 fail-closed input, RX34 no-provider stream, RX35 EXTERNALS, RX37 output capability, allocation-failure, and resource-limit targets passed. |
| ASan | **PASS** | Fresh RX37 sanitizer run using the installed MSVC 19.51.36263 runtime. |
| UBSan | **PASS** | Fresh RX37 sanitizer run using installed LLVM `clang-cl` 22.1.8. |
| Regina differential corpus | **NOT RUN** | Regina is unavailable; 196 differential cases were recorded as not run. This does not reduce the local suite pass result. |
| Freestanding AMD64 compile/link | **PASS** | Ten REXX C objects; no RX34 qualification fixture. ELF SHA-256 `11aa057a68734c8ec39defac19b9a1310ab7f1d7c946f6f64ef8d22f92bfe6a8`. |
| QAC / native guest | **NOT RUN** | Explicitly outside RECOVERY2 scope. |

The hosted runner’s historical protected-artifact manifest pointed at the unavailable `D:` checkout, so its first invocation stopped at preflight before compilation. An opt-in `-GuardManifestPath` argument was added to the hosted, sanitizer, and native qualification scripts. It checks that the selected manifest names this checkout; defaults remain unchanged. A fresh E-checkout manifest tracked only the three root object files that actually exist. All three hashes passed the guard at each qualification stage. The 28 other historical paths were not recreated.

The freestanding build initially demonstrated that the locked Mbed TLS dependency was absent. The repository’s tracked lock/profile and bootstrap script specify Mbed TLS `0fe989b6b514192783c469039edd325fd0989806` (4.1.0) and TF-PSA Crypto `29160dd877d29658279fd683b2ae57b320ddcf09` (1.1.0), so the tracked bootstrap was used in this REXX checkout only; all three patches verified. The isolated native runner was then configured to use Windows `cmd.exe` for Make recipes and the build passed.

During shell diagnosis, one `mingw32-make ... info` probe unexpectedly entered dependency recipes under the default ignored `kernel/build/amd64` directory. The exact process tree was stopped. Generated files were left intact; no cleanup was run. The successful qualification used the runner’s isolated `build/rexx/rx37/native-amd64-*` output root. No source or file in `E:\dev\guideXOSServer` was changed by RECOVERY2.

## Evidence

New run records are separate from historical RX37 evidence under `docs/rexx/evidence/recovery2/`. The compact qualification summary and principal logs are:

- `docs/rexx/evidence/recovery2/qualification-summary.json`
- `docs/rexx/evidence/recovery2/hosted-rx37-console.log`
- `docs/rexx/evidence/recovery2/sanitizer-rx37-console.log`
- `docs/rexx/evidence/recovery2/native-amd64-console.log`
- `docs/rexx/evidence/recovery2/native-amd64/native-link-evidence-79fb56c7653c42c58037c9b14a283fe9.json`
- `docs/rexx/evidence/recovery2/mbedtls-bootstrap.log`
- `docs/rexx/evidence/recovery2/protected-artifacts-e-checkout.json`

Full per-target sanitizer output folders were retained locally in the RX37 evidence tree. Their console summaries, runner metadata, and root artifact-preservation records are included with this report. They do not establish Server runtime or guest qualification.
