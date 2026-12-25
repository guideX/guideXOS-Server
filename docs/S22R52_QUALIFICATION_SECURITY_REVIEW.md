# S22R52 protected Notepad qualification and security review

## Scope reviewed

This review covers the accepted S22R51 implementation at candidate source commit `6aa66f1dcf8154b587cc3303a8b7650628ddd8f6`, the diagnostic ISO used for new managed runs, and the unchanged production Notepad route. The authenticated application is the 8,789-byte Notepad ELF with SHA-256 `a49a328b406812e5e2fb7f75bb66eaca6bd6cb5e0aac231e769c52069edc6afd`.

The accepted qualification also preserves the earlier S22R51 review, document ABI, source build records, guest evidence, and QAC Recovery 4 report. Recovery 4 records 111/111 hosted checks, a successful live deployment and managed smoke, and a clean final coordinator census. The fresh S22R52 runs below exercise the integrated candidate ISO with the repaired coordinator.

## Admission and capability checks

- The loader authenticates the pinned image and the launch policy admits the `com.guidexos.notepad` identity. The kernel gate checks that admitted identity and obtains the caller's current task identity, generation, and grants; a user process cannot construct its own grants.
- Notepad receives WindowAccess, DocumentRead and DocumentWrite in the opt-in qualification policy. General Native ELF policy is not expanded by this change.
- The document service accepts only the exact path `/Documents/NOTE.TXT`, byte-for-byte. It denies `..`, repeated separators, trailing separators, other directories, aliases and alternate spellings. The VFS adapter requires the trusted writable Documents mount and device generation.
- Read and write handles carry task identity and generation. Cross-task and stale tokens fail. Operations require the matching read or write grant. User buffers are validated and copied at the syscall boundary. Transfer chunks are limited to 512 bytes; the service caps the document at 4096 bytes and serializes staged writers.

The tests cover forged and cross-owner tokens, missing grants, invalid paths, invalid buffers and operation bounds. Guest denial probes passed in all four managed boots.

## Editor bounds and cleanup

Each editor instance owns a bounded document model. It accepts printable ASCII bytes `0x20` through `0x7e` and LF; other bytes are rejected. Capacity is 4096 bytes. Cursor, selection, insertion, deletion, multiline movement and redraw are bounded by the document size. The application uses private document/readback pages per admitted task. Independent instances passed without shared document state.

Cancellation, close, guard fault and task retirement paths were exercised. FXSAVE and XSAVE runs returned process, window, handle, mapping, stack, heap and frame counts to the expected baseline. Faulted and cancelled instances left no owned resources behind.

## Save behavior and limits

Save stages into `/Documents/NOTE.NEW` using exclusive creation, checks every write length, flushes and closes, then rereads and compares the staged bytes and exact length. If a target exists, the service renames it to `/Documents/NOTE.BAK`, installs the staged document, opens and flushes the installed file, and reports success only after the required checks. The application then reads back and compares the saved bytes before displaying its saved state.

Write, flush, close, readback, rename and replacement failures propagate as errors. The implementation attempts to restore the previous target after install or post-install synchronization failure. Failure of rollback may leave `NOTE.BAK`; a leftover temporary or backup blocks a new save. Failure to remove a backup after a verified save can leave it in place. These outcomes are covered by hosted failure tests and are recorded in the accepted document ABI review.

The storage contract does **not** provide atomic rename or replacement. The FAT operation sequence cannot promise crash consistency or power-loss durability. S22R52 verifies only the successful save and readback sequence followed by a guest-originated clean shutdown and reboot.

## Exact managed evidence

All runs used the same diagnostic ISO hash `5d22c98603062aee902658aa160371c3b73e14bf879e7ee4a66b43bffa55ce0e`. Each run used a disposable writable data image and an exclusive QAC acceptance reservation.

| Run | Reservation | Child PID | Guest result | Offline document SHA-256 |
| --- | --- | ---: | --- | --- |
| FXSAVE A | `dc0548de176d4856a3078a43ca910454` | 9656 | PASS, released | `bbfb79e82216bd2db1ad2c507d44ddf80aeb12f64f9562056afe93aad43154d9` |
| FXSAVE B | `3f540b3b2c9e48a7a96436e4e645e2b6` | 33356 | PASS, released | `f3220283d05d1ff2ae350cfe9e0e367cb5aef46e10efb203c8a53c678e2218c8` |
| XSAVE A | `cd47bcc59683412391920175d571fda5` | 20076 | PASS, released | `bbfb79e82216bd2db1ad2c507d44ddf80aeb12f64f9562056afe93aad43154d9` |
| XSAVE B | `be8baeaba1574b72bd3a24dc1d0dfea7` | 12644 | PASS, released | `f3220283d05d1ff2ae350cfe9e0e367cb5aef46e10efb203c8a53c678e2218c8` |

Each reservation recorded a verified owner and the expected QEMU executable/start identity, `degraded=false`, client exit code 0, owned QMP shutdown, and Released status. A-phase gates include desktop launch, editor input and selection, authorized save/open, independent instances, denial probes, fault/cancellation cleanup, baseline restoration, legacy desktop/PIT, and guest shutdown. B-phase gates include persistent reopen, resave, denial probes, baseline restoration, legacy desktop/PIT, and guest shutdown.

Offline checks found `/NOTE.TXT` with exact bytes `alpha\nbeta` after each A boot and `alpha\nbeta\ngamma` after each B boot. Both FAT copies matched, chains were valid, and no staging or backup file remained. Per-run receipts and transcripts are in [S22R52 guest evidence](qualification/s22r52/guest).

## Production route and claim boundary

Diagnostics remain off in the default build. The protected Notepad route is opt-in to the qualification build; the production Notepad App Model path remains unchanged. The production handler regression still resolves `.txt` to `gxos.builtin.notepad`, and the existing production Notepad smoke passed its 43 assertions and 100 overlap cycles.

Clean-shutdown persistence is verified. Crash durability is unverified. General Native ELF support remains scoped to individually authenticated and qualified applications; this qualification does not establish general-purpose Native ELF readiness.
