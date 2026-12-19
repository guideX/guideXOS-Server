# RECOVERY2 Studio v0.6 — initial inventory

Status: incomplete. No Studio v0.6 implementation is claimed. This document records the starting audit, not hosted readiness or a completed reconstruction.

## Repository and search

The separate worktree `D:/dev/guideXOSServer_AARCH64_STUDIO_RECOVERY` and branch `recovery/aarch64-studio-v06` start at `8644489b70a08a90ff3d5916a5bb1e7b07476df3`. The primary branch `recovery/aarch64-nvme-20261204` has no configured upstream; `8644489b` is the child of `0633c79bd36df7fe2401c377f0eef50d747edeed`, itself a child of `d22400cdeceb097c45dee6a97c2203a1e559fac3` (origin/AARCH64_SUPPORT). The primary tracked and untracked working tree was clean. Ignored `out/` recovery candidates, fixtures and logs exist and must be preserved. Before this work there was one registered worktree.

The historical `9730ff80aae52dbd43c627071ab5807a19da67b4` is not a local object or reflog reference. A filename search under D:/dev did not find the specified async headers or contract documents. A live GitHub API branch list did not show the historical branch; its commit endpoint returned HTTP 422. Local remote-tracking refs are available but are not a fresh fetch. The historical work is not represented as recovered or byte-identical. The RUNSAFE4-B, RUNSAFE3-B and RUNSAFE4-A checkpoint objects are reported as present in RECOVERY1; this audit did not restore any missing original commit. The separate Studio checkout is clean at `058c83fe1ae270a103eadc7caca961328e8abe2a`; it has not been changed.

## Source inventory before implementation

* `kernel/core/aarch64_studio_v05_abi_adapter.cpp` asserts the original 400-byte and Studio v0.5 464-byte layouts and converts Build and Run records. No v0.6 table or extension negotiation has been reconstructed.
* `kernel/core/compiler/compiler_build_service.cpp` implements the resident Build service and captures immutable readback bytes with project, owner, generation, package, architecture, ABI, size and hashes. Generation is set from the actual Build job handle. `current_artifact` validates supplied fields, but the single static snapshot is cleared at the next Build start and its returned bytes are only stable until then. This is not retained ownership for an asynchronous child across subsequent Builds. Owner identity issuance and propagation into the Studio consumer require further audit.
* `kernel/arch/arm64/phase2_el0_runtime.cpp` contains scheduler-backed EL0 create, start, query, cancel and reap operations and checks current task ownership. This is existing runtime functionality, not the missing GUI-independent async request contract. Partial construction cleanup, owner death and slot-reuse behavior require a dedicated production-backed audit before integration.
* `kernel/core/include/kernel/aarch64_studio_run_gate.h` and `kernel/core/native_elf_baremetal_arm64.inc` reject public Studio child execution. Studio is a trusted EL1 NativeElf application; isolated compiler-generated children have separate EL0 address spaces. Host function pointers must not be passed to those children.
* The separate Studio consumer remains v0.5. Its v0.6 negotiation and authentic identity flow are not implemented. Original, v0.5 and proposed v0.6 sizes are 400, 464 and 472 bytes respectively; the proposed extension offset is 464 and historical identity size is 720. The last two are historical requirements, not validated structures in this branch.

## Fresh hosted checks

On the reconstruction worktree, `test-aarch64-studio-v05-adapter.ps1` with the pinned Studio and SDK checkouts passed 181/181; `test-aarch64-studio-run-gate.ps1` passed its prepare, start, loader and no-synthetic-exit checks. `test-aarch64-runsafe4a-host.ps1` passed the Build-service and ELF loader controls, including 254 EL0 hosted structural/scheduler assertions. The scheduler results are simulations, not native execution. No new v0.6 tests, full regression suite, kernel/EFI build or Studio package build were run in this worktree. Earlier RECOVERY1 results are historical and are documented separately.

## Preservation and remaining work

The primary candidate manifest `out/aarch64-runsafe4b-native-recovery1-20261204-03/candidate-manifest.json` was read and its SHA-256 matched `3da57f3c8e02d74bb230dc88addb9a9932327d9b616acb877b32ef0b3962bc27`. It was not rebuilt or modified. No QAC admission or QEMU launch occurred; native qualification remains 0/3.

The next Studio milestone is to design and test retained snapshot ownership and failed-construction cleanup against the existing scheduler, then implement separately versioned ABI negotiation and the consumer, with owner close/death and retry tests. Public Run must remain disabled. Full hosted and freestanding controls, separate native qualification, review of both repositories and explicit later branch integration remain necessary. This audit does not establish compatibility of the proposed v0.6 ABI and does not establish the historical failed-construction repair.

## Retained snapshots and construction cleanup

The Build service now supports four retained kernel copies. Acquisition requires the current successful Build handle, owner and project. Tokens are monotonically issued and release checks ownership. A new Build still invalidates the current runnable generation, including when compilation fails. Existing retained copies remain stable until release.

The new internal Studio preparation entry requires the Build owner to match the scheduler owner and retains the snapshot through child reap. Failed construction transfers cleanup ownership to a kernel record before allocating resources. If task or page release fails, the record remains occupied and retries through the cleanup service or the next allocation. The existing diagnostic entry retains its separate Build identity convention.

Production Build-service hosted checks passed, including retention across rebuild and failure, cross-owner rejection and duplicate release. EL0 hosted structural and scheduler simulation passed 257 assertions, including injected allocation and release failure, deferred retry, cancellation and duplicate reap. The Studio Run gate passed. Phase 4 and Phase 12 freestanding builds passed, including kernel, EFI and pinned Studio v0.5 package. No native execution was performed.

Remaining integration includes mapping the GUI application owner to a stable scheduler identity, wiring normal close and unexpected task death to cancellation and deferred cleanup, and providing versioned v0.6 discovery and consumer support. The current Studio Build adapter uses the runtime address as its owner identity, so the new preparation entry cannot yet accept its Builds. The cleanup retry service is not yet wired to periodic maintenance. Public Run remains disabled. The RUNSAFE4-B candidate remains pinned in the primary worktree with qualification at 0/3. The Phase 12 output is a separate reconstruction build and carries no native qualification.
