# NDB-DURABILITY2 — Native guest qualification

**NDB_DURABILITY2_PARTIAL**. Hosted storage and SQL checks passed. The guest candidate failed to compile against the available SQL checkout, and the build list contains only the read service. No guest acceptance, crash recovery, or physical power-loss durability was established.

## Baseline and isolation

The actual DURABILITY1 worktree was `D:/dev/guideXOSServer_NDB_DURABILITY1`, branch `codex/NDB-DURABILITY1`, clean at `7cb284d27ab04b8e5451dc76a453b81f143b9d0e`. Its report and commits db813c19 and 68e95550 are present. Git fsck completed with exit 0, with one dangling commit reported on the initial full scan. The no-dangling scan also passed.

The shared repository has origin `git@github.com:guideX/guideXOS-Server.git`. The original `NATIVE_DB_STORAGE` branch is at 9a4f61c827d09647bbbc75be1054fd065a6bb937 with zero ahead/behind against its local tracking ref. The registered R2 worktree remains at c6da8ecb. No remote refresh was performed. No other process referencing the DURABILITY1 checkout was found apart from the inspection command.

Created `D:/dev/guideXOSServer_NDB_DURABILITY2` on `codex/NDB-DURABILITY2` at the DURABILITY1 SHA. The branch has no upstream. Existing checkouts were left unchanged.

## Guest contract

The kernel Makefile enables `gx_native_sql_read_service`, the index page provider and portable page/index code with `GX_NATIVE_SQL_READ_QUALIFICATION=1`. The application service accepts only read-only opens of approved identities. Its close releases an owner session. This does not create a writable SQL transaction or establish a WAL commit. The production C bridge exists independently and delegates to VFS, FAT32, block device and the registered transport. It checks transfer sizes and propagates flush and close errors. ATA PIO flush checks device completion; missing block flush callbacks fail closed. RAM disk synchronization is volatile. NVMe lacks a flush callback.

The hosted SQL engine appends transaction records and synchronizes the WAL before acknowledging commit. Database flush precedes WAL checkpoint; recovery redoes committed pages and flushes before checkpoint. A failed WAL sync can leave a commit record with an uncertain outcome. A torn checkpoint header can prevent reopen. FAT metadata changes are not atomic and can leak clusters or leave mirrors inconsistent after failure.

SQL Database::close resolves an active transaction, attempts flush and closes handles with first-error reporting. VFS closes writable handles with a flush. Kernel desktop `perform_shutdown` and `perform_restart` directly exit/reset. No coordinated writer admission stop, drain, database close, filesystem sync and device flush barrier was demonstrated. A clean exit would not establish that ordering.

## Build and evidence

Logs and hashes are under `D:/dev/NDB_DURABILITY2_EVIDENCE`; `log-hashes.json` inventories the logs. Toolchain was MinGW GCC 15.2.0, GNU Make 4.4.1 and CMake 4.3.1. Commands below ran from the new worktree unless indicated.

```powershell
$e = 'D:/dev/NDB_DURABILITY2_EVIDENCE'
foreach ($s in @('run-ata-flush-status-test','run-ata-flush-propagation-test',
 'run-vfs-file-resize-test','run-native-database-file-bridge-test',
 'run-block-device-generation-test')) {
  powershell -NoProfile -ExecutionPolicy Bypass -File "scripts/$s.ps1" -OutputPath "$e/$s.exe"
}
cmake -S D:/dev/guideXOSSQL -B "$e/sql-build" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$e/sql-build" --target database_transaction_test database_wal_portable_test database_wal_recovery_portable_test -j 4
$env:TEMP = Join-Path $e ('sql-temp-' + [guid]::NewGuid().ToString('N'))
$env:TMP = $env:TEMP
New-Item -ItemType Directory $env:TEMP
ctest --test-dir "$e/sql-build" -R '^(database_transaction_test|database_wal_portable_test|database_wal_recovery_portable_test)$' --timeout 600 --output-on-failure
powershell -NoProfile -ExecutionPolicy Bypass -File tests/test-ndb-disposable-fixture.ps1 -EvidenceDirectory $e
```

Storage logs show 21/21 ATA status, 14/14 propagation, 171/171 VFS resize, 53/53 bridge and 5/5 block generation. SQL isolated run passed 3/3. The first SQL run used the default TEMP and was stopped during the long stress test. That test contains a wildcard deletion of .gxdb and .gxwal in its fixed TEMP subdirectory. Whether any pre-existing files there were affected was not established. Subsequent execution used a new dedicated TEMP directory.

The initial kernel build lacked Mbed TLS. The pinned dependency was reconstructed into the isolated worktree using `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/bootstrap-mbedtls.ps1 -Install -StagingRoot D:/dev/NDB_DURABILITY2_EVIDENCE/mbedtls-bootstrap`. Profile verification passed, with three patches. The default shell caused make recipe errors. From `kernel` the retry used

```powershell
mingw32-make ARCH=amd64 BUILD_DIR=build/ndb-durability2 GX_NATIVE_SQL_READ_QUALIFICATION=1 GX_SQL_DATABASE_ROOT=D:/dev/guideXOSSQL 'SHELL=cmd.exe' -j 4
```

`kernel-build-cmd.log` records the failure in native_sql_application_service.cpp. Server expects `GX_NATIVE_SQL_INDEX_ROWS_EDGE64` and `GX_NATIVE_SQL_COMPARE_SIGNED_ASCENDING_NO_NULLS`. SQL at fb6c01e4de54db1fd6a28cc69ab1f76f271cb080 provides EDGE32 and SIGNED_ASCENDING_NULLS_FIRST. The earlier Server source reconstruction has unverified ancestry. No complete kernel, boot medium, writable guest candidate or disk manifest was produced. There was no guest boot command.

## Fixture foundation and admission

`scripts/verify-ndb-disposable-fixture.ps1` checks a declared purpose, local path under a supplied root, image extension, reparse-point ancestry, length and SHA-256. Its deterministic test creates a new four-byte file in a unique evidence directory and checks rejection of wrong hash, length, purpose and location. This file is a verifier test input, not a bootable disk. The test directory and manifest are retained under the evidence root. The verifier does not reserve QAC, prove file provenance, hold the file open after verification, or launch anything. A future runner must independently create the disk, bind its identity and prevent replacement before launch.

Read-only QAC census used `D:/dev/QAC_RECOVERY1_CLI/GuideXOS.QAC.Cli.exe status` and `list`, plus Win32_Process inspection. The observed foreign-to-this-phase managed reservation was e5c13880d2264e05802942c1b6ebef60, owner PID 32400, QEMU PID 4908. No reservation was requested or released. Final status still reported one managed session. No other session was changed. The candidate was unavailable, so admission was not attempted.

## Gates

| Gate | Result | Evidence |
|---|---|---|
| A | PASS | Baseline SHA, worktrees, Git fsck and report above |
| B | PARTIAL | Source trace identifies read-only guest and independent writable bridge |
| C | FAIL | kernel-build-cmd.log shows SQL API mismatch; hosted suites pass |
| D | PARTIAL | Fixture verifier test passes; no boot disk or launcher |
| E | BLOCKED | QAC managed session observed; no admission or launch |
| F | BLOCKED | Writable SQL engine absent from guest build |
| G | BLOCKED | No independent boots or persisted records |
| H | BLOCKED | Hosted SQL recovery tests pass; native injection unavailable |
| I | PARTIAL | Close and reset paths traced; no coordinated shutdown barrier |
| J | PARTIAL | SQL main is clean at fb6c01e4; Disk Manager is clean at 723046ff; Server API reconciliation pending |
| K | PASS | Scoped local changes and retained logs; no push, merge or phase marker change |

## Next phase

Reconcile the Server read service API with its owning SQL revision first. Establish a freestanding writable SQL adapter and allocator contract in the owning SQL track. Add a bounded guest diagnostic with operation, sync, close and recovery markers, plus a shutdown barrier with explicit error handling. Then create a fresh disposable disk, record candidate and disk hashes, and run independent QAC-admitted boots and bounded fault scenarios. Preserve copies and verify release of only phase-owned resources. Virtual disk results cannot establish physical power-loss durability.
