# TASKBAR-INTEGRATION5 — Mainline Merge Qualification

**Outcome: `TASKBAR_INTEGRATION5_READY_PENDING_DELIVERY`**

**Qualified staging branch:** `integration/taskbar-integration5-current-main-817e-20261130`

**Staging worktree:** `D:\dev\guideXOSServer_TASKBAR_INTEGRATION5_CURRENT_REMOTE_MAIN_20261129`

**Current-main reconciliation merge:** `e0a05c42861d2267bc8efee6f69e6300f314fc8f`

**Integration merge:** `38a44265f677fbaceefde953af2a7faf2cfe9ba5`

The original Integration5 candidate passed production, storage, persistence, and CPL3 qualification. After GitHub `main` advanced to `817e5958`, a fresh reconciliation merge was created with that commit as first parent and the original qualified candidate as second parent. The advanced commit adds S22R31 documents and its QAC runner, with no product or build source changes. The reconciliation was requalified with a fresh production build and a QAC boot smoke on the resulting ISO. No release promotion was performed.

## 1. Starting Git state and preservation

The remote is `origin` (`git@github.com:guideX/guideXOS-Server.git`). The GitHub connector independently resolved these branch heads during qualification and again before recording this result:

| Reference | Verified commit |
| --- | --- |
| GitHub `main` | `817e5958b7ddfff81523612cae2c558e86e0e4ce` |
| GitHub `integration/taskbar-integration4` | `348e04c70705d9ccc25dcb4e5e09e22ca4c701af` |
| Protected checkout `D:\dev\guideXOSServer` | `8e954d85af2dd3812f158992cf9c3d863e30dfa8` |

The original candidate push was safely rejected as non-fast-forward after `main` advanced. The user's SSH-authenticated `git ls-remote` and the GitHub read API both confirmed `main=817e5958`; no force update was used.

The protected checkout `D:\dev\guideXOSServer` remains on `main` at `8e954d85`, one commit ahead of its `origin/main` tracking ref. Its worktree currently has three modified S22R32 documentation files. The local-only S22R32 commit adds a scheduler diagnostic, tests, and changes `kernel/core/protected_task.cpp`. This separate workstream and its current edits were not included in this candidate and remain untouched.

The Integration4 worktree remains clean at `348e04c7`. The original Integration5 branch remains at `25d16fdd`; the new reconciliation branch is `integration/taskbar-integration5-current-main-817e-20261130`. Other existing D-drive Integration3/Integration4/Integration5 worktrees and external qualification artifacts were preserved. No stale worktree metadata was pruned after the drive move.

The pre-existing requested path `D:\dev\guideXOSServer_TASKBAR_INTEGRATION5` and branch `integration/taskbar-integration5` already exist at `88d11981` and were inspected clean; they were preserved. The current reconciliation candidate uses a separate branch and worktree because the original candidate push was rejected after `main` advanced. Candidate `git diff --check` passed. `git fsck --full --no-reflogs --connectivity-only` exited 0; it reported dangling objects but no missing or corrupt object. No garbage collection, pruning, reset, stash, branch deletion, or artifact overwrite was performed. Qualification outputs remain in ignored `out/` directories or their separate `E:\CodexArtifacts` locations.

## 2. Mainline changes and merge ancestry

The earlier candidate was based on `dfe5a2a9`; the user's rejected push then reported current GitHub `main` at `817e5958b7ddfff81523612cae2c558e86e0e4ce`. A fresh GitHub ref read during this reconciliation again confirmed `main=817e5958`; Integration4 remains `348e04c70705d9ccc25dcb4e5e09e22ca4c701af`. Their merge base is `ab212fd4363324e62f588f4d718270b77782c44f`; since that base, current main contains 20 commits and Integration4 contains 40. The newer mainline includes the S22R29 fault-recovery closure, S22R30 timer-preemption diagnostics, S22R31 controlled CPL3 termination, and subsequent exception, protected-task, memory, QAC, and data-device changes.

The first Integration5 merge `38a44265` remains in the candidate's history, with:

1. First parent: then-current main `dfe5a2a995db701fe5949a6308c1274aac4aa50d`.
2. Second parent: verified Integration4 `348e04c70705d9ccc25dcb4e5e09e22ca4c701af`.

The current-main reconciliation merge `e0a05c42861d2267bc8efee6f69e6300f314fc8f` is a normal two-parent merge with current GitHub main `817e5958` first and the original qualified candidate `25d16fddc886af39108fb67bd2fcfe4a18b400a4` second. Both parents are in its ancestry. Integration4's taskbar history, including source merge `8d5858b4` and RF correction `5392312c`, remains in ancestry. The source corrections after `38a44265` are `d77c21ad` (persist taskbar state through `/AppData`) and `4f005111` (guard S22R31-only diagnostic state when that opt-in feature is disabled).

The product-source and build-input diff from `4f005111` to `e0a05c42` contains only the three S22R31 documents, its QAC runner, and this merge record; no kernel, application, taskbar, storage, package, or build-configuration input changed. The added runner passed Python AST parsing and static review; details are in Section 10.

## 3. CPL3 compatibility and safety

Integration4 isolated the prior `task=0` rejection to the architectural resume flag in the processor-saved RFLAGS value. The merged validator accepts the permitted RF bit while retaining the existing checks for task ownership, selectors, frame structure, exception class, and recovery context. Eligibility was not broadened to arbitrary kernel exceptions.

The current-mainline Guest C run reproduced the relevant architectural frame: a genuine CPL3 #PF with `RFLAGS=0x10002`. The merged implementation attributed it to task `0x522900`, recorded vector `0x0E`, error `0x4`, and `CR2=0x00007F8000002000`, then restored kernel CR3, reaped the faulted task, and returned frame accounting to baseline. The normal protected task returned result 42 afterward.

The same QAC guest recovered #UD (task `0x522902`, vector 6), #GP (task `0x522904`, vector 13, error `0x40A`), and a repeated #PF (task `0x522906`, vector 14). Each record reported verified task ownership, kernel continuation, cleanup/reaping, and baseline accounting. The diagnostic gate completed with `result=PASS`, normal-after-fault checks passed, and the PIT heartbeat continued. A real desktop Start menu was also shown after recovery.

Hosted exception-frame, protected-task, termination/lifecycle, and fault-gate contract executables all exited 0 from the exact qualified source. The termination contract retains S22R31 readiness coverage. The CPL3 guest used the fault-recovery diagnostic profile with S22R31 termination opt-in disabled; production defaults also keep diagnostics disabled.

## 4. Persistent-data architecture

The candidate stores taskbar presentation settings and pin records through the existing VFS `/AppData` paths. In the supported external-data profile, `/AppData` is an alias to `/Documents/APPDATA` on the writable data device. `/Apps` remains under the trusted read-only release RAMDISK. The taskbar persistence code does not treat writable user data as an executable package source or bypass VFS with direct disk writes.

The current user-data selection policy still requires stable identity `GXOS-DATA-V1`, rejects missing or duplicate identities, prevents the trusted system device from being reused as user data, and rejects unsupported write/flush/controller/geometry cases. Hosted FAT/VFS persistence exercised the production FAT and VFS sources against a disposable copy, including existing document preservation, settings and taskbar pin readback, restart reload, rename rollback, flush failure, and shutdown sync.

## 5. Native ELF and taskbar lifecycle

The production guest launched the real File Explorer from Start. Evidence includes the real window and running taskbar entry, minimize and restore, the taskbar context menu, pin and unpin, and close cleanup. The after-close screenshot shows the desktop with only Start in the taskbar; clicking the Files taskbar item subsequently reopened the real Explorer window. Screenshots are under `E:\CodexArtifacts\TASKBAR-INTEGRATION5\qac\guest-a-production-current-main-20261129\output\screenshots`.

Guest B independently closed a pinned Files window and relaunched it from its pinned taskbar item. Guest C's post-recovery screenshot and serial record show that the desktop remained responsive after fault recovery. The hosted Native ELF security-policy regression passed 29 policy cases with zero failures, including rejection of writable package storage, writable aliases, AppData impersonation, altered executable identity, changed storage generation, and incomplete runtime resource pins.

The following remain partial, as in Integration4: full hover-preview popup interaction, same-AppID multiwindow grouping, taskbar overflow/pagination, and genuine File Explorer copy-progress display. These were not fabricated, and no serious new defect was observed in the accepted taskbar flows.

## 6. Memory, paging, and RAMDISK

The UEFI paging-alias regression passed, including validation of noncanonical, overflowing, misaligned, and conflicting mappings before mutation, followed by a 16,385-page alias with 525 page tables. RAMDISK integrity helpers passed 17 assertions. The release RAMDISK mount test passed 9/9 checks against the exact production image, including read-only ownership, root registration, `/Apps` enumeration, and PacMan manifest identity.

The 16 KiB GCC stack-budget guard passed using `.su` records from the exact `4f005111` diagnostic worktree. The guarded worst CPL3 lifecycle/reaper path measured 3,384 bytes, leaving 13,000 bytes of the 16,384-byte stack; exception dispatch measured 1,640 bytes, and readiness measured 3,592 bytes. All guarded paths exceeded the required 4,096-byte headroom. The hosted context-switch ABI test passed; it does not claim timer preemption or guest scheduling coverage.

## 7. Builds and artifacts

The original qualification artifacts below were built from source `4f005111668329e2ac0ef1037256bdeaa3899edb`; no stale binary substitution was used.

| Profile | Build identity and result |
| --- | --- |
| Production `ServerV03PacManOnly` | Build ID `70e16b2b-e45e-47cb-84eb-c7f3636ac1a2`; success; diagnostics and public-preview mode disabled. UEFI ISO: `E:\gXOS_TASKBAR_I5_PROD\out\release-profile\70e16b2b-e45e-47cb-84eb-c7f3636ac1a2\artifacts\guideXOS-Server-v0.3.0-amd64-pacman-only-candidate.iso`; 90,245,120 bytes; SHA-256 `8a89546ddb3a17507492a7220c9147b10c21d2f7a71561cc1e544413d3b97286`. |
| Public Preview persistent-data profile | Build ID `a02aefab-1dcb-478a-9e46-4d1666745b87`; production diagnostics off. ISO: `E:\gXOS_TASKBAR_I5_PREVIEW\out\release-profile\a02aefab-1dcb-478a-9e46-4d1666745b87\preview-artifacts\guideXOS-Server-v0.3.0-amd64-public-preview-pacman-only-candidate.iso`; SHA-256 `527ab535e1f4a9103267fe154f33c0fbaa44fcbf1ecb4f9afb4e763c38011061`; 90,245,120 bytes. |
| CPL3 fault-recovery diagnostic | Build ID `de9ee0dc-5a6c-4714-8f0c-d4f09336ccec`; CPL3 fault diagnostics enabled and S22R31 termination opt-in absent. ISO SHA-256 `735b8ab9c0c01fe95674c59eeb20df2efa5be8dc2c3c625294bd1e6a454531dc`. |
| Reconciled production `ServerV03PacManOnly` | Build ID `92f69b40-281b-49f6-b18e-754516f80a3f`, source commit `9f6103717024e756a7786cdc4b3608d0eb10b82a`, clean detached worktree `D:\dev\I5_MAIN_817E_BUILD`. ISO: `D:\dev\I5_MAIN_817E_BUILD\out\release-profile\92f69b40-281b-49f6-b18e-754516f80a3f\artifacts\guideXOS-Server-v0.3.0-amd64-pacman-only-candidate.iso`; 90,245,120 bytes; SHA-256 `cd43b8843c1a76b659febb0aadae128d7a8ec22beab12da7d7c0058cc7cdcf07`; ISO manifest SHA-256 `43d90d65aaf3935e94da2f95f6125795676657e15e4b7d77439f8a4c0f96636d`. |

The reconciliation build ran the canonical `create-release-iso.ps1` with `-RequireCleanWorktree -BootstrapTools`. It exported pinned PacMan commit `8fc2aedd603ddc57e492bdc02c99442bb165109b`, verified the locked Mbed TLS 4.1.0 / TF-PSA-Crypto 1.1.0 tree and three profile patches, and completed all six build stages plus ISO verification. Its manifest records clean packaging start and source commit `9f610371`; the only changes from the prior qualified product-source tip are documentation and the S22R31 runner. The pinned PacMan path was restored at `D:\dev\pacman\guidexos` (repository root `D:\dev\pacman`, clean HEAD `5d6133bfd206ab44d3d369a95b98ee004523936d`).

Two earlier rebuild attempts were preserved without substituting artifacts: build ID `158bb30b-7df2-41b6-b510-bfa878aedf62` stopped before ISO creation when the PacMan path was absent; build ID `23381b72-db94-4c55-9553-9739a1644623` hit Windows path-length limits while extracting the committed PacMan archive from the long worktree. A short detached worktree at the exact candidate commit avoided that extraction limit. A subsequent attempt stopped at the missing generated Mbed TLS dependency; the repository's pinned bootstrap then installed and verified it before the successful build above. No failed attempt produced a release ISO.

The reconciled production kernel SHA-256 is `12fbfaba80cd963fd4ff6ffffd1ee892e43c5f31dfa9f85b4d42a545b877e0fa`; RAMDISK SHA-256 is `ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05`; UEFI `BOOTX64.EFI` SHA-256 is `17a76c11e202f79b21c59e027d0e744b4c3df62c2c71953ea7694f218c1f636c`; PacMan ELF SHA-256 is `eeb544bbb2e2574eeaed7bb7f0bad61ea24f6945231b7757223a225b30b8e1cc`; PacMan `app.json` SHA-256 is `3f3592e6c76053e323f16d48073e98c67d7f5702b8e47f0b507d6bfb3d126449`. The UEFI loader hash differs from the previous build (`f6de7e3a...`); the new loader was booted through desktop readiness in Guest A2 below. The production packages retain pinned identity checks.

## 8. Hosted regression results

Fresh hosted outputs are under the candidate's ignored `out\validation\taskbar-integration5-final` directory. Additional rerun transcripts are under `final-verification-logs-20261129`.

| Area | Result |
| --- | --- |
| Taskbar application model | 118 labelled assertions passed. |
| App Model identity / file activation / application actions | 25/25, 60/60, and 55/55 passed. |
| Settings native runtime | 908/908 passed; 100 lifecycle repetitions, 250 provider refresh cycles, and 1,000 notification/state transitions. |
| Window UI, compositor pointer, compositor resize | All three focused executables passed. |
| CPL3 exception recovery, protected task, task termination, diagnostic fault gate | All four exact-source executables exited 0. |
| AMD64 memory foundation, paging alias, RAMDISK integrity, context switch | All passed. |
| Stack-budget guard | Passed with the measurements in Section 6. |
| ATA PIO flush | 80 checks, 0 failures. |
| VFS mount table / hosted read | 19/19 and 4/4. |
| User-data volume policy | All 9 selection and rejection cases passed. |
| FAT mount diagnostics | Diagnostics off: 7/7; diagnostics on: 15/15. |
| Release RAMDISK mount | 9/9. |
| FAT/VFS persistence | 88 checks, 0 failures on a disposable image copy. |
| Native ELF security policy | 29 cases, 0 failures. |
| QAC persistent-profile / acceptance-runner / development-launcher contracts | 8/8, 171/171, and 80/80. |
| Navigator smoke stack contract | 7 heap-scoped fixtures; no automatic kernel-stack `NavigatorApp` objects. |

`git diff --check` passed after the source integration and again before documenting this result.

## 9. QAC native acceptance

QAC 2.0 was online before and after the runs. All QEMU launches were acceptance-mode children registered with QAC; networking was disabled. Guest B used the supported external raw data image with `ide-hd` serial `GXOS-DATA-V1`. The preview ISO, OVMF, and data image were identified before launch. OVMF SHA-256 was `2df617a6fd1bae41ec7c0e3bceca96c928a5a88d8dc198468d34733393ab2792`.

**Guest A — production desktop:** QAC reservation `109ee7d9ad174165abce696fb9544657`, child PID 30148. It reached the UEFI desktop with the real File Explorer and completed the essential taskbar interactions in Section 5. Start-menu shutdown recorded flush status 0, VFS sync completion, and ACPI S5.

**Guest A2 — reconciled production ISO boot smoke:** QAC reservation `d14d99f3f7a64064a6431bf095c8bc1f`, child PID 10016, ran the new ISO from Build ID `92f69b40-281b-49f6-b18e-754516f80a3f` with OVMF SHA-256 `2df617a6fd1bae41ec7c0e3bceca96c928a5a88d8dc198468d34733393ab2792`, TCG, and networking disabled. Serial confirmed the UEFI bootloader, kernel load, 64 MiB RAMDISK, and `desktop_event_loop_active=true`. A QMP screendump was preserved at `D:\dev\I5_MAIN_817E_BUILD\out\validation\taskbar-integration5-reconciled-iso-boot-20261130\production-desktop.ppm`. QMP `quit` ended this bounded bootloader smoke; it does not claim ACPI S5 or repeat the taskbar interaction suite. QAC reported child exit 0 and `inspect` state `Released`.

**Guest B — persistent settings and pins:** The same 128 MiB disposable FAT32 image was used through three cold boots:

1. Boot A reservation `da97b14d6d0b4b8db4a17f5838936530`, child 24876. `ata1s` was selected by stable identity; `/Documents` and `/AppData` mounted on that device while `/Apps` remained on the read-only release RAMDISK. The guest saved top/expanded/icons-only settings and one File Explorer pin, then completed a clean flush/VFS-sync/ACPI-S5 shutdown.
2. Boot B reservation `9d557cc8d6ba46808f70736b5e45f520`, child 8308. Cold boot restored those settings and the pin. The pin was removed; left/compact/icons-and-labels settings with previews and activity enabled were saved, followed by clean S5.
3. Boot C reservation `cf2e351c612f45e3b9b48efd842d4813`, child 6956. Cold boot restored the second settings set and an empty pin list. Flush and VFS sync completed before guest shutdown.

Every shutdown recorded ATA flush status `0x00`, VFS sync completion, and an ACPI S5 request. Each reservation is now confirmed `Released`. The image `E:\CodexArtifacts\S22R22\persistent-data\taskbar-integration5-preview-persistence-data-20261129.img` ended at SHA-256 `c8597ef5d29d0696b43916d06c66ff4393491ba1b2b520bb42391cc857b5bb5d`. A byte-identical copy was audited read-only: FAT mirrors match; 26 allocated clusters are all reachable; no orphan, bad, reserved-link, or other FAT errors were found. The pin file contains `version=1`; `DESKTOP.CFG` contains the restored left/compact and presentation values. Audit output is `E:\CodexArtifacts\TASKBAR-INTEGRATION5\storage-audit-20261129\audit-result.json`.

**Guest C — CPL3 fault recovery:** QAC reservation `4a4c8d928a1a413190d7cbac68b541f1`, child PID 30004. The raw guest serial and QMP transcript show the fault recoveries in Section 3, desktop responsiveness after recovery, and a guest-originated ACPI S5 shutdown.

## 10. QAC runner classification and cleanup

The QAC launcher contract passed 171/171 checks, the QAC development launcher contract passed 80/80, and the persistent-data launch-profile contract passed 8/8. The added `scripts/run-s22r31-qac-guest.py` passed Python AST syntax parsing and static review: it checks for an exclusive idle QAC lane, launches QEMU only as a QAC-managed child, controls it through loopback QMP, and verifies QAC reservation release. It was not run because it starts a separate opt-in S22R31 termination guest. The additional Guest A2 boot smoke used a one-off harness whose post-run parser initially looked for QAC output only on stdout; QAC had written its launch/release transcript to stderr, so that harness exited 1 after the child exited. Independent `inspect`, serial milestones, QAC child-exit record, and final coordinator inventory verified this guest run and release. Native evidence came from actual QAC-managed acceptance children.

Guest C's helper `output\execution.json` remains classified `RecoveryRequired` / `INCOMPLETE`; after guest S5, a QMP query returned `VM not running`, so that helper did not record its own child-exit/release fields. This is **not** relabeled as a helper PASS. A fresh QAC `inspect` of the exact reservation later reported `state=Released`, reason `Registered child process exited`; child PID 30004 was absent. The Guest A2 reservation also inspected as `Released`, reason `Managed child exited`. Final QAC `status` showed zero QEMU processes, reservations, managed sessions, queued entries, or blocked entries. The other four original Guest A/B reservations also inspect as `Released`.

Thus QAC ownership cleanup is verified, while Guest C's wrapper-level terminal assessment remains incomplete. The native CPL3 acceptance result is supported separately by the preserved serial, QMP, screenshots, reservation identity, and live QAC release inspection.

## 11. Acceptance matrix

| Gate | Status | Evidence |
| --- | --- | --- |
| M1 — Current remote main and Integration4 verified | **PASS** | GitHub ref API and the user's SSH read confirmed main `817e5958`; Integration4 is `348e04c7`. |
| M2 — Existing local work preserved | **PASS** | Existing `D:\dev\guideXOSServer_TASKBAR_INTEGRATION5` at `88d11981` is clean and untouched. Protected `D:\dev\guideXOSServer` remains at local-only `8e954d85` with three modified S22R32 docs preserved. |
| M3 — Correct isolated merge ancestry | **PASS** | Reconciliation merge `e0a05c42` has `817e5958` first and qualified candidate `25d16fdd` second; the nested `38a44265` preserves Integration4 as its second parent. |
| M4 — New CPL3 source reconciled | **PASS** | RF frame compatibility retained; S22R31 opt-in state guarded; no recovery-policy broadening. |
| M5 — Required diagnostic recovery gates | **PASS** | Hosted contracts pass; Guest C recovered #PF, #UD, #GP, and repeated #PF with identity and cleanup. |
| M6 — Persistent-data architecture preserved | **PASS** | `/AppData` alias and `GXOS-DATA-V1` selection validated; `/Apps` remains trusted/read-only; policy cases pass. |
| M7 — Native ELF and taskbar lifecycle | **PASS** | Real Explorer launch, running state, minimize/restore, context menu, pin/unpin, close cleanup, and relaunch observed; Native ELF policy tests pass. |
| M8 — RAMDISK and paging checks | **PASS** | Paging alias, integrity helpers, read-only release mount, and 16 KiB stack budget pass. |
| M9 — Production AMD64 build | **PASS** | Fresh clean `ServerV03PacManOnly` build ID `92f69b40` from candidate commit `9f610371`; ISO checksum verified and embedded payload identities recorded in Section 7. |
| M10 — Hosted regression suites | **PASS** | Taskbar, App Model, settings, compositor, CPL3, memory, storage, QAC contracts, and native-ELF policy results in Section 8. |
| M11 — Native desktop and taskbar | **PASS** | Prior Guest A completed real Explorer/taskbar interactions; Guest A2 booted the freshly built reconciliation ISO through desktop readiness; Guest B closed and relaunched Explorer from its pin. |
| M12 — Native CPL3 recovery | **PASS** | Guest C genuine fault records, reaping, normal-after-fault tasks, and continued heartbeat. |
| M13 — Settings and pin persistence | **PASS** | Guest B restored settings/pin A→B and a second settings set/empty pin list B→C. |
| M14 — FAT integrity and clean S5 | **PASS** | All three Guest B boots flushed and synced before S5; read-only image audit has no FAT errors. |
| M15 — No serious new integration regression | **PASS** | No new taskbar, kernel-safety, executable-authorization, data-volume, or shutdown regression found. |
| M16 — QAC fully released | **PASS** | Six exact reservations, including Guest A2 `d14d99f3...`, inspect as `Released`; final QAC status has zero processes, sessions, reservations, or queue entries. Guest C wrapper caveat remains recorded in Section 10. |
| M17 — Remote main stable during qualification | **PASS** | GitHub ref API immediately before recording this reconciliation still returned `817e5958`. Recheck immediately before push. |
| M18 — Final integration source and evidence committed | **PASS** | Source merge `e0a05c42` and this report are committed on `integration/taskbar-integration5-current-main-817e-20261130`; the final report commit is the documentation-only branch tip. |

## 12. Delivery status and protected local main plan

The technical candidate is prepared, but **GitHub `main` has not been updated**. The user's push of the original candidate branch was safely rejected as non-fast-forward after `main` advanced; the user then authenticated a read and confirmed `817e5958`. A noninteractive SSH read from this agent environment failed with `Permission denied (publickey)`, so this environment cannot perform the push. No force update or alternate write identity was used.

From the PowerShell prompt, use the reconciliation worktree and push its exact branch:

```powershell
Set-Location 'D:\dev\guideXOSServer_TASKBAR_INTEGRATION5_CURRENT_REMOTE_MAIN_20261129'
git status --short --branch
git push origin integration/taskbar-integration5-current-main-817e-20261130:main
git ls-remote origin refs/heads/main
```

This is a normal fast-forward because verified remote `main` `817e5958` is the first parent of merge `e0a05c42`, which is an ancestor of the candidate branch tip. If main advances, stop and reconcile the new commits. If branch protection rejects the update, use the repository's PR workflow; do not force-push or bypass protection. The original `integration/taskbar-integration5` branch and its existing `D:\dev\guideXOSServer_TASKBAR_INTEGRATION5` checkout remain preserved.

Do not reset or fast-forward protected local checkout `D:\dev\guideXOSServer` automatically. It is at `8e954d85` (one commit ahead of `origin/main`) and has three modified S22R32 documentation files. First preserve those edits and commit under their own workstream or record a patch; then fetch and review both histories and the S22R32/source overlap. Keep `8e954d85` reachable, reconcile deliberately, and rerun the S22R32 scheduler contracts/guest qualification before any later integration into main.

## 13. Remaining limits and next milestone

Native qualification used QEMU TCG with OVMF. It does not claim hardware-accelerated validation. The four bounded taskbar scenarios in Section 5 remain follow-up work. Guest C's QAC helper remains `RecoveryRequired` even though QAC itself later verified the child exit and reservation release; improve that wrapper's handling of guest-originated S5/QMP `VM not running` only in a separate targeted change.

Next milestone: deliver this branch with the normal fast-forward push (or required PR), verify the GitHub `main` SHA and parentage, and perform lightweight post-delivery source/contract checks. Do not promote a v0.3 release from this integration.
