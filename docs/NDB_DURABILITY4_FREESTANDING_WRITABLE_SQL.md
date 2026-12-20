# NDB-DURABILITY4 — Freestanding writable SQL boundary

**NDB_DURABILITY4_PARTIAL**

The Server now has an opt-in freestanding SQL3 WAL append transport over
the native file bridge. Its encoded records match the hosted SQL WAL writer.
The native kernel links the transport and portable SQL codecs. The SQL
transaction facade, recovery coordinator and relational engine remain hosted.
There is no writable guest SQL candidate. QAC admission and guest execution
were deferred.

## Baseline and preservation

The verified DURABILITY3 worktree was
`D:/dev/guideXOSServer_NDB_DURABILITY3`, branch `codex/NDB-DURABILITY3`,
at `ef68710483997d2e5f9e8dbb0adf02aa483240c0`. It had no upstream,
staged, modified or untracked files. Its ignored directories included
`kernel/build/` and `third_party/mbedtls/`. `git fsck --no-reflogs
--no-dangling` passed. No other process using the checkout was identified.
The shared origin is `git@github.com:guideX/guideXOS-Server.git`.
The worktree list also contained the Server base, R1, and DURABILITY1 and 2.
No remote refresh was performed.

The three DURABILITY3 commits after
`9ba75639770f525537a6cdbddbd52e097ffaa095` were
`b31b0818e1648170706be6ba6e74b6aaa07989ff`,
`a5865152f9b3cfe795b52a579ccad54e6e2b4c10`, and
`ef68710483997d2e5f9e8dbb0adf02aa483240c0`. The report, adapter and
test sources were present. All 48 entries in the DURABILITY3 evidence
manifest matched their SHA-256 hashes, including the report and kernel.
The retained adapter log showed 104 checks and the SQL CTest log showed 5/5.

The isolated worktree is `D:/dev/guideXOSServer_NDB_DURABILITY4`, branch
`codex/NDB-DURABILITY4`, created at the verified DURABILITY3 HEAD with
no upstream. SQL main was clean at
`fb6c01e4de54db1fd6a28cc69ab1f76f271cb080` on `main`, tracking
`origin/main`. The read-only recovered SQL source used here is the clean
`D:/dev/NDB_DURABILITY3_EVIDENCE/sql-r3bm` at
`bd85eb66b2e9ec927a605ffea08ca2822890c18b`. No SQL checkout was edited.
Git closure and artifact hashes are recorded in the phase evidence manifest.

## Temporary workspace and earlier cleanup

Phase evidence is under `D:/dev/NDB_DURABILITY4_EVIDENCE`. Build and test
commands set `TEMP`, `TMP`, `TMPDIR` and `GX_NDB_FIXTURE_ROOT` to its
`temp` directory. The first hosted SQL build used the phase-owned
`sql-build` directory; the final repeat used `temp/sql-build-isolated`.
Kernel outputs, test executables and the fixture-verifier input were placed
under `temp`. Logs and the copied kernel outputs are retained outside it.
The phase-owned build tree remains available for inspection. No recursive
cleanup was performed.

The DURABILITY3 inventory showed two stress files in shared TEMP. Its
report identified a SQL test cleanup that deletes `*.gxdb` and `*.gxwal`
from a shared directory. No before-cleanup inventory or deletion audit is
available. This phase found no new evidence establishing which earlier
files, if any, were deleted. No restoration was attempted.

## Dependency reproduction and ownership

The actual guest compiler was GCC 15.2.0 with `-ffreestanding
-nostdinc++ -nostdlib -fno-exceptions -fno-rtti -fno-builtin`.
`database_native_io.cpp`, `database_engine.cpp`,
`database_relational.cpp`, `database_transaction.cpp`, and
`database_wal.cpp` each failed at `<memory>`. `database_sql.cpp` failed
at `<map>` and `database_header.cpp` at `<string>`. Individual logs are
`*-probe.log`; `freestanding-native-io-probe.log` records
`fatal error: memory: No such file or directory`.

| Dependency | Actual path and ownership | Effect and disposition |
|---|---|---|
| File callbacks and positional I/O | SQL `NativeDatabaseFileSystem` → Server `gx_db_file_*` → VFS/FAT/block | Existing Server bridge supplies status, size, write, shrink, flush and close. It requires serialized handle access. The hosted adapter still uses SQL standard-library types. |
| Allocation and containers | `Database::create/open` → `DatabaseFile`, `Catalog`, `Transaction`, `WriteAheadLog`; SQL uses `unique_ptr`, `string`, `vector`, `new` and `bad_alloc` handling | Required for the current facade and its cleanup. Portable `GxAllocator`, arrays, page ownership and WAL codecs already work with explicit callbacks. They cover only part of the allocations. Server heap services exist, but an allocator alone cannot supply the hosted object and failure semantics. SQL owns the conversion. |
| Serialization and threads | `Database::_operationMutex`, `DatabaseReadView`, `Transaction::commit` and table operations use recursive mutexes and scoped guards | Required for consistent publication and lifetime. Server has synchronization primitives, but the SQL facade needs an explicit lock/ownership contract and a reviewed mapping. No no-op lock is safe. SQL owns the abstraction. |
| Error and exception model | `DbResult` owns a string, allocation paths in relational/WAL code catch `std::bad_alloc` | Required for failure propagation and cleanup. Server builds without exceptions. SQL must expose allocation failures and bounded errors through a freestanding interface. No success stubs were added. |
| Identity and time | `DatabaseFile::create` → `generateDatabaseId` and `currentUnixTimeNanos` in `database_header.cpp`, using `random_device`, `mt19937_64` and `chrono` | Defaults introduce hosted dependencies. Explicit create options can supply identity and time, but SQL must isolate the hosted implementations or accept platform callbacks. Identity uniqueness remains a correctness requirement. |
| SQL text, formatting and numeric helpers | `SqlEngine::execute` → tokenizer/parser/executor, AST and expression evaluation; `database_sql.cpp`, `database_sql_tokenizer.cpp`, `database_index.cpp` use hosted containers, algorithms and math | Text execution requires these features. A first relational transaction can omit the text frontend. Keep text, indexes and other optional features disabled until their contracts and runtime support are tested. No SQL behavior was replaced. |
| WAL encoding and scanning | SQL portable `gx_wal_record`, `gx_wal_page_image`, `gx_page_codec`, allocator/array and scanner | Encoding and native writes now build without hosted C++ headers. Recovery scanning and replay coordination remain SQL-owned. The portable scanner exists but is not wired into the Server writer. |

The missing hosted facade is a SQL repository dependency. The shared runtime
can provide reviewed allocation, locking and identity services where suitable.
The Server owns native file transport and shutdown integration. Compiler
flags alone cannot provide these contracts.

## Writable contract and implementation

The genuine SQL path is `Database::create/open` with a live
`NativeDatabaseFileSystem`, `Database::beginTransaction`, a supported
transaction operation such as `Transaction::createTable`, and `commit` or
`rollback`. A table insert can use the relational table API within the same
transaction. `Database::close` reports flush and close errors. Reopen scans
the sidecar and replays committed records before validating the base file.
The hosted test exercises create, catalog change, commit, close and reopen.
The SQL text frontend enters through `SqlEngine::execute`.

`Transaction::commit` saves changed catalog pages into the private overlay,
appends BEGIN, PAGE_IMAGE records, an optional DB_HEADER and COMMIT, then
syncs the WAL before installing committed page images. `Database::flush`
flushes the committed buffer before checkpointing the WAL. A failed WAL
sync can leave commit bytes on storage, so the outcome can be uncertain.
After a durable commit, a failed publication requires recovery. An
incomplete WAL is discarded only after validating the base file.
Read-only open reports recovery required for a committed WAL.

The filesystem outlives the database. SQL owns its file objects and the
Server bridge owns native handles. Closing consumes a handle even on error.
The hosted SQL facade uses a recursive per-database coordinator, with read
views released on their acquiring thread. The bridge's seek/I/O/restore
sequence needs serialized access. Existing SQL file methods reduce
read/write/resize/flush errors to booleans. Growth through truncate is
unsupported by the bridge. Callers must append through writes.

`NativeSqlWalSink` borrows an open handle and a copied allocator table.
The allocator context must outlive the attachment. The SQL owner validates
the WAL header and recovery state before attaching at the current file end.
The sink encodes SQL records, enforces append order and size limits, and
returns native and encoding statuses. A failed write or sync latches a
recovery requirement. The caller must check every result, recover abandoned
or failed streams before reuse, and detach before closing the handle. The
sink never closes the handle, publishes pages, checkpoints or recovers.
It is linked under `GX_NATIVE_SQL_WAL_BOUNDARY=1` and has no guest caller.
The production SQL transaction coordinator still needs integration.

## Build and tests

Tool versions were GCC 15.2.0, GNU ld 2.46.0.20260210, GNU Make 4.4.1,
CMake 4.3.1 and Ninja 1.13.2. The pinned Mbed TLS profile was bootstrapped
with `scripts/bootstrap-mbedtls.ps1 -Install -StagingRoot
D:/dev/NDB_DURABILITY4_EVIDENCE/temp/mbedtls-bootstrap -PythonPath python`.
Profile verification passed with Mbed TLS 4.1.0 and TF-PSA-Crypto 1.1.0.

With `E=D:/dev/NDB_DURABILITY4_EVIDENCE` and
`S=D:/dev/NDB_DURABILITY3_EVIDENCE/sql-r3bm`, the kernel command from
`kernel/` was

```powershell
mingw32-make ARCH=amd64 "BUILD_DIR=$E/temp/kernel-build" GX_NATIVE_SQL_READ_QUALIFICATION=1 GX_NATIVE_SQL_WAL_BOUNDARY=1 "GX_SQL_DATABASE_ROOT=$S" 'SHELL=cmd.exe' -j 4
```

The first attempt exposed missing `GxArray` declaration and
`isSupportedPageSize` include errors in the new sink. Both were fixed and
the retry linked successfully. Logs retain both attempts. The PE symbol
table contains `NativeSqlWalSink::begin/page/commit/sync`.
Linked SQL objects were `database_checksum`, `database_format`,
`gx_allocator`, `gx_array`, `gx_page_codec`, `gx_page_visit_set`,
`gx_index_boolean_key`, `gx_index_integer_key`, `gx_index_text_key`,
`gx_index_physical_key`, `gx_index_leaf_entry`, `gx_index_leaf_traversal`,
`gx_index_internal_node`, `gx_index_tree_descent`, `gx_index_lookup`,
`gx_native_sql_index_page_provider`, `gx_native_sql_read_service`,
`gx_wal_record` and `gx_wal_page_image`. The Server links
`native_database_file.o` and `native_sql_wal_sink.o`.

The kernel uses the Makefile's AMD64 freestanding flags, including
`-m64 -mcmodel=large -mno-red-zone -mno-mmx -mno-sse -mno-sse2`.
`kernel-build-retry.log` records complete compiler and linker commands.
Copied outputs under `candidate/` have SHA-256 hashes

| File | SHA-256 |
|---|---|
| kernel.elf | `6B332ACFD3DF489F6C9999EC9CCC2E75EC17B9D6A60238205A595BBAD6E0A20E` |
| kernel.pe | `6366B2E774B2D86A64AF5CEBCD65FA4DDE76049B694E63CDD696ECF4F93F2A08` |

These are partial integration kernels. No boot media or guest disk was
created. The SQL build and final CTest commands were

```powershell
cmake -S $S -B "$E/temp/sql-build-isolated" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$E/temp/sql-build-isolated" --target gxos_database database_transaction_test database_native_io_test database_wal_portable_test database_wal_page_portable_test database_wal_recovery_portable_test -j 4
ctest --test-dir "$E/temp/sql-build-isolated" -R '^(database_transaction_test|database_native_io_test|database_wal_portable_test|database_wal_page_portable_test|database_wal_recovery_portable_test)$' --output-on-failure
```

| Test | Result |
|---|---|
| SQL transaction, native I/O and three WAL targets | 5/5 passed |
| Hosted SQL facade through native bridge | 104 checks passed, including ordering and failed WAL flush |
| ATA flush status / propagation | 21/21 and 14/14 passed |
| VFS resize / native file bridge / block generation | 171/171, 53 checks and 5/5 passed |
| Fixture verifier | Valid four-byte test input accepted, hash, length, purpose and outside-root cases rejected |
| WAL transport | 125 checks passed, including SQL byte parity, invalid input, allocation failure, short write and failed sync |

`scripts/run-native-sql-wal-sink-test.ps1` builds the transport, native
bridge and SQL codecs with `-ffreestanding -nostdinc++ -nostdlib
-fno-builtin -fno-exceptions -fno-rtti` when
`-FreestandingObjectDirectory` is supplied. It links those objects to a
hosted mock VFS and hosted SQL reference. `wal-sink-freestanding-final.log`
records the commands and result. This is freestanding-object execution in a
hosted harness. It does not exercise the full engine or guest FAT.

## Shutdown and device flush review

`ata_flush.h`, `ata.cpp`, `block_device.cpp`, `fs_fat.cpp` and `vfs.cpp`
are byte-identical to the DURABILITY1 worktree at
`7cb284d27ab04b8e5451dc76a453b81f143b9d0e`. ATA completion polling
checks ERR, DF, timeout, unexpected DRQ and transport errors. The result
maps through block flush, FAT flush, VFS flush and `gx_db_file_flush`.
Unsupported block flush returns an error. VFS flush returns success for
non-FAT mounts, so that result alone does not establish durability there.

`desktop.cpp:264` and `:306` perform shutdown and restart directly.
Desktop and shell callers reach these paths without a filesystem-wide
barrier or a database writer drain. There is no observable shutdown sync
result. SQL close/flush ordering is covered in the hosted test only.
Adding a global barrier safely requires writer admission control, draining
active operations and reporting failures before reset. That coordination
belongs with the future native database lifecycle and shutdown owner.
No shutdown code was changed and orderly shutdown durability is unqualified.

## Admission, recovery and next work

Read-only QAC status/list and process census showed the coordinator online,
zero QEMU processes and one other Server acceptance reservation in
Recovery Required. No reservation was requested, no guest was launched and
no resources were acquired. The other reservation was untouched. The
offline writable-engine gate independently prevents admission. The
fixture-verifier test input is not bootable. Cross-boot persistence,
interruption recovery and physical power-loss durability remain untested.

The SQL owner should separate the file/byte transport, allocator, lock,
identity/time and error interfaces from hosted types in
`database_io.h`, `database_native_io.h`, `database_result.h`,
`database_relational.h/.cpp`, `database_transaction.cpp`, and
`database_wal.h/.cpp`. Retain the existing portable page overlay and WAL
codecs. Provide a bounded single-writer session with explicit close,
recovery and checkpoint results, and preserve the existing on-disk format.
Replace the default hosted identity/time implementation with explicit
platform inputs. Define how allocation failure, failed sync and failed
publication invalidate the session. Integrate the Server sink after the
SQL owner validates that interface, then exercise create/write/reopen on
native FAT with failed write and flush injection. Coordinate shutdown drain
and barrier ownership before claiming orderly shutdown. Obtain QAC admission
only after a genuine writable candidate and verified disposable disk exist.

| Gate | Result | Evidence |
|---|---|---|
| A Baseline | PASS | Clean verified worktree, fsck and 48 manifest hashes |
| B Dependencies | PASS | Seven compile probes and ownership inventory |
| C Contract | PASS | Actual SQL transaction, WAL and provider lifecycle documented |
| D Integration | PARTIAL | Native WAL transport passes; full SQL facade remains hosted |
| E Build and regressions | PARTIAL | Partial kernel links, prior suites pass, writable engine absent |
| F Shutdown and flush | PARTIAL | ATA error propagation present, shutdown barrier absent |
| G Fixture provenance | PARTIAL | Verifier tests pass, no bootable writable fixture |
| H QAC and guest | BLOCKED | Admission deferred, no writable candidate; other reservation retained |
| I Cross-boot | BLOCKED | No guest boots |
| J Recovery and errors | PARTIAL | Hosted WAL tests and transport failure tests pass; guest recovery untested |
| K Cross-track readiness | BLOCKED | SQL freestanding facade and shutdown coordination outstanding |
| L Documentation and closure | PASS | Scoped local commits and phase evidence manifest |
