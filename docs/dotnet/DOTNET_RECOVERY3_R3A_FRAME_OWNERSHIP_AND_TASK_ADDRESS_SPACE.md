# DOTNET_RECOVERY3-R3A — Protected-Task Frame Ownership and Private Address-Space Foundation

December 4, 2026 (Pacific). Build and test directories carry the UTC stamp `20261205T061012Z`.

## Outcome

**A — `DOTNET_RECOVERY3_R3A_MEMORY_FOUNDATION_ACCEPTED`** (hosted- and build-qualified; not guest-qualified).

.NET Support now carries Main's S22R27 frame owner and private task address space **byte-for-byte**, under a new opt-in profile, `TASK_ADDRESS_SPACE_PORT=1`. A .NET adapter supplies what differs on this kernel:

- a 2 MiB task-frame arena;
- a page-table platform that maps only arena frames and the kernel root;
- monotonic task identities and per-slot generations;
- a boot report that builds, verifies and destroys four code/data/guard/stack task roots **without ever loading one**.

Evidence:

- **Hosted tests.** All pass: 2,802 checks, every one of 15 mutants detected (§F).
- **Production.** Every object and `kernel.elf` are identical to R2 (§G).
- **Port.** It links, with no new warning.

**What A means here:** the ownership, protection and reclamation invariants hold for the production C++ under hosted execution, and the production kernel is unchanged. **It does not mean** any private root was ever loaded into CR3, any CPL3 code ran, or the port profile has booted. Hosted page-table walks are not hardware-enforced protection. No QEMU boot or QAC reservation was made.

One brief requirement is met by a documented equivalent rather than literally. The arena is not "reserved from the existing physical allocator". It is a page-aligned block of the kernel image, proven to lie outside that allocator (§C, §D). The literal form is unsafe on this kernel: allocator frames have no stable kernel mapping.

## A. Starting state

| Item | Value |
| --- | --- |
| Repository / branch | `E:\dev\guideXOSServer_DOTNET_SUPPORT`, `dotnet-recovery2` |
| HEAD at start | `c5f62932736ea1ea6e162f19fe356e0ad18a6b95` ("record RECOVERY3-R2 git closeout"). The R2 implementation `71d798c1` is its parent. |
| Synchronization | HTTPS `git ls-remote` on GitHub: `refs/heads/dotnet-recovery2 = c5f62932`. The owner pushed both R2 commits, so R3A started from a synchronized branch. |
| Other heads (HTTPS) | `v1.1_DOTNET_SUPPORT = 97dc7b0d` (untouched); `CPU_IMPROVEMENTS = 35561ce2`; `main = 36b396fc` |
| Worktree at start | Clean |
| SSH from this shell | `git fetch` over SSH hangs or is refused (publickey), as in R1 and R2. HTTPS was used for every remote read. |
| Ignored dependencies | `third_party/mbedtls` and `out/dotnet/**` were not modified. New outputs went into fresh `recovery3-r3a-*` directories only. |

No reset, clean, rebase, merge, stash, checkout or force-push was used. No other branch or worktree was written.

## B. Upstream provenance

| Source | Identity | Use |
| --- | --- | --- |
| Main Integration (local) | `E:\dev\guideXOSServer`, `main` at `817e5958` (S22R31 docs). It contains `bc2acf5a` "feat(memory): add S22R27 frame ownership foundation". | Read-only source of the shared files |
| Main Integration (remote) | `36b396fc` (S22R34R1). A shallow tree-only fetch into a scratch bare repository shows the four shared blobs are unchanged at that commit. | Read-only, to confirm no later correction |
| CPU Improvements | `E:\dev\guideXOSServer_CPU_IMPROVEMENTS` at `35561ce2` (CPU7C3 docs), equal to the remote. It has one uncommitted `tests/pic8259_ack_test.cpp` edit from another workstream, which was not touched. | Read-only; carries the same four blobs and the same S22R27 test |

| File | Main `bc2acf5a` blob | Main remote `36b396fc` | CPU Improvements `35561ce2` | .NET R3A |
| --- | --- | --- | --- | --- |
| `kernel/core/include/kernel/physical_frame_owner.h` | `3eaf8614` | same | same | **byte-identical** |
| `kernel/core/physical_frame_owner.cpp` | `9e445102` | same | same | **byte-identical** |
| `kernel/core/include/kernel/task_address_space.h` | `9802ea29` | same | same | **byte-identical** |
| `kernel/core/task_address_space.cpp` | `5e81ce2a` | same | same | **byte-identical** |
| `tests/amd64_memory_foundation_test.cpp` | `21e68297` | `80b08acf` (later S22R29+ edits that depend on Main-only files) | `21e68297` | **byte-identical to `bc2acf5a` / CPU Improvements** |

The hosted script re-checks every blob against the pinned value, against local Main HEAD and against CPU Improvements HEAD (§F).

**Read, not ported:**

- `amd64_memory_foundation.cpp`: Main `a66eec65`, CPU Improvements `f17ddf7e`. Its job is to turn BootInfo v3 into the arena configuration, and the .NET adapter does that here (§D).
- `protected_task.cpp` and its asm. That is R3B scope.
- The S22R28/S22R29 GDT/TSS and exit paths, already handled in R1 and R2.

## C. Memory-layout assessment

### BootInfo v1 vs v3

| | Main (BootInfo v3) | .NET (BootInfo v1) |
| --- | --- | --- |
| Arena | `TaskFrameArenaBase/Size`: the bootloader allocates one EfiLoaderData range and identity-maps it | **No arena field.** Version 1 with strict size equality, so adding fields means changing the bootloader and every consumer. |
| Kernel image | Below the bootloader identity window | `__kernel_start = 0x00100000`, `__kernel_end = 0x0B188C70` (production): about 177 MiB, mostly BSS (the runtime VM's `g_regions` alone is about 96 MiB) |
| Direct map of free RAM | Identity window for the arena | The bootloader identity window 0x04000000–0x08000000 lies **inside** the kernel image. A frame the allocator hands out has no stable kernel virtual address. `address_space.cpp` reaches frames through an 8-slot PTE-rewrite window at 0x07F00000. |

Porting BootInfo v3 was out of scope ("do not migrate unrelated BootInfo structures"), and it would touch the bootloader.

### Allocator ownership

`address_space.cpp` builds the .NET frame ledger from usable firmware types only: boot-services code and data and conventional memory (types 3, 4 and 7). `frameIndexForPhysical()` returns `UINT64_MAX` for anything else. The kernel image is EfiLoaderData (type 2), so no kernel-image frame is ever enrolled, handed out, released or zeroed. The hosted ledger regression proves this against the unmodified `address_space.cpp` (§F).

### Consequence

A block of the kernel image is the one region with all of these properties:

- a fixed supervisor mapping (the bootloader maps the image linearly: `VA = __kernel_start + (PA − KernelPhysicalBase)`);
- typed LoaderData in the real firmware map, which the shared frame owner checks unchanged;
- outside the general ledger, so no conflicting ownership exists.

That is the arena (§D). No new page-table mechanism, BootInfo field or bootloader change is needed.

### Address-space restrictions found

1. **Latent production defect (pre-existing, not fixed).** The 0x07F00000 physical-access window lies inside `gxos::runtime::virtual_memory::g_regions` (0x05185B20–0x0B187720 in the R3A production image). `address_space.cpp` rewrites those PTEs while it zeroes or copies a frame. If that ever happens while `g_regions` is live, the runtime VM metadata is briefly aliased to another frame. The adapter refuses any arena that overlaps the window, but it cannot fix the window. Recorded for the owner.
2. **EFER.NXE** is owned by firmware. The kernel never enables it, yet the runtime VM already sets NX bits, which only works because firmware enabled NXE. The port checks it read-only and fails closed.
3. **Kernel-half snapshot.** A task root copies the kernel PML4 when it is built, as in Main. A PML4 entry the kernel creates later is not propagated to existing task roots. `verify_kernel_half` detects such divergence, but nothing repairs it.
4. **Shared kernel tables are walked only through identity.** The validator reads them through the identity window, and only outside the image span and the arena. The mapper never dereferences them.
5. **Managed applications live in PML4[0]**, not in the private window PML4[255]. Running one as a protected task would need relocation. That is R3B and later.

None of these prevents safe private-root construction. Items 1, 3 and 5 constrain live use.

## D. Implementation

### Files

| File | Kind | Role |
| --- | --- | --- |
| `kernel/core/include/kernel/physical_frame_owner.h`, `kernel/core/physical_frame_owner.cpp` | Shared, byte-identical | Bounded arena (at most 4,096 frames); per-frame `{taskId, kind, mapped}`; must lie inside exactly one EfiLoaderData descriptor |
| `kernel/core/include/kernel/task_address_space.h`, `kernel/core/task_address_space.cpp` | Shared, byte-identical | Task root that copies the kernel PML4, private window PML4[255] at `0x00007F8000000000`, three-walk destroy (validate, invalidate, release) |
| `kernel/core/include/kernel/dotnet_task_memory.h`, `kernel/core/dotnet_task_memory.cpp` | New, hostable, no assembly | Arena layout validation, platform mapper, identity and generation domain, kernel-half verification, fixture |
| `kernel/core/dotnet_task_memory_platform.cpp` | New, port profile only (`#error` otherwise) | Linked arena, read-only CPU callbacks, boot hook, `amd64_address_space_platform()` |
| `kernel/Makefile` | +34 lines | `TASK_ADDRESS_SPACE_PORT` gate and source exclusion |
| `kernel/core/main.cpp` | +8 lines, all under `#if defined(GXOS_ENABLE_TASK_ADDRESS_SPACE_PORT)` | Include, plus one call after the ledger initializes |
| `tests/amd64_memory_foundation_test.cpp` | Shared, byte-identical | Unmodified S22R27 regression |
| `tests/dotnet_task_memory_test.cpp`, `tests/dotnet_task_arena_ledger_test.cpp`, `scripts/test-dotnet-task-memory.ps1` | New | Hosted qualification (§F) |

### Arena provider (`FrameOwner`'s task arena, through Main's API)

Main's frame owner already defines the ownership type: arena frames are `FrameKind::{TaskPrivateCode, TaskPrivateData, TaskPrivateStack, PageTableStorage}` with a task ID. There is no second allocator. The adapter feeds Main's `initialize_frame_owner()` with:

- `alignas(4096) static uint8_t s_taskArena[512 * 4096]`, a 2 MiB BSS block. It sits at 0x02884000 in the port image.
- Its physical base `KernelPhysicalBase + (VA − __kernel_start)`.
- The real BootInfo v1 firmware map, which the shared owner checks for one covering EfiLoaderData descriptor.

`validate_arena_layout()` runs before binding and rejects, in order:

| Fault | Check |
| --- | --- |
| `InvalidInput`, `ArenaMisaligned`, `ArenaSizeInvalid` | Non-null callbacks, 4 KiB alignment, 8 to 4,096 frames |
| `ArenaOutsideKernelImage` | Wholly inside `[__kernel_start, __kernel_end)` |
| `ArenaOverlapsAccessWindow` | No overlap with 0x07F00000–0x08000000 |
| `PhysicalOverflow` | No wrap in the physical range |
| `ArenaOverlapsProtectedRange` | Not over the low 1 MiB, BootInfo, memory map, frame metadata, ramdisk or framebuffer |
| `ArenaInGeneralAllocator` | **Every** arena frame is absent from the .NET ledger |
| `KernelRootInvalid`, `KernelRootUserEntry`, `KernelRootWindowOccupied` | CR3 root page-aligned, outside the image identity span and the arena; no PML4 entry has U/S=1; PML4[255] empty |
| `Translation*`, `PageTable*` | A 4-level walk of every arena page in the live tables: present, supervisor-only, writable, no large page, linear to the expected physical frame; every table readable, outside the image span and outside the arena |

Initialization is exactly-once (`AlreadyInitialized`), and every API refuses before it (`NotInitialized`). A failed layout or initialization prints `[TASK-MEMORY] port=disabled stage=… reason=…` and leaves the kernel exactly as production would, with no halt.

### Platform (`AddressSpacePlatform`)

| Callback | .NET implementation |
| --- | --- |
| `mapPhysicalAddress` | `map_arena_or_kernel_root`: an arena frame maps to its image address, the kernel root to the pointer recorded at validation, everything else to `nullptr` |
| `readCurrentCr3` | `arch::amd64::read_cr3()` |
| `ensureNxEnabled` | Read-only CPUID 0x80000001.EDX[20] and `read_msr(IA32_EFER) & NXE`. It never writes. |
| `supportsSafeTlbInvalidation` | `read_cr4() & PCIDE == 0` |
| `invalidatePage` | Inline `invlpg`, on private-window addresses that were never active |
| `enter/leaveCriticalSection` | `pushfq; cli`, and `sti` only if IF was set |

The build verifies that the platform object imports `read_cr3`, `read_cr4` and `read_msr`, imports no writer, and contains no `mov …,%crN` or `wrmsr` (§F).

### Task roots: identity and generation

- **Four slots.** A `TaskMemoryHandle{slot, generation}` is checked on every call. Destroy marks the slot dead and the next create bumps its generation, so a stale handle gets `StaleHandle`. A slot whose generation reaches `UINT32_MAX` is retired (`GenerationExhausted`), never wrapped.
- **Frame-owner task IDs** start at `0x4E000001`, distinct from Main's diagnostic IDs. They are monotonic and **never reused**: a failed create still consumes its ID. Wrap-around gives `IdentityExhausted`.
- **Create** checks CR3 against the validated root (`KernelRootChanged`), then calls Main's `create_task_address_space`. It then runs `verify_kernel_half`:
  - every PML4 entry other than 255 must equal the kernel's and have U/S=0;
  - entry 255 must be absent, or `P|U|W`, not NX, not PS, pointing to a frame this task owns as `PageTableStorage`.
- **Map** allocates the frame under the task's ID, maps it through Main's `map_task_frame`, and releases the frame if the mapping fails.
- **Destroy** uses Main's three-walk destroy. Accounting must return to its value before create (`AccountingMismatch` otherwise).

### Boot hook (port profile only)

The hook is called right after `address_space::initialize(bootinfo)` succeeds. It validates, binds, and runs the fixture four times. Each cycle builds code (RX) at `kTaskUserWindowBase`, data (RW/NX) at +0x1000 and stack (RW/NX) at +0x3000, with +0x2000 left as an absent guard. It then verifies the effective permissions and the kernel half, destroys the root, and checks that the kernel root is unchanged and accounting is back at baseline. Report line:

```
[TASK-MEMORY] port=ready arena-virtual=0x… arena-physical=0x… frames=0x200 tables-checked=0x… fixture-cycles=0x4 kernel-root=unchanged cr3-loaded=no cpl3=disabled user-execution=none
```

What the port never does:

- **Never loads** a task CR3, enters CPL3, installs a DPL3 0x80 gate, arms TSS.RSP0, schedules a task or touches the NativeAOT runtime mappings.
- **Writes only** arena pages through their kernel-image addresses. No live page-table entry is changed: the root's PML4[255] stays empty, and that is checked at boot and after every cycle.

### Build gate

| Combination | Result |
| --- | --- |
| default (`TASK_ADDRESS_SPACE_PORT=0`) | The four new sources are filtered out of `CORE_SOURCES`; the object set is identical to R2 |
| `TASK_ADDRESS_SPACE_PORT=1` | Links the four sources and adds `-DGXOS_ENABLE_TASK_ADDRESS_SPACE_PORT` |
| `=1` with `CPL3_DIAGNOSTIC=1` | `$(error … cannot be combined with CPL3_DIAGNOSTIC=1 in RECOVERY3-R3A)` |
| `=1` with `EXCEPTION_ENTRY_PORT=1` | `$(error … cannot be combined with EXCEPTION_ENTRY_PORT=1 in RECOVERY3-R3A)` |
| `=2`, or `=1` on x86 | Error |
| The define, or `GXOS_DOTNET_TASK_MEMORY_HOSTED_TEST`, smuggled in `EXTRA_CFLAGS` | Error |

The exception-entry port was **not** enabled to make anything pass. The two profiles are qualified separately.

## E. Isolation invariants

| Requirement | How it is enforced | Hosted evidence |
| --- | --- | --- |
| Explicit owner and generation per root | Never-reused task ID plus slot generation; the root frame is `PageTableStorage` owned by that ID | Generation and stale-descriptor group; mutants `identity-reused`, `handle-ignores-generation` |
| Page-table frames individually owned | Every private table frame is allocated by the shared owner under the task ID | Isolation group; `pageTableFramesPeak` in the fixture |
| Construction never mutates the kernel root | Task root is a fresh arena frame; kernel root is read-only to the adapter; byte snapshot compared after every operation | Fixture `kernelRootUnchanged`; isolation group `tables_unchanged()` |
| Destroy never releases kernel frames | Shared release walk only frees frames owned by the task; mapper refuses any non-arena address | Mutants `shared-release-any-owner`, `mapper-identity-fallback` |
| Reuse requires a new generation | Slot generation bump; stale handles refused | Stale handle after destroy and after reuse |
| Kernel mappings supervisor-only | Layout refuses any user PML4 entry at boot; shared builder refuses one at every create; adapter verifies all 511 shared entries U/S=0 after every create | Mutants `shared-no-kernel-user-check`, `kernel-half-ignores-user-bit`, `layout-accepts-user-translation` |
| User mappings cannot overwrite or expose kernel pages | Shared `map_task_frame` accepts only PML4[255] addresses and only frames the task owns | Mutant `shared-any-pml4-slot`; mapping of a kernel root or another task's frame refused |
| Shared tables not writable by a task | The only U/S=1 path is PML4[255]; every other entry stays U/S=0, so no CPL3 access reaches shared tables | Kernel-half verification |
| A task cannot modify another's mappings | Frames carry the owning task ID; mapping another task's frame is `ForeignOwner` | Isolation group (two live tasks, cross-mapping refused) |
| RX code, RW/NX data and stack, guard absent, W^X | Shared leaf permissions; code is never writable | Fixture flags; mutant `shared-code-writable` |
| Intermediate permissions validated | Entry 255 must be `P|U|W`, no NX, no PS, task-owned | Kernel-half group (diverged, extra and malformed entries) |
| Leaf frames released exactly once | Shared owner refuses double-release and foreign release | Double-free and foreign-owner cases |
| Partial construction rolls back | Shared builder unwinds; adapter releases a frame whose mapping failed | 23 construction-stage mapper injections with 0 leaks; exhaustion at every stage; mutant `map-failure-leaks-frame` |
| Accounting returns to baseline | Checked after every create failure, destroy and fixture cycle | Every group, plus 24 fixture cycles |

**Upstream finding (not fixed, recorded for Main).** Main's `destroy_task_address_space` is not transactional across its release walk.

- **Injection sites.** There are 43 mapper-call points in build and teardown.
  - **Construction.** All 23 construction-stage injections roll back with no leak.
  - **Teardown.** 20 injections hit teardown.
    - 10 are refused in the validate or invalidate walk, and a retry recovers them fully.
    - 10 fail inside the release walk, after some frames have already been released. The task is then **stranded**: its remaining frames stay owned by it and are never handed to another task (the test checks that), but a retry cannot finish.
- **.NET impact.** On .NET the mapper cannot fail for an arena address, and Main's own identity mapper cannot fail either, so this cannot occur in practice. It is still a contract weakness for any future mapper that can fail.
- **Possible fix.** Pre-translate every frame in the validate walk and make the release walk infallible.

## F. Hosted tests

Run from the repository root:

```
pwsh -NoProfile -File scripts/test-dotnet-task-memory.ps1 `
  -OutputDirectory out\dotnet\c188-external-app-identity\recovery3-r3a-hosted-20261205T061012Z `
  -ProductionObjDir …\recovery3-r3a-kernel-20261205T061012Z\obj -PortObjDir …\recovery3-r3a-port-20261205T061012Z\obj `
  -ProductionKernel …\recovery3-r3a-kernel-20261205T061012Z\bin\kernel.elf -PortKernel …\recovery3-r3a-port-20261205T061012Z\bin\kernel.elf `
  -BaselineObjDir …\recovery3-r2-kernel-20261129T161936Z\obj
```

Result: **`DOTNET_TASK_MEMORY_HOSTED=PASS total_checks=2802`**: 124 script checks, 352 adapter checks and 2,326 ledger checks, all passing, plus the S22R27 regression. Compiler: MinGW-w64 g++ 15.2.0, `-std=c++14 -O2 -Wall -Wextra -Werror -fno-exceptions -fno-rtti`, image base 0x140000000 (outside the modeled PML4[255], as in Main).

| Section | What it shows |
| --- | --- |
| 1. Upstream identity | All five shared blobs equal the pinned S22R27 values, local Main HEAD and CPU Improvements HEAD |
| 2. S22R27 regression | Main's own test, unmodified, against the .NET copies: `PASS: bounded frame ownership, rollback, effective AMD64 permissions, shared kernel mappings, and repeated teardown` |
| 3. Adapter regression (`tests/dotnet_task_memory_test.cpp`, 352 checks) | Runs on a simulated 4 MiB kernel image with a 64-frame arena, 4-level identity tables and a synthetic firmware map. Groups: <br>• **Layout faults:** every `LayoutFault`, one at a time. <br>• **Initialization:** once only, premature use, bad map, bad platform. <br>• **Fixture:** 24 cycles. <br>• **Generations and stale descriptors.** <br>• **Isolation:** two tasks; foreign map and query; kernel-root and kernel-table mapping refused. <br>• **Kernel-half divergence:** changed, extra, user and malformed entries. <br>• **Exhaustion at every build stage:** {0, 1, 1, 1, 1, 2, 3, 4} free frames. <br>• **Mapper fault injection** at all 43 points (above). <br>• **Platform failures:** NX off, PCID on, invalidation failure, CR3 changed, a kernel PML4 entry that gains U/S after initialization. <br>• **Frame IDs and limits:** unaligned, outside the arena, double-free, foreign owner. <br>• **Identity and generation exhaustion.** |
| 4. Real-ledger regression (`tests/dotnet_task_arena_ledger_test.cpp`, 2,326 checks) | Drives the **unmodified** `address_space.cpp`: <br>• The ledger enrolls only the 768 usable frames. <br>• Draining as `VmRegion`, `PageTable` and `Kernel` never returns a kernel-image or arena frame. <br>• The ledger refuses to release or zero arena frames, and the kernel-image claim does not touch them. <br>• A kernel range mis-typed as conventional or boot-services data, or one overlapping conventional frame, makes layout fail with `ArenaInGeneralAllocator`. |
| 5. Make gates (dry run) | The eight combinations in §D, including that R2's `EXCEPTION_ENTRY_PORT=1` alone is still accepted |
| 6. Source gates | Platform `#error` outside the port; adapter has no assembly; no CR3/CR4/MSR write, LGDT/LIDT/LTR, IRETQ, SYSRET, SWAPGS, user entry, RSP0 arming or 0x80 gate in any new file; `main.cpp` changes are confined to the gated hook and remove no line; no other kernel caller of the API; test hooks exist only under the hosted define; R1 and R2 protected paths unchanged since `c5f62932` |
| 7. Artifacts | **Production:** none of the four objects, no `s_taskArena`, no adapter symbols. **Port:** all four objects; no control-register or MSR write; platform imports only `read_cr3`, `read_cr4` and `read_msr` and uses `invlpg`. The arena symbol is 2 MiB, page aligned, inside `[__kernel_start, __kernel_end)` and outside the access window. **Object comparison with R2:** 161 objects, 0 differences (`arch/boot.o` differs only in its COFF TimeDateStamp, §G). |
| 8. Mutants | 15 must build and then fail (table below) |

| Mutant | Target | Detected by |
| --- | --- | --- |
| `layout-no-ledger-check` | adapter | ledger regression, 3 failures |
| `layout-no-access-window` | adapter | 2 failures |
| `layout-no-linear-check` | adapter | 2 failures |
| `layout-accepts-user-translation` | adapter | 4 failures |
| `mapper-identity-fallback` | adapter | 1 failure |
| `identity-reused` | adapter | 25 failures |
| `handle-ignores-generation` | adapter | 1 failure |
| `kernel-half-ignores-user-bit` | adapter | 3 failures |
| `map-failure-leaks-frame` | adapter | 53 failures |
| `destroy-keeps-slot-live` | adapter | process crash (access violation, exit 0xC0000005) after a later create walks a released root. It counts as detected, but by a crash rather than a reported assertion. |
| `shared-code-writable` | shared | 55 failures |
| `shared-any-pml4-slot` | shared | 9 failures |
| `shared-no-kernel-user-check` | shared | 1 failure (the after-initialization U/S case, added in this milestone) |
| `shared-release-any-owner` | shared | 1 failure |
| `shared-no-loader-data-check` | shared | 4 failures |

Mutants are compiled with `-Wno-error`, because a mutation can leave a helper unused.

**Other suites, on the R3A tree and the R3A production objects:**

| Suite | Result |
| --- | --- |
| `scripts/test-amd64-protected-task-contract.ps1` | exit 0 |
| `scripts/test-amd64-privilege-foundation.ps1` (R1) | `AMD64_PRIVILEGE_FOUNDATION_HOSTED=PASS total_checks=436` |
| `scripts/test-amd64-exception-entry.ps1 -NoMutations` (R2), with the R2 exception-port objects | `AMD64_EXCEPTION_ENTRY_HOSTED=PASS total_checks=4395`; CPU7C2 equivalence 114,304/0 and Main equivalence 32/0 |

**Limits.** These are hosted executions of the production C++ on simulated page tables. They prove the code's bookkeeping and the permission bits it writes. They do not prove what a CPU enforces, and they do not show that the port boots.

## G. Build qualification

| Build | Command | Result |
| --- | --- | --- |
| Production kernel | `pwsh -NoProfile -File scripts/dotnet/build-c188-production-kernel.ps1 -BuildRoot out\dotnet\c188-external-app-identity\recovery3-r3a-kernel-20261205T061012Z` (unmodified script, 49 features) | **PASS.** `kernel.elf` is 2,390,400 bytes, **SHA-256 `47A45D091D1A3A463410691924655D3A19150BCA32749BF5ADAEFD38629F068F`, byte-identical to R2 and R1.** 425 warnings, the same as R2. |
| Task-address-space port (link only, never booted) | `mingw32-make -C kernel ARCH=amd64 TASK_ADDRESS_SPACE_PORT=1 BUILD_DIR=../out/dotnet/c188-external-app-identity/recovery3-r3a-port-20261205T061012Z EXTRA_CFLAGS=<the same 49 -D features> -B` (PATH without `sh.exe`, as in the production script) | **PASS.** Exit 0, 425 warnings, none in R3A files. `kernel.elf` is 2,432,048 bytes (+41,648), **SHA-256 `79C27FE10FA8B17B785C48556ECDF0C40C60B88DD077209A7623EF7B071E038B`**. `__kernel_end = 0x0B39AC70` (+0x212000: the arena plus frame-owner metadata and adapter state). Arena `s_taskArena` at 0x02884000, 0x200000 bytes. |
| Managed NativeAOT production | `pwsh -NoProfile -File scripts/dotnet/build-c188-production-nativeaot.ps1 -BuildRoot out\dotnet\c188-external-app-identity\recovery3-r3a-nativeaot-20261205T061012Z` | **PASS.** `HostLogProof.elf` SHA-256 `8E8572543DA6991164ACC9394B554DFDADF3CA3F29CA4CC1C60EC517BEC11558`, 2,183,168 bytes, the same size as R2. |

**Production identity.** 161 production objects were compared with R2's. 160 are byte-identical. `arch/boot.o` (NASM, win64 COFF) differs only in header bytes 4–7, the COFF TimeDateStamp. The linked `kernel.elf` hash is identical to R2's, which shows the stamp does not reach the image.

**NativeAOT identity.** The image hash differs from R2's (`2B616CF2…`), as it did between R1 and R2. Explanation:

- After normalizing the MSVC anonymous-namespace hash and GUIDs, `HostLogProof.map` differs only in the link timestamp.
- In the ELF, the read-execute segment (file offsets 0x2000–0x170600) is identical.
- The 694 differing bytes are the PE timestamp, the debug-directory timestamp, the RSDS GUID and the embedded PDB path. The R3A build-directory name is one character longer than R2's, which shifts the bytes that follow it.

That is the known missing `/Brepro` metadata. The managed build consumes no R3A file.

**Dependencies.** MinGW-w64 g++ 15.2.0, NASM 2.16.03, GNU binutils 2.46, PowerShell 7, and the Mbed TLS 4.1.0 / TF-PSA-Crypto 1.1.0 profile of `cac8f3d6` (unchanged).

## H. Compatibility

| Boundary | Status |
| --- | --- |
| Main frame owner and task address space | Shared byte-for-byte. A future Main correction can be taken as a blob update, and the hosted script fails if the blobs drift. |
| `amd64_address_space_platform()` | Main declares it in `task_address_space.h`. .NET defines it in the port to return the adapter's bound platform, so Main's `protected_task.cpp` can call it unchanged in R3B. |
| `amd64_memory_foundation.cpp` (BootInfo v3 → arena) | Not ported; replaced by the adapter's kernel-image arena. Convergence would need a neutral "arena source" seam upstream. |
| CPU Improvements | Same blobs and test. No CPU Improvements file was changed or copied beyond them. |
| R1 GDT/TSS and R2 exception entry | Untouched (the protected-path check passes). The R3A port cannot be combined with `EXCEPTION_ENTRY_PORT` or `CPL3_DIAGNOSTIC` yet. |
| NativeAOT runtime | No runtime mapping, VM region or managed image is touched. The arena is ordinary kernel BSS, invisible to the runtime VM. Applications still run in PML4[0]. |

**Cross-branch defects (status only, none fixed here):**

- **IRQ stub alignment (.NET production).** `sub $40` before the C call leaves the stack 8 bytes misaligned, and there is no `cld`. Unchanged; the R2 port profile fixes both but is not guest-qualified.
- **FS/GS exit order (CPU Improvements).** Still unfixed at `35561ce2`. `protected_task.asm` writes the FS and GS bases with `wrmsr` (around lines 170/175) and reloads the selectors afterwards (lines 183/184), which zeroes the restored bases. Main fixed this in S22R29 `ce4d4a98`, and .NET keeps its R1 correction. The minimal patch is the one recorded in the R2 report §I.
- **Neutral exception-frame header.** Still absent from Main and CPU Improvements. .NET keeps `amd64_exception_frame.h` (R2 §C).

## I. Remaining architectural blockers

Nothing blocks safe construction and destruction of private task roots; that is what R3A delivers. These constraints block live use and must be settled in or before R3B:

1. **No guest evidence.** The port has never booted. The live layout checks — the 4-level walk, the ledger, the protected ranges, the firmware LoaderData descriptor and NXE — have run only on simulated inputs.
2. **The access-window and `g_regions` overlap** (§C) is a pre-existing production hazard that a protected-task path would make more likely to be hit. It should be fixed first, for example by moving the window to a dedicated reserved page-table slot.
3. **Kernel-half propagation.** PML4 entries created after a task root exists are not shared with it (detected, not repaired).
4. **EFER.NXE is firmware-dependent.** The port fails closed if it is off, but the kernel cannot enable it yet without a guest-qualified change.
5. **Teardown non-transactionality upstream** (§E). It is harmless with today's mappers but should be fixed in Main before any mapper can fail.
6. **Managed applications are in PML4[0].** Protected managed tasks need relocation or a second private window.
7. **Arena size is fixed at 2 MiB (512 frames).** That is enough for 4 slots × 7 frames with a wide margin, but it is not configurable without a rebuild.

## J. Git synchronization

Generated kernels, objects, managed artifacts and hosted outputs under `out/` are not committed. Only source, tests, the script and this report are. See the Git closeout section at the end of this report.

## K. Next milestone — smallest bounded preparation for protected-task execution

**RECOVERY3-R3A-G (guest qualification, separately authorized).** Boot `TASK_ADDRESS_SPACE_PORT=1` once in QEMU/QAC and capture the `[TASK-MEMORY]` line. Expected: `port=ready`, `frames=0x200`, `fixture-cycles=0x4`, `kernel-root=unchanged`, and the desktop and managed applications unaffected. Still no CR3 load. In parallel, guest-qualify `EXCEPTION_ENTRY_PORT=1` as R2 proposed.

**Prerequisite fix (small, its own commit):** move the `address_space.cpp` physical-access window out of `g_regions`, with a hosted check that the window lies in no linked symbol.

**Then R3B**, as one bounded step:

1. Allow `TASK_ADDRESS_SPACE_PORT=1` together with `EXCEPTION_ENTRY_PORT=1`.
2. Port Main's `protected_task.cpp` on top of `amd64_address_space_platform()`.
3. Add the RSP0 transition stack alongside the CPU7C2 IST table, the DPL3 0x80 exit gate, and the FS/GS-correct exit.
4. Run a single code/data/stack diagnostic task in PML4[255].
5. Guest-qualify it before any default change.

## Final engineering questions

1. **Can .NET Support safely reserve and own a dedicated task-frame arena?** Yes.
   - The arena is a 2 MiB page-aligned kernel-image block. It is LoaderData in the firmware map and outside the .NET ledger, and it is validated against the live tables, the ledger and the protected ranges before use.
   - Main's frame owner holds it exclusively.
   - It is not reserved *from* the general allocator: that allocator's frames have no stable kernel mapping on this kernel, and the brief allows an equivalent provider in that case.
   - Hosted-proven; not yet booted.
2. **Can Main's frame-owner implementation be reused without introducing conflicting allocation state?** Yes, byte-for-byte. The two allocators own disjoint ranges by construction: the ledger enrolls only types 3, 4 and 7, and the arena is type 2. Layout refuses any arena frame the ledger enrolls, and the unmodified ledger is proven to never hand out, release or zero one.
3. **Can separate task roots be constructed without modifying the live kernel root?** Yes. Roots are built in arena frames, the kernel root is only read, CR3 is never written, and after every operation the kernel root's bytes are compared with a snapshot. The port's boot fixture repeats that check four times. Hosted only.
4. **Are kernel mappings demonstrably protected at every page-table level?**
   - **PML4.** Every shared entry has U/S=0, which is checked at layout, by the shared builder at every create, and by the adapter after every create. Because AMD64 requires U/S=1 at every level for user access, this protects the whole kernel half.
   - **Private window.** Its tables are task-owned and carry `P|U|W`, no NX and no PS.
   - **Deeper shared levels** are not walked through the mapper by design (they are proven unreachable from CPL3 at the PML4).
   - **The arena itself** is walked at all four levels and must be supervisor-only.
   - Demonstrated on simulated tables, not enforced by a CPU yet.
5. **Can task-owned pages and tables be reclaimed completely after partial or successful construction?**
   - **Construction failures:** yes. Exhaustion at every stage and all 23 mapper injections leave accounting at baseline.
   - **Successful construction:** yes. Over 24 hosted and 4 port fixture cycles, accounting returns to baseline exactly.
   - **Teardown failures:** only with qualification. A mapper failure inside Main's release walk strands a task (10 of 43 points). The stranded frames stay owned and are never reused, but they are not reclaimed. It cannot happen with the .NET mapper and needs an upstream fix (§E).
6. **Does the existing .NET memory layout introduce a hard architectural dependency?** Not for the foundation: the kernel-image arena avoids both BootInfo v3 and a direct map. For live use, there are dependencies:
   - the physical-access window inside `g_regions` (a pre-existing defect);
   - firmware-enabled NXE;
   - the kernel-half snapshot;
   - managed apps in PML4[0].
   None needs a BootInfo or bootloader change.
7. **Is the production kernel unchanged or are all differences explained?** Unchanged. `kernel.elf` is byte-identical to R2 (`47A45D09…068F`). 160 of 161 objects are identical, and `arch/boot.o` differs only in its COFF timestamp. The NativeAOT image differs only in the PE/PDB metadata explained in §G.
8. **Are we ready for the protected-task lifecycle port, or is a smaller prerequisite necessary?** A smaller prerequisite first:
   - guest-boot both port profiles once (R3A-G and R2-G);
   - move the physical-access window out of `g_regions`.
   R3B (`protected_task.cpp`, RSP0, the 0x80 gate, the FS/GS-correct exit) should follow those (§K).
9. **Are all relevant commits preserved and pushed?** See the Git closeout below.

## Git closeout

- **Implementation commit:** `05e08944c196fadf851602af9006db71326edd62` "RECOVERY3-R3A: adopt S22R27 frame owner and private task address space behind TASK_ADDRESS_SPACE_PORT".
  - It contains the source, tests, script and this report (14 files, +5,095 lines).
  - `git diff --cached --check` was clean.
  - The committed shared blobs are `3eaf8614`, `9e445102`, `9802ea29`, `5e81ce2a` and `21e68297`, identical to Main `bc2acf5a` and CPU Improvements `35561ce2`.
- **Closeout commit:** this section.
- **Stale lock.** Before staging, `.git/index.lock` was found: 0 bytes, created 2026-11-29 09:01, after the R2 closeout commit, and held by no process. Every git process running at the time belonged to other repositories. It was moved aside, not deleted, and nothing else in `.git` was touched.
- **Push: failed from this shell.** `git push origin dotnet-recovery2` returned `fatal: Could not read from remote repository` (SSH), the same limitation as R1 and R2. HTTPS `git ls-remote` afterwards shows:
  - `refs/heads/dotnet-recovery2 = c5f62932` (R2, unchanged);
  - `refs/heads/v1.1_DOTNET_SUPPORT = 97dc7b0d` (untouched).
- **Pending local commits:** `05e08944` and this closeout commit, both on `dotnet-recovery2`. They are preserved locally. Nothing was force-pushed or rewritten, and no other branch was touched.
- **Owner action:** from a terminal with working GitHub credentials, run `git -C E:\dev\guideXOSServer_DOTNET_SUPPORT push origin dotnet-recovery2`. Then confirm with `git ls-remote origin refs/heads/dotnet-recovery2`.
- Per the brief, R3B (and R3A-G) must not start until the owner confirms synchronization.
