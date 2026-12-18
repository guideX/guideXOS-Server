# AARCH64 RECOVERY1 — NVMe and GitHub Restore

| Field | Value |
|---|---|
| Date | December 4, 2026 |
| Host | LEON2_RDT |
| Outcome | AARCH64_RECOVERY_PARTIAL |
| RUNSAFE4-B native result | QAC-pending; zero recovery-candidate guest boots |

## Recovery summary

The restored repository is the expected guideXOS Server repository. Its starting checkout was clean at AARCH64_SUPPORT, commit d22400cdeceb097c45dee6a97c2203a1e559fac3, tracking origin/AARCH64_SUPPORT. The RUNSAFE2, RUNSAFE3-B, RUNSAFE4-A, and RUNSAFE4-B source milestones and their principal historical commits are present in GitHub history and in this clone.

The old RUNSAFE4-B candidate directory and manifest are missing. A new Phase 12 production-mode candidate was built from the restored source and verified against its emitted manifest hashes. Hosted build and control gates passed except that the QAC supervisor regression remains pinned to the missing November candidate and stops after 55 state-machine assertions. The recovered candidate has not been run in a guest.

The separate Studio asynchronous integration branch and commit 9730ff80aae52dbd43c627071ab5807a19da67b4 were not found locally or on GitHub. Current source contains the Studio v0.5 adapter and fail-closed Run gate, but not the v0.6 async contract. The previously captured firmware DTB file was also not present on the replacement workspace, so its historical parser result could not be repeated against the original bytes.

A local recovery branch was created at the restored d22400c baseline. No source implementation was reconstructed or changed in this recovery commit; the new tracked change is this record. Generated builds and test logs remain under ignored out directories. Nothing was pushed or merged, and no failed-NVMe or DMDE recovery location was accessed.

## Repository identity and starting state

| Item | Verified value |
|---|---|
| Hostname | LEON2_RDT |
| Repository root | D:/dev/guideXOSServer_AARCH64 |
| Origin fetch and push | git@github.com:guideX/guideXOS-Server.git |
| Starting branch and HEAD | AARCH64_SUPPORT at d22400cdeceb097c45dee6a97c2203a1e559fac3 |
| Starting upstream | origin/AARCH64_SUPPORT |
| Starting worktree | Clean; no untracked files |
| Shallow clone | No |
| Tags | v0.2 |
| Reflog | One entry: clone from GitHub on December 4, 2026 at 04:49:59 -0800 |
| Recovery branch | recovery/aarch64-nvme-20261204, created from the starting HEAD |

The clone has origin/HEAD pointing to origin/main at 079212c8. Its remote-tracking refs also include AARCH64_SUPPORT, v0.5_DEVELOPER_STUDIO, v0.2, v0.3_SCI_FI_THEME, and other unrelated product branches. A normal git fetch origin was attempted but did not complete within the bounded wait and was interrupted without changing or pruning refs. Read-only GitHub branch and commit lookups confirmed AARCH64_SUPPORT at d22400c and found no codex/aarch64-studio-run-contract branch; a lookup for commit 9730ff80aae52dbd43c627071ab5807a19da67b4 returned no commit.

The working directory D:/dev/guideXOSServer_AARCH64_STUDIO_RUN_CONTRACT does not exist. D:/dev/guideXOSServer_AARCH64_ exists but is not a Git repository. D:/dev/DeveloperStudio_MAIN is a separate Studio checkout at 058c83fe1ae270a103eadc7caca961328e8abe2a; it is not the missing async integration branch. The separate v0.5 SDK checkout is at 801b4763, with pinned ABI contract commit f63a7710a30b49f785aac134abf06a3a6c5b5aca.

## Historical checkpoint reconciliation

| Milestone | Historical commit | Local object | Reachable from origin/AARCH64_SUPPORT | Source or evidence status |
|---|---|---:|---:|---|
| RUNSAFE4-B candidate source | 88bedfe19976225445fa6866a786000d0d8a3eae | Yes | Yes | Source is present; old ignored candidate bytes are missing |
| Later AARCH64_SUPPORT checkout | 873dde6a3ed3bee509f374fcdca709080fba79c8 | Yes | Yes | Present in branch history |
| QAC provenance correction | d22400cdeceb097c45dee6a97c2203a1e559fac3 | Yes | Yes | Starting HEAD; current provenance correction |
| RUNSAFE3-B qualification report | fa530862708c54e7e23e8d5fec65029daab6efa6 | Yes | Yes | Historical report and source history present; old guest evidence remains historical |
| RUNSAFE4-A loader foundation | d0feb820ff3d78f3bc49f5ff493a73526902aa30 | Yes | Yes | Present in branch history and current source |
| Studio async integration | 9730ff80aae52dbd43c627071ab5807a19da67b4 | No | No | Commit and codex/aarch64-studio-run-contract branch absent |

These results are based on object lookup and branch reachability, not on hashes copied from historical reports alone. The Studio commit identity is not recreated or inferred.

## Source implementation inventory

### RUNSAFE2 — EL0 isolation

Present in current source, including child-owned TTBR0 address spaces, EL0 code/data/stack mappings, EL1-only mappings, W^X controls, lower-EL exception handling, SVC completion, memory/GICD negative probes, root restoration, and cleanup. Current host controls passed 254 assertions, but this is structural and hosted scheduler evidence, not a new hardware permission result.

### RUNSAFE3-B — scheduled EL0 execution

Present in the common scheduler and Phase 2 EL0 runtime: timer-driven scheduling, saved child context, execution budget, cancellation, fault/result reporting, cleanup, and reaping. Phase 3 scheduler host controls passed. The historical three-boot QAC acceptance remains historical; this recovery did not repeat it.

### RUNSAFE4-A — compiler-generated ELF loader

Present in the Build identity and ELF loader source: immutable Build-owned bytes, AArch64 ELF validation, fixed image base, private mappings, guarded stack, C entry/return trampoline, and truthful SVC result handling. The current hosted Build-service test produced return-42 ELF bytes with SHA-256 76c5a81849c6f9372432a5e164563d10226a5c8ae211f4a16a8e70b5f09e48b2. Hosted simulation does not establish native guest execution.

### RUNSAFE4-B — candidate diagnostic

The production isolated ELF loader and guest-side diagnostic source are present. The new candidate build is configured to have the resident compiler produce two distinct Build artifacts, return 42 and return 43, and pass Build-owned bytes into the kernel-internal EL0 lifecycle. This source path has not been observed in a native guest during RECOVERY1.

### Developer Studio

The original 400-byte server ABI and the Studio v0.5 464-byte ABI are present and covered by layout and adapter controls. The Studio v0.6 472-byte ABI, extension lookup at offset 464, pointer-free 720-byte Build identity, async execution records, exact resident Build-handle propagation, and close/owner-death query-cancel-reap-release lifecycle are absent from current AARCH64 source. The public Run path remains fail-closed; the Run-gate control passed. No Run button was enabled.

## Recovered, reconstructed, missing, and unverified

**Recovered:** The AARCH64_SUPPORT source and reachable historical commits listed above; Phase 12 source/build inputs; the separate Studio v0.5 SDK checkout; QAC CLI source; current compiler/UEFI/QEMU tools.

**Reconstructed:** A new recovery candidate from HEAD d22400c; a disposable QAC CLI publish outside its source checkout; and ignored Studio ELF test fixtures regenerated from committed fixture sources. The phase 10 fixture needed explicit debug compilation directory and prefix-map flags for this workstation path. These regenerated files are not claimed to be byte-identical to historical generated files.

**Missing:** The Studio async branch/commit; old candidate aarch64-runsafe4b-native-20261114-03 and its manifest; the old return-43 compiled ELF fixture; the captured firmware-source.dtb; and the prior workstation’s ignored generated artifacts. The old candidate manifest hash b93f3ae8b39025503701f226942ed0c62c7e87452fe18986c93d183cd45e41ca was not validated because its file is absent. The historical return-42 hash matched the newly generated hosted fixture; that does not recover the old candidate.

**Unverified:** Native EL0 permission enforcement, timer preemption, resident compiler ELF provenance inside a guest, return 42/43 guest results, exactly-once native cleanup/reaping, continuing native scheduling, QAC child exit/release for this candidate, the missing v0.6 Studio lifecycle, and parsing of the original captured firmware DTB bytes.

The regenerated ignored Studio debugger fixtures were built from committed sources in D:/dev/DeveloperStudio_MAIN/tests/fixtures. The regenerated phase 10 ELF is 12,656 bytes with SHA-256 2893fb89bd98615a4f70827965a27d11f2e397d195245a116a04b165f39ec8d6. The other regenerated fixtures were phase3b, 11,872 bytes, SHA-256 ef26baee2a161496a93338cf6d5a8cc334dd20e9b9aa415b912f5cce82482e12; phase8, 12,808 bytes, SHA-256 4e70aec4ca7d1ccc0d3f1ad5b3906776395799f1f8fd7f9d841c16867126ca18; and phase9, 11,928 bytes, SHA-256 11d442f192dc8d3015b61b0527f97f65c812e87230fb8be467f98c0271781202. The initial phase 10 build lacked source path normalization and produced zero in-project line rows; the regenerated fixture loaded with DWARF 5, two source files, and 183 line rows.

A search of D:/dev and the known Codex artifact locations found no firmware-source.dtb. Historical reports identify a 1,052,672-byte fixture with SHA-256 5aec32b925cb7259d651aca355106e58d77f7f1c553d80f0420c5b3e3036f311 and report 52 passing parser assertions. That fixture and result were not re-created or counted as a RECOVERY1 run. The current synthetic Phase 2 parser controls passed 51 assertions.

## Toolchain and build environment

| Dependency | Verified path or version | State |
|---|---|---|
| ARM64 compiler | C:/Program Files/LLVM/bin/clang.exe | Present; used in Phase 2–12 builds |
| ELF linker | C:/Program Files/LLVM/bin/ld.lld.exe | Present |
| UEFI linker | C:/Program Files/LLVM/bin/lld-link.exe | Present |
| ELF inspection | C:/Program Files/LLVM/bin/llvm-readobj.exe | Present; used by builds |
| QEMU | C:/Program Files/qemu/qemu-system-aarch64.exe | Present; no guest launched |
| AArch64 UEFI code | C:/Program Files/qemu/share/edk2-aarch64-code.fd | Present |
| QAC runner vars template | C:/Program Files/qemu/share/edk2-arm-vars.fd | Present; this is the runner’s configured path |
| Studio SDK headers | D:/dev/guideXOSServer_DEVELOPER_STUDIO/sdk/include | Present; pinned v0.5 SDK |
| Host compiler | C:/mingw64/bin/g++.exe | Present |
| Other build tools | .NET SDK 10.0.404, Python 3.12, CMake, Ninja, PowerShell | Present and usable |
| Optional LLVM tools | llvm-readelf.exe and llvm-dwarfdump.exe | Not present at the configured LLVM path; these scripts skipped optional readelf use |

The QAC runner’s default CLI path, D:/dev/guideXOS_QAC/src/GuideXOS.QAC.Cli/bin/Debug/net10.0-windows/GuideXOS.QAC.Cli.exe, is stale and absent. The QAC source checkout is D:/dev/QAC at 1ea193258690f9e7b39390b101a117166ef8bbdd. The CLI was published to D:/dev/QAC_RECOVERY1_CLI using build intermediates under D:/dev/QAC_RECOVERY1_ARTIFACTS, leaving the QAC source checkout untouched.

## Hosted controls and build results

| Check | RECOVERY1 result |
|---|---|
| EL0 structure and hosted scheduler controls | PASS, 254 assertions; no hardware permission claim |
| Phase 2 parser/memory/exception controls | PASS, 51 assertions using synthetic inputs; no captured source DTB available |
| Phase 3 scheduler controls | PASS; hosted contract only |
| Phase 4 allocator/VFS and scheduler controls | PASS; GICv2 GICC and GICv3 GICR resource-table controls passed |
| Phase 9 application lifecycle | PASS; forged/stale/cross-app/wrong-kind handles, quotas, saturation and duplicate cleanup covered |
| Phase 10 ELF validation/resolver | PASS; ARM64 and AMD64 machine checks plus missing/unknown/wrong-machine/traversal/malformed/oversized/duplicate/legacy negatives |
| Phase 11 resident compiler build | PASS; ARM64 resident Studio client and AMD64 control payload built |
| GICv3 hosted controls | PASS, 62 assertions; script did not start QEMU |
| Native ABI layout | PASS; original 400-byte contract and v0.5 464-byte SDK contract |
| Studio v0.5 adapter | PASS, 181 hosted checks |
| Studio Run fail-closed gate | PASS; prepare/start/loader backstop and no synthetic exit 42 |
| RUNSAFE3-B evidence parser | PASS; hex formatting, child outcomes, identity and continuation |
| Native filesystem contract | PASS; compiler emitted existing warnings, which remain visible in the preserved log |
| Full Phase 12 production candidate build | PASS on attempt --03; pinned Studio ARM64 NativeElf ELF built and package staged |
| QAC supervisor host regression | FAIL overall after 55 passing state-machine assertions; preflight cannot open missing out/aarch64-runsafe4b-native-20261114-03/candidate-manifest.json |

The old QAC supervisor test also expects the historical return-43 ELF file. That file is absent. The regression did not reach its candidate hash/provenance assertions and is not a pass for the recovery candidate. Historical reports of 77 supervisor assertions are not the count achieved here.

Candidate attempts --01 and --02 were preserved separately under out. Attempt --01 stopped when generated ignored Studio debugger fixtures were absent. Attempt --02 reached the debugger watches test but its phase 10 fixture had no in-project source line mappings. Attempt --03 completed after regenerating the fixtures with path normalization. Existing compiler warnings were not suppressed or relabeled as build failures.

## Rebuilt RUNSAFE4-B candidate

| Candidate field | Verified value |
|---|---|
| Directory | out/aarch64-runsafe4b-native-recovery1-20261204-03 |
| Source revision | d22400cdeceb097c45dee6a97c2203a1e559fac3 on AARCH64_SUPPORT |
| Studio source | 058c83fe1ae270a103eadc7caca961328e8abe2a |
| SDK | f63a7710a30b49f785aac134abf06a3a6c5b5aca; Studio v0.5 464-byte ABI |
| Manifest SHA-256 | 3da57f3c8e02d74bb230dc88addb9a9932327d9b616acb877b32ef0b3962bc27 |

| Candidate artifact | SHA-256 |
|---|---|
| BOOTAA64.EFI | 1605c55a4d7c0c7b0589bd181e28d2e32f7ef9da31a6aeb23695c237ff7bfe42 |
| kernel.elf | 9cf3c251925a7394ce9b21a54fcdb8acb47ee5945d490e4045ad415d1462c572 |
| esp/ramdisk.img | 22b8316ff43fcd91e9baa5f6c9ca74a570b1524ac2f6de6c615b360bbfdfa195 |
| Studio ARM64 ELF | a08fc9c4599475165874a983b7d11366dcac2f35f5dc377ad6e875a960f2e483 |
| Studio app manifest | 62af7dce96baa5605092bb561e6c4bfe5428367bff8bbb229d4f01d41691ad4c |

The manifest records a clean source worktree and server HEAD d22400c. It also records the production Studio build overlay, generated compatibility include, EL0 negative and scheduled controls, and RUNSAFE4-B qualification flags. The overlay operated on a copied build driver and generated headers in the output; the Studio source checkout was not modified. Studio Run remains disabled. The candidate’s guest profile is QEMU virt with GICv2 and AArch64 UEFI.

The manifest carries the historical return-43 compiler ELF hash e636e87fca022d1e2d4b4068067e2a7d19f59a626d24c28872c4fe23ebecc8d6 as a prior reference. No corresponding return-43 ELF bytes survived or were regenerated in this recovery. Therefore the manifest’s historical reference is not evidence of current guest provenance or return-43 execution.

## QAC and native execution

One bounded QAC status query was made after building the CLI. It exited 0 and reported Coordinator Online, guideXOS QAC version 2.0.0, PID 13956, zero QEMU processes, zero managed sessions, zero queued sessions, and zero blocked sessions. No reservation was requested and no guest was launched.

RUNSAFE4-B native qualification remains pending with zero qualifying RECOVERY1 boots. The candidate has not demonstrated resident-compiler provenance in a guest, immutable artifact selection, EL0 loading, scheduler-owned execution, actual compiled C instructions, real returns 42 and 43, terminal reporting, exactly-once cleanup/reaping, continued kernel scheduling, IRQ/exception cleanliness, or QAC child exit and reservation release. Recovery success is not native acceptance.

## Remaining work and next milestone

1. Reacquire the missing Studio async branch/artifacts if another surviving copy becomes available. If unavailable, reconstruct that work on its own branch with new commit identities and explicit ABI/lifecycle regressions; do not claim byte identity with 9730ff80.
2. Add a recovery-specific supervisor preflight for the new candidate manifest and source revision, while retaining pinned hash and source-scope checks. Generate or locate the distinct return-43 compiled fixture and record its actual bytes. Keep the historical test’s old candidate pin intact.
3. Recover the original captured DTB fixture if available; otherwise retain the parser source test result as historical evidence and report the fixture missing.
4. Once the candidate-specific hosted provenance controls pass, confirm exclusive QAC admission and run the bounded RUNSAFE4-B diagnostic. If that first diagnostic passes, freeze the exact candidate bytes and use two fresh authorized guest boots for repeat qualification.
5. Keep Studio Run disabled and keep Studio v0.6 integration separate from the RUNSAFE4-B acceptance branch.

**RECOVERY1 disposition:** AARCH64_RECOVERY_PARTIAL. The restored core source and a reproducible build candidate are available, while the Studio async local-only work, historical candidate artifacts, captured DTB, and candidate-specific native qualification evidence remain missing or pending.

## Follow-up verification — December 18

The restored checkout began this follow-up at 0633c79bd36df7fe2401c377f0eef50d747edeed on recovery/aarch64-nvme-20261204. The source candidate remains d22400cdeceb097c45dee6a97c2203a1e559fac3. The live GitHub branch listing contained 35 branches, with AARCH64_SUPPORT at d22400c. The Studio async branch was absent and the commit lookup returned HTTP 422. The full local and GitHub reference inventory is in AARCH64_RECOVERY1_REPOSITORY_SNAPSHOT_20261218.txt. SSH access failed with a public-key error; the live branch inventory used the GitHub API. No refs were pruned or merged.

The earlier supervisor failure was caused by its hard-coded historical candidate path. The new opt-in recovery mode pins the recovered manifest and preserves the historical default. Source ancestry, permitted host-only differences, artifact hashes and the Studio fail-closed contract remain checked. A hosted return-43 fixture was generated using build-recovery1-return43-fixture.ps1. Its SHA-256 matches the historical reference, e636e87fca022d1e2d4b4068067e2a7d19f59a626d24c28872c4fe23ebecc8d6. This is hosted compiler evidence only. The generated fixture is not a recovered native artifact.

The recovery supervisor test passed 77 assertions. A fresh EL0 hosted run passed 254 assertions, the Studio v0.5 adapter passed 181/181, the SDK layout checks passed, and the Studio Run gate passed. The earlier Phase 2–12 builds and hosted controls are recorded above and in the ignored out/recovery1-*.log files. The original captured DTB remains unavailable. The built kernel, EFI and ramdisk hashes were verified against the pinned manifest.

One bounded native admission attempt reported QAC online and occupied by one unrelated managed session. No reservation was requested, no guest started, and no other session was controlled. The session record is preserved in AARCH64_RECOVERY1_QAC_PREFLIGHT_20261218.json. Native qualifying boots remain 0/3. No further QAC polling was performed. The recovery runner now copies the pinned ESP into each session directory before launch. The supervisor module subsequently gained a host-only allowlist entry for the fixture generator.

The next milestone is a fresh authorized RUNSAFE4-B admission using the same pinned candidate. After a fully passing diagnostic, run two fresh boots with identical candidate bytes. The recovery runner requires -Recovery1Candidate and the published QAC CLI at D:/dev/QAC_RECOVERY1_CLI/GuideXOS.QAC.Cli.exe. The recovery-specific hosted check is scripts/test-aarch64-runsafe2-qac-supervisor.ps1 -Recovery1Candidate.

Disposition remains AARCH64_RECOVERY_PARTIAL. Studio v0.6 remains a separate source gap. After native acceptance, reconcile its ABI extension, resident Build identity and kernel-owned execution lifecycle on a separate branch. Keep public Studio Run disabled until its own Build-to-Run qualification.
