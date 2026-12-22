# TASKBAR-INTEGRATION5R3R3 mainline reconciliation and final readiness

## 1. Disposition and scope

**TASKBAR_INTEGRATION5R3R3_FINAL_MERGE_READY** is the technical qualification result for the pinned cutoff below. Publication remains pending, followed by an owner-authorized merge. No merge into the primary checkout was performed. Native qualification here means managed QEMU guest execution. Physical hardware acceptance was not performed.

The source qualified was `ac0c91ef561527461bee9d18f59bde068253846d`. The report commit contains documentation only. All build and guest evidence was produced from that source. The normal ServerV03PacManOnly profile retains its writable-root compatibility policy. The additional public-preview profile was separately built and exercised for the read-only boot-image policy.

## 2. Starting Git topology and preservation

The owner-designated primary checkout `D:\dev\guideXOSServer` was on `codex/s22r43r2` at `76609b19cb5e89dc07e6ad0dc6c23196e787051e`. It was inspected read-only and left untouched. Its tracked and staged state was clean, its branch matched its configured upstream, and its local main was 66 commits ahead of its cached origin/main. Its local main and cached remote state were not used as the cutoff. The older `E:\dev\guideXOSServer` topology has a separate Git directory and its cached refs are not authoritative.

The R3R2 checkout `D:\dev\guideXOSServer_TASKBAR_INTEGRATION5R3R2` has its own Git directory. Its clean branch `integration/taskbar-integration5r3r2` and published head were `749bedec14dde08bcd31623de1cc51797c1c6223`. Its tracked and staged state was clean and its branch matched its configured upstream. Its native-qualified source was `b6f3e2893a1ee6a3f4fe6ccae14dbf416d780d57`. The R3R2 report and ignored evidence at `out\validation\taskbar-integration5r3r2-20261220-161835` were preserved. No historical taskbar recovery was reopened.

R3R3 is a linked worktree at `D:\dev\guideXOSServer_TASKBAR_INTEGRATION5R3R3` using the R3R2 object store. Its branch is `integration/taskbar-integration5r3r3`. GitHub main was independently checked and fetched into `refs/remotes/r3r3-cutoff/main`. Git integrity checks passed. The primary, R3R2 and older E: repositories were inspected for worktrees, upstreams, local-only commits, staged and untracked changes, and ignored build and validation outputs. Existing ignored outputs were preserved. The R3R3 branch had no upstream at the start. No worktrees were removed, moved or pruned.

## 3. Pinned cutoff and mainline comparison

Shared ancestry `079212c87b0809bbab6e1f6cdc89ea8e2371af0f`. Pinned GitHub main `798ba6aa64aa510e293937c2088c6495864942e4`. GitHub main was checked again after qualification and remained at this SHA. The following is the full mainline commit range from the shared ancestor.

- `36b396fcc834a5dd976439c19a4c1f2e9d360776` docs: close out S22R34R1 qualification
- `e094f4b01e6fbeb4b2e5ae48ed08584c38b608a8` S22R34: qualify processor-state isolation handoff
- `0ad340eb6e003c589d4de3efc93d2a9bb1f0de88` docs: record S22R34R1 interactive guest results
- `59c257ed9fe96fbd9d1bcfc15dc1a88dd2e9a181` S22R35: qualify legacy processor-state fallback
- `d5d51322efd2ac301183ca5e181de18c73d2c84f` S22R35: qualify guest data persistence and shutdown
- `00a39a396ea83a13c8df6626c54c5ab8f556aa29` docs: qualify S22R35 processor and lifecycle
- `cb8bd01fbb83aba168ad9e6f76d7ab283febaaaf` Add S22R36 protected resource syscalls
- `cd9edfb8c30f0e76aee209faa91082d5ba3a30ed` Use PowerShell-compatible archive extraction
- `01b5d3f5e829111471a5c832c086fe25a00c64a0` Record S22R36 candidate and QAC disposition
- `6f9f10a1fd00e17e700ab6a49dfb3bf90689c6ed` Refresh final S22R36 QAC preflight
- `136c76d3d5c13a810ee13e6044d298713dd1bc71` Record final S22R36 QAC owner state
- `f7e298ef2d0e66f3e83ff88de980f18adea5f9b9` ...
- `f606f252f4e21a69bcb196663b0e9144e09558b0` Fix S22R36 syscall return shadow-space restoration
- `b1bac5f9d17533e5bf320d8e2d4a67e4f46932cc` Wait for live owner handle in isolation diagnostic
- `d4e90c7e24e3c9d4b27c0ddd56dd0cf7f914c3ad` Merge main PHYSICAL1 instrumentation into S22R36
- `b2a479dde21ba67ca511191c4fc5bc2189d807f8` Forward complete S22R36 diagnostic profile through release builds
- `e51bba22a65534fc70eb51634a342b718875c04e` Set expected user flags before resource fault diagnostic
- `88b09d937385e20101abaf88151870f5bb2da4e8` Publish live resource handle to isolation diagnostic
- `7eca1c4c1d033e0ffd6b86b93ce52c7e3e1f953d` Record S22R36R1 reconciliation and managed guest results
- `5e185f7418567a693df2acd09f20dc29a97c2d9c` Add opt-in S22R36R2 guest persistence probe
- `ec945ed4afbc67b7c67cd4db225ffb324d99e2b7` Synchronize fault diagnostic with observed survivor progress
- `fec182c9bfaa2770fd448f31970285c128c5804f` Record R2 qualification evidence and provenance
- `acbf7ddad18b2dd71a6a7706087a2b44fcb5a8ee` Limit diagnostic publication to live ready fault task
- `f2d2428fcfcf18f7e79ec82febab46d465313c41` Close S22R36R2 managed lifecycle qualification
- `798ba6aa64aa510e293937c2088c6495864942e4` Clarify offline inventory evidence location

Mainline added S22R35 processor capability and fallback handling, S22R36 protected-resource syscalls and ownership, native ELF resource access, diagnostic build support, and storage and boot regressions. The taskbar branch carries application grouping, identity, window controls, persistence, customization, and desktop shutdown. The resulting tree retains the selected mainline history and reconciles the overlapping implementations.

## 4. Merge ancestry and semantic decisions

Merge `ac0c91ef561527461bee9d18f59bde068253846d` has first parent `749bedec14dde08bcd31623de1cc51797c1c6223` and second parent `798ba6aa64aa510e293937c2088c6495864942e4`. The tree is `dfea238f2f837fd428886c2c5fe30f57f1ae13b6`. No squash was used.

The conflicts were resolved in `kernel/core/desktop.cpp`, `kernel/core/protected_task.cpp`, `kernel/core/include/kernel/amd64_multitask_scheduler_contract.h` and `tests/amd64_multitask_scheduler_contract_test.cpp`. The desktop retains taskbar routing, pin and window controls, layout and settings, and uses the storage-synchronized shutdown path. Trailing whitespace in four incoming historical documents was removed for the final diff check.

### S22R35 processor compatibility

The S22R35 processor and lifecycle reports and S22R36 syscall architecture, ownership and final lifecycle reports were reviewed with their tests. The mainline capability discovery and XSAVE/FXSAVE selection remain in place. The kernel does not require unconditional host XSAVE or AVX support. The native tests exercised WHPX XSAVE with enabled mask 7, size 832 and alignment 64, and TCG with XSAVE/AVX disabled, FXSAVE mask 3, size 512 and alignment 16. The fallback test requires XGETBV to remain blocked. Both runs checked per-task state, kernel-entry stacks and return frames. These results describe the two emulated configurations only.

### S22R36 protected resources

The mainline protected syscall dispatch, user-range validation, handle and memory ownership, per-task entry protection, and resource release paths remain. The fault publication path checks the ready task, runnable-queue membership and owned resources before writing its private frame. Fault acceptance retains identity, generation, saved-context, CR3, owned-frame and survivor checks. The mainline Native ELF resource access and protected-resource service remain subject to the mainline checks, including cross-task rejection and cleanup after exit or cancellation.

### S22R34 recovery and desktop compatibility

Progress is published only after the survivor has a nonzero observation below its workload limit. The faulting task waits with a bounded loop and traps on timeout. The publication checks the target task state, queue membership and owned data frame. Recovery retains the kernel continuation and selective reaping checks. App Model identity, real File Explorer activation, taskbar running and pinned state, preview settings, and `/AppData` preference remain in the integrated desktop. Native ELF discovery and package-relative access remain on the mainline authorization path.

## 5. Hosted qualification

Final result **25 of 25 scripts passed** against the source commit. The first pass returned 23 of 25 because the two UEFI scripts require fresh output directories. Both passed on retry with fresh directories. No test assertions were changed to obtain a pass. Counts are script-level results. Per-test output and executable hashes are in `hosted-v3` under the evidence directory.

| Test | Final result |
| --- | --- |
| `run-taskbar-application-model-test` | PASS |
| `run-settings-native-runtime-test` | PASS |
| `run-user-data-volume-policy-test` | PASS |
| `run-fs-fat-persistence-test` | PASS |
| `run-ata-pio-flush-test` | PASS |
| `run-uefi-paging-alias-test` | PASS (retry) |
| `run-uefi-ramdisk-alias-regression-test` | PASS (retry) |
| `run-ramdisk-integrity-diagnostic-test` | PASS |
| `test-native-elf-security-policy` | PASS |
| `test-amd64-exception-recovery-contract` | PASS |
| `test-amd64-timer-preemption-contract` | PASS |
| `test-amd64-task-termination-contract` | PASS |
| `test-amd64-multitask-scheduler-contract` | PASS |
| `test-amd64-protected-task-contract` | PASS |
| `test-cpl3-fault-recovery-diagnostic-gate` | PASS |
| `test-amd64-extended-state-contract` | PASS |
| `run-compositor-pointer-buttons-test` | PASS |
| `run-app-model-file-activation-test` | PASS |
| `run-app-model-identity-test` | PASS |
| `run-file-explorer-open-with-model-test` | PASS |
| `test-amd64-protected-resource-syscall-contract` | PASS |
| `test-amd64-memory-foundation` | PASS |
| `test-release-build-integrity` | PASS |
| `amd64_s22r33_continuation_assembly_test.py` | PASS |
| `test-s22r36-int80-stack.py` | PASS |

## 6. Production builds and artifacts

Both canonical builds used the clean source commit above. GCC 15.2.0, GNU ld 2.46.0 and NASM 2.16.03 were recorded in each `ESP/build-identity.txt`. The package was compiled with the LLVM toolchain. Bootloader, AMD64 kernel, symbol audit, RAMDISK and PacMan package stages passed. The package manifest and ELF were checked during packaging. The canonical ISO verification checked the UEFI layout and manifest. The root image and writable data are separate in the public-preview security profile.

| Profile | Build identity | ISO SHA-256 |
| --- | --- | --- |
| `ServerV03PacManOnly` | `b364786c-54c9-47f0-bdb3-a6faa5df6d55` | `5af3bdaee62adc5a3fe0bc5b37100c207faad7fdf40f59247b1b2124cf04dd69` |
| `ServerV03PublicPreviewPacManOnly` | `c02635ed-5436-42ce-951f-408a5611570f` | `f06dac8ea89d26d61c99e27e5c025fad8169296cf8d0b370d0df3df516efed09` |

Artifacts are under `out/release-profile/<build-id>/artifacts` for the standard profile and `out/release-profile/<build-id>/preview-artifacts` for public preview. Each includes the ISO, checksum and manifest. Build logs are `production-build-retry.log` and `production-preview-build.log` in the evidence directory.

| Component | SHA-256 |
| --- | --- |
| Standard kernel | `b05e590ebc3780af80c87c1eccd1bdca2dd9a9887311051d75a9e91064fa35e1` |
| Preview kernel | `a44645325f00f5052caf5cf317e91da6f567d67c10e7220ae25f86cd1d3b3c25` |
| PacMan manifest, both | `3f3592e6c76053e323f16d48073e98c67d7f5702b8e47f0b507d6bfb3d126449` |
| PacMan ELF, both | `eeb544bbb2e2574eeaed7bb7f0bad61ea24f6945231b7757223a225b30b8e1cc` |
| RAMDISK, both | `ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05` |

Diagnostics are disabled in the normal builds. Diagnostic artifacts were packaged separately from freshly built kernels with the public-preview security policy enabled. The build logs record the full compiler flags. Their source commit is the same qualified source, with tree dfea238f2f837fd428886c2c5fe30f57f1ae13b6.

| Diagnostic | ISO under evidence | SHA-256 |
| --- | --- | --- |
| S22R34 | `package-s22r34/diagnostic.iso` | `02e658030f767fa2402e88b2d702a7e500092d1cf269d92694c6cb282a952db4` |
| S22R35 | `package-s22r35/diagnostic.iso` | `5ebb84fcd4be8299ad980d8ebdc6fc27201bc44e842e18fab4538f64f8dc6562` |
| S22R36R2 | `package-s22r36r2/diagnostic.iso` | `dd25b65aeb5f434aebe0637bdc47ccfa762ec5907e66ca70aa4628d8d614864b` |

### Diagnostic build switches

All diagnostic builds used AMD64 and `-DGXOS_PUBLIC_PREVIEW_SECURITY_PROFILE`. S22R34 enabled `S22R34_PROCESSOR_STATE_DIAGNOSTIC=1`, `CPL3_DIAGNOSTIC=1`, `CPL3_FAULT_RECOVERY_DIAGNOSTIC=1`, `S22R30_TIMER_PREEMPTION_DIAGNOSTIC=1`, `S22R31_CPL3_TERMINATION_DIAGNOSTIC=1`, `S22R32_MULTITASK_DIAGNOSTIC=1` and `S22R33_ISOLATION_DIAGNOSTIC=1`. S22R35 added `-DGXOS_ENABLE_S22R35_LIFECYCLE_DIAGNOSTIC` to that profile. S22R36R2 used `-DGXOS_S22R36_DIAGNOSTIC_BUILD` and `-DGXOS_S22R36R2_PERSISTENCE_DIAGNOSTIC`. The separate build directories and complete compiler invocations are recorded in `diagnostic-s22r34-build.log`, `diagnostic-s22r35-build.log` and `diagnostic-s22r36r2-build.log`.

## 7. Native kernel qualification

| Gate | Result | Evidence |
| --- | --- | --- |
| K1 S22R34 | PASS, serial validated | `package-s22r34/guest-run/native-a9a83098` and `s22r34-offline-validation.json` |
| K2 S22R35 | PASS, serial validated | `package-s22r35/r2-guest-run/S22R36R2-20261222T025835Z-a6279105` and `s22r35-offline-validation.json` |
| K3 S22R36 | PASS | `package-s22r36r2/r2-guest-run/S22R36R2-20261222T024523Z-a52ad409` |

K1 observed readiness, task identity and generation, owned fault frame and CR3, survivor progress, accepted page fault, continuation, selective reaping, survivor checksum, extended state and baseline frame accounting. Gates A–D passed in the captured guest. Nine switches were validated with XSAVE. The original runner reported incomplete because its parser expected an older CPUID log format and counted unscoped result records. The offline validator checked the captured serial with the updated format and scoped records. The original runner log remains available.

K2 used TCG `qemu64,-xsave,-avx`. The guest reported FXSAVE with XGETBV blocked, 34 switches and the required state and recovery results. The legacy runner rejected the blocked XGETBV record. The offline validator checked the fallback plan and task records from the same serial. Its result and original runner output are retained. The supported QEMU baseline and public-preview hardware policy remain unchanged.

K3 used the established S22R36R2 lifecycle scenario under TCG. The guest reported protected syscall entry, real open/read/EOF/close, cross-owner rejection and zero remaining handles. Fault and cancellation both passed stale-handle rejection and cleanup, with survivor read after reaping, baseline frames and subsequent kernel result 42. The persistence probe passed. Hosted contract tests cover user-memory validation and syscall stack safety. The native summary records `SERVICE_GATES_PASS` and QAC exit 0.

## 8. Native desktop, persistence and shutdown

The standard ISO ran under managed QAC with actual QMP mouse input. UEFI boot, desktop readiness, Start Menu, File Explorer dispatch with canonical AppID `gxos.builtin.fileexplorer`, running icon, minimize, restore, context menu, pin, close, pinned relaunch, unpin while running, final close and stale-entry cleanup passed. The desktop remained responsive. A settings change disabled previews and was saved alongside the pin. Screenshots, serial and input transcript are in `production-native/lifecycle-b25b7bf6`.

Cold boot of the same disposable data image restored the pin and preview setting. Unpin and clean shutdown followed by a third boot confirmed the pin was absent. See `production-native/coldboot-d6fc36e7` and `production-native/coldboot-unpin-cb17d7d6`. The final taskbar pin file contains only its version header. Settings retain `taskbarShowPreviews=0`.

The public-preview ISO also booted and completed the File Explorer minimize, restore, pin, close, relaunch, unpin and final-close sequence. The boot root and `/Apps` were on the read-only boot image, and `/Documents` and `/AppData` were on the disposable writable data volume. See `production-native/preview-8f5bc7d5`.

Start → Shut Down → Yes emitted storage sync begin, successful ATA flush, VFS sync complete, and ACPI S5 request with PM1a `0x3400` followed by the Bochs fallback. QEMU exited 0. The QMP click helper could report a connection reset after the guest shut down on button-down. The serial and QAC exit establish shutdown.

## 9. Storage integrity and QAC ownership

The original accepted seed remained unchanged with SHA-256 `3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148`. Read-only FAT32 audits passed after cold boot and final unpin, after the S22R36 run, and after preview shutdown. The standard final image had 37 allocated and reachable clusters and SHA-256 `8a5fa7592211920065467a6b059808d1fdb27bf886ee828c62475cc4794147bb`. S22R36 and preview had 30 allocated and reachable clusters each. FAT mirrors matched with zero orphans, cross-links or chain errors. See `fat32-*.json`.

QAC 2.0 was online. Every guest was launched through `qac run --project guideXOSServer --mode acceptance` with exclusive managed ownership. Paused QMP checks recorded the guest configuration and attached images. Final QAC status showed zero QEMU processes, foreign processes, reservations, managed sessions, queued or blocked requests. Each guest retains its own ownership and release record.

## 10. Evidence index

Evidence root `D:\dev\guideXOSServer_TASKBAR_INTEGRATION5R3R3\out\validation\taskbar-integration5r3r3-20261221-183356`. This directory is ignored and uniquely identified. The original R3R2 evidence was not modified. Build identities, manifests and checksums are also retained in the release-profile directories above. The evidence includes raw serial, screenshots, QMP transcripts, build logs, diagnostic validators, hosted logs, and FAT audits.

## 11. Final acceptance matrix and risks

| Requirement | Status |
| --- | --- |
| Pinned mainline and R3R2 ancestry | PASS |
| S22R34 recovery, S22R35 fallback, S22R36 ownership | PASS |
| Taskbar lifecycle, settings and pins | PASS |
| GUI shutdown, ATA/VFS sync and S5 | PASS |
| Cold boot and FAT32 consistency | PASS |
| Hosted regressions | PASS, 25/25 after two output-directory retries |
| Canonical production and preview packaging | PASS |
| QAC release | PASS |
| GitHub publication | PENDING, local Git authentication unavailable |

The two legacy diagnostic collectors required offline validation of the new serial format as documented above. No physical hardware test was performed. The standard profile retains writable-root compatibility. Use the public-preview profile for the read-only boot-image policy. No unrelated UI, storage or platform expansion was made.

## 12. Mainline movement and next action

GitHub main remained `798ba6aa64aa510e293937c2088c6495864942e4` at the final check. If it advances, review the new commits and their impact before any owner-authorized merge. Preserve this qualified source and rerun affected gates for any changed integration. The noninteractive HTTPS push could not obtain credentials and the configured SSH remote returned permission denied (publickey). The GitHub branch was absent at the final API check. The committed local branch is preserved. The owner can publish it from an authenticated PowerShell session using the command below. Verify the remote head against the local report commit after pushing. The owner must explicitly authorize the final merge into main.

    git -C 'D:\dev\guideXOSServer_TASKBAR_INTEGRATION5R3R3' push -u origin integration/taskbar-integration5r3r3
