# DOTNET RECOVERY3-R3B3 — Arena Reference Inventory

Inventory only. No source was changed, nothing was rebuilt for the guest, and no guest was booted.

## Result

After the R3B2 fixture returns, the runtime holds **16** pointers into the task-owned arena, not 10. The R3B2 census missed 6, because they are in memory it never reads:
- **5** in a second managed heap that the GC reserves for itself;
- **1** in the GC handle table.

**The second heap matters more than the count.** This runtime does not keep all managed objects in the task arena. At startup it puts 50 objects, one per class with reference-type statics, in the GC's own pinned heap. That memory comes from the kernel's virtual-memory service; no task owns it and no task budget covers it. The arena and that heap point at each other, so neither can be freed alone.

R3B2's refusal to reclaim was right. Its report called the count of 10 a lower bound, which holds. It did not mention the second heap; this document adds that.

## How it was measured

- The accepted fixture image (`837E8894…B945`) ran on Windows in a scratch copy of the R3B2 test harness. All 14 of the harness's own checks still pass.
- The probe read **every committed, readable page of the process**, at every byte offset, at managed entry, before managed return, and after return.
- The image was run twice with the arena at two addresses. Every aligned pointer slot appeared in both runs. Three unaligned matches appeared in one run only, so they are chance.
- Every 64-bit word in the image that differed between runs was reviewed. None is a disguised arena pointer.

**Confidence.**
- *Measured in the guest:* the image and TLS counts (8 and 2), from the R3B2 boot.
- *Measured hosted only:* the 6 extra pointers. The guest ran the same image and reached the same two arena cursors (`0x1EC0`, `0x1FF0`), so they are expected there, but nothing has read them there.
- *From source only:* items marked "source" below.

## A. Runtime holders (16)

Offsets are from the arena base.

| # | Holder | Points to | Purpose | Seen by R3B2 census |
| --- | --- | --- | --- | --- |
| 1 | TLS block `+0x30` | `+0x1FF0` | Allocation cursor | Yes |
| 2 | TLS block `+0x38` | `+0x10000` | Allocation limit | Yes |
| 3 | `g_guideXosManagedHeap` | `+0x0` | Arena base used by the allocator | Yes |
| 4–10 | `g_guideXosAllocationDiagnostics`: `heapBase`, `initialAllocationPointer`, `allocationPointerAfter`, `previousObject`, `lastObject`, `returnedObject`, `arrayData` | various | Diagnostics only | Yes |
| 11 | GC heap: `StartupCodeHelpers` statics | `+0x0` | Module list | **No** |
| 12 | GC heap: `CastCache` statics | `+0x1F0` | Cast cache | **No** |
| 13 | GC heap: `TypeCast` statics | `+0x250` | Cast cache | **No** |
| 14 | GC heap: `SyncTable` statics | `+0xE80` | Lock object | **No** |
| 15 | GC heap: `SyncTable` statics | `+0xEA8` | Sync table entries | **No** |
| 16 | GC handle table, one slot | `+0x20` | Roots the list of all static bases | **No** |

- All 16 slots exist **before managed user code starts**. The fixture only changes the values of the cursor and some diagnostics.
- The static-base objects are allocated by `StartupCodeHelpers.InitializeStatics` through `RhAllocateNewObject` with flag `0x40` (pinned heap), bypassing the arena allocator.
- The handle is attributed to `StartupCodeHelpers.InitializeModules`, the startup caller of `RhHandleAlloc`. That is inferred from the disassembly, not traced.

## B. What is in the arena

| Offset | Size | Object | Created by |
| --- | --- | --- | --- |
| `+0x0000` | 32 | `TypeManagerHandle[1]` | Startup |
| `+0x0020` | 40 | `Object[2]`, points to the next row | Startup |
| `+0x0048` | 424 | `Object[50]`, one pointer to each static base in the GC heap | Startup |
| `+0x01F0` | 96 | `Int32[18]` | Startup |
| `+0x0250` | 3120 | `Int32[774]` | Startup |
| `+0x0E80` | 40 | `System.Threading.Lock` | Startup |
| `+0x0EA8` | 4120 | `SyncTable.Entry[128]` | Startup |
| `+0x1EC0` | 280 | `Byte[256]` | Fixture |
| `+0x1FD8` | 24 | `TaskArenaNode` | Fixture |

Startup owns 7,872 bytes and the fixture 304. Only the fixture's two objects are task data; the rest is runtime state that happens to live in the task's memory.

## C. Kernel holders

These belong to known owners and can be cleared deliberately.

| Holder | Contents | Basis |
| --- | --- | --- |
| Task-memory slot, `slot->arena` | Kernel alias, task address, physical base | Measured |
| `g_taskArenaSession.arena` | Copy of the same | Measured |
| `g_taskArenaBinding.base` | Kernel alias | Source |
| Task A's record page | Base, array, array data and node addresses | Measured |
| Task A's page tables | 16 entries mapping the same frames | Source |

## D. Stacks, registers and worker

| Place | Finding |
| --- | --- |
| Boot stack | Stale copies remain below the return point. The hosted run found 18 stack words, some of them the harness's own. The code that wrote them has returned. The guest stack was not read |
| Registers | None can carry a runtime value across the return: callee-saved registers are restored and the rest are dead (calling convention, not a guest reading) |
| Fiber-local storage | No values set |
| TLS `+0x78` | A stale **stack** pointer. Not an arena pointer, but dangling |
| Finalizer worker | Created during startup. Its context holds no arena pointer |

**The worker is a hazard (source).**
- It is a real kernel thread, queued as runnable. It runs only if the current thread waits on something or exits. No serial line shows it running in the R3B2 boot.
- A thread switch does not change the GS base, and there is one TLS block. If the worker ran, it would use the **same allocation cursor and limit** as the main thread.
- The kernel cannot stop another native thread from outside. The one path that can, `terminate_process_threads`, removes every thread with the same owner. The worker inherits the launcher's owner, so that call would also hit the launcher.

## E. What must go together

No single piece can be freed alone. A discard has to cover:

| Resource | Hosted size | Released today? |
| --- | --- | --- |
| Finalizer worker thread | 1 thread, 8 KiB stack | No safe path |
| Runtime image | 288-page span | Only on launch failure (`releaseMappedPages`) |
| GC and runtime allocations | 51 calls over the run (3 GC reserves, 48 small blocks) | No bulk release; `g_vmSlots` lists the live ones |
| – including the GC heap, handle table and bookkeeping | within the above | as above |
| Events | 8 created | No bulk release |
| FLS index, thread-store attachment | 1 each | No path exercised |
| TLS block and GS base | 0x110 bytes | Never cleared |
| Kernel copies in section C | – | Not cleared while bound |
| Task arena and record page | 17 frames, plus 4 for tables | Yes, once unbound |

**The event table looks full.** It has 8 slots (`kMaxEventSlots`) and startup created 8 events in the hosted run. The probe did not record closes, so some may already be free. If none are, a second image would fail until the first one's events are released.

## F. Recommendation

**Discard the whole image; do not try to empty the runtime's pointers.** Holders 11–16 are live runtime state, and the runtime has no shutdown that would clear them. Clearing them by hand would leave a runtime that crashes on its next use.

Suggested order, hosted first:
1. Deal with the worker: either never start it in this profile, or give it a cooperative exit and join it. Everything else depends on this.
2. Track every resource in section E against one image instance.
3. Release in order: worker, FLS and thread store, TLS and GS base, events, VM regions, image pages, kernel copies, arena.
4. Extend the census to VM regions and handles, and require **zero** before unbinding.
5. Load a **fresh** image for task B and run the fixture again.

**Decision needed:** should the GC's own heap also belong to the task? Discard works either way. Without it, a task's managed memory is only partly covered by its budget.

## G. Not covered

- Notes and other full applications. They hold more statics and handles, so this list is a minimum for them.
- Finalizable, pinned and very large objects. The fixture creates none, and which heap they would use was not tested.
- A running GC. None ran here.
- Guest confirmation of holders 11–16. That needs a census change and a boot.

## Evidence

Untracked, in `out\dotnet\recovery3-r3b3-inventory\`: probe source, both run logs, raw hit lists, arena and TLS dumps, and the two analysis outputs.
