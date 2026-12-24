# DOTNET RECOVERY3-R3B1 — Native Task Memory Ownership and Teardown Foundation

## Outcome

**`R3B1_NATIVE_TASK_MEMORY_ACCEPTED`** (Outcome A), within the documented protection scope.

The native task-memory domain has been verified in one QAC-owned guest boot (M1–M13 all PASS). The verified behaviour is:
- tasks own memory;
- each task's frame budget is enforced;
- teardown reclaims every frame;
- reclaimed frames are scrubbed before reuse;
- stale references are refused.

**Scope limit, stated up front.**
- No task root is ever loaded into CR3, and nothing executes at CPL3.
- "Isolation" in this report means per-task ownership metadata, plus private page tables that a software walk validates.
- It is **not** hardware-enforced protection. No guest page fault was taken or claimed.
- "Task completed / quiesced" means the task's root was never the active CR3. There is no scheduler-level task execution to stop.

## A. Baseline

| Item | Value |
| --- | --- |
| Repository | `D:\dev\guideXOSServer_DOTNET_SUPPORT`, branch `dotnet-recovery2`. The E: checkout (HEAD `409a9587`) is stale and was not modified |
| Starting HEAD | `db96df249b0d0500adb8cefe80b760a9a28fc110` (R3A5 report), worktree clean, verified |
| Implementation commit | `92fc8bc515cc5a5d37ea0b4a1ca7e4f085842f22` |
| Final HEAD | This report, committed on top of `92fc8bc5`. See §L |

## B. Existing fixture inventory (Phase 1)

| Component | File | Owner |
| --- | --- | --- |
| Frame owner | `kernel/core/physical_frame_owner.{h,cpp}` | Shared S22R27; byte-identical to Main `bc2acf5a`, enforced by the suite |
| Private task address space | `kernel/core/task_address_space.{h,cpp}` | Shared S22R27; byte-identical |
| .NET adapter: arena, identity, slots, generations | `kernel/core/dotnet_task_memory.{h,cpp}` | .NET |
| Kernel glue / boot hook | `kernel/core/dotnet_task_memory_platform.cpp` | .NET; linked only with `TASK_ADDRESS_SPACE_PORT=1` |
| Hosted regression | `tests/dotnet_task_memory_test.cpp`, `tests/dotnet_task_arena_ledger_test.cpp`, `scripts/test-dotnet-task-memory.ps1` | .NET |

Answers to the ten Phase 1 questions:

1. **Creation.** `create_task_memory()` picks a free slot and checks that CR3 is the validated kernel root. It then calls `create_task_address_space()`, which allocates a task-owned root and copies the kernel PML4.
2. **Identity.** Each task has a frame-owner task id, starting at `0x4E000001`. Ids are monotonic and **never reused**, even after a failed creation; exhaustion is explicit. The caller holds a `TaskMemoryHandle {slot, generation}`.
3. **Stale-identity defence.**
   - There is a per-slot generation. A generation that reaches `UINT32_MAX` retires its slot.
   - Ids are never reused.
   - The frame owner checks `(kind, taskId)` on every pointer, release and retype.
4. **Assignment.** `map_task_page()` allocates one leaf frame of kind Code, Data or Stack for the task's id. The shared code maps it at a user-window virtual address, with W^X chosen by kind.
5. **Address ranges.**
   - The frame owner keeps a per-frame record (kind, taskId, mapped).
   - The private page tables record the virtual→physical mapping.
   - The window is PML4[255] (`0x7F8000000000`). The arena is a 2 MiB block (512 frames) inside the kernel image.
6. **Private / shared / global.**
   - The user window is private: each task has its own PDPT/PD/PT and its own frames.
   - The kernel half is the shared kernel PML4, copied and verified supervisor-only.
   - The arena has a supervisor linear mapping in the kernel, which is how the kernel writes the frames.
7. **Enforcement.**
   - Software validation only: walks, ownership queries, and permission propagation checks.
   - A task root is never activated, so the hardware never enforces it.
   - The boot line says so: `cr3-loaded=no cpl3=disabled user-execution=none`.
8. **Exit / termination.** `destroy_task_memory()` is the only lifecycle end. There is no execution to terminate.
9. **Cleanup.** `destroy_task_address_space()`:
   - refuses an active root (`AddressSpaceActive`);
   - validates the whole tree;
   - invalidates each user page;
   - releases leaves, then tables, then the root.

   `release_task_frame()` **zeroes** each frame before freeing it, and `allocate_task_frame()` zeroes it again.
10. **Did the fixture cover the whole lifecycle?** Partly.
    - `run_task_memory_fixture` built and tore down roots four times at boot.
    - It proved teardown and reuse **only through accounting counters**.
    - It wrote no data, never proved the scrub, and kept no second task alive across a teardown.
    - Nothing prevented one task from taking the whole arena.

## C. Ownership contract (Phase 2)

| Concern | Contract |
| --- | --- |
| Identity and lifetime | A task exists from a successful `create_task_memory` until a successful `destroy_task_memory`. The handle is `{slot, generation}`; the identity is a never-reused frame-owner id |
| Ownership | Every frame (root, tables, leaves) is recorded in the frame owner with the task's id. Only that id can obtain a pointer to it, release it or retype it |
| Alignment / usable size | The unit is one 4 KiB frame mapped at a 4 KiB-aligned window address. Misaligned, non-canonical, out-of-window and colliding addresses are refused, and the refused frame is returned |
| Bounds / budget | **New.** A task may own at most `arena frames / 4 slots` frames (minimum 8), counting root, tables and leaves: 128 in the port kernel, 16 hosted. The exact need is computed before allocation; over budget returns `BudgetExceeded` with nothing allocated |
| Allocation failure | An empty arena below budget returns `FrameAllocationFailure` (`OutOfFrames`), uncharged. A mapping failure returns the frame |
| Exit and reclamation | Destroy is refused while the root is the active CR3. After a successful destroy, every frame the task owned is Free and **all-zero** |
| Reuse | Reused frames come back zeroed and owned by the new id; the old id can no longer reach them |
| Stale references | The old handle gets `StaleHandle` on every call. The old id gets `nullptr` or `DoubleRelease` from the frame owner |
| Concurrency | Up to 4 live tasks. The owner is single-core and IRQ-guarded; SMP is not claimed |
| Shared memory | Not supported. A frame has exactly one owner; aliasing and foreign mapping are refused |
| Teardown failure | A teardown refused by corruption, invalidation failure or mapper failure keeps the task live and its frames owned. They are never released halfway into a pool that others draw from. In the port kernel the mapper is total over the arena, so the mapper-failure strand is unreachable there. It is pre-existing (R3A §finding) and still reported by the regression |

## D. Changes and rationale (Phase 6)

Only the .NET adapter changed. The shared S22R27 files are untouched, and the suite's byte-identity check passes.

1. **Per-task frame budget.** This is the demonstrated missing piece: one task could take every arena frame, starving every other slot. The change:
   - adds `Slot::ownedFrames` and `DomainState::taskFrameBudget`;
   - adds `frames_needed()`, which walks the task's private tables to count the missing tables plus the leaf;
   - checks the budget before any allocation in `map_task_page()`;
   - charges the actual frame-owner delta after each successful map;
   - adds `task_memory_usage()` and `task_frame_budget()`;
   - appends status `BudgetExceeded` (existing status numbers are unchanged).
2. **`run_task_lifecycle_fixture()`.** The lifecycle proof from §E. It reads memory and checks ownership; it does not depend on counters.
3. **Boot hook.** It runs the lifecycle fixture (4 cycles) after the existing fixture and prints three `[TASK-MEMORY-R3B1]` lines. A failure disables the port, as before; nothing halts. The existing `port=ready` line is byte-identical.

Not changed: scheduler, process manager, VM architecture, NativeAOT runtime, the managed arena (still `Primary64KiB`), and the production kernel.

## E. Lifecycle fixture: allocation, teardown and reuse

A sentinel task S stays live for the whole run, with a patterned data page. Each cycle:

1. Create A, then map code, data and stack (7 frames).
2. Check ownership of all 7 frames (kind, taskId, mapped), and that usage is 7 against the budget. Check that the kernel half is intact.
3. Write a deterministic non-zero 64-bit pattern (task id, page, word) to all 3 leaves through the frame owner's kernel pointer, then read it back word by word.
4. Check S is intact (pattern, ownership, kernel half).
5. Check A's root is not the active CR3.
6. Destroy A. Then read every one of A's 7 frames back as Free, taskId 0, unmapped and **all-zero**, through the arena mapping.
7. Use A's handle and id, and expect each call to be refused:
   - destroy again → `StaleHandle`;
   - map → `StaleHandle`;
   - identity → `StaleHandle`;
   - usage → `StaleHandle`;
   - `task_frame_pointer` → `nullptr`;
   - release → `DoubleRelease`.
8. Create B: a new, higher id and a new generation (or a different slot). Check that A's handle is still stale.
9. Check that B's frames are B-owned and its leaves read zero. Every frame A owned that B received is unreachable under A's id. B's pattern is then written and verified.
10. Cycle 0 only:
    - Fill B to exactly its budget. The next mapping returns `BudgetExceeded` and the accounting is unchanged.
    - A third task C still builds and is reclaimed. A task stopped after its code page (incomplete startup) is reclaimed and scrubbed.
11. Check S is intact, destroy B, and read every frame of B back as Free and zero.

After the last cycle S is destroyed and its frame is checked Free and zero. Accounting returns to baseline, and the kernel root matches the snapshot.

## F. Hosted qualification (Phase 7)

Logs are under `out/dotnet/recovery3-r3b1/` (not committed).

| Suite | Result |
| --- | --- |
| Task memory: `scripts/test-dotnet-task-memory.ps1 -PortObjDir … -PortKernel …` (record run `hosted-final/suite.log`) | Results below this table |
| R3A5: `test-dotnet-r3a5-notes-input-arena.ps1 -CandidateRoot <R3A5 candidate>` | **PASS 67/67** |
| R3A4: `test-dotnet-r3a4-toolchain-heap-input.ps1 -CandidateRoot <R3A5 candidate>` | 102/103. The single failure is the source pin "unchanged since R3A2: `kernel`" (see the note below) |
| C188R11 lifecycle: `scripts/dotnet/test-c188r11-runtime-lifecycle.ps1` | **PASS 7/7** |
| Production kernel rebuild: `build-c188-production-kernel.ps1` from the R3B1 tree | **SHA-256 `1252F46B…96A7`, byte-identical to the R3A2 kernel** |

**Task-memory suite results.**
- The S22R27 shared regression passes.
- The adapter passes **406/406**, up from 352.
- The ledger passes 2326/2326 and the window 15/15.
- Script checks: 124, with 2 failures (see the next paragraph).
- **19/19 mutants are killed.**

The 2 script failures are both "protected path unchanged since R2" checks (`tools/dotnet/runtime-pack`, `samples/managed`). Both paths were changed on purpose in R3A3–R3A5, and the baseline run at `db96df24` shows the same 2 failures. The checks were not weakened.

**Note on the R3A4 kernel pin.** R3A4 asserts that `kernel/` is unchanged since R3A2. R3B1 changes kernel/ sources that are linked **only** with `TASK_ADDRESS_SPACE_PORT=1`. The production kernel rebuilt from this tree is byte-identical to the R3A2 kernel that R3A4 and R3A5 accepted, so their accepted evidence still holds. As with the R3A3 runtime-pack pin, the check is left as it is and its failure is reported here as a superseded pin, not as a regression.

New hosted cases (adapter):

| Area | Cases |
| --- | --- |
| Before initialization | Lifecycle fixture, usage and budget are all refused |
| Budget | Root-only charge = 1; first page = 5; same table = 1; new 2 MiB region = +2; new 1 GiB region = +3; charge equals the frame owner's delta; fill to exactly 16; next map refused; map needing new tables refused; refusal allocates nothing; a second task gets its own full budget; two full tasks cannot starve a third; empty arena under budget fails as `FrameAllocationFailure`, uncharged; misaligned address refused, uncharged; usage through a stale handle refused; a reused slot starts a fresh charge; no leak |
| Lifecycle | 6 cycles pass. 18,432 pattern words verified. 42 of A's frames proven Free and zero. 42 of A's frames reused by B (reuse is exercised, not avoided). 36 stale refusals. Budget filled to 16 then enforced. Incomplete startup reclaimed. Sentinel intact. Identities monotonic. No kernel table write. No live task left |
| Lifecycle fail-closed | Zero cycles or null report refused. A foreign active CR3 makes the fixture fail with nothing verified and nothing leaked. Mapper failures injected at 56 sampled points: every failure is reported and none passes falsely. 10 injection points are benign and still pass; this is expected, because a failed table lookup in the budget walk falls back to the worst-case estimate. The 48 stranded frames are recovered by the regression, matching the pre-existing teardown-strand finding |

New mutants:

| Mutant | Failures |
| --- | ---: |
| `r3b1-budget-ignored` | 11 |
| `r3b1-budget-not-charged` | 24 |
| `r3b1-shared-release-no-scrub` (frame owner releases without zeroing) | 9 |

The scrub mutant matters because allocation also zeroes, so the old fixtures would have passed it. Only the lifecycle fixture's free-and-zero read catches it. Skipping just the zero or pattern comparison would be an equivalent mutant on correct code, so those two mutants were dropped rather than counted.

## G. Candidate and packaging (Phase 8)

No NativeAOT component was rebuilt; Notes was not rebuilt.

| Artifact | Value |
| --- | --- |
| Port kernel | `out\dotnet\c188-external-app-identity\recovery3-r3b1-port-20261224T032131Z\bin\kernel.elf`, 2,446,232 bytes, **SHA-256 `E57EDDE2AF372110368E0913C3CFB4770E91061B05CEF193DE60A4DF64F466FE`** |
| Build | `mingw32-make -C kernel ARCH=amd64 TASK_ADDRESS_SPACE_PORT=1 BUILD_DIR=… EXTRA_CFLAGS=<the 49 production features> -B`, with `sh.exe` removed from PATH. Exit 0; no warnings in task-memory files |
| Port arena | `0x2890000`, 0x200000 bytes, inside the image, clear of the access window `0x2F4000` |
| Production kernel (control) | `recovery3-r3b1-production-20261224T032658Z`, `1252F46B…`, identical to R3A2 |
| Ramdisk | R33 `055B9FDCFEAB8C65D8292F2008F11D6CC39B9134CC3C57B11AC9F30320701374`, the same image the R3A2 port boot used, copied read-only |
| Bootloader | R33 `BOOTX64.EFI` `D72A35DA882892BA97356A1C006562ABA2908D9DD909152B96DCBB655D6C2D9B` |
| Firmware | edk2 `33090CC07675BAA5190D9F1E84BF5176B33BCBFA9BACAC522961150CDB6DBB2A` |
| Staged ESP | `out\dotnet\c188-external-app-identity\recovery3-r3b1-guest-port-20261224T033000Z\esp`, a fresh directory with every source hash checked before copying |

**Offline rehearsal** (`scripts/dotnet/r3b1-guest-evaluate.py`; runner and evaluator both compiled):

| Input | Expected | Result |
| --- | --- | --- |
| The real R3A2 port serial | Fail closed | M1–M11 FAIL, M12–M13 PASS (that boot was clean) |
| A synthetic passing serial | Pass | PASS |
| 7 mutated serials: stale count short, no reuse, scrub count short, lifecycle fail, budget unverified, page fault, extra CPU reset | Each fails on the right milestone | M10, M9, M7, M5/M12, M11, M12 and M12 failed respectively |
| A wrong kernel hash | Fail | M1 failed |

**Preserved artifacts, rechecked after the run:**
- R3A5 ramdisk `66FDF82D…`
- R3A5 ELF `B75EBD4B…`
- R3A2 production kernel (reproduced as `1252F46B…`)
- R33 source ESP

Nothing was overwritten.

## H. QAC guest acceptance (Phase 9)

| Point | State |
| --- | --- |
| Preflight (`preflight/qac-preflight-*-20261224T*.txt`) | Coordinator online 2.0.0, PID 27236; QEMU 0 (0 foreign); managed sessions 0; queued 0; blocked 0; reservations 0; queued reservations 0; no `qemu-system*` process |
| Guard | `one-boot-guard.json`, written with `CreateNew` at 2026-12-24T03:30:30Z, commit `92fc8bc5` |
| Boot | **One** boot, 03:30:31–03:31:35 UTC; TCG, 1 vCPU, 1 GiB, paused admission. No retry |
| Runner result | `RECOVERY3_QAC_GUEST=PASS label=R3B1-PORT-TASK-MEMORY-LIFECYCLE released=True`; QAC CLI exit 0 |
| After (`output/qac-after-status.txt`, `preflight/qac-post-*.txt`) | QEMU 0, sessions 0, reservations 0, queued 0; no `qemu-system*` process |

Guest serial:

```
[TASK-MEMORY-R3B1] lifecycle=pass status=ok cycles=0x00000004 failed-cycle=0x00000000 failed-check=0x00000000 task-a=0x4E000006 task-b=0x4E000007 sentinel=0x4E000005
[TASK-MEMORY-R3B1] ownership=verified contents=verified pattern-words=0x00003000 quiesced=root-inactive reclaimed=free-and-zero scrubbed-frames=0x0000001C reused-by-b=0x0000001C
[TASK-MEMORY-R3B1] stale=rejected stale-refusals=0x00000018 budget=enforced budget-frames=0x00000080 budget-filled=0x00000080 incomplete-startup=reclaimed sentinel=intact accounting=baseline kernel-root=unchanged isolation=software-walk cr3-loaded=no cpl3=disabled
[TASK-MEMORY] port=ready arena-virtual=0x0000000002890000 arena-physical=0x0000000032F59000 frames=0x00000200 tables-checked=0x00000600 fixture-cycles=0x00000004 kernel-root=unchanged cr3-loaded=no cpl3=disabled user-execution=none
[PRIV] foundation=valid cpu=0 gdt=7 tr=0x0028 iopb=closed rsp0=disarmed ist1=exception-stack ist2=reserved ist3=reserved
[BOOT-STACK] result=PASS size=0x0000000000100000 peak-used=0x00000000000033F0 headroom=0x00000000000FCC10 exhausted=no
[KERNEL] Entering main loop (waiting for input)...
```

| M | Requirement | Evidence | Result |
| --- | --- | --- | --- |
| M1 | Qualified kernel and fixture loaded | Kernel `E57EDDE2…`; `port=ready frames=0x200`; PRIV valid; R3B1 lines before `port=ready` | PASS |
| M2 | Task A created | `task-a=0x4E000006`, distinct from the sentinel `0x4E000005` | PASS |
| M3 | A allocated, ownership verified | `ownership=verified` | PASS |
| M4 | A contents verified | `contents=verified pattern-words=0x3000` (4 cycles × 6 pages × 512 words) | PASS |
| M5 | A completed | `lifecycle=pass status=ok cycles=4` | PASS |
| M6 | Quiesced before reclamation | `quiesced=root-inactive` (root never active; destroy refuses an active root) | PASS |
| M7 | A reclaimed | `reclaimed=free-and-zero scrubbed-frames=0x1C` (4 × 7, read back byte by byte) | PASS |
| M8 | Task B created | `task-b=0x4E000007` > A | PASS |
| M9 | B allocation and ownership | Ownership verified; `reused-by-b=0x1C` (B received A's frames, zeroed, under B's id) | PASS |
| M10 | Stale references rejected | `stale=rejected stale-refusals=0x18` (4 × 6) | PASS |
| M11 | Repeated lifecycle consistent | 4 cycles; `budget=enforced 0x80/0x80`; incomplete startup reclaimed; sentinel intact; accounting at baseline; kernel root unchanged | PASS |
| M12 | No faults, resets or corruption | No failure marker; BOOT-STACK PASS (peak 13,296 B); main loop; 45 s stability; CPU Reset count 2 = power-on baseline | PASS |
| M13 | QAC released, cleanup verified | Released; CLI exit 0; post-run census empty | PASS |

Evaluation: `r3b1-evaluation.json` in the run directory, `R3B1_GUEST_EVALUATION=PASS`.

## I. Isolation limitations (not claimed as passing)

1. **No hardware enforcement exercised.** No task CR3 has been loaded and no CPL3 code has run. The U/S, R/W and NX bits are validated by software walks only. A user access to the kernel half, the guard page or another task's window has never actually faulted.
2. **No execution lifecycle.** "Abnormal termination" is reduced to destroying a partially built task. There is no thread or scheduler state to stop. Reclamation is safe only because the root was never active, and destroy refuses an active root.
3. **Writes go through the kernel.** Patterns are written through the supervisor arena mapping, not through the task's user virtual addresses.
4. **Single core.** IRQ guards only; there is no SMP TLB shootdown.
5. **Teardown strand.** It is pre-existing and unreachable in the port kernel because the mapper is total. A refused teardown keeps frames owned, which is safe but leaks.
6. **The production kernel does not contain this domain.** Notes (R3A5) runs on the production kernel, where `TASK_ADDRESS_SPACE_PORT=0`. The two have never run in the same image.

## J. Managed-arena integration contract (Phase 5)

The R3A5 arena is untouched: a fixed 64 KiB `Primary64KiB` block inside the NativeAOT image, a bump allocator that never collects. For a future managed task:

| Question | Contract |
| --- | --- |
| Who allocates | The kernel, through `map_task_page(handle, va, TaskPrivateData, &pa)` for each 4 KiB page of a contiguous window range. 64 KiB = 16 leaves, about 19 frames with tables, within the 128-frame port budget |
| Owner | The task identified by the handle. Every page is `TaskPrivateData` for its id |
| Where base and capacity are recorded | The base is a window virtual address chosen by the launcher. Capacity is the number of mapped pages. Both should go into the task's launch descriptor; `task_memory_usage` reports the frames owned. *There is not yet a per-task "arena descriptor" field in the adapter; R3B2 should add one rather than infer it.* |
| When NativeAOT may use it | Only after every page maps successfully and the task's root is active, which requires the CR3/CPL3 entry path that does not exist yet. Until then the kernel can fill the arena through the arena mapping |
| Normal exit | The runtime stops using the arena; the task leaves CPL3; CR3 returns to the kernel root; `destroy_task_memory` reclaims and scrubs every page |
| Abnormal exit | The same order is required. Destroy is refused while the root is active, so the fault path must switch CR3 first |
| Transfer / return | Not supported. There is no shared or transferred memory; a frame has one owner for its whole life |
| When reclamation is safe | When no CPU has the task's root in CR3, and no kernel path holds a pointer obtained through `task_frame_pointer` for that id |
| A later managed task | It creates a new task with a new id and maps fresh pages. They arrive zeroed; the previous handle and id are refused |

**Runtime state outside task ownership.** Reclaiming the arena does **not** make the runtime restartable. The following state lives in the NativeAOT image or the kernel, not in task frames, and has no reset contract:
- GC statics and the bump pointer;
- TLS and ThreadStore;
- the handle table;
- the module initialization flags;
- the type-manager registration;
- the host surface cache (R3A5) and the registry.

Task-memory acceptance (this phase) and managed-runtime lifecycle acceptance are separate. **This report makes no claim that Notes can be restarted.**

## K. R3B2 readiness and recommendation

| Question | Answer |
| --- | --- |
| Native task ownership verified | Yes (hosted and guest) |
| Teardown reliably reclaims | Yes. Every frame was read back Free and zero, across 4 guest cycles and 6 hosted cycles |
| Memory reuse safe | Yes. Reused frames are scrubbed and re-owned, and old identities are refused |
| Isolation enforced | **In software only.** Hardware enforcement is unproven |
| Task-local arena through existing interfaces | Yes for allocation (`map_task_page` × N, within budget). No for use: there is no task execution path |
| Runtime-global state outside ownership | GC statics, TLS/ThreadStore, handles, module init, type manager, host caches |

**Recommended R3B2 (narrow):**
1. Add a per-task arena descriptor (base, pages) to the adapter.
2. Map a 64 KiB task-owned data range.
3. Have the kernel hand its base and capacity to a minimal managed fixture that allocates a few objects, using a separate small NativeAOT test image, not Notes.
4. Still run with the kernel root active. Prove the fixture's allocations land inside the task's frames, then destroy and recreate the task and prove a fresh arena.
5. Treat as an explicit gate, not an assumption: whether the runtime's global state can be re-initialized.

Notes should move only after:
- a protected entry path exists (task CR3, CPL3, syscall return) with hardware-fault evidence; and
- a runtime re-initialization contract has been proven.

## L. Files and Git

Implementation (`92fc8bc5`):
- `kernel/core/include/kernel/dotnet_task_memory.h`: budget API, two appended statuses, `TaskLifecycleReport`, `run_task_lifecycle_fixture`.
- `kernel/core/dotnet_task_memory.cpp`: budget, `frames_needed`, usage, lifecycle fixture.
- `kernel/core/dotnet_task_memory_platform.cpp`: runs the lifecycle fixture (4 cycles) and prints the R3B1 lines.
- `tests/dotnet_task_memory_test.cpp`: budget and lifecycle sections (D2, D3).
- `scripts/test-dotnet-task-memory.ps1`: three new mutants.
- `scripts/dotnet/r3b1-guest-evaluate.py`: M1–M13 evaluator.

Evidence (not committed, under `out\`):
- `recovery3-r3b1/{baseline,hosted-1,hosted-final,regression}`
- `c188-external-app-identity\recovery3-r3b1-port-20261224T032131Z`
- `…\recovery3-r3b1-production-20261224T032658Z`
- `…\recovery3-r3b1-guest-port-20261224T033000Z`: ESP, manifest, guard, preflight/post census, serial, QMP transcript, desktop capture, summary, evaluation

Git:
- Starting HEAD: `db96df24`.
- Implementation: `92fc8bc5`.
- This report is committed on top.
- The v1.1 repository and the E: checkout were not modified.
- Nothing was pushed.
