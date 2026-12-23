# AARCH64 Studio RUN1 native integration

## Outcome

**D — STUDIO_ARM64_RUN_BLOCKED.** Public Run remains disabled. The preserved RUNSAFE4-B candidate failed its diagnostic before the compiled child started. It has zero qualifying boots out of three. Studio native diagnostic and qualifying boots were not run. There are no observed Studio child return values. The hosted controls and separate qualification build passed. Their results do not establish native acceptance.

## Repository audit and preservation

All paths below are absolute. At entry, tracked files, index and untracked files were clean in each worktree. Upstream comparisons were against the locally recorded remote-tracking refs.

| Worktree | Branch | Starting HEAD and subject | Upstream and ahead/behind |
| --- | --- | --- | --- |
| D:/dev/guideXOSServer_AARCH64 | recovery/aarch64-nvme-20261204 | 8644489b70a08a90ff3d5916a5bb1e7b07476df3 — aarch64: verify recovery candidate and record occupied QAC admission | origin/recovery/aarch64-nvme-20261204, 0/0 |
| D:/dev/guideXOSServer_AARCH64_STUDIO_RECOVERY | recovery/aarch64-studio-v06 | 3e26753fc900c0520bcbedf7f56610937f9317c8 — Correct candidate hash table formatting | origin/recovery/aarch64-studio-v06, 0/0 |
| D:/dev/DeveloperStudio_AARCH64_STUDIO_RECOVERY | recovery/aarch64-studio-v06 | f79750f6d795871a51b6123c824ba7ff857bfa0d — Integrate qualification-only Studio asynchronous Run consumer | origin/recovery/aarch64-studio-v06, 0/0 |
| D:/dev/guideXOSServer_DEVELOPER_STUDIO | v0.5_DEVELOPER_STUDIO | 801b4763aa09ddd6cab06bf726610063ca0389de — [COMP4P-R1] fix hosted project directory creation | origin/v0.5_DEVELOPER_STUDIO, 0/0 |

The reported a4db5fa9 server and 45c2b038 Studio commits exist as ancestors of the actual recovery heads. Subsequent recovered commits include the asynchronous contract and qualification-only consumer. The primary and recovery server directories are linked worktrees. The earlier missing historical implementation was not assumed available. Recovery work and ignored output directories were preserved. No reset, clean, rebase, merge or push was performed.

Server implementation commits a4557627035795fde7c86591c847487d870445b9 and 6486b891b66df8cb7a4e6be55320f166dc424ba5 were followed by this report and test/packaging adjustments. Studio commits 31953293ed10c635f662704cdca3b06d63d14aaf and d24f0fd41f7475151cdc0e9d4a68c3ed912a39a7 contain the consumer changes. Ending heads and worktree state can be read with git log and git status in each recovery worktree.

## Recovered contract and implementation

The recovered kernel owns Studio identities bound to the current kernel task and its incarnation. Build snapshots retain the owner, handle, generation, project, artifact metadata and immutable artifact bytes. The scheduled EL0 runtime owns address-space construction, task generation, cancellation, deferred construction cleanup and reaping. Studio close and the scheduler task-exit observer mark owners closing. Bounded maintenance retries deferred stack and construction cleanup and abandons outstanding children before releasing the owner. Snapshot release is tied to runtime reaping or abandonment. A request is released once after reaping.

The existing ARM64 table remains 400 bytes, the v0.5 table 464 bytes and the v0.6 table 472 bytes. The extension lookup remains at offset 464 and Build identity v1 remains 720 bytes. The v2 extension provides explicit prepare and start with detailed terminal results. Legacy extension behavior remains intact. Qualification builds alone advertise v2. Production retains the fail-closed gate and has no privileged Phase 9 fallback.

Prepare validates owner and the full canonical Build identity, checks current saved inputs and uses the retained artifact through the existing EL0 loader. Start checks owner incarnation, request and execution IDs, exact stored identity, current Build identity, saved input identity and created state. The existing scheduler checks readiness and eligibility. Start authorizes scheduling without manufacturing a result. The scheduler supplies completion, fault metadata, timeout and cancellation. Only completion carries an actual signed result. Generated children receive no kernel pointers.

The Studio consumer selects the latest successful Build when the extension is available. It rejects dirty documents, mismatched project identity, target, configuration and source membership. Kernel checks cover saved source, project and manifest bytes at prepare and start. The consumer carries the authentic identity into prepare and start and polls asynchronously. The immutable snapshot supplies the executable. Native responsiveness, VFS editing and close behavior still require guest verification.

## Source changes

| Repository | Files | Change |
| --- | --- | --- |
| Server | kernel/core/compiler/compiler_build_service.cpp and .h | Validate saved Build inputs against retained identity |
| Server | kernel/core/aarch64_studio_async.cpp | Revalidate inputs at prepare and start, emit qualification-only lifecycle observations |
| Server | kernel/arch/arm64/phase4_main.cpp | Correct the diagnostic boolean entry-point flag check |
| Server | tests/aarch64_el0_isolation_host_tests.cpp, tests/compiler_build_service_host_test.cpp | Exercise saved input and lifecycle rejection controls, count Build-service assertions |
| Server | scripts/build-aarch64-recovery2-studio.ps1, scripts/package-aarch64-studio-run1.ps1 | Allow skipping repeated hosted builds, package separately identified candidates and hashes |
| Server | scripts/test-aarch64-runsafe2-qac-supervisor.ps1 | Test against an explicit preserved repository and reject altered guest source |
| Server | docs/aarch64/AARCH64_STUDIO_RUN1_NATIVE_INTEGRATION.md | Record this integration and its evidence |
| Studio | src/main.cpp, src/studio_run1_selection.h, tests/studio_v06_consumer_test.cpp | Select the current successful Build and validate selection, propagate identity, observe qualification results |
| Studio | build.ps1 | Permit skipping previously run hosted controls on repeat builds |

## Hosted and build gates

Hosted scheduler and exception behavior is simulated. Structural and source checks do not prove hardware permissions or native execution.

| Gate | Result |
| --- | --- |
| EL0 structural and hosted scheduler simulation | 287 assertions, pass, source contract pass |
| Resident Build service | 45 assertions, pass, return-42 ELF hash verified |
| Studio v0.6 consumer | 18/18 |
| Studio v0.5 adapter and v0.6 discovery | 181/181 and 15/15 |
| ABI layout and SDK alignment | 400/464/472/720 bytes and offset 464 verified, compile-time layout controls passed |
| GICv3 | 62 assertions, pass |
| Phase 2 DTB/platform host controls | 51 assertions, pass |
| QAC supervisor | 79 assertions, pass with preserved source selection |
| Native filesystem contract | Pass |
| RUNSAFE3-B evidence parser | Pass |
| Studio production gate | Pass |
| Phase 10 host controls | Pass |
| Phase 9, 11 and 12 builds | Pass |
| Studio hosted suite | Pass, including AppModelActivation 145/145 and DocumentActivationAbi 9/9 |
| Studio qualification and production configurations | ARM64 kernel, EFI, ramdisk and Studio build/staging passed |

Logs are under out/studio-run1-final-gates, out/studio-run1-fast-gates-r3, out/studio-run1-phase-regressions, out/studio-run1-build-service-counted.log, out/studio-run1-qac-current.log and out/studio-run1-native-qualification-r3-build.log. The full hosted Studio suite ran in the r2 build before evidence-only logging changes. The r3 build reran the v0.6 consumer controls. The SDK alignment script prints its expected negative compilation rejection and both SDK contracts verified. An earlier QAC test invocation failed because it assumed the candidate lived in the recovery worktree. The corrected test passed 79 assertions.

## RUNSAFE4-B prerequisite

The preserved candidate is D:/dev/guideXOSServer_AARCH64/out/aarch64-runsafe4b-native-recovery1-20261204-03. Its manifest SHA-256 is 3da57f3c8e02d74bb230dc88addb9a9932327d9b616acb877b32ef0b3962bc27. All manifest artifact hashes were verified. Kernel 9cf3c251925a7394ce9b21a54fcdb8acb47ee5945d490e4045ad415d1462c572, EFI 1605c55a4d7c0c7b0589bd181e28d2e32f7ef9da31a6aeb23695c237ff7bfe42, ramdisk 22b8316ff43fcd91e9baa5f6c9ca74a570b1524ac2f6de6c615b360bbfdfa195, Studio a08fc9c4599475165874a983b7d11366dcac2f35f5dc377ad6e875a960f2e483, package manifest 62af7dce96baa5605092bb561e6c4bfe5428367bff8bbb229d4f01d41691ad4c.

The supported QAC supervisor obtained exclusive reservation a93a0be4f41141d19be7e28340825cde. The diagnostic observed the trusted EL0 control result 42, kernel-data and GICD permission faults, and RUNSAFE3-B timeout, cancellation, fault isolation and scheduler continuation. It built the resident ARM64 artifact, then reported RUNSAFE4B compiled_elf_acceptance=failed before executing the compiled child. The preserved binary compares a boolean artifactEntryPoint flag to an address. The recovery source corrects the boolean check and retains independent ELF entry validation. The corrected source has no native qualification.

The runtime timed out at 300.572 seconds. QAC and QEMU exited with code 0, child exit was verified and reservation release was ReleasedVerified. No unrelated process was terminated. The diagnostic is not a qualifying boot. No follow-up qualifying boots were attempted. No genuine compiled-child result 42 or 43 was observed. Evidence is in out/studio-run1-runsafe4b-qac-primary/runsafe4b-20261222-153227-955/session.json (SHA-256 9238e3cfd65566327c43edbb2f19b79412d9921f83d42034c44d0c387d0dae51) and guest.log (SHA-256 e92ce37186a7513ff4ec29ffa28d0f8ca521828e19f25754a79b0975f902c). The earlier recovery-worktree invocation stopped at branch validation before launch.

## Separate Studio candidate

The complete candidate is out/aarch64-studio-run1-native-qualification-r3/candidate-complete. Its manifest SHA-256 is e2a3c682e88cf867b7b1487a535e1e44bd7ca8b38fee746f40e830148517272a. All recorded artifact hashes were verified. The earlier incomplete package directory was retained and never booted.

Source server 6486b891b66df8cb7a4e6be55320f166dc424ba5, Studio d24f0fd41f7475151cdc0e9d4a68c3ed912a39a7, SDK 801b4763aa09ddd6cab06bf726610063ca0389de. Configuration Phase12Proof + StudioRun1Qualification.

| Artifact | SHA-256 |
| --- | --- |
| Kernel | 0da13d086094c09d51acb2c54eab3e9dad31896b68554a783c3f6bba438a94bb |
| EFI | 1605c55a4d7c0c7b0589bd181e28d2e32f7ef9da31a6aeb23695c237ff7bfe42 |
| Ramdisk | c47b7204d10b6e2c9a1fd3a9b47a76c74ff3b29eda2ef1cc2ad479bb684d5e8a |
| Studio ELF | 1c0bc09c086f336627c7b6278af29bafad288d20710bdf8c485cbe8a4d90612e |
| Studio app manifest | 5f14956a94f15df28fbd11121f0ed8512057b1c1f5f757b68e7328ceddbb0193 |
| Hosted compiler return 42 | 76c5a81849c6f9372432a5e164563d10226a5c8ae211f4a16a8e70b5f09e48b2 |
| Hosted compiler return 43 | e636e87fca022d1e2d4b4068067e2a7d19f59a626d24c28872c4fe23ebecc8d6 |

The 43 source was compiled through the hosted Build-service fixture. Neither fixture has run natively in this candidate. The separate production-gate build in out/aarch64-studio-run1-production-gate passed with public Run disabled. Its kernel SHA-256 is 199c86b02448419a30918f39aa414ec8b6f3e9bfa4fbc3ee8f7f2b930f9eb176. The qualification extension is absent from the production configuration.

## Remaining work

A separately identified corrected RUNSAFE4-B candidate needs reviewed QAC support and authorization, a passing diagnostic and three fresh qualifying boots with actual compiled results 42 and 43. Preserve the original candidate and its failed diagnostic. Then run the Studio diagnostic through the genuine NativeElf entry and real VFS edit/save, Build, prepare, start, observed results, reap and release. Exercise cancellation or timeout and verify owner close, desktop continuation, timer and page counters, zero unexpected IRQs and fatal exceptions, and QAC cleanup. After a passing diagnostic, freeze the Studio candidate and run three fresh qualifying boots with separate firmware variable files. No native Studio boot is counted. Public Run stays disabled until these gates pass.
