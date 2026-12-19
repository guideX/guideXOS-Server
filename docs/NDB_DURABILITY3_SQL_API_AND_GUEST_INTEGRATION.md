# NDB-DURABILITY3 — SQL API and guest integration

**NDB_DURABILITY3_PARTIAL**

The six-index read integration builds against the recovered SQL interface. A
hosted test exercises the actual SQL database and transaction facade through
the Server file bridge. The freestanding writable SQL facade and guest
scenario remain open. QAC admission was deferred because no writable guest
candidate passed the offline gate.

## Baseline and ownership

The clean DURABILITY2 worktree at
`D:/dev/guideXOSServer_NDB_DURABILITY2` was at
`9ba75639770f525537a6cdbddbd52e097ffaa095` on
`codex/NDB-DURABILITY2`, with no upstream. The shared Server origin is
`git@github.com:guideX/guideXOS-Server.git`. Git fsck with
`--no-reflogs --no-dangling` passed. No applicable AGENTS.md was found.
The only ignored DURABILITY2 directories reported were `kernel/build/` and
`third_party/mbedtls/`. No other process referencing that checkout was
identified. The prior R3BM Server source reconstruction has unverified
ancestry, as recorded in the DURABILITY1 report.

The isolated worktree is `D:/dev/guideXOSServer_NDB_DURABILITY3` on
`codex/NDB-DURABILITY3`. The four local commits after
`9a4f61c827d09647bbbc75be1054fd065a6bb937` include the DURABILITY1
block fix and tests, DURABILITY1 report and DURABILITY2 fixture verifier
and report. Both reports and the verifier are present. Other worktrees
were left unchanged. Server main checkout
`D:/dev/guideXOSServer` was clean at
`b5608484bd0c6be3aa6e2869b364a23bd409648e`; the R2 worktree was
clean at `c6da8ecb371ec8d52cfb4b23920b7d24d55b6f6a`.
Disk Manager was clean at `723046ff6f90641a87330e7d2774dedcb6dfd3a7`
on `DISK_MANAGER_IMPROVEMENTS`, tracking its local origin ref.
No remote refresh was performed.

SQL main was clean at `fb6c01e4de54db1fd6a28cc69ab1f76f271cb080`,
tracking origin/main with zero ahead or behind. The separate clean
`E:/dev/guideXOSSQL_RECOVERY_R3BM` checkout was at
`1d2c3c7747b922f36008cc5e028d4509e2c27c59`. Its R3BM report identifies
the six-index contract and its Edge64 provenance. The SQL repository's
recovery branch contains `3407f5f89caec2583e27822d290cd653e998e0c1`
and `bd85eb66b2e9ec927a605ffea08ca2822890c18b`, based on main
`fb6c01e4`. A separate phase-owned clone at
`D:/dev/NDB_DURABILITY3_EVIDENCE/sql-r3bm` was checked out at
`bd85eb66`. Its entire `database/` directory compared equal to the
recovery checkout's directory. The latter report identifies the accepted
Edge64 reference implementation `977cf778d910c4dcb6c9f96187dea2fcf102a07c`.
No separate SQL checkout was edited.

## Shared TEMP incident

The retained `sql-ctest.log` identifies
`C:/Users/guideX/AppData/Local/Temp/gxos_gxdb_sql3_tests` as the
initial test directory. SQL `tests/database_transaction_test.cpp`,
lines 77–95 and 2459–2468, selects TEMP, then TMP, then `.`, appends
`gxos_gxdb_sql3_tests`, and executes `del /q "<dir>\\*.gxdb" >nul 2>nul`
followed by the equivalent `*.gxwal` command through `std::system`.
The initial DURABILITY2 command used the default TEMP. Its report records
an interrupted stress test. The isolated rerun passed 3/3.

No before-cleanup inventory or deletion audit was found in the retained
evidence. The read-only current inventory in
`shared-temp-current-inventory.txt` contains two stress files dated during
the earlier run. Whether pre-existing files were deleted **cannot be
determined**. No restoration or shared TEMP cleanup was attempted.
All DURABILITY3 test runs used phase-owned directories under
`D:/dev/NDB_DURABILITY3_EVIDENCE/temp`. The fixture test used a fresh
GUID directory directly under the same evidence root.

## API reconciliation

The failing build used SQL main `fb6c01e4`. In
`kernel/core/native_sql_application_service.cpp`, the static assertion at
line 45 required `GX_NATIVE_SQL_INDEX_ROWS_EDGE64` and catalog validation
at line 334 required `GX_NATIVE_SQL_COMPARE_SIGNED_ASCENDING_NO_NULLS`.
Both names were absent from main's
`database/native/gx_native_sql_read_service.h`. The full reproduction
is in `build-fb6.log`.

| Boundary | Decision |
|---|---|
| Index identities | R3BM adds Edge64 ID 5 while retaining Edge32 ID 6. Both remain distinct. |
| Comparison | R3BM adds signed ascending without NULLs, value 4, for Edge64. Existing nullable comparisons retain their values. |
| Read operations | Edge64 and Edge32 support point lookup. Unsupported ranges remain rejected. |
| ABI and ownership | Public callback signatures and structures are unchanged. Read sessions belong to the Server app context. SQL opens and closes the approved immutable image for each read. |
| Validation | Server now statically checks both edge identities and all directly published comparison values. The existing runtime catalog checks remain in force. |
| Storage format | No format, root mapping, or migration changes were made. |

The writable SQL facade uses `NativeDatabaseFileSystem` and copies its
`NativeDatabaseFileApi` table. The new Server adapter binds every callback
to the production `gx_db_file_*` bridge and checks status and open-mode
values at compile time. The bridge owns native handles, rejects stale
handles and unsupported growth, and consumes a handle on close even on
failure. The SQL filesystem must outlive its database. Read, write,
resize and flush return booleans at the SQL file interface, so detailed
bridge errors for those operations are reduced to failure by SQL. Open,
size and close return `DbResult`. SQL serializes database operations using
its recursive mutex. The bridge uses seek/read-or-write/restore on shared
handle state and requires serialization of access to each handle.

The adapter includes the hosted SQL header and is currently used by the
hosted test only. It is not linked into the kernel. The actual SQL facade
uses standard strings, vectors, smart pointers, recursive mutexes and
exception handling, and uses the hosted allocator. A compile probe with
the kernel's `-nostdinc++` fails at `<memory>` in
`database_native_io.h`. See `freestanding-native-io-probe.log`.
The portable SQL page and WAL components alone do not supply a complete
writable database facade.

## Hosted integration and ordering

`scripts/run-native-sql-file-adapter-test.ps1` links the genuine SQL
`gxos_database` library and Server `native_database_file.cpp` with the
existing test's mock VFS. It creates a database, stages and commits a
catalog change, closes, reopens and checks the catalog. It injects a
VFS flush timeout during a second commit and checks that commit fails.
Invalid modes, truncation flags and null output are rejected. The test
also checks handle release. The final run passed 104 checks.

The hosted trace in `adapter-test-final.log` shows WAL writes, WAL flush,
database writes, database flush, WAL header write, WAL truncate and WAL
flush in that order. Assertions check WAL flush before database writes
and database flush before WAL truncation. This uses a mock VFS and does
not establish FAT or guest persistence. A failed WAL sync can leave
commit bytes present, so the outcome of that transaction may be uncertain
until recovery. SQL checkpoint header writes can tear.

SQL `Database::close` rolls back an active transaction, attempts
`flush`, closes WAL and database handles, and returns the first error.
`Database::flush` flushes the buffer before checkpointing the WAL.
The bridge calls VFS flush, which propagates FAT and block flush errors.
The desktop shutdown and restart paths in `kernel/core/desktop.cpp`
directly perform platform exit or reset. No coordinated writer admission
stop, drain, filesystem sync or device flush barrier is established.
No shutdown behavior was changed.

## Build and evidence

Evidence root `D:/dev/NDB_DURABILITY3_EVIDENCE` contains full command
output logs, the isolated SQL clone and build, test executables and
fixture-test directory. Toolchain was MinGW GCC 15.2.0, GNU Make 4.4.1,
CMake 4.3.1 and Ninja 1.13.2. The pinned Mbed TLS dependency was
bootstrapped into the new worktree with
`scripts/bootstrap-mbedtls.ps1 -Install` and a phase-owned staging root.

From `kernel/`, the failing reproduction used

```powershell
mingw32-make ARCH=amd64 BUILD_DIR=build/ndb-durability3-repro GX_NATIVE_SQL_READ_QUALIFICATION=1 GX_SQL_DATABASE_ROOT=D:/dev/guideXOSSQL 'SHELL=cmd.exe' -j 4
```

The successful read-only kernel build used

```powershell
mingw32-make ARCH=amd64 BUILD_DIR=build/ndb-durability3-r3bm GX_NATIVE_SQL_READ_QUALIFICATION=1 GX_SQL_DATABASE_ROOT=D:/dev/NDB_DURABILITY3_EVIDENCE/sql-r3bm 'SHELL=cmd.exe' -j 4
```

`build-r3bm.log` and `build-r3bm-final.log` record the build.
The linked PE contains `gxNativeSqlExecuteRead` and `gx_db_file_open`.
No writable SQL facade is linked and no boot package was produced.
The ELF SHA-256 is
`2447AE66F5FBB82CFC8A2905E7B0FFE0C8B4DD9EB20E7466DD8A76A1113B970E`.
The PE SHA-256 is
`C0CAF94E9AF49959A6C7B4227EDE41EC4A67C87CDDEACD5B6C787B8AEA574350`.
Both are under `kernel/build/ndb-durability3-r3bm/bin/`.
The hosted SQL library SHA-256 is
`23EABE4F29DCE1443CF7DF7AD105692417F34AD3E2E415D583202F1A6A01CF3A`.

SQL was configured with `cmake -S <sql-r3bm> -B <sql-build> -G Ninja
-DCMAKE_BUILD_TYPE=Release` and built with `cmake --build <sql-build>
--target gxos_database database_transaction_test database_wal_portable_test
database_wal_recovery_portable_test database_native_io_test -j 4`.
The WAL page test target was built separately after the first CTest run
reported its executable missing. The isolated CTest retry passed all
five targets. The initial adapter build used an include path that shadowed
hosted stdio; switching to quote-only include paths fixed it. Logs retain
both attempts.

The storage scripts `run-ata-flush-status-test`,
`run-ata-flush-propagation-test`, `run-vfs-file-resize-test`,
`run-native-database-file-bridge-test` and
`run-block-device-generation-test` passed 21/21, 14/14, 171/171,
53/53 and 5/5 respectively. Each used a phase-owned TEMP and output path.
`tests/test-ndb-disposable-fixture.ps1` passed the verifier's negative
cases. Its four-byte image is a verifier input, not a bootable disk.

## Admission and gates

Read-only QAC census used
`D:/dev/QAC_RECOVERY1_CLI/GuideXOS.QAC.Cli.exe status` and `list`.
The first census showed the coordinator online with zero QEMU processes
or reservations. The final census showed one managed Server acceptance
session and one QEMU process, owned by another session. The final
status and list are retained in `qac-final-status.log` and
`qac-final-list.log`. No reservation was requested, no guest launched
and no phase-owned QAC resource required release. The other session
was left unchanged. No physical storage operation was performed.

| Gate | Result | Evidence |
|---|---|---|
| A Repository | PASS | Clean baseline, fsck, worktrees and revisions above |
| B Shared TEMP | PARTIAL | Cleanup code and current inventory identified, prior effects unknown |
| C API reproduction | PASS | Two compiler errors reproduced with SQL main |
| D Reconciliation | PASS | Recovered contract builds, metadata assertions and hosted adapter tests pass |
| E Writable guest | PARTIAL | Hosted facade/bridge test passes; freestanding facade missing |
| F Build and regressions | PARTIAL | Read kernel and hosted suites pass, writable kernel unavailable |
| G Fixtures | PARTIAL | Verifier tested, no bootable writable candidate or guest disk |
| H QAC | BLOCKED | Admission deferred at offline candidate gate |
| I Cross-boot | BLOCKED | No independent boots |
| J Recovery | PARTIAL | Hosted WAL tests and flush failure passed, native recovery untested |
| K Shutdown | PARTIAL | Hosted ordering observed, kernel shutdown barrier absent |
| L Cross-track | BLOCKED | SQL freestanding writable API and runtime required |
| M Closure | PASS | Scoped local changes and retained evidence, no push or merge |

## Next phase

In the SQL track, define a freestanding writable database/session API with
an explicit allocator, ownership and serialization contract, using the
existing portable page, transaction and WAL code. Specify uncertain commit
outcomes, recovery and cleanup failures. Expose a provider contract
independent of hosted standard-library types. Integrate the Server bridge
with that contract and test it through writable FAT32/VFS/block operations.
Add writer admission and a shutdown drain with observable sync results.
Only after the writable candidate and disposable fixture gates pass,
obtain exclusive QAC admission for separate write/read boots and bounded
failure scenarios. Virtual results will not establish physical power-loss
durability.
