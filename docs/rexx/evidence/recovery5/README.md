# RECOVERY5 evidence index

## Build and compiler reports

- freestanding-stack-audit.log/status.json records the initial opt-in build. Compilation completed; linking failed because the configured x86_64-w64-mingw32-ld alias was not installed.
- freestanding-stack-audit-link-retry.log/status.json records the same isolated build directory with LD=ld. Both PE and ELF links completed, exit code 0.
- stack-usage/integration contains 14 fresh .su files and their 14 .ci graphs from the exact integration source. The .su files compare byte-for-byte with RECOVERY4.
- source-current-compiler-reports-integrationflags.log/status.json records the current REXX_SUPPORT source compile: ten C translation units, -O2, freestanding AMD64 integration flags, 36 indirect-call records.
- stack-usage/source-rexx-support contains those current-source .su/.ci reports. source-snapshot-differences.json records the three C/headers that differ from the integration snapshot.
- source-current-compiler-reports.log and source-current-compiler-reports-o2.log are earlier successful report-only passes with different flag sets. The integrationflags pass is authoritative for the source cross-check.

## Hosted and sanitizer runs

- source-hosted/hosted-rx37.log/status.json records the RX37 hosted run: 4,203 RX37 assertions, 28/28 CLI cases, and zero RX37 assertion failures.
- source-hosted/preservation contains the hosted artifact-guard preflight and final reports. The post-sanitizer-root-artifact-check.json independently confirms the three tracked root object files retain their baseline hashes after both sanitizer attempts.
- sanitizer-address and sanitizer-undefined preserve each failed rx1_cli.exe, its PDB when emitted, SHA-256, compiler-version output, run stdout/stderr/status, build/run wrapper log, artifact-preservation report, and direct replay status.
- Both retained binaries reproduce exit code 1 for --help with empty stdout/stderr. This is a failed smoke attempt with no sanitizer diagnostic, not a passing sanitizer result.

## Scope

The report set is diagnostic only. It does not include QAC, a QEMU/native guest run, a release ISO, or a Mainline merge. No recovery output replaced the source checkout's pre-existing untracked evidence.
