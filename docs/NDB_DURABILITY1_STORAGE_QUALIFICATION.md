# NDB-DURABILITY1 — Storage qualification

## Outcome

**NDB_DURABILITY1_PARTIAL**. Hosted storage regressions and targeted SQL WAL tests pass. Missing block flush support now fails closed. Native writable SQL integration and coordinated shutdown remain unqualified. No guest or physical device was used.

## Repository and provenance

- Server checkout at `D:\dev\guideXOSServer_NATIVE_DB_STORAGE` was clean on `NATIVE_DB_STORAGE`, tracking `origin/NATIVE_DB_STORAGE` at `9a4f61c827d09647bbbc75be1054fd065a6bb937`. Both ahead/behind counts were zero. Origin is `git@github.com:guideX/guideXOS-Server.git`.
- `git fsck --no-reflogs --no-dangling` completed successfully. No tracked, staged, or untracked changes were present at discovery. No relevant ignored files appeared in the initial status inspection. No AGENTS.md was found in the checkout. A process command-line inspection found no other process referencing the checkout.
- Work was isolated in `D:\dev\guideXOSServer_NDB_DURABILITY1` on `codex/NDB-DURABILITY1`, starting at the SHA above. The new branch has no upstream. Regression commit `db813c19` adds the failing test and implementation commit `68e95550` repairs the block contract. The documentation commit completes the local history.
- The registered `D:\dev\guideXOSServer_NATIVE_DB_STORAGE_R1` worktree is on `codex/NDB1R4P11R3BN-R2` at `c6da8ecb`. It was left untouched. Its R3BN-R2 catalog diagnostics and read-only mount checks differ from this baseline in native_database_file.cpp, native_sql_application_service.cpp and two tests. They are not assumed present here.
- NDB1R1 fixed ATA completion status, NDB1R2 added FAT shrink, and NDB1R3 added the VFS file bridge. NDB1R4 documented the freestanding SQL runtime blocker. The current tree also contains a partial R3BM source reconstruction, documented in SQL_RECOVERY2_20261127_SERVER_SOURCE_RECOVERY.md. Its original ancestry remains unverified. The native phase marker still says NDB1R3 / NDB1R4.

## Storage path

The SQL provider calls NativeDatabaseFile in SQL's database_native_io.cpp, which delegates to the C bridge in kernel/core/native_database_file.cpp. The default operations call production VFS open, read, write, seek, tell, file_size, truncate_shrink, flush and close. The bridge maps .gxdb to .GDB and .gxwal to .GWL under bounded short-name rules. It checks the 32-bit extent, rejects short transfers, restores the cursor and reports restoration failures. Closing invalidates the bridge slot even when VFS close fails. Failed opens initialize the output to an invalid handle and close an acquired VFS handle on subsequent failure. The operations table allows a hosted test substitute; the default table uses the kernel VFS.

VFS dispatches writable file operations to FAT32. FAT performs sector I/O via block_device.cpp and the registered transport. ATA PIO uses ata_pio_flush and the status helper in ata_flush.h. A write return indicates completion of that layer's operation. A successful device flush indicates completion of the transport's specified synchronization operation. Physical persistence depends on the device and its cache contract. RAM synchronization provides no cross-power-loss persistence.

The block layer previously returned success for a missing flush callback, including the NVMe registration. The new test failed before repair (13/14). The block layer now returns BLOCK_ERR_UNSUPPORTED for a missing callback. RAM disks explicitly provide a memory synchronization callback to preserve their volatile semantics. NVMe still lacks a device flush implementation and cannot qualify for durable database writes. FAT and VFS translate a failed flush to failure. ATA errors and timeouts propagate.

## FAT32 shrink and failure behavior

The VFS rejects read-only, directory, oversized, growth and conflicting-handle requests. FAT validates the expected chain, bounds traversal and checks ownership before releasing clusters. A shrink within a cluster changes the directory size. A cross-cluster shrink publishes the shorter directory entry, marks the retained tail EOC, and frees the suffix in the FAT copies. Zero length clears the first-cluster pointer. The in-memory allocation hint is updated; FSInfo counts are not maintained.

The hosted 171-check suite covers zero, same-cluster, multicluster, fragmented, reopen, rewrite, cursor, unrelated-file, malformed-chain and cross-link cases. Injected traversal, directory, FAT, allocation and flush failures are observable. The suite checks invalidated handles after ambiguous metadata writes. A failure after directory publication can leak clusters or leave FAT mirrors inconsistent. FAT metadata is not journaled or atomic. Arbitrary interruption and physical recovery remain unqualified.

## WAL and shutdown

In SQL database_transaction.cpp, commit appends BEGIN, page/header images and COMMIT, then calls wal.sync before publishing the committed page view and returning success. database_wal.cpp propagates flush failure. In database_relational.cpp, Database::flush flushes the buffer and database file before checkpointing the WAL. Recovery writes committed images, flushes the database and validates pages before checkpoint. WAL scanning distinguishes incomplete tails from corrupt records. Repeated redo is covered by the hosted transaction suite.

Checkpoint rewrites the WAL header and truncates before flushing the WAL. A torn header can prevent reopen even after the database flush. Failed commit synchronization leaves the outcome uncertain because the COMMIT bytes may already exist. SQL must define and test the recovery and subsequent-write policy for that case. No WAL format changes were made. SQL owns these behaviors.

Database::close rolls back an active transaction, attempts flush, closes WAL and database handles and returns the first error. VFS close flushes writable FAT handles and releases the handle even on failure. The current native application service exposes read-only sessions; its close releases a session. desktop.cpp perform_shutdown and perform_restart invoke platform exit/reset without a demonstrated database writer drain or filesystem/device synchronization barrier. Future writable integration must establish admission control, operation drain, error reporting and ordered flush/close before shutdown. No shutdown subsystem was changed.

## Qualification evidence

Full logs and disposable build outputs are in `D:\dev\NDB_DURABILITY1_EVIDENCE`. Commands below run from the isolated Server worktree unless noted. Each Server script was invoked with `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/<name> -OutputPath D:\dev\NDB_DURABILITY1_EVIDENCE\<name>.exe`.

| Script | Result |
|---|---|
| run-ata-flush-status-test.ps1 | 21/21 |
| run-ata-flush-propagation-test.ps1 | 14/14 after repair |
| run-vfs-file-resize-test.ps1 | 171/171 after repair |
| run-native-database-file-bridge-test.ps1 | 53 checks, zero failures after repair |
| run-block-device-generation-test.ps1 | 5/5 after repair |

The broader run-native-filesystem-contract-test.ps1 failed at link time on waveOut imports. An external copy of the runner, filesystem-retry.ps1, added -lwinmm and passed. Both logs are retained. The tracked runner was unchanged.

SQL was built outside its checkout with `cmake -S D:\dev\guideXOSSQL -B D:\dev\NDB_DURABILITY1_EVIDENCE\sql-build -G Ninja -DCMAKE_BUILD_TYPE=Release`, then `cmake --build D:\dev\NDB_DURABILITY1_EVIDENCE\sql-build --target database_transaction_test database_wal_portable_test database_wal_recovery_portable_test -j 4`. `ctest --test-dir D:\dev\NDB_DURABILITY1_EVIDENCE\sql-build -R '^(database_transaction_test|database_wal_portable_test|database_wal_recovery_portable_test)$' --output-on-failure` passed 3/3. These tests exercise SQL's hosted provider and portable WAL logic. They do not establish native SQL commit durability.

Freestanding syntax check passed for ramdisk.cpp and block_device.cpp with `g++ -std=c++14 -ffreestanding -fno-exceptions -fno-rtti -nostdinc++ -iquote kernel/core/include -I kernel/arch/amd64/include -fsyntax-only kernel/core/ramdisk.cpp kernel/core/block_device.cpp`.

## Acceptance gates

| Gate | Result | Evidence |
|---|---|---|
| A | PASS | Git integrity, clean baseline and isolated worktree recorded |
| B | PASS | Production bridge, VFS, FAT, block and ATA traced above |
| C | PARTIAL | 171 hosted checks, no physical interruption qualification |
| D | PASS | 53 bridge checks including short transfers, bounds, timeout and stale handles |
| E | PASS | ATA status and propagation tests, missing-callback red/green regression |
| F | PARTIAL | SQL transaction and WAL tests pass; native end-to-end commit unavailable |
| G | PARTIAL | Shutdown lacks demonstrated coordinated writable database drain |
| H | PARTIAL | Deterministic production FAT faults and bridge faults tested separately |
| I | PASS | Focused suites and block generation pass; broad filesystem runner passes with external -lwinmm correction |
| J | PARTIAL | Separate SQL, Disk Manager and Server contracts reviewed; reconciliation pending |
| K | PASS | Scoped local commits and report, no phase markers advanced |

## Readiness and convergence

| Area | Status |
|---|---|
| Hosted implementation | Qualified for tested file and flush contracts |
| Hosted fault injection | Qualified for exercised cases; combined native SQL fault injection remains |
| Native guest execution | Deferred by offline restriction |
| Cross-boot persistence | Historical evidence only, no fresh guest execution |
| Physical storage durability | Unqualified |
| Server main integration | Pending reconciliation and shutdown contract |

The SQL checkout `D:\dev\guideXOSSQL` is clean at `fb6c01e4de54db1fd6a28cc69ab1f76f271cb080` on main. It owns WAL ordering and the native provider adapter. Its phase marker remains SQL9 / SQL10 despite later R3BL work. The Disk Manager checkout `D:\dev\guideXOSServer_DISK_MGR` is on DISK_MANAGER_IMPROVEMENTS at `723046ff6f90641a87330e7d2774dedcb6dfd3a7`. Its physical storage reconnaissance must remain fail-closed. Server main was inspected read-only at `f7e298ef2d0e66f3e83ff88de980f18adea5f9b9`.

The file contract and tested flush correction are candidates for later integration. Reconcile the overlapping R3BN-R2 bridge changes and recovered Server provenance before any merge. Keep Disk Manager changes and SQL engine changes in their owning tracks. Native SQL still needs the freestanding runtime and allocator contract identified in NDB1R4. Establish a writable shutdown protocol and test failed sync, interrupted checkpoint, reopen and repeated recovery through the actual provider. No cross-track changes were transplanted.

Recommended next phase is a coordinated integration design and source reconciliation. Once separately authorized, qualify a dedicated disposable QEMU image across independent boots and WAL interruption points. Physical qualification requires a separately approved disposable device and explicit device identity checks. No QAC reservation, guest boot, or physical experiment was performed here.
