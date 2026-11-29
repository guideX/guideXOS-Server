# TASKBAR-INTEGRATION4 — Final Mainline Readiness

- **Outcome:** `TASKBAR_INTEGRATION4_REGRESSION_OPEN`
- **Candidate branch:** `integration/taskbar-integration4`
- **Source merge commit:** `8d5858b4090ea236ff617fd9facb2de1eabb61d1`
- **Qualification mode:** QEMU TCG, QAC acceptance coordinator
- **Protected main checkout:** `E:\dev\guideXOSServer` (left unchanged)

## 1. Summary

Integration4 merges the native-qualified Integration3 taskbar history into the latest verified GitHub `main` history with a traceable two-parent merge. Source review and hosted regressions found no CPL3/taskbar reconciliation defect. The production AMD64 ISO built from clean candidate source and passed a QAC-managed UEFI boot to the desktop. A genuine File Explorer window launched and appeared as a taskbar entry. The guest then shut down through the built-in shell; serial evidence shows VFS sync, a successful FAT32 flush, and an ACPI S5 request.

The candidate is **not ready for the final main merge**. The production run reported settings-volume unavailability, so taskbar settings/pin persistence was not established. A second QAC-managed run of the supported diagnostic ISO did reach the armed gate and triggered a real CPL3 page fault. Recovery rejected the fault (`policy=unsafe-recovery-rejected`) and halted before any post-fault task or kernel continuation. That is a reproducible release-blocking defect in the current candidate. Native minimize/restore, pin save/restore, taskbar cleanup after close, and read-only FAT integrity were also not requalified on the merged source. The failing guest and logs are preserved; no other QAC owner's session was interrupted.

## 2. Git baseline and preservation

At candidate creation, the verified GitHub `main` head was `ab212fd4363324e62f588f4d718270b77782c44f` (`Finalize S22R29R1 guest acceptance record`). The verified GitHub Integration3 head was `ff4794839e76f3145540b335a9717770c7a795de` (`docs(taskbar): record Integration3R1 native qualification`). The live GitHub branch listing and commit search confirmed these refs; Integration4 did not exist on GitHub at that check.

The protected main worktree was on local `main` at `e71e66e7...`, six local commits ahead of its `origin/main` tracking ref. That worktree and its local commits were preserved. The Integration3 checkout was left intact. Candidate `origin` is `git@github.com:guideX/guideXOS-Server.git`. Candidate source was clean at the start of release packaging; generated artifacts and qualification evidence remain outside tracked source under `E:\CodexArtifacts\TASKBAR-INTEGRATION4\integration4-362b268fffde46c3abac3c408bf4c12b\` and the short-path diagnostic workspace under `E:\CodexArtifacts\TI4D_20261128_1632_362b\`.

The candidate starts at verified GitHub `main`, then merges Integration3 without rewriting either history:

| Ancestry item | Commit |
| --- | --- |
| First parent — verified GitHub main | `ab212fd4363324e62f588f4d718270b77782c44f` |
| Second parent — Integration3 | `ff4794839e76f3145540b335a9717770c7a795de` |
| Actual merge base | `02422a86d44319e6e6473342af7e8b1e29c55ff9` |
| Integration4 merge commit | `8d5858b4090ea236ff617fd9facb2de1eabb61d1` |

Git reported no textual conflicts. Semantic review covered `kernel/Makefile`, the protected-task/exception entry paths, `kernel/core/main.cpp`, and `kernel/core/native_elf_baremetal.cpp`. The final tree retains both histories. `git fsck --full --no-reflogs --unreachable` reported no object errors. The candidate branch itself remains separate from `main`.

## 3. CPL3 and Native ELF reconciliation

The Makefile keeps mainline CPL3/recovery defaults and the Integration3 platform/build integration. Diagnostic fault recovery is not enabled in the production build. A separate diagnostic ISO was built with `GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE`, `GXOS_ENABLE_CPL3_DIAGNOSTIC`, and `GXOS_ENABLE_CPL3_FAULT_RECOVERY_DIAGNOSTIC` explicitly enabled.

The shared Native ELF path preserves Integration3's canonical application identity and window/application ownership while retaining mainline's validated user-fault attribution and managed recovery path. CPL0/unclassified faults and invalid user contexts retain fatal handling; the merge does not broaden recovery to arbitrary kernel exceptions or remove privilege isolation. Hosted exception-frame, protected-task, diagnostic-gate, Native ELF policy, App Model identity, and action regressions passed. No source fix was needed.

These results establish source/hosted contract compatibility only. The Integration4 guest has not yet delivered a processor-generated CPL3 fault, observed its task transition/reaping, or demonstrated taskbar cleanup after such a fault. Those runtime claims remain open below.

## 4. Boot memory, RAMDISK, desktop, and taskbar

The release boot record retains UEFI BootInfo v3, the supervisor RAMDISK alias at `0x0000400000000000`, bounded page-table ownership validation, and read-only `/system` access. The production guest log records the RAMDISK alias, successful page-table-tree validation, successful root FAT32 mount, `/system` mount, heartbeat progress, and desktop initialization. The native screen capture shows the guideXOS desktop and wallpaper. Start opened through a guest key event; real File Explorer launched as a window and appeared as the “Files” taskbar entry.

The merged guest did not complete the broader taskbar cycle: minimize/restore, context-menu actions, pin/unpin, close cleanup, and relaunch identity were not re-run here. Integration3R1 records prior native results, but those historical results are not counted as fresh Integration4 acceptance.

The known partial behaviors remain complete hover-preview popup interaction, same-AppID multiwindow grouping, taskbar overflow/pagination, and real Explorer copy progress. No artificial windows or progress events were created. These remain bounded follow-up qualification items; no regression was demonstrated.

## 5. Storage, shutdown, and FAT integrity

The Production A image was a fresh 128 MiB disposable FAT32 guest image with ATA serial `GXOS-DATA-V1`. Its pre-boot SHA-256 was `f5934c5c81ceac86495f79d9ff3b70cbb7586ea4b0fd5953cc881d86aa223070`; after guest shutdown it was `e97b6a82420fb9adf55c70ad5fbe905cedc7ea31a4bfbb23bed582d4399d8848`. The guest root mounted writable and was browsable. The public-preview `/Documents` and `/AppData` mounts were not available in this production profile. Diagnostic Boot B used a separate copy of the previously preserved S22R22 data image (pre-boot SHA-256 `3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148`); it passed the user-data mount and all diagnostic filesystem readiness checks.

The shell `shutdown` path produced `[SHUTDOWN] storage_sync_begin`, `LFPASTE_FLUSH_END status=0x00`, `[VFS] sync complete mount=/ fs=FAT32`, `[SHUTDOWN] storage_sync_complete`, and `[SHUTDOWN] poweroff_request method=acpi-s5`. QAC then reported no remaining reservation or managed child for Production A. This is a clean sync/S5 result for that run. It does not prove settings or pin persistence across cold boots.

The ATA flush (80 checks, 0 failures), VFS mount (19/19), VFS read (4/4), both FAT mount diagnostic modes, and disposable hosted FAT/VFS persistence regressions passed. The production image was not subjected to a fresh offline FAT mirror/reachability inspection after release from QEMU; G16 remains partial. No unrestricted ISO writes or installation path were introduced.

## 6. Builds and hosted regressions

The canonical `ServerV03PacManOnly` production release build succeeded from clean source. The ISO is 90,245,120 bytes. Production kernel-profile flags were unset and diagnostic macros were disabled. Its SHA-256 is `d1bac13c001adaf6ceaa85ba65c7580096d9bc74a529484f8b54ba744d8811ea`; packaged kernel SHA-256 is `f4d5eeacebc270bf56fae4d40f98d565f5fdee9f84185d27fb57915667274cbc`; bootloader SHA-256 is `821144544fcdc59363aecc2adf242884bdc65feccbb68f11f23ff5ba43999b13`; RAMDISK SHA-256 is `ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05`.

The separate diagnostic ISO is explicitly marked not for public release. Its SHA-256 is `7c455c3b786c08c4b8192d0639b283eb684f63ac77617d3b68de9838c459ba37`; diagnostic kernel SHA-256 is `58fd22794a6745410e8acd6ab934bf56194487c309564d16e7e098380c4172ce`; bootloader SHA-256 is `d2ff7b0cf3a3f9ea1e6a7baf0085dcff9ef9b3f3c582c68c464c21d11f31228a`; RAMDISK SHA-256 matches the production image. The diagnostic build succeeded in a short-path clone after the long-path pip invocation exceeded Windows path limits. The outer wrapper returned a misleading failure after successful packaging because it checked a blank PowerShell `$LASTEXITCODE`; the manifest, artifact hashes, and build receipt verify the produced diagnostic ISO. The wrapper log is preserved.

Fresh hosted regression stdout and exit statuses are under `E:\CodexArtifacts\TASKBAR-INTEGRATION4\integration4-362b268fffde46c3abac3c408bf4c12b\hosted-run-20261129T012212Z\`. The run exited 0 for App Model identity (25/25), file activation (60/60), application actions (55/55), Settings runtime (908/908), ATA flush (80 checks), Native ELF security policy, taskbar model, VFS mount/read, user-data policy, CPL3 exception contract, protected-task contract, CPL3 diagnostic gate, AMD64 memory foundation, paging/RAMDISK alias, RAMDISK integrity, release RAMDISK mount (9/9), FAT mount diagnostics on/off, AMD64 context switch, and compositor pointer buttons. The paging alias test mapped 16,385 pages and validated 525 page tables. The release-RAMDISK test's first captured invocation omitted its required image argument and printed usage; the corrected invocation against the production `ESP\ramdisk.img` passed 9/9. This harness usage error is preserved separately and is not a source failure.

`git diff --check` is run before delivery. No test was changed to force a pass. The hosted memory result is not treated as native CPL3 evidence.

## 7. QAC native evidence

Production A was launched as QAC acceptance reservation `a501fbd5fd6e454ba9d95cfddaa968a4`, QEMU PID `28884`, under TCG with networking disabled. The exact ISO and QEMU arguments are in `production-bootA\launch.json`; serial output, QEMU debug log, QMP exchange transcript, ownership traces, and screenshots are preserved in that evidence directory. The observed native checks were UEFI boot, BootInfo, page-table tree, RAMDISK alias, root FAT32, `/system`, desktop, Start, File Explorer launch, and its taskbar entry.

The native log also reports `pin persistence=unsupported reason=settings-volume-unmounted`, and `/desktop.taskbar.position` was absent. Therefore no setting/pin save and cold-boot restore is claimed. Diagnostic Boot B passed readiness for `/`, `/Apps`, `/Documents`, and `/AppData`, with `/Apps/PacMan` registered. The supported `Ctrl+Alt+D` trigger was accepted and produced vector 14 at CPL3: error code `0x4`, CS `0x23`, RIP `0x00007F800000000A`, CR2 `0x00007F8000002000`, task CR3 `0x000000007CA40000`. The dispatcher returned task ID zero and logged `policy=unsafe-recovery-rejected`; it did not log a recovered/reaped task or post-fault result-42 task. The guest stopped making progress at the fatal rejection path. We did not observe a new boot, so the later un-timestamped QEMU CPU-reset diagnostic is not classified as a guest reboot.

Diagnostic Boot B ran under QAC reservation `3e468235fc1e4f1598ae471c915b07df`, QEMU PID `20704`, TCG, networking disabled. It used the candidate diagnostic ISO and a unique copy of the preserved S22R22 data image. The fault-trigger key chord was sent only after serial reported `readiness result=READY` and `trigger=CTRL+ALT+D state=ARMED`. After capturing the rejection, the owned guest was ended using the QMP `quit` command because the guest had entered the fatal halt path; QAC reported child exit code 0 and released the reservation. This was controlled harness cleanup, not a guest clean shutdown. The full serial file, pre-fault serial snapshot, QEMU debug log, QMP transcript, ownership trace, launch preflight, and screenshots are retained under `E:\CodexArtifacts\TI4D_20261128_1632_362b\cpl3-diagnostic-bootB-20261129T012406Z\`.

## 8. Artifact identities

| Artifact | SHA-256 | Qualification use |
| --- | --- | --- |
| Production candidate ISO | `d1bac13c001adaf6ceaa85ba65c7580096d9bc74a529484f8b54ba744d8811ea` | Native taskbar/desktop Boot A |
| Production kernel | `f4d5eeacebc270bf56fae4d40f98d565f5fdee9f84185d27fb57915667274cbc` | CPL3 diagnostics off |
| Production bootloader | `821144544fcdc59363aecc2adf242884bdc65feccbb68f11f23ff5ba43999b13` | UEFI image |
| Diagnostic ISO (not public release) | `7c455c3b786c08c4b8192d0639b283eb684f63ac77617d3b68de9838c459ba37` | CPL3 gated diagnostic |
| Diagnostic kernel | `58fd22794a6745410e8acd6ab934bf56194487c309564d16e7e098380c4172ce` | CPL3 and fault-recovery diagnostic enabled |
| RAMDISK (both profiles) | `ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05` | read-only system files |
| Production A data image before boot | `f5934c5c81ceac86495f79d9ff3b70cbb7586ea4b0fd5953cc881d86aa223070` | disposable writable root |
| Diagnostic B data image before boot | `3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148` | disposable copy; read/write diagnostic mount |
| Diagnostic B data image after fatal halt and QMP exit | `6cd043e16e7d96d35a761eaf2bdd2d27de81977ced7dd86f18fe729094ff1d5b` | no FAT-integrity claim; no guest clean shutdown |

## 9. Acceptance gate matrix

| Gate | Status | Evidence / remaining condition |
| --- | --- | --- |
| G1 — Current Git baseline and synchronization | **PASS** | GitHub main and Integration3 heads were verified; candidate starts from current GitHub main. Local protected main remains six commits ahead and untouched. |
| G2 — Isolated candidate and valid merge ancestry | **PASS** | Two-parent merge, exact base and parents recorded above; no textual conflicts; candidate worktree clean before report. |
| G3 — CPL3 exception-recovery reconciliation | **FAIL** | The supported native CPL3 #PF was attributed, but the merged recovery path rejected it and entered the fatal halt path. |
| G4 — Native ELF/application lifecycle consistency | **FAIL** | The native protected-task fault record was rejected before managed teardown; no post-fault taskbar cleanup/continuation occurred. |
| G5 — RAMDISK and paging validation | **PASS** | Native serial reports a valid page-table tree and mounted alias; hosted alias maps 16,385 pages with 525 page tables; release mount 9/9. |
| G6 — AMD64 release build | **PASS** | Canonical ServerV03PacManOnly ISO built from clean candidate source with diagnostics off. |
| G7 — CPL3 and targeted hosted regressions | **PASS** | Exception, protected-task, diagnostic-gate, memory, paging and context-switch tests passed. These are hosted/structural evidence. |
| G8 — Taskbar, desktop, App Model regressions | **PASS** | App Model 25/25, activation 60/60, actions 55/55, taskbar model, Settings 908/908, and pointer tests passed; native screen shows real Explorer. |
| G9 — Storage/filesystem regressions | **PASS** | ATA flush 80 checks, VFS mount/read, FAT mount modes, user-data policy, and hosted disposable FAT/VFS persistence tests passed. |
| G10 — QAC native UEFI boot | **PASS** | Production A reached the desktop with valid BootInfo, RAMDISK/paging evidence, root FAT32 and `/system`. |
| G11 — Native desktop, Explorer, essential taskbar | **PARTIAL** | Start, real Explorer launch, visible window and taskbar entry passed. Minimize/restore, menu actions, pinning, close cleanup and relaunch were not requalified. |
| G12 — Native CPL3 fault recovery | **FAIL** | Readiness passed and a processor-generated CPL3 #PF occurred, but the production diagnostic dispatcher logged `task=0 policy=unsafe-recovery-rejected` and entered its fatal halt path. |
| G13 — Post-fault lifecycle/kernel survival | **FAIL** | No recovery continuation, reaping, result-42 follow-up task, or advancing kernel heartbeat followed the #PF. |
| G14 — Settings and pin persistence | **PARTIAL** | Production A reports settings volume unmounted. No successful save/cold-boot restore was demonstrated. |
| G15 — ATA flush, VFS sync, ACPI S5 | **PASS** | Serial shows FAT flush status 0, VFS sync complete, and ACPI S5; QAC released the owned child. |
| G16 — Read-only FAT integrity | **PARTIAL** | No offline mirror, cluster-reachability, or directory integrity scan was run on the post-boot Integration4 image. |
| G17 — Preview/grouping/overflow/progress assessment | **PARTIAL** | Known limits are recorded; unsupported scenarios were not fabricated. |
| G18 — QAC cleanup | **PASS** | Production A and Diagnostic B child processes and reservations were released. Diagnostic B used owned QMP `quit` after the fatal halt; no other owner's reservation was interrupted. |
| G19 — GitHub candidate synchronization | **PARTIAL** | Candidate report/commit still needs a fast-forward push and remote head verification. No force-push or main update is authorized. |
| G20 — Final mainline merge readiness | **FAIL** | A real CPL3 page fault fails the merged recovery path. Fix and requalify before any controlled merge; other partial gates remain open. |

## 10. Remaining risks and smallest next actions

The primary blocker is the recovery contract rejection in Diagnostic B. Candidate commit `b30d118c8734847bec6ff23365dfec0b4e4d4ce4` adds diagnostic-only field logging to `gxos_amd64_record_user_fault`; it does not weaken the recovery predicate. Rebuild the diagnostic ISO from that clean source, run the same supported gate under QAC, identify the exact rejected contract field, and make the smallest correct source repair. Preserve this failing run. Never weaken frame validation or route an arbitrary kernel exception through the user-task reaper.

After the source repair: repeat the readiness and supported trigger; verify #PF, #UD, #GP, repeated #PF, CR3 restoration, safe off-stack reaping, and following result-42 tasks. Confirm heartbeat/kernel continuation, then cleanly shut down the guest and confirm QAC release. Separately use the native UI across two cold boots with a fresh writable image, then run a read-only FAT mirror/reachability inspection. Re-run the essential taskbar minimize/restore, context menu, pin, close cleanup and relaunch cycle on the merged candidate.

## 11. Candidate delivery and recommendation

The implementation merge commit is `8d5858b4090ea236ff617fd9facb2de1eabb61d1`. The final branch head will additionally contain this report and any completed qualification addendum. Before delivery, verify the final branch and worktree, run `git diff --check`, commit only the readiness report/qualification evidence intended for source control, and push only `integration/taskbar-integration4` as a fast-forward/new branch. Record the exact pushed branch head in the delivery record. Do not update protected `main` and do not force-push.

**Recommendation:** classify this snapshot as `TASKBAR_INTEGRATION4_REGRESSION_OPEN`; do not recommend the controlled merge into `main`. The CPL3 #PF recovery failure must be repaired and requalified first. Settings/pin persistence, post-boot FAT integrity, essential taskbar lifecycle, and GitHub candidate synchronization also remain incomplete.
