# NDB-DURABILITY5 — Freestanding SQL runtime integration

**NDB_DURABILITY5_PARTIAL**

The native WAL record reader now uses the same Server file bridge as the
writer and the SQL portable scanner. The native kernel links with both.
The real writable SQL facade still cannot compile freestanding. No guest
candidate, QAC reservation or guest launch was made.

## Baseline and preservation

The Server baseline was `d9d9c1b4e66071d48dd4fc5358d0013da33a47fe`
on `codex/NDB-DURABILITY4`. Its tracked and untracked status was clean,
with ignored `third_party/mbedtls/`. `git fsck --no-reflogs
--no-dangling` passed. The DURABILITY4 report and all 38 entries in
`D:/dev/NDB_DURABILITY4_EVIDENCE/manifest.json` were checked. All hashes
matched. The origin was `git@github.com:guideX/guideXOS-Server.git`.
The branch had no upstream. No remote refresh was performed.

The isolated worktree is `D:/dev/guideXOSServer_NDB_DURABILITY5` on
`codex/NDB-DURABILITY5`, created at the baseline above. The shared Git
repository also lists the base, R1 and DURABILITY1–4 worktrees. The
preflight and local-only commit inventory are in
`D:/dev/NDB_DURABILITY5_EVIDENCE/preflight-and-environment.txt`.
The process census found no process using the DURABILITY4 worktree.
An unrelated Git dry-run fetch was left alone.

The SQL source is the clean detached
`D:/dev/NDB_DURABILITY3_EVIDENCE/sql-r3bm` at
`bd85eb66b2e9ec927a605ffea08ca2822890c18b`. The separate
`D:/dev/guideXOSSQL` main checkout was clean at
`fb6c01e4de54db1fd6a28cc69ab1f76f271cb080`, tracking origin/main.
Its other registered worktree is `E:/dev/guideXOSSQL_RECOVERY_R3BM`.
SQL was read only throughout.

## Runtime dependencies

The smallest reproductions compile the production translation units with
GCC 15.2.0 and `-std=c++14 -ffreestanding -nostdinc++ -nostdlib
-fno-builtin -fno-exceptions -fno-rtti`. Exact commands and diagnostics
are in the individual `database_*-probe.log` files in the evidence
directory. Each probe failed before linking.

| Dependency | Production operation and owner | Smallest next step |
|---|---|---|
| `<memory>` | Native I/O, engine, relational, transaction and WAL facade ownership in `database_native_io.h`, `database_engine.h`, `database_relational.h`, `database_transaction.h`, `database_wal.h` | SQL owner supplies explicit fallible ownership and file interfaces for one database session, with deterministic close. Retain portable page and WAL code. |
| `<string>` | Header identity and result descriptions in `database_header.h` and `database_result.h` | SQL owner separates bounded status from hosted text, and accepts explicit identity and timestamp inputs. Test allocation failure and unique identity handling. |
| `<map>` | Text frontend in `database_sql.h` and related parser/index code | Optional for the first relational write. Keep text execution disabled until containers and numeric helpers have a freestanding contract. |
| Recursive mutex and guards | `Database::_operationMutex`, read views and transaction commit in `database_relational.cpp` and `database_transaction.cpp` | SQL owner defines session serialization and lock lifetime. Map to Server synchronization only after checking reentrancy and thread ownership. |
| Exceptions and hosted allocation | Relational and WAL recovery use `std::bad_alloc`, vectors and owned strings; hosted object undefined symbols are recorded in `relational-undefined.txt` and `transaction-undefined.txt` | SQL and shared runtime owners provide fallible allocation with matching release and bounded error results. Server heap alone does not supply object lifetime semantics. |
| Randomness and clock | Defaults in `database_header.cpp` use hosted random and chrono | SQL owner isolates defaults and accepts platform-supplied identity and time. Define uniqueness and unknown time policy before guest use. |
| Native file transport | `gx_db_file_*` maps to VFS and FAT | Server owns handles and error mapping. Serialize seek/read/restore and write sequences. File growth uses writes, shrink uses truncate. |

Portable `GxAllocator` callbacks own scanner scratch allocation and release.
The allocator context must outlive each call. The native reader borrows the
handle, preserves native read and size errors, and leaves handle closure to
its owner. The visitor borrows each payload until return. The caller must
serialize access and validate the WAL header before scanning. The adapter
does not validate transaction ordering, retain pages, replay or checkpoint.

## Storage contract and ordering

The hosted path is `Database::create/open` → `DatabaseEngine` →
`DatabaseFile` and `WriteAheadLog`. The database opens and scans the WAL
through its filesystem provider. A supported relational write uses
`Database::beginTransaction`, `Transaction::createTable` and
`Transaction::commit`. The transaction saves the catalog to its private
page overlay, appends BEGIN, PAGE_IMAGE, optional DB_HEADER and COMMIT,
then calls `WriteAheadLog::sync`. Only after a successful sync does it
install pages in the committed view. `Database::flush` flushes the
buffer and file before checkpointing and flushing the WAL. Close rolls
back an active transaction, flushes and closes the WAL and database,
returning errors. Reopen scans and replays committed WAL transactions.

`NativeSqlWalSink` writes SQL3 record bytes to a borrowed handle and
requires successful sync before publication. It has no publication or
replay logic. The new `scanNativeSqlWalRecords` routes reads into
`gxWalScanRecords`, which checks framing and CRC and reports incomplete
tails. SQL's hosted visitor additionally validates transaction sequence,
page images and database identity. Its recovered-page ownership and
replay coordinator remain unported. The native sink is still disconnected
from `Transaction::commit`. The hosted file adapter exercises the real
SQL facade through the Server bridge, but retains hosted SQL types.

Native writes and reads reject short I/O. A failed sink write or sync
latches recovery required. A failed sync can leave commit bytes on disk,
so the outcome may be uncertain. The caller must recover before reuse.
Abandoned streams also require recovery before reattachment. The scanner
never turns an I/O error into an incomplete tail. No native replay or
atomic commit acknowledgement is established by these tests.

## Builds and tests

Tools were GCC 15.2.0, GNU ld 2.46.0.20260210, GNU Make 4.4.1,
CMake 4.3.1 and Ninja 1.13.2. All outputs, TEMP, TMP, TMPDIR and
GX_NDB_FIXTURE_ROOT were placed under the new
`D:/dev/NDB_DURABILITY5_EVIDENCE/temp` directory. The pinned Mbed TLS
copy in this worktree was copied from the verified DURABILITY4
dependency and passed `verify-mbedtls-profile.ps1`. It is ignored by Git.
No shared TEMP cleanup was performed.

With `E=D:/dev/NDB_DURABILITY5_EVIDENCE`,
`S=D:/dev/NDB_DURABILITY3_EVIDENCE/sql-r3bm` and
`W=D:/dev/guideXOSServer_NDB_DURABILITY5`:

```powershell
cmake -S $S -B "$E/temp/sql-build" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$E/temp/sql-build" --target gxos_database database_transaction_test database_native_io_test database_wal_portable_test database_wal_page_portable_test database_wal_recovery_portable_test -j 4
ctest --test-dir "$E/temp/sql-build" -R '^(database_transaction_test|database_native_io_test|database_wal_portable_test|database_wal_page_portable_test|database_wal_recovery_portable_test)$' --output-on-failure
# From $W/kernel
mingw32-make ARCH=amd64 "BUILD_DIR=$E/temp/kernel-build" GX_NATIVE_SQL_READ_QUALIFICATION=1 GX_NATIVE_SQL_WAL_BOUNDARY=1 "GX_SQL_DATABASE_ROOT=$S" 'SHELL=cmd.exe' -j 4
# From $W
./scripts/run-native-sql-wal-sink-test.ps1 -SqlRoot $S -SqlLibrary "$E/temp/sql-build/libgxos_database.a" -OutputPath "$E/temp/wal-sink-verified.exe" -FreestandingObjectDirectory "$E/temp/wal-verified-objects"
./scripts/run-native-sql-file-adapter-test.ps1 -SqlRoot $S -SqlLibrary "$E/temp/sql-build/libgxos_database.a" -OutputPath "$E/temp/adapter-test.exe"
./tests/test-ndb-disposable-fixture.ps1 -EvidenceDirectory "$E/temp"
```

The SQL CTest selection passed 5/5. The hosted adapter passed 104
checks. The freestanding-object WAL harness passed 132 checks, including
SQL byte parity, native scan, invalid handle, size failure, short read,
allocation failure, corruption, torn tail, short write and failed sync.
It runs inside a hosted test process. `wal-sink-verified.log` records
the object compilation and hosted link commands. It does not execute
the writable SQL engine freestanding.

The scripts `run-ata-flush-status-test.ps1`,
`run-ata-flush-propagation-test.ps1`, `run-block-device-generation-test.ps1`,
`run-vfs-file-resize-test.ps1` and
`run-native-database-file-bridge-test.ps1` were run with
`-OutputPath "$E/temp/<test>.exe"`. Results were 21/21, 14/14, 5/5,
171/171 and 53 checks respectively. The fixture verifier accepted a
four-byte test input and rejected wrong hash, length, purpose and
outside-root paths. Logs are in the evidence directory.

The native kernel linked with the existing read qualification objects,
native file bridge and WAL sink, plus SQL `gx_wal_scan.cpp` and its
portable codec, allocator and array dependencies. Full compile and link
commands are in `kernel-build.log`; symbols are in
`kernel-wal-symbols.txt`. This is a partial kernel with no SQL facade
or guest write entry point. The production SQL facade probes failed at
missing standard headers, so a writable SQL link could not be reached.
No unresolved-symbol link result is claimed for that facade.

| Partial kernel artifact | SHA-256 |
|---|---|
| `temp/kernel-build/bin/kernel.elf` | `036B6C6EAC5950578A64DA59153CF9FEC8C75DA8FA7A068918E261B732F856C7` |
| `temp/kernel-build/bin/kernel.pe` | `2E1504F2656AFFD203C09243C4F59BCAAE5AD39A657C6E5C3E804045AE24B7BA` |

## Shutdown and device flush

The hosted WAL sync and database flush propagate errors to commit or
close. The adapter test injected a failed WAL flush. The native path
maps `gx_db_file_flush` to VFS, FAT, block flush and ATA cache flush.
ATA completion checks status errors, device fault, timeout and unexpected
DRQ. Unsupported block flush returns an error. VFS flush on non-FAT
mounts does not establish a device barrier.

`kernel/core/desktop.cpp:264,306` enters shutdown and restart without
a database writer drain or observable filesystem-wide sync barrier.
The candidate has no native database lifecycle to drain. The relevant
ATA, block, FAT, VFS and desktop files match DURABILITY1–4 byte for
byte. Local origin/main differs; no changes were merged. Shutdown
ownership must provide admission control, drain, flush results and an
observable failure policy before orderly shutdown can be qualified.

## Gates

| Gate | Result | Evidence or limit |
|---|---|---|
| A Baseline | PASS | Git integrity, clean baseline and 38 evidence hashes |
| B Dependencies | PASS | Seven production compile probes and ownership matrix |
| C Contract | PASS | Actual SQL ordering and native bridge compared |
| D Runtime integration | PARTIAL | Native record scan linked; SQL facade remains hosted |
| E Writable build | BLOCKED | Missing hosted headers; no writable engine linked |
| F Regressions | PASS | Hosted SQL 5/5, adapter and native storage tests |
| G Shutdown | PARTIAL | Device error path reviewed; shutdown barrier absent |
| H Provenance | PARTIAL | Kernel hashes and verifier tested; no bootable writable candidate or guest disk |
| I QAC and guest | BLOCKED | Deferred because the offline writable gate failed; no admission requested |
| J Independent boot | BLOCKED | No guest launched |
| K Failure and recovery | PARTIAL | Native scan and transport fault tests pass; native replay and guest failures untested |
| L Cross-track | BLOCKED | SQL runtime facade, recovery coordinator and shutdown lifecycle remain open |
| M Documentation | PASS | Scoped changes and local closure recorded in Git and evidence manifest |

The next phase should have the SQL owner implement and test one
freestanding single-writer session using explicit allocation, lock,
identity and error callbacks. Connect its WAL append and recovery paths
to the native bridge, then test create/write/sync/close/reopen and
failed publication. Coordinate shutdown with the Server owner before
requesting exclusive QAC admission. Use fresh, verified disposable
virtual disks for independent boots and failure tests.

No guest fixture or physical storage was used. The earlier shared-TEMP
deletion impact remains unknown. No before-cleanup inventory or deletion
audit was available. No physical power-loss durability is established.
The evidence manifest records retained logs and artifact hashes.
No push, merge or unrelated phase marker changes were made.
