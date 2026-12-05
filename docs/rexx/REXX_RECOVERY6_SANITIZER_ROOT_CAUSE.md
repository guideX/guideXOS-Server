# RECOVERY6 sanitizer CLI root cause

## Finding

The RX37 sanitizer command was a valid smoke test. RX1 CLI documents successful `--help` as exit 0, and the RX37 runner correctly captured and propagated the child exit status. The same behavior reproduced through direct execution and the runner-shaped process invocation, with the same working directories and redirected stdout/stderr. No ASan or UBSan diagnostic was emitted.

The interpreter defect was in usage rendering. The formatter assembled the three-line usage text, including three copies of `argv[0]`, in a fixed 512-byte scratch buffer. Its required size was 88 + 3 × the byte length of `argv[0]`. At a short executable path the requirement was below 512 bytes and `--help` returned 0. At a 153-byte path the requirement was 547 bytes; formatting failed, producing exit 1 and empty stdout/stderr. The behavior was identical in retained ASan, UBSan, and unsanitized binaries. The original CLI executable hash and replay details are in the sanitizer evidence directory.

## Correction and regression

`rexx_cli_print_usage` now writes the three literal fragments and program-name slices through the output writer instead of assembling a long composite string. It preserves the existing documented return codes and output. `tests/rexx_recovery6_cli_usage_test.c` exercises a long `argv[0]` and checks the successful exit and exact three-line output. The hosted version passed.

Retained pre-fix binaries passed with short executable paths and failed at the long path:

| Binary | Short path / bytes / result | Long path / required / result |
| --- | --- | --- |
| ASan | 34 bytes / 195 stdout bytes / exit 0 | 153 bytes / 547 bytes required / exit 1, no output |
| UBSan | 36 bytes / 201 stdout bytes / exit 0 | 153 bytes / 547 bytes required / exit 1, no output |
| Unsanitized | 38 bytes / 207 stdout bytes / exit 0 | 153 bytes / 547 bytes required / exit 1, no output |

This isolates the defect to path length crossing the formatter capacity. The first replay attempt could not start ASan because its runtime DLL directory was absent from the child PATH; the recorded replay sets that directory explicitly. It then reproduced the same short-pass/long-fail behavior, with no sanitizer report.

## Requalification

On the disposable RX38 source clone at `C:\r6`, the corrected CLI completed both full RX37 sanitizer runs: ASan built 36 targets and passed 36 hosted tests; UBSan built 36 targets and passed 36 hosted tests. In both runs `rx1_cli --help` returned 0. The sanitizer suite summary, per-target logs, result manifests, and artifact-preservation records are under `evidence/recovery6/sanitizer/rx37-address/` and `evidence/recovery6/sanitizer/rx37-undefined/`.

Separate bridge harnesses instrumented the C and C++ private-stack, allocator, admission, OS-I/O, and output sources with MSVC ASan and clang-cl UBSan. Both tests returned 0. The NASM stack-switch and probe objects were linked but were not instrumented; the bridge result record states this boundary. The Regina differential reference was unavailable, so 196 local corpus executions ran and zero reference comparisons ran. This is `NOT_RUN`, not a sanitizer failure.

Evidence: `evidence/recovery6/sanitizer/cli-controls/1966097bc7c046129c13af64a2267ffd/`, `evidence/recovery6/sanitizer/rx37-summary.json`, and `evidence/recovery6/sanitizer/private-stack-bridge/result.json`.
