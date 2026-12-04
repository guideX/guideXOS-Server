# RECOVERY5 sanitizer investigation

## Replayed RX37 sanitizer phase

The current REXX_SUPPORT checkout was at f2877f322dc391eb5677e5ec80c8653b1b3542cd on branch REXX_SUPPORT. Both RX37 sanitizer runs used fresh, isolated build roots and a protected-artifact manifest matching the three tracked root .obj files. The guard reported all three unchanged.

| Check | Result |
| --- | --- |
| MSVC AddressSanitizer build | All 36 targets built |
| Clang UndefinedBehaviorSanitizer build | All 36 targets built |
| First run target | rx1_runtime passed in each run |
| First failing target | rx1_cli.exe --help, exit 1, not timed out |
| Captured stdout/stderr | 0 bytes / 0 bytes in both runs |
| Sanitizer diagnostic | None captured |
| Retained-binary replay | Both binaries reproduced exit 1 with 0-byte stdout/stderr |

The AddressSanitizer build used MSVC 19.51.36263, tool path version 14.51.36231. The version-only cl /Bv probe also emitted D8003 because the compiler was invoked without a source file; the actual sanitizer target builds completed. The UndefinedBehaviorSanitizer build used clang-cl 22.1.8.

The test driver forwards argc/argv to guide_rexx_main. In the current REXX_SUPPORT source, --help is handled by the usage writer and is intended to return the success status when output succeeds (rexx_cli.c:414-422). The observed exit 1 and empty streams do not identify whether failure occurs during CRT/sanitizer startup, standard output initialization, or the runner contract. That explanation is only a hypothesis; no source-level sanitizer finding was produced.

The failures are preserved with each rx1_cli.exe, hash, run status, empty output files, compiler-version log, build/run log, preservation report, and direct replay in evidence/recovery5/sanitizer-address and evidence/recovery5/sanitizer-undefined.

## Scope limits

These runs stop at the first failing plan. Later sanitizer test executables were built but were not run by the scripts. Kernel-specific REXX VFS, output, allocator, private-stack, interrupt, and page-table bridges were not built under these hosted sanitizer drivers. Bridge-specific sanitizer coverage remains open. Do not report ASan or UBSan as passing; do not interpret the empty logs as proof of a clean run.
