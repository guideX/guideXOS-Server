# RECOVERY6 offline acceptance

## Result

**Outcome A: RECOVERY6 scope accepted.** The sanitizer CLI failure has a source-level root cause and regression fix; the indirect-call totals are reconciled against preserved raw reports; the current production shell reachability and candidate callback targets are documented; non-reentrant private-stack admission is implemented and hosted-qualified; and a source-grounded guarded-stack implementation contract is ready for the next phase.

This acceptance does not enable production REXX, certify a cumulative stack maximum, or implement preventive kernel guard pages or safe exception delivery.

## Checks

| Check | Result | Evidence or limit |
| --- | --- | --- |
| Retained sanitizer CLI controls | PASS | Original ASan, UBSan, and unsanitized binaries pass at short argv[0] and fail at 153-byte argv[0] with 547 required bytes. Direct and runner-shaped executions agree. |
| CLI root-cause regression | PASS | Long argv[0] usage regression checks exit 0 and exact output. |
| Full RX37 ASan | PASS | 36 targets built, 36 hosted tests passed; corrected `rx1_cli --help` exit 0. |
| Full RX37 UBSan | PASS | 36 targets built, 36 hosted tests passed; corrected `rx1_cli --help` exit 0. |
| Differential reference corpus | NOT RUN | 196 local executions; Regina reference executable unavailable. |
| Private-stack bridge ASan/UBSan | PASS | Separate MSVC ASan and clang-cl UBSan hosted harnesses each returned 0. C/C++ objects were instrumented; NASM switch/probe objects were linked but not instrumented. |
| Admission and private-stack tests | PASS | Sequential, nested callback, registration mutation, allocator failure/reuse, concurrent thread denial, cleanup, canary, and RSP-restoration coverage. |
| Recovery3 shell/VFS bridge regression | PASS | Real CLI callback on private stack; ADDRESS allowlist and malformed input RC 127; mocked VFS path/open/read/error/close/cleanup; shell command RC 127. |
| Source-current RX37 hosted suite | PASS | 4,203 focused assertions, zero failures, 28/28 CLI cases; RX32–RX35 fixtures pass. Four protected root `.obj` artifacts and sentinel remained unchanged. Console transcript was not saved; preservation manifests are saved. |
| AMD64 opt-in build | PASS | PE and ELF linked with 15 REXX C/C++ objects. Artifact sizes and hashes are in `evidence/recovery6/freestanding-amd64-result.json`. |
| Current stack report build | PASS | 15 translation units; 30 `.su`/`.ci` reports; 318 function records. This is static frame evidence, not a cumulative bound. |
| Default-off isolation | PASS | `REXX_INTEGRATION=0` dry-run compiles no REXX sources or objects. Makefile default remains 0. |
| Production shell | PASS / DISABLED | `shell_cmd_rexx` and line wrapper keep RC 127 before interpreter entry. |
| Mainline and original checkout | PASS / PRESERVED | Mainline checkout was not edited or merged. The original recovered REXX source checkout was not modified; only its retained binaries were read/copied into isolated replay directories. |

## Excluded work and remaining gate

No QAC, QEMU, guest boot, release ISO, Mainline merge, or production shell enablement was performed. The next phase must implement a guarded per-invocation CPL0 mapping, page-safe compiler stack probing, #PF/#DF emergency-stack entry and terminal fault behavior, cumulative callback/service accounting, and native paging/exception contract tests. Only after those checks pass may a separately reviewed change consider shell enablement.
