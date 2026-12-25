# S22R52 protected Notepad mainline integration

## Integration result

The accepted S22R51 protected Notepad source was integrated from its actual ancestry into a candidate based on local `main` at `50a77fd2c04bb4f22ed7160d10d6d1f24f152e0c`. The accepted recovery tip is `6aa66f1dcf8154b587cc3303a8b7650628ddd8f6`; the implementation history remains intact from S22R51 commit `1b0fc50d5640abc9908cb27dc26e0a95d63ad2a4` through that tip.

The candidate diff has 87 files, 3,794 insertions and 43 deletions. It contains the Notepad implementation, its qualification code and the evidence committed with S22R51. The implementation source was qualified from `232dbc562ef795f141513e5506dcecb2ce6f5ad3`; later commits in the accepted chain preserve the original qualification and QAC recovery records. The candidate is a direct descendant of local main. No unrelated desktop, scheduler, VFS or storage branch was merged. Existing concurrent worktrees were left untouched.

The release profile remains default-off. The production Notepad route is unchanged. The protected Notepad launch requires the diagnostic `GXOS_S22R51_NOTEPAD` build flag and the qualification profile flag. The qualification does not authorize changing the production launch route.

## Build and package identity

The default-off build at the accepted candidate tip `6aa66f1dcf8154b587cc3303a8b7650628ddd8f6` succeeded with only `-DGXOS_PUBLIC_PREVIEW_SECURITY_PROFILE`. Its kernel is 2,852,064 bytes, SHA-256 `0e2890ac31afcdb4e066c2dd5b5517130f718b499affe7e3dcd59bd660968683`. Its `BOOTX64.EFI` is 58,368 bytes, SHA-256 `7e0c5a5ba13d5c89126d5846c64814936f0f66c90f808e518ec1624216d54895`. The symbol audit passed.

The diagnostic build succeeded from that same source commit with the public-preview, S22R36, S22R38, S22R40 Manifest Viewer, S22R42 protected-window, S22R51 Notepad, and Notepad qualification flags. Its kernel is 3,076,320 bytes, SHA-256 `9f1b88aeb450a8a8ef17baf1f697a3084c5e12f23410cfbd666fcce562b227d9`. The loader SHA-256 is `24da3db72c92670d3a2b097c79d7f64701c43df022636afcba2fd8f285c08eee`.

The authenticated Notepad `APP.ELF` is 8,789 bytes, SHA-256 `a49a328b406812e5e2fb7f75bb66eaca6bd6cb5e0aac231e769c52069edc6afd`. The managed guest ISO is 134,285,312 bytes, SHA-256 `5d22c98603062aee902658aa160371c3b73e14bf879e7ee4a66b43bffa55ce0e`. Its verification receipt records a bootable UEFI image. Build receipts and ISO verification are under [S22R52 build evidence](qualification/s22r52/builds).

## Verification

Four Notepad hosted contracts passed: editor model, document service and replacement, protected dispatch, and task-reap cleanup. The S22R34–S22R51 focused regression scripts all passed, including protected ELF loading and execution, services, pilot, launch policy, protected windows, AMD64 context switching, exceptions, extended state, scheduling, resource syscalls, tasks, termination, timer preemption, the CPL3 fault-recovery diagnostic gate, and Native ELF policy. Receipts are in [Notepad results](qualification/s22r52/notepad-hosted-results.json) and [regression results](qualification/s22r52/hosted-s22r34-s22r51-results.json).

Calculator, Paint, Tally Counter, and Manifest Viewer pinned application checks passed. The production App Model default-handler regression passed 54/54 assertions and 100/100 persistence cycles; it confirms `.txt` still selects built-in Notepad by default. URI/protocol activation passed 41/41 checks. The existing production Notepad isolation smoke passed 43/43 assertions and 100/100 overlap cycles with eight simultaneous documents, then returned Notepad processes and windows to zero. Logs and application ELF hashes are in [application evidence](qualification/s22r52/apps).

Fresh managed candidate qualification passed under both FXSAVE and XSAVE. Each profile completed A and B boots on a separate disposable writable FAT32 image. All four QAC runs used a verified process owner, the registered QEMU child, `degraded=false`, client exit code 0 and a Released reservation. Guest gates passed for CPL3 desktop launch, editing and authorized save/open, denial probes, independent instances, cancellation and fault cleanup, resource-baseline restoration, legacy desktop/PIT operation, guest-originated shutdown and reboot persistence. The machine-readable run ledger includes reservation IDs, child identities, gate results and image hashes: [managed guest ledger](qualification/s22r52/guest/managed-guest-ledger.json).

Offline read-only inspection verified equal FAT copies and valid cluster chains. The exact documents were:

| Profile and phase | Document bytes | SHA-256 |
| --- | --- | --- |
| FXSAVE A; XSAVE A | `alpha\nbeta` (10 bytes) | `bbfb79e82216bd2db1ad2c507d44ddf80aeb12f64f9562056afe93aad43154d9` |
| FXSAVE B; XSAVE B | `alpha\nbeta\ngamma` (16 bytes) | `f3220283d05d1ff2ae350cfe9e0e367cb5aef46e10efb203c8a53c678e2218c8` |

The guest summaries, serial logs, QMP transcripts, offline checks and QAC stderr records are under [guest evidence](qualification/s22r52/guest). The writable images and full-size screenshots remain in `D:\CodexArtifacts\S22R52` to avoid adding 512 MiB of disposable qualification media to source history.

The post-run QAC census is in [QAC cleanup census](qualification/s22r52/qac-cleanup-census.json): coordinator online, zero QEMU processes, zero reservations, zero managed sessions, zero queued requests and zero blocked requests.

## Persistence and security claim boundaries

The evidence establishes persistence across a **guest-originated clean shutdown and reboot** on the disposable data image. It does not establish crash durability, power-loss recovery, atomic replacement, or guaranteed rollback after interruption. The FAT replacement sequence uses `NOTE.NEW` and `NOTE.BAK`; rename is not atomic. A retained backup can require manual recovery.

Native ELF readiness remains limited to explicitly authenticated and qualified applications. This result does not establish arbitrary native ELF admission, dynamic linking, TLS, SMP safety, unrestricted filesystem access, or production readiness for other applications.

## GitHub and recovery

After integration, the public-preview release wrapper completed on the local main code tip `417b20c6fa4c590c8d594187968393ac688e89f3`. Build ID `82e997b3-db9d-4041-9c90-a97146a1cfe2` records `buildStatus=success` and only `-DGXOS_PUBLIC_PREVIEW_SECURITY_PROFILE`. The final kernel is 2,852,064 bytes, SHA-256 `0e2890ac31afcdb4e066c2dd5b5517130f718b499affe7e3dcd59bd660968683`; the final bootloader is 58,368 bytes, SHA-256 `54493a981fa5e92eb21f933fbb417bd5eff519e4eea4b5fee782ca9020897675`. The final symbol audit passed.

The focused S22R34–S22R51 suite passed all 16 scripts on integrated main. The four S22R51 Notepad unit contracts also compiled and ran successfully on main. Final main-worktree receipts and logs are retained under `D:\CodexArtifacts\S22R52\hosted\main-final` and the release build output under `D:\CodexArtifacts\S22R44\main\out\release-profile\82e997b3-db9d-4041-9c90-a97146a1cfe2`.

Live SSH inspection of GitHub `main` failed with `Permission denied (publickey)`. The ordinary `git push origin main` attempt failed with the same error. The live remote head therefore remains unknown. Cached `origin/main` is `798ba6aa64aa510e293937c2088c6495864942e4`; it was an ancestor of the local main tip before integration, but it is not a live remote observation. No credentials were changed and no force push was used.

Local main was preserved. A complete-history recovery bundle is delivered at `D:\CodexArtifacts\S22R52\S22R52-main-recovery.bundle`. `git bundle verify`, a bare clone from the bundle, and `git fsck --full` completed successfully. The bundle digest and final workspace status are in `D:\CodexArtifacts\S22R52\S22R52_SHA256SUMS.txt` and `D:\CodexArtifacts\S22R52\S22R52_git_status.json`.
