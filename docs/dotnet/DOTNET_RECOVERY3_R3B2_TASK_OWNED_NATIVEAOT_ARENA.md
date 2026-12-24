# DOTNET RECOVERY3-R3B2 — Task-Owned NativeAOT Arena and Minimal Managed Execution

## Outcome

**`R3B2_MANAGED_ARENA_BINDING_VERIFIED`** (Outcome B).

In one QAC-owned guest boot, the real NativeAOT allocator took its only 64 KiB arena from memory owned by a native task. Compiled C# allocated in it, returned the expected value, and the kernel checked the objects through the owner's own frames. Guest milestones M1–M15 all pass.

**Why not Outcome A.** The managed arena cannot be reclaimed. The accepted runtime has no shutdown, and it still holds pointers into the arena after the fixture returns. The kernel therefore refuses teardown and keeps the arena. That refusal is verified; managed teardown is not, and it stays an open gate. M11 passing means "nothing unsafe was reclaimed", not "the managed arena was reclaimed".

**Scope limits.**
- Managed code ran in the **kernel's trusted context**: ring 0, kernel CR3, on the boot stack. It was not run by a task scheduler.
- It used the kernel's supervisor alias of the task's frames, not the task's own virtual mapping.
- No CPL3, CR3 switch, hardware isolation, safe arbitrary termination, cross-process GC isolation or runtime restart is claimed.

## A. Baseline

| Item | Value |
| --- | --- |
| Repository | `D:\dev\guideXOSServer_DOTNET_SUPPORT`, branch `dotnet-recovery2`. The stale E: checkout was not modified |
| Starting HEAD | `5d6640b9d77ae20c7ce67909b308f19cd636c294`, worktree clean, verified |
| Implementation commit | `3f27ebfba0a9e89d982581770010420222cc98f5` |
| Final HEAD | This report, committed on top of `3f27ebfb` |

Task-memory reference: the R3B1 adapter `kernel/core/dotnet_task_memory.{h,cpp}` on the shared S22R27 frame owner and address space. The shared files are still byte-identical to Main `bc2acf5a`. No second physical-memory manager was added.

## B. Three separate contracts

| Contract | Status |
| --- | --- |
| A. Native ownership of arena frames | Verified, hosted and guest |
| B. NativeAOT allocator bound to that arena | Verified, hosted and guest |
| C. Runtime shutdown / restart | **Not established.** Unsupported; the arena is protected instead |

## C. Arena ownership contract

| Property | Rule |
| --- | --- |
| Owner | `TaskMemoryHandle {slot, generation}` plus a task id that is never reused |
| Capacity | 65,536 bytes; frame count is `bytes / page size` = 16 |
| Alignment | 4096, for the base and the size |
| Budget | The whole cost (leaves plus missing tables) is checked against the 128-frame task budget before anything is allocated |
| Mapping | Read/write, not executable, private to the task's root. One physically contiguous run, so the kernel alias is contiguous too |
| Contents | Read back as zero before it can be bound; the runtime checks again |
| Binding | One at a time, under a lease that is never reused. Task id, base, size and alignment must all match |
| Exhaustion | The runtime's own bounded fail-fast, reason 6. It never falls back to other memory |
| Unbind | Needs all of: managed code returned, transition frames balanced, runtime shut down, complete reference census, zero references, correct lease |
| Destruction | Refused with `arena-in-use` while bound. Otherwise the ordinary R3B1 teardown and scrub |
| Failure while building | A fragmented run is released in full. A partly mapped arena can never be bound and goes back with its task |

An early version mapped page by page. Page-table frames then landed between arena pages and broke contiguity. The run is now allocated first and mapped afterwards.

## D. Memory layout (guest)

| Item | Value |
| --- | --- |
| Task A | id `0x4E000011`, slot 1, generation 9, lease 1 |
| Arena, kernel alias | `0x000000000289F000`–`0x00000000028AF000` (used by managed code) |
| Arena, task virtual | `0x00007F8000100000` (mapped, never active in CR3) |
| Arena, physical | `0x0000000032F63000` |
| Task A frames | 21 = 1 root + 3 tables + 1 record page + 16 arena |
| Fixture image | Fixed base `0x100000000` |

## E. Runtime integration

`GUIDEXOS_NATIVEAOT_TASK_ARENA_BINDING` is an opt-in build profile, off everywhere else.
- `g_guideXosManagedHeap` becomes a null pointer instead of a 64 KiB array, so the image **has no arena of its own**. Starting without a binding fails.
- `guidexos_nativeaot_bind_task_arena()` accepts one binding, before runtime start. It rejects a bad header, identity, range, image overlap, or non-zero contents.
- The allocator, its bounds checks and its failure behaviour are unchanged. Only the base pointer's source differs.
- The startup wrapper takes an extended context: `-106` wrong context, `-107` rejected binding, `-108` any second start.

**Default profile unaffected.**
- With the R3B2 `#if` blocks removed, the platform source, startup wrapper and `nativeaot_application.cpp` equal the starting commit line for line.
- A fresh default build differs from the accepted R3A5 image in 58 bytes, in the fields that hold build identity: time stamps, module id, PDB signature and build path. No other bytes differ. The hash is therefore different, but code and data are the same.

## F. Minimal managed fixture

`samples/managed/HostLogProof/ManagedTaskArenaFixture.cs`, compiled by NativeAOT with MSVC 14.51.36231. It has no windows, files, input or dialogs. It:
1. allocates `new byte[256]` and one small object;
2. checks that the array is zero, fills it with a pattern based on the task id, and computes an FNV-1a checksum;
3. writes addresses and results to a record page owned by task A;
4. returns `0x3B2`.

The kernel does not trust the record. It recomputes the pattern and checksum from the arena, and checks each object's address, header and type pointer.

## G. Hosted verification

| Suite | Result |
| --- | --- |
| R3B2: `scripts/test-dotnet-r3b2-task-arena.ps1` | **PASS 53/53**, 18/18 mutants killed |
| – arena contract | 249/249; 181 injected construction faults, no leaks |
| – real fixture image run on Windows, 9 modes | 55/55. Covers success, exhaustion, six bad bindings and a missing startup magic |
| – evaluator rehearsal | 70/70. Real R3B1 evidence is rejected on M1–M13 |
| R3B1: `scripts/test-dotnet-task-memory.ps1` (unmodified) | Adapter **406/406**, ledger 2326/2326, window 15/15; every mutant applied and was killed. Script checks 135/138 (below) |
| R3A5 Notes | **PASS 67/67** |
| R3A4 | 101/103 (below) |
| C188R11 lifecycle | **PASS 7/7** |
| Production kernel rebuild | **Byte-identical**, `1252F46B…96A7` |

**Superseded source pins.** These checks were left as they are and still report failure:
- R3B1 suite, "unchanged since R2": `tools/dotnet/runtime-pack` and `samples/managed` were already known. `kernel/core/nativeaot_application.cpp` is new, from the opt-in kernel hook.
- R3A4: "kernel unchanged since R3A2" was already known. "Platform source minus telemetry equals R3A2" is new, from the binding blocks.

The stripped-source, image and kernel comparisons above cover what those pins protected.

**Limits.**
- In the exhaustion run only, one `int 29h` in the mapped copy is replaced so the harness can inspect memory at the refusal.
- The R3B1 suite's port kernel was built just before the implementation commit. It is a hosted input only and was not booted.

## H. Build and candidate

| Artifact | SHA-256 |
| --- | --- |
| Fixture ELF (1,040,384 bytes) | `837E8894108D6F35A73DBB453ABBD5B1F92978DFB46DC6F93FFDF029D593B945` |
| Fixture kernel (`TASK_ADDRESS_SPACE_PORT=1` + fixture hook) | `49FDCA3639906A1E5844288000EDE1E0CA654EA7C74A86CB52C6CB06CB3EB566` |
| Ramdisk (R33 copy + `/WALL/C102.ELF`) | `0A07DE0F8AB95CB6498124599D3BCE644E3DEBFDB1608881042DFD0A21BC7538` |
| Bootloader (unchanged) | `D72A35DA882892BA97356A1C006562ABA2908D9DD909152B96DCBB655D6C2D9B` |

- The candidate was built from clean commit `3f27ebfb`.
- All 186 existing ramdisk files are unchanged, including the Notes image already in it.
- The fixture kernel is the 49 production features plus the task port, `GXOS_C102_PRODUCTION_LAUNCH` and `GXOS_NATIVEAOT_TASK_ARENA_FIXTURE`. It is a test kernel, not a replacement for the Notes kernel.
- The accepted R3A5 image and ramdisk, the R3B1 kernel and the R33 ramdisk were rehashed and match.

## I. Native guest evidence

One boot, no retry: `recovery3-r3b2-guest-20261224T132756Z`.

| Milestone | Result | Evidence |
| --- | --- | --- |
| M1 kernel and fixture loaded | PASS | Hashes match; ordered markers |
| M2 task A created | PASS | `0x4E000011`; 21 of 128 frames |
| M3 64 KiB arena | PASS | 16 frames, aligned |
| M4 ownership and zeroing | PASS | Verified before binding |
| M5 allocator bound to A's arena | PASS | Kernel and runtime print the same base, task and lease; `image-arena=none` |
| M6 managed fixture entered | PASS | One entry and one pass message |
| M7 allocation used the arena | PASS | Cursor `0x28A0FF0`; 8,176 bytes used |
| M8 expected result | PASS | Return `0x3B2`; checksum `0x780D19C5`, recomputed independently by the evaluator |
| M9 returned and quiesced | PASS | Transition frames balanced |
| M10 teardown evaluated | PASS | 10 references; unbind and destroy both refused |
| M11 reclaimed only if safe | PASS | Managed arena **retained**; native-only arena reclaimed |
| M12 task B fresh | PASS | Zeroed; reuses 16 reclaimed frames |
| M13 stale refused, sentinel intact | PASS | 8 refusals |
| M14 no faults or resets | PASS | Boot stack peak 10,096 bytes of 1 MiB |
| M15 45 s stability, QAC cleanup | PASS | Released; 0 QEMU processes |

Of the 8,176 bytes used, 7,872 were allocated by the runtime during startup and 304 by the fixture run.

## J. Teardown and reuse

**Can be reclaimed safely:** an arena that was never given to a runtime. Task N's arena was filled, destroyed, and read back free and zero. Task B then received those same 16 frames, zeroed. Task B ran no managed code, because that would need a second runtime start.

**Cannot be reclaimed:** task A's arena, after managed code has run in it. After the fixture returned, 8 words in the image's writable pages and 2 in its TLS block still pointed into the arena. All 21 of A's frames stay owned until reboot.

The reference count is a **lower bound**. It covers writable image pages, the TLS block and FLS values, but not stacks, registers or memory the runtime allocated through the PAL. The refusal does not depend on the count: it also requires a runtime shutdown and a complete census, and neither exists.

## K. Remaining runtime limitations

| State | Position |
| --- | --- |
| GC | No collector runs in this profile. The arena is a bump allocator and nothing is freed |
| GC statics, frozen data, type manager, module init | Global to the image; initialized once; some point into the arena |
| TLS / ThreadStore | One TLS block. In this profile the entry bridge records a transition frame but does not use the stock thread-attach path |
| Finalizer worker | The hosted run records one worker request during startup. Its later behaviour was not examined |
| Restart | Refused with `-108`. Startup was never attempted twice |
| Arenas per image | One, for the life of the image. Two tasks cannot each have an arena in one runtime |

**Hardware isolation:** none. Ownership is checked in software. Ring 0 code, including this managed code, can reach any task's frames.

## L. Recommended R3B3 scope

Establish contract C before moving Notes:
1. List every runtime location that can point into the arena, including PAL allocations, handles and the finalizer thread.
2. Decide between a real runtime shutdown and discarding the whole image (image, TLS, PAL memory and arena together). Discarding looks the more promising, since the runtime has no shutdown to build on.
3. Prove it with this fixture: discard A's instance, verify zero references, reclaim the arena, then load a **fresh image** for B.

Keep CPL3 and CR3 execution as a separate phase. Do not migrate Notes yet.

## M. Files, evidence and Git

- Contract: `kernel/core/include/kernel/dotnet_task_arena_contract.h`
- Build and staging: `scripts/dotnet/build-r3b2-task-arena-{fixture,kernel}.ps1`, `stage-r3b2-fixture-ramdisk.py`
- Evaluator: `scripts/dotnet/r3b2-guest-evaluate.py`
- Tests: `tests/dotnet_task_managed_arena_test.cpp`, `dotnet_task_arena_image_test.cpp`, `dotnet_r3b2_guest_evaluate_test.py`
- Evidence (not committed): `out\dotnet\recovery3-r3b2\` and `out\dotnet\c188-external-app-identity\recovery3-r3b2-{fixture,kernel,nativeaot,production,guest}-20261224T132756Z`

Nothing was pushed. The v1.1 repository and the E: checkout were not modified.
