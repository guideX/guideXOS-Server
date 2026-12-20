# NDB-DURABILITY6 — Writable SQL dependency reconciliation

**NDB_DURABILITY6_PARTIAL**

The production writable facade cannot compile with the AMD64 guest flags.
No writable engine, bootable candidate or guest qualification is claimed.
The Server change is a repeatable compiler probe. SQL remains read-only.

## Baseline and preservation

The isolated worktree is `D:/dev/guideXOSServer_NDB_DURABILITY6` on
`codex/NDB-DURABILITY6`, starting at
`1ce0ead7089ddeec746eda74decdc363c7cf4afb`. The DURABILITY5 worktree
was clean apart from ignored `third_party/mbedtls/`. Its origin is
`git@github.com:guideX/guideXOS-Server.git` and its branch has no
upstream. Git fsck completed without errors. The local remote refs
were not refreshed. Ten commits were reachable from the starting HEAD
and absent from local remote refs. The full inventory, worktrees, status
and process census are in `D:/dev/NDB_DURABILITY6_EVIDENCE/preflight.txt`.
The observed unrelated Git dry-run was left alone.

The DURABILITY4 checkpoint is `d9d9c1b4e66071d48dd4fc5358d0013da33a47fe`.
The DURABILITY5 changes add the native WAL transport and reader and
document the runtime boundary. All 38 DURABILITY4 and 29 DURABILITY5
manifest entries matched their recorded hashes. The pinned SQL source
is the clean detached `D:/dev/NDB_DURABILITY3_EVIDENCE/sql-r3bm` at
`bd85eb66b2e9ec927a605ffea08ca2822890c18b`. SQL main is clean at
`fb6c01e4de54db1fd6a28cc69ab1f76f271cb080`, tracking local
`origin/main`. The registered recovery worktree is on a separate
branch at `1d2c3c7747b922f36008cc5e028d4509e2c27c59`.
No SQL source was edited.

## Reproduction

From the isolated Server worktree, with a new output directory

```powershell
./scripts/probe-writable-sql-dependencies.ps1 `
  -SqlRoot D:/dev/NDB_DURABILITY3_EVIDENCE/sql-r3bm `
  -OutputDirectory D:/dev/NDB_DURABILITY6_EVIDENCE/amd64-probe
```

The script sets TEMP, TMP, TMPDIR and GX_NDB_FIXTURE_ROOT to a new
phase-owned directory. It records complete commands, exit codes,
compiler and linker versions and per-unit diagnostics. GCC is MinGW-w64
15.2.0 and GNU ld is 2.46.0.20260210. The probe uses the kernel's
C++14, freestanding, no-exception, no-RTTI and AMD64 code generation
flags, with SQL include directories. The strict pass adds
`-nostdinc++`. The diagnostic pass allows the toolchain's C++ headers
while retaining freestanding mode.

The strict engine compilation fails in `database_engine.h:9` on
`<memory>`. All 14 strict translation units failed, including the
optional text frontend. Four header-visible probes also failed.
`database_transaction.cpp:111` reports disabled exception handling.
The toolchain's hosted-only headers reject freestanding mode and
mutex headers reference unavailable error helpers. No genuine facade
object was produced, so the linker cannot resolve a writable engine.
The script records the link deferral. The existing portable objects
compile with the guest flags in the WAL harness. Hosted undefined
symbols from the freshly built SQL objects are in
`database_*-hosted-undefined.txt` in the evidence directory. These
are diagnostic references, not a freestanding linker's error list.

## Minimum supported operation

`Database::create/open` in `database_relational.cpp` calls
`DatabaseEngine` and `DatabaseFile`, constructs the buffer and
catalog, and opens the sidecar `WriteAheadLog` through
`IDatabaseFileSystem`. `Database::beginTransaction` creates a
transaction. `Transaction::createTable` changes the catalog and
an insert through the relational table API stages page images.
`Transaction::commit` saves the catalog, appends BEGIN, PAGE_IMAGE
and an optional HEADER_IMAGE, then COMMIT. It calls WAL sync before
installing the committed pages. `Database::flush/close` and
`openAndRecoverWal` complete the lifecycle. Text parsing through
`database_sql.cpp` is outside this first relational workload.

The native file adapter is implemented in SQL's `database_native_io.cpp`.
It uses the Server `gx_db_file_*` ABI through a function table.
The hosted adapter test exercises the real facade with that provider.
The Server `NativeSqlWalSink` is a diagnostic transport and is not
called by SQL's transaction implementation. Its scanner checks record
framing and CRC. SQL recovery additionally checks identity, ordering,
coverage and retained page ownership.

## Dependency matrix

| Facility | Evidence and owner | Minimum path and contract | Resolution |
|---|---|---|---|
| `<memory>`, ownership | `database_engine.h`, `database_file.h`, `database_relational.h`, `database_native_io.h` fail with missing memory | Required. Owned files, database, transaction and table must be released exactly once; close errors must be observable. | SQL owner separates explicit fallible ownership from hosted facade. Server has allocation primitives, not a compatible smart-pointer runtime. |
| `<string>` and status | `database_result.h`, `database_header.h`; strict string failure | Required for paths and errors today. Message allocation must not hide failure. | SQL owner uses bounded status and explicit path views; retain hosted rendering. |
| `<vector>` and containers | `database_catalog.h`, `database_buffer.h`, `database_wal.h`; hosted objects reference string allocation and delete | Required for catalog, page views and recovery transactions. Allocation failure must leave owners valid. | SQL owner uses existing portable arrays and allocators where contracts fit; add fallible operations for remaining catalog and recovery state. |
| `<map>` | `database_sql.h` strict failure | Optional text frontend. Its table map and parser are not needed for relational create/insert. | Exclude text frontend from the supported profile; preserve the hosted build. |
| Recursive mutex and guards | `database_relational.h`, `database_relational.cpp`, `database_transaction.cpp`; header-visible mutex errors | Required in the current facade. Nested calls and read views retain the instance coordinator. Kernel locks have no established equivalent recursive ownership contract. | SQL owner introduces a coordinator interface. Begin with externally serialized sessions and reject concurrent/reentrant entry where unsupported. Audit nested internal calls before removing guards. |
| Exceptions | `database_transaction.cpp:111` catch fails with exceptions disabled; hosted objects reference `__cxa_begin_catch`, `__gxx_personality_seh0`, `_Unwind_Resume` | Required by current allocation paths, including catalog snapshots and WAL recovery. Kernel C++ ABI helpers do not provide unwinding. | SQL owner converts fallible operations to explicit status and preserves cleanup at every exit. |
| Heap and alignment | `gxHostedAllocatorInit` in `database_transaction.cpp`, `database_wal.cpp`, `database_file.cpp` | Required. Portable `GxAllocator` supports callbacks, bounded allocation and paired release. Kernel `cxx_runtime.cpp` supplies new/delete but does not establish fallible container behavior. | SQL accepts an allocator for every owner, including recovery; Server supplies bounded aligned allocation and release. Test exhaustion and lifetime. |
| Clock and random | `database_header.cpp` hosted object references `random_device` and `system_clock::now` | Creation requires unique identity. Creation time 0 currently selects the clock. Kernel clock availability and entropy quality are unproven. | SQL accepts explicit identity and time with a distinct unknown-time policy. Server provides a reviewed identity source or rejects creation. |
| Hosted files | `database_io.h` fails on `<cstdio>`; `database_io.cpp` uses stat, seek and host I/O | Hosted backend is optional. Native file provider is required and has short-I/O and error reporting. | SQL separates host defaults from provider-only code. Server retains native bridge, with serialized seek/read/restore and write. |
| WAL and recovery | `database_wal.cpp`, `database_relational.cpp`, portable `gx_wal_scan.cpp` and recovered pages | Required. Native scanner and sink cover bytes. Replay needs validated identity, transaction order, complete extent and retained pages. | SQL owns recovery coordinator and commit publication. Preserve SQL3 encoding and error distinctions. |
| ABI and arithmetic | Hosted undefined-symbol files include `___chkstk_ms`, `memcpy`, new/delete and runtime helpers | Stack probes and hosted ABI references vary with flags. Kernel AMD64 disables stack probes. Memory routines alone do not satisfy C++ lifetimes. | Audit actual freestanding objects and link map after SQL changes. Resolve every reference using the guest runtime. |

## Strategy comparison

| Route | Scope and evidence | Assessment |
|---|---|---|
| Reuse freestanding C++ runtime | Kernel `cxx_runtime.cpp` has new/delete and ABI support. No compatible standard containers, exception unwinder, recursive mutex or hosted clock was found in kernel sources. | Large shared-runtime effort. Requires ABI and failure tests across consumers. |
| Add narrow Server services | Allocator, native file callbacks and serialized admission are bounded Server work. | Useful after SQL accepts callbacks. Recreating standard library behavior in Server would leave SQL ownership and exception assumptions unresolved. |
| SQL portable platform interface | Modify SQL facade, file, transaction, catalog and WAL ownership while retaining portable codecs. | Selected. Medium to large SQL change with focused failure and parity tests; requires SQL owner review and a new pinned revision. |
| Supported build profile | Omit text frontend and optional hosted backend. No existing profile removes the relational facade's hosted dependencies. | Combine with the SQL interface. Excluding text alone cannot provide a writable engine. |

## SQL owner change proposal

Base the proposal on `bd85eb66b2e9ec927a605ffea08ca2822890c18b`.
Keep the hosted API and format compatible. The following names are
proposed APIs and require SQL review.

1. In `database_result.h`, introduce a trivially owned status with a
   bounded diagnostic identifier. Preserve status codes and provide
   hosted formatting separately. All operations return status on
   allocation and I/O failure.
2. In `database_io.h/.cpp`, separate the hosted implementation from
   the file interface. Add a provider-only interface with path views,
   explicit handle ownership, size, read/write at offset, shrink,
   flush, close, exists and remove. Specify exact-length I/O and
   propagate close failures. No implicit hosted fallback.
3. In `database_header.h/.cpp` and `database_file.h/.cpp`, accept
   identity and creation time explicitly. Keep header serialization,
   CRC and bootstrap ordering. Reject missing identity on create.
   Separate hosted defaults and use a distinct flag for unknown time.
4. In `database_buffer.*`, `database_catalog.*`, `database_heap.*`,
   `database_page.*` and `database_index.*`, move required ownership
   to fallible portable storage. Pass a `GxAllocator` with a lifetime
   longer than the session. Preserve catalog and row encodings.
   Audit every allocation and unwind partial initialization explicitly.
5. In `database_relational.h/.cpp` and
   `database_transaction.h/.cpp`, add a session coordinator and
   explicit create/destroy operations. A single owner serializes the
   public API; reject overlapping operations and outstanding views on
   close. Keep internal nested calls under the same operation.
   Preserve private overlays and publish only after WAL sync.
6. In `database_wal.h/.cpp`, inject allocator and file provider,
   retain the portable record codecs and use portable recovered-page
   owners. Validate header identity, sequence, CRC, bounds and extent
   before replay. Retain WAL on any replay or flush failure. A failed
   sync may have persisted COMMIT, so require recovery before reuse.
7. In SQL's build configuration, add a provider-only freestanding
   target excluding `database_sql*` and hosted allocator/file defaults.
   Link the real facade and test entry point with no hosted libraries.
   Supply an object list, map and undefined-symbol audit.

Acceptance requires create, table creation and insert, commit, close,
reopen and row verification with the same native provider. Compare
database and WAL bytes with hosted SQL for fixed identity and time.
Inject allocation, short write, sync, close and recovery read failures;
verify no premature publication, retained recovery evidence and
balanced ownership. Test torn tails, wrong identity and malformed
transaction ordering. Exercise rejected concurrent entry and close
with an active transaction or view. Pin the new SQL commit only after
SQL's hosted regressions and freestanding tests pass.

## Server boundary and shutdown review

The native bridge maps flush to VFS, FAT, block and ATA flush. The
bridge's positional operations seek and restore the shared handle
position, so a session must serialize access. Growth uses writes and
shrink uses truncate. The native sink latches failed writes and syncs;
it cannot publish pages or recover a transaction itself.

SQL commit syncs WAL before installing pages. Flush writes the
committed buffer and database before WAL checkpoint. Close reports
errors. A post-sync publication failure requires recovery. A sync
failure has an uncertain outcome. Server shutdown and restart in
`kernel/core/desktop.cpp:264,306` lack writer admission control,
drain and an observable filesystem-wide barrier. Before qualification,
Server must stop new writes, drain sessions, propagate close and
device flush failures, and define the shutdown failure policy.

The DURABILITY4 and DURABILITY5 versions of desktop, ATA, block,
FAT and VFS match. The local `origin/main` at
`079212c87b0809bbab6e1f6cdc89ea8e2371af0f` differs in all five.
Its ATA code also differs in flush handling. Those changes were
reviewed read-only and were not incorporated or qualified. Reconcile
the relevant fixes with the storage owner before guest qualification.

## Offline regressions

All test outputs and logs are under `D:/dev/NDB_DURABILITY6_EVIDENCE`.
The test environment sets TEMP, TMP, TMPDIR and GX_NDB_FIXTURE_ROOT
to its `temp` directory. No shared TEMP cleanup occurred.

```powershell
$E = 'D:/dev/NDB_DURABILITY6_EVIDENCE'
$S = 'D:/dev/NDB_DURABILITY3_EVIDENCE/sql-r3bm'
cmake -S $S -B "$E/temp/sql-build" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$E/temp/sql-build" --target gxos_database database_transaction_test database_native_io_test database_wal_portable_test database_wal_page_portable_test database_wal_recovery_portable_test -j 4
ctest --test-dir "$E/temp/sql-build" -R '^(database_transaction_test|database_native_io_test|database_wal_portable_test|database_wal_page_portable_test|database_wal_recovery_portable_test)$' --output-on-failure
$lib = "$E/temp/sql-build/libgxos_database.a"
./scripts/run-native-sql-wal-sink-test.ps1 -SqlRoot $S -SqlLibrary $lib -OutputPath "$E/temp/wal.exe" -FreestandingObjectDirectory "$E/temp/wal-objects"
./scripts/run-native-sql-file-adapter-test.ps1 -SqlRoot $S -SqlLibrary $lib -OutputPath "$E/temp/adapter.exe"
foreach ($name in @('ata-flush-status','ata-flush-propagation','block-device-generation','vfs-file-resize','native-database-file-bridge')) {
  & "./scripts/run-$name-test.ps1" -OutputPath "$E/temp/$name.exe"
}
./tests/test-ndb-disposable-fixture.ps1 -EvidenceDirectory "$E/temp"
```

SQL CTest 5/5, native WAL 132 checks, hosted adapter 104 checks,
ATA status 21/21, ATA propagation 14/14, block generation 5/5,
VFS resize 171/171 and native bridge 53 checks passed. The WAL
harness links freestanding objects into a hosted process. The fixture
verifier accepted its four-byte test file and rejected wrong hash,
length, purpose and outside-root paths. No virtual disk was launched.

## Gates

| Gate | Result | Evidence |
|---|---|---|
| A Repository and baseline | PASS | Checkpoints, clean tracked state, Git integrity and manifests verified |
| B Dependency frontier | PASS | AMD64 strict and header-visible probes reproduced |
| C Ownership and strategy | PASS | Source and hosted symbol review, SQL proposal |
| D Runtime integration | PARTIAL | Existing native transport only |
| E Writable compile and link | BLOCKED | Missing memory header; no facade objects |
| F Real engine operation | BLOCKED | Hosted adapter passed, freestanding engine unavailable |
| G Regressions | PASS | Offline tests above |
| H Shutdown and flush | PARTIAL | Device path reviewed, shutdown coordination missing |
| I Candidate provenance | NOT APPLICABLE | No writable candidate or guest disk |
| J QAC and guest | BLOCKED | Deferred before admission because engine cannot compile |
| K Independent boot and recovery | BLOCKED | No guest execution |
| L Cross-track readiness | BLOCKED | SQL portable facade and Server shutdown coordination needed |
| M Documentation and Git | PASS | Scoped local commit and evidence manifest |

The earlier shared-TEMP cleanup impact remains unknown. No deletion
audit or before-cleanup inventory was available. No physical storage
operations, QAC reservations, guest launches, pushes or merges were
performed. Phase outputs are retained for review. No physical
power-loss durability is established.

The next phase should implement the SQL-owned provider-only profile,
then link and test the actual engine. After offline success and
shutdown coordination, obtain fresh exclusive QAC admission and use
a newly verified disposable virtual disk for independent boots.
