# AARCH64 RECOVERY2 — Studio v0.6 reconstruction

## Result

Outcome — STUDIO_V06_RECONSTRUCTED_HOSTED_READY. Public Studio Run remains disabled. The implementation is reconstructed from the recovered source and engineering evidence. The historical Studio async commit has not been recovered, and no byte-identical restoration is claimed.

## Repository and provenance

The primary worktree is D:/dev/guideXOSServer_AARCH64 on recovery/aarch64-nvme-20261204 at 8644489b70a08a90ff3d5916a5bb1e7b07476df3. Its parent is 0633c79bd36df7fe2401c377f0eef50d747edeed, whose parent is d22400cdeceb097c45dee6a97c2203a1e559fac3. The reported source HEAD 0633c79b is the parent of the actual recovery HEAD 8644489b. The primary branch has no upstream. Origin is git@github.com:guideX/guideXOS-Server.git. Local remote-tracking refs include origin/AARCH64_SUPPORT at d22400c and origin/v0.5_DEVELOPER_STUDIO at 801b4763.

The primary tree was clean. Its ignored out/ directory contains the preserved recovery candidates and hosted controls. The original registered worktree and the separate reconstruction worktree are listed by git worktree list. The server reconstruction branch is recovery/aarch64-studio-v06 at D:/dev/guideXOSServer_AARCH64_STUDIO_RECOVERY. The Studio consumer uses a separate worktree at D:/dev/DeveloperStudio_AARCH64_STUDIO_RECOVERY on the same branch name in its own repository. The original Studio checkout remains at 058c83fe and the v0.5 SDK checkout remains at 801b4763, both clean.

The local object checks found the five checkpoints 88bedfe1, 873dde6a, d22400cd, fa530862 and d0feb820. The original 9730ff80aae52dbd43c627071ab5807a19da67b4 object and codex/aarch64-studio-run-contract branch were absent from local refs and reflogs. A targeted D:/dev filename search found no historical async headers or the requested R0/R1R2/R1R3/R1R4 documents. A read-only GitHub branch listing did not contain the branch and the commit endpoint returned HTTP 422. Existing local remote-tracking refs were inspected without changing the primary refs. The historical commit was not recreated.

## Inventory before implementation

The initial source inventory was committed in 6425cfb9 before the integration changes. The original 400-byte host table and 464-byte Studio v0.5 table already existed with adapter controls. Studio v0.5 provided Build and fail-closed Run handling. The resident compiler produced ARM64 artifacts with immutable readback and SHA-256. RUNSAFE3 supplied scheduled EL0 task creation, cancellation, result reporting and reaping. RUNSAFE4 supplied the restricted ELF validator and isolated loader. The legacy NativeElf path ran trusted applications at EL1. The existing snapshot was cleared on a subsequent Build, and Studio lacked a kernel-issued owner, retained asynchronous snapshot ownership and versioned extension discovery. Partial construction cleanup and task-slot reuse needed additional protection.

## Reconstructed contracts

The SDK header studio_extensions_v1.h defines an explicit v0.6 identity and a 720-byte, 8-byte-aligned, pointer-free Build identity. The adapter asserts the original 400-byte and v0.5 464-byte tables, the 472-byte v0.6 table, 8-byte alignment and extension lookup at offset 464. The v0.5 prefix retains its original layout and identity. Extension discovery checks the requested ID, version and minimum size. The v0.6 consumer checks the host version and size before accessing lookup, then checks extension size, version, capabilities and required callbacks. It falls back to normal v0.5 Build behavior when v0.6 is unavailable. It stores the authentic identity before releasing the Build handle and clears it on failure.

The resident Build service records the exact handle at successful transaction completion. Identity includes owner, project, generation, handle, target architecture, package identity, artifact size and source and artifact hashes. Failed and subsequent Builds invalidate the current runnable generation. Preparation compares the complete identity against the kernel record and passes the explicit Build handle to snapshot retention. The retained bytes remain kernel-owned through reap. Cross-owner, cross-project, stale and substituted identities are rejected. A hosted test deliberately uses different handle and generation values.

Kernel-owned async records issue distinct request and execution IDs. The internal preparation path uses the existing RUNSAFE3 scheduler and RUNSAFE4 isolated ELF loader. Query, cancel, reap and release are owner checked. A failed scheduler start is represented as START_FAILED with the scheduler failure kind. A created record has no synthetic exit result. The public extension submit callback returns unsupported and clears its output. There is no public start callback or synchronous execution path.

A kernel-issued application owner is bound to a scheduler task ID and incarnation. Normal window close and unexpected task exit close the owner. Kernel maintenance cancels and reaps children independently of the GUI, retries deferred cleanup and releases retained snapshots. Failed construction keeps the kernel cleanup record until partially allocated task, address-space and snapshot resources are released. Deferred scheduler stack releases are retried. Duplicate cleanup and stale task identities are rejected.

Studio remains a trusted EL1 NativeElf application. The host extension contains privileged function pointers and is restricted to that trusted application. Compiler-generated children use separate EL0 address spaces and receive no Studio host table or privileged callbacks. The isolated path remains separate from the legacy privileged loader.

## Validation

The hosted Build-service controls passed with production compiler output and immutable snapshot checks. The ELF and lifecycle suite passed 278 assertions. Its scheduler, interrupt and exception behavior is a hosted simulation. It does not establish native execution or hardware isolation. The adapter passed 181 v0.5 checks and 15 v0.6 discovery checks. The Studio consumer passed 12 checks. Historical counts of 221, 18, 37, 45 and 286 were comparison points and were not used as pass targets.

Phase 2 passed 51 assertions. Phase 3 scheduler and Phase 4 allocator, VFS, scheduler and interrupt controls passed. Phase 9 NativeElf compatibility and lifecycle controls passed. Phase 10 ELF validation and resolver controls passed during the freestanding build. Phase 11 compiler and cross-architecture build passed. Phase 12 kernel and EFI linking and Studio v0.6 ARM64 package staging passed. Native ABI layout, native filesystem contract, GICv3 hosted controls with 62 assertions, RUNSAFE2 isolation, RUNSAFE3 lifecycle, RUNSAFE4 loader and identity, and the Studio Run fail-closed gate passed. Studio hosted controls ran in the staged source build. Existing compiler warnings remain visible in the logs.

The reproducible host-only entry point is scripts/build-aarch64-recovery2-studio.ps1. Supply the separate clean Studio checkout and revision, pinned v0.5 SDK checkout and a new output directory under out/. It archives the Studio revision, regenerates debugger fixtures with normalized debug paths, builds kernel and EFI, builds the ARM64 Studio package and stages a separate ramdisk. The output manifest records source revisions and artifact hashes. The Studio implementation commits are cca5d028 and 45c2b038. The latter identifies the default ARM64 v0.5 package explicitly. The server implementation commits are e64afd6e and e7479251. Commit 2ce5211f expands the hosted owner-close and runnable-child death checks. Commit e7479251 passes the exact Build handle through the loader boundary. The final hosted build evidence is under out/recovery2-host-release. The RUNSAFE4-A controls are under out/recovery2-handle-final-runsafe4a, and the expanded lifecycle controls are under out/recovery2-owner-verified. The staged build used 2ce5211f and Studio 45c2b038. A separate default ARM64 Studio build passed with the v0.5 manifest identity in out/recovery2-studio-v05-final. The full hosted Studio controls ran in the v0.6 staging build.

## Candidate preservation

The primary candidate aarch64-runsafe4b-native-recovery1-20261204-03 was read for verification only. Its manifest SHA-256 remains 3da57f3c8e02d74bb230dc88addb9a9932327d9b616acb877b32ef0b3962bc27. The EFI, kernel, ramdisk, Studio ELF and Studio manifest hashes also match RECOVERY1. No candidate files were rebuilt, overwritten, relabeled or merged. The native qualification count remains 0/3. No QAC admission was requested and no QEMU was launched.

## Differences and remaining work

The historical implementation is unavailable. The extension IDs, layouts beyond the specified sizes, bounded record capacities and API details are reconstructed choices. The hosted tests exercise production code where possible and use a simulated Build backend for the scheduler integration. Native owner death, scheduling, EL0 permission enforcement and GUI behavior remain unqualified.

The next ARM64 milestone is separately authorized native qualification of the unchanged RUNSAFE4-B candidate, which remains at 0/3. The reconstructed Studio needs its own reviewed integration of the server and consumer commits, a fresh candidate and separate native tests for Build identity, owner close/death, deferred cleanup and isolated execution. Public Run must remain disabled until a later explicitly authorized milestone. No push or merge was performed.

The final host build manifest records kernel SHA-256 bea5958473d4be37ae2d6dfc504ed66eb5c98082ce70daa712f652afb2aec732, EFI SHA-256 1605c55a4d7c0c7b0589bd181e28d2e32f7ef9da31a6aeb23695c237ff7bfe42 and staged ramdisk SHA-256 62c4f0e02e716dc2615bce3db7cb826ed1176e87c768d7e9bd40926259a74987. The staged Studio ELF SHA-256 is f2174091b20e240c3a5d10a2d8ca8d192cdfc82303680ccdabf925062844da1f. The ELF hash is also recorded in the Studio build log.

## Changed files and integration

Server changes cover the Studio ABI adapter and SDK extension header, the async service, Build service, EL0 runtime, scheduler and NativeElf owner lifecycle. The build and hosted test scripts and the adapter, Build-service and EL0 test sources were updated. The separate Studio commit changes build.ps1, the Build model, main.cpp, the two consumer contract headers and the consumer test. The v0.5 SDK and primary worktree remain unchanged.

Review both repository commits together before any later integration. The shared extension header must match across repositories, and the v0.6 Studio manifest must accompany its matching kernel. Retain the v0.5 package and RUNSAFE4-B candidate independently. A fresh native candidate and explicit admission are required for a later qualification.

### File list

Server files changed from the recovered starting HEAD

- docs/aarch64/AARCH64_RECOVERY2_STUDIO_V06_RECONSTRUCTION.md
- kernel/arch/arm64/phase2_el0.h
- kernel/arch/arm64/phase2_el0_runtime.cpp
- kernel/arch/arm64/phase4_main.cpp
- kernel/core/aarch64_studio_async.cpp
- kernel/core/aarch64_studio_v05_abi_adapter.cpp
- kernel/core/common_scheduler.cpp
- kernel/core/compiler/compiler_build_service.cpp
- kernel/core/compiler/compiler_build_service.h
- kernel/core/include/kernel/aarch64_studio_async.h
- kernel/core/include/kernel/aarch64_studio_v05_abi_adapter.h
- kernel/core/include/kernel/common_scheduler.h
- kernel/core/native_elf_baremetal.cpp
- kernel/core/native_elf_baremetal_arm64.inc
- scripts/build-aarch64-phase10.ps1
- scripts/build-aarch64-recovery2-studio.ps1
- scripts/test-aarch64-el0-host.ps1
- sdk/include/guidexos/studio_extensions_v1.h
- tests/aarch64_el0_isolation_host_tests.cpp
- tests/aarch64_studio_v05_abi_adapter_tests.cpp
- tests/compiler_build_service_host_test.cpp

Studio files changed from 058c83fe

- build.ps1
- src/developer_studio_build.cpp
- src/developer_studio_build.h
- src/main.cpp
- src/studio_extensions_v1.h
- src/studio_v06_consumer.h
- tests/studio_v06_consumer_test.cpp
