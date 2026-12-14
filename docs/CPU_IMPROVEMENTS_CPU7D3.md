# CPU Improvements — CPU7D3 Native ELF Runtime Stack Protection and Task-Stack Lifecycle Safety

- Date: 2026-12-13 (Pacific)
- Branch: `CPU_IMPROVEMENTS`
- Workspace: `D:\dev\guideXOSServer_CPU_IMPROVEMENTS` (canonical). The E: recovery checkout `E:\dev\guideXOSServer_CPU_IMPROVEMENTS` was not modified.
- Implementation commit: `ba67d175` (CPU7D3: guarded Native ELF runtime stack slot and RFLAGS-preserving recovery)
- Evidence: `E:\CodexArtifacts\CPU7D3-20261213`. CPU7D2 evidence under `E:\CodexArtifacts\CPU7D2-20261211` is retained unchanged (§15).
- Result: **Outcome A — NATIVE_ELF_STACK_GUARD_QUALIFIED**, within the limits in §16.

**Summary of the change:**
- **Before:** the Native ELF runtime stack was a 128 KiB `new uint8_t[]` block from the kernel heap.
  - It had no guard.
  - Its frames could share pages with heap headers.
- **Now:** the stack is a dedicated, page-aligned BSS slot of 16 KiB guard plus 128 KiB usable stack.
  - The CPU7D1 transactional page editor makes the guard non-present for each launch and restores it after the app exits.
  - A lease state machine enforces the slot's ownership.
- **Guard hits:** a hit on the guard is classified from CR2 and always ends in a kernel fail-stop. This holds both for a direct `#PF` and for `#PF → #DF` on IST3. It is never recovered.
- **Pre-existing defect fixed:** the Native ELF fault-recovery continuation returned with interrupts disabled (IF=0), which hung the PIT heartbeat after any recovered application fault (§8).

**Evidence:**
- **Hosted:** 108 new checks with 37/37 behavioural mutations rejected, and every CPU1–CPU7D2 runner passes.
- **TCG:** controlled guard faults produce exactly the expected host exceptions.
- **WHPX:** PacMan launches, plays, exits and relaunches on the guarded slot, and the CPL3, page-editor and integrated diagnostics still pass.

**Not claimed:** Native ELF applications still run in ring 0. The guard contains ordinary stack overflow and nothing else. It does not isolate privileged or unresponsive applications from the kernel (§16).

## 1. Starting Git state

- **D: checkout:** branch `CPU_IMPROVEMENTS` at `da9cad3d9b74c080e8062bf50bb0d3a85df4df16`, the CPU7D2 report commit (implementation `06a08391`).
  - The working tree was clean, the stash empty, and there were no local-only commits.
  - `origin/CPU_IMPROVEMENTS` was `da9cad3d` (read over HTTPS `ls-remote`; plain SSH `fetch` from the agent shell hangs).
- **E: recovery checkout:** at `0db53f2c`, untouched.
- **Protected artifacts:** 50 files, hashed before any guest work.
  - The CPU7D2 protected list (35) re-matched 35/35.
  - The other 15 are the CPU7D2 lane ISOs and kernels and the CPU7D2 `identities.json`.
  - All 50 were hashed again at the end (§15).
- **Tooling:** the CPU7D2 tools were copied into `tools\`, with source hashes in `PROVENANCE-cpu7d2-tools.sha256`, retargeted to the CPU7D3 directory, and given the guest-token prefix `gxos-cpu7d3-`.

## 2. Current Native ELF and CPL3 stack ownership

Audit of every stack the kernel enters (BSP only):

| # | Stack | Owner / allocation | Guard before CPU7D3 | After CPU7D3 |
|---|-------|--------------------|---------------------|--------------|
| 1 | Native ELF runtime stack (128 KiB) | `run_package`, `new uint8_t[]` from the kernel heap | none; heap headers could share its pages | dedicated BSS slot with a 16 KiB editor-installed guard for each launch |
| 2 | Native ELF fault-recovery continuation | runs on the boot/desktop stack (recovery RSP ≈ `0x22B90860`) | CPU7D2 boot-stack guard | unchanged; release refuses a recovery RSP inside the slot |
| 3 | Boot/desktop stack | BSS | CPU7D2 | unchanged |
| 4 | CPU7C2 interrupt stacks (exception, nested-fatal, IST1–IST4) | BSS block | CPU7D2 separators | unchanged (fixed layout not modified) |
| 5 | TSS.RSP0 user-entry stack | BSS | CPU7D2 | unchanged |
| 6 | Protected-task lifecycle stack | BSS | CPU7D2 | unchanged |
| 7 | CPL3 user stack | one frame-owner frame mapped at `0x7F8000000000` | unmapped page below it, validated as `MappingNotFound` | unchanged |
| 8 | `arch_thread_create` / `create_init_process` stacks | no amd64 production caller (dormant) | n/a | unchanged; no reaping path invented |

**Protected-task (CPL3) lifecycle:**
- The CPL3 path creates, enters, traps (`int 0x80`), exits and reaps a task three times.
- The kernel stack of each trap is the guarded RSP0 stack.
- Task roots copy all 512 PML4 entries, so every task shares the kernel PDPT, PD and PT. The runtime-stack guard holes are therefore visible, and identical, under any task root.
- CPU7D3 does not add a fault-reaping path. The three-cycle diagnostic is kept as a regression gate (§13).

## 3. Allocation design and justification

**Why the heap was rejected:** `g_kernelHeap` is a first-fit free list with 32-byte inline headers.
- A guard carved from `new[]` could share frames with heap metadata.
- A later split could write a header into a hole.

**Why the frame owner was rejected:** the task arena lies outside the kernel virtual alias, which the CPU7D1 editor may edit; it does not cover that arena.

**The chosen design: a pre-reserved arena of one slot.** Exclusivity and sequential reuse are proven, as the specification requires.
- **Single runtime:** `native_elf::launch` refuses to start while `s_launchInProgress` is set, and `run_package` is the only caller of `gxos_native_call_on_stack`. One slot reused in sequence is therefore enough.
- **Layout:** `native_elf_call.asm`, `section .bss align=4096`:
  - `gxos_native_runtime_stack_guard` — 16,384 bytes;
  - `gxos_native_runtime_stack_bottom` — 131,072 bytes;
  - `gxos_native_runtime_stack_top`.
- **Requirements met:**
  - usable size 128 KiB (unchanged);
  - top is 16-byte aligned;
  - the entry RSP leaves the 32-byte MS x64 home space;
  - the guard is directly below the stack;
  - the frames belong to the kernel image, not to the heap.
- **Plan validation:** `build_plan` in the new freestanding header `amd64_native_elf_stack.h` checks the linked symbols at boot. It rejects:

  | Result | Rejected when |
  |--------|---------------|
  | `InvalidImage` | the image range is invalid |
  | `Misaligned` | the guard, stack or top is not page-aligned |
  | `AddressOverflow` | address arithmetic overflows |
  | `NotAdjacent` | the guard is not directly below the stack |
  | `WrongCapacity` | the usable size is not 128 KiB |
  | `OutsideBss` | the slot is not inside the image BSS |
  | `SharedAllocation` | the slot overlaps a foreign range |

  The 21 foreign ranges are the heap, the 10 CPU7D2 guards, the 9 fixed stacks, and the guard-page state itself.
- **If planning fails:** the kernel logs `runtime-stack=unguarded reason=…`. A launch then runs on the same slot in an explicit, logged `Unguarded` mode, made exclusive by a busy flag.
  - This mode exists only when no plan exists: either the CPU7D2 fixed guards are inactive, or the slot layout fails `build_plan`. It is logged at boot and again at every launch.
  - When the plan exists but `acquire` refuses, the launch is refused (`fallback=none`); it never silently falls back to an unguarded stack.
- **Why not change the fixed CPU7D2 layout:** the slot is a separate symbol group. The CPU7D2 emergency-stack layout is unchanged.

## 4. Physical/virtual ownership evidence

- **Boot record:** at boot the kernel logs `[CPU7D3] runtime-stack slot=reserved` with the guard, stack, guard frame, stack frame, entry RSP and `foreign=0x15`.
- **Stock lane on TCG:** guard `0x22BBD000..0x22BC1000`, stack `0x22BC1000..0x22BE1000`, guard frame `0x7BB25000`, stack frame `0x7BB29000`, entry RSP `0x22BE0FE0`.
- **Stock lane on WHPX:** guard frame `0x7BF26000`; the virtual addresses are the same.
- **Physical addresses come from the editor's own `query`:** the authorized region names exactly the 4 guard frames. The editor refuses any edit whose leaf does not map the expected frame.
- **Linked-image gate:** every lane's `kernel.elf` was checked (§10). In each lane:
  - the guard is 0x4000 bytes, the usable stack 0x20000, and both are page-aligned;
  - the slot lies above `__bss_start`;
  - the slot is disjoint from the heap.
- **Protected ranges:** the editor policy for the slot holds the 15 CPU7D2 ranges, the usable stack and the heap. An edit outside the four-page region is therefore refused.

## 5. Runtime guard layout

```
0x…BD000  guard page 0  ┐
0x…BE000  guard page 1  │ 16 KiB, ClearPresent while a lease is held
0x…BF000  guard page 2  │
0x…C0000  guard page 3  ┘
0x…C1000  usable stack bottom ┐
   …                          │ 128 KiB (32 pages), zeroed at acquire
0x…E1000  stack top           ┘ entry RSP = top - 32 (home space)
```

- **Why 16 KiB:** the guard must be larger than any single RSP descent, because the kernel builds with `-mno-stack-arg-probe`.
  - Kernel: largest descent 10,200 bytes; limit `kMaxStackStepBytes` 15,360.
  - PacMan ELF (`pacman.elf`, sha256 `eeb544bb…`): 157 static `sub $imm,%rsp`; the largest is 10,544 bytes, and only one is ≥ 4 KiB. There are no dynamic, `lea` or `and` descents and no `__chkstk`.
- **Coverage is the virtual alias only:** the identity alias of the guard frames stays mapped and writable, as with CPU7D2 (§16).

## 6. Mapping installation and restoration

All edits go through `page_editor::apply` with the slot's single authorized region (`MappingClass::RuntimeStackGuard`, `kAllowClearPresent`) and the CPU7D2 root and limits.

**acquire:**
1. Refuse in these cases, writing nothing:
   - the slot is `Unsafe`, unplanned or busy;
   - the owner is invalid;
   - the policy is unbound;
   - the stack base cannot be queried in the current CR3;
   - the usable pages are not intact.
2. Capture the leaves of the neighbours below and above the slot.
3. Apply `ClearPresent` to the 4 holes. If an edit is rejected, restore the applied holes newest-first; if a restore fails, the slot becomes `Unsafe`. An `Unsafe` result stops at once.
4. Post-verify three things: the holes are non-present, the 32 usable leaves are present and writable with the right frames, and the neighbours are unchanged. On any mismatch, restore everything and return `VerifyFailed`.
5. On success, bump the generation, record the owner, set the state to `GuardActive`, and zero the usable stack (so the peak can be measured).

**release:**
1. Refuse without changing anything in these cases:
   - stale or double release;
   - the current RSP is in the slot (`StackPointerInSlot`);
   - the recovery continuation RSP is in the slot (`LiveContinuation`);
   - the wrong address space.
2. Refuse to restore over an intervening modification: if the holes are not exactly as installed, the slot becomes `Unsafe`.
3. Restore all holes, then verify the usable pages, the neighbours and the original entries.

**Kernel policy:**
- `Unsafe` from either operation calls `fail_stop` (`runtime-stack-acquire-unsafe` / `runtime-stack-release-unsafe`).
- A refused release ends the launch with `lifecycle FAIL runtime-stack-release-refused`.

**Hole leaves in guest evidence:** `…202` while active (present bit clear, provenance marker set), `…003` after restore.

## 7. Stack lifecycle state machine

**Slot states:** `Unallocated → Reserved → GuardActive → InUse → Reserved`, plus the terminal `Unsafe`. **Lease states:** `None → GuardActive → InUse → Released`.

| Operation | Allowed from | Result |
|-----------|--------------|--------|
| `plan_slot` | Unallocated | Reserved (or stays Unallocated with a reason) |
| `acquire` | Reserved | GuardActive, generation+1; Busy if held; Unsafe is sticky |
| `enter` | GuardActive with a matching lease | InUse, returns the top; StaleLease / NotActive otherwise |
| `release` | GuardActive / InUse with a matching lease | Reserved; DoubleRelease / StaleLease / StackPointerInSlot / LiveContinuation refused |
| any | Unsafe | refused; the kernel fail-stops |

**`run_package` order:**
1. acquire;
2. final security verification (on reject, release);
3. `enter`, refusing the launch unless top == stack + 128 KiB;
4. call the app;
5. clear `s_activeRuntime`;
6. release while the recovery RSP is still recorded, so release can prove it is outside the slot;
7. clear recovery;
8. free the image.

## 8. Exception recovery and fail-stop contract

- **Guard hits are never recovered.**
  - In `gxos_native_exception_dispatch`, `report_if_guard_hit` runs for `#PF` before the IRQ gate and before the single `return kExceptionDispositionRecover;`. The hosted gate checks this source order.
  - On a slot hit it prints `[CPU7D3] runtime-stack-guard-hit … policy=halt-no-recovery` and `[NATIVE-ELF-FAULT] guard-hit … containment=kernel-fail-stop recovery=refused`, then halts.
- **Overflow by push:** the `#PF` frame cannot be pushed onto the exhausted stack, so the CPU raises `#DF` on IST3.
  - The CPU7C2 `#DF` path classifies CR2 (`via=double-fault`).
  - `interrupt_stacks::stack_of` now names the interrupted stack `native-elf-runtime`.
- **Ordinary faults are unchanged.** Recovery covers exactly the CPU7C1 set and has not been broadened.
- **Pre-existing defect, found and fixed:** the recovery continuation is reached from an interrupt gate (so IF=0) by a jump, with no `iretq`.
  - Before CPU7D3, any recovered application fault returned to the desktop with interrupts disabled. The first development guest showed no IRQ0 after `v=06` and the PIT heartbeat stopped.
  - CPU7B3 never exposed this because it uses its own `#GP` fixup, so the Native ELF recovery path had not been guest-qualified before.
  - **Fix:** the trampoline saves RFLAGS (`pushfq`) before recording the recovery RSP, and `.fault_return` restores it (`popfq`). The normal return discards it.
  - **Alignment:** the 32-byte home space is reserved before the recovery-setup call (`sub rsp,32`, since nine pushes leave RSP at 0 mod 16).
  - **Verification:** the lifecycle diagnostic asserts that IF and DF are identical before and after both normal and recovered calls.

## 9. Hosted tests and mutation results

**New `tests/amd64_native_elf_stack_test.cpp`:**
- Run by `scripts/test-amd64-native-elf-stack.ps1` (g++ `-std=c++14 -O2 -Wall -Wextra -Werror`).
- Uses the production header and CPU7D1 editor over a tree built by the loader's `PageTables::Build`: a 128-page image at 0x100000, with the slot guard at page 22.
- **108 checks** in these groups:
  - plan and plan rejections (every `build_plan` result);
  - acquire, including Busy, owner 0, unbound policy, wrong CR3 and pre-damaged usable pages;
  - refusals that leave the table untouched;
  - editor rejection mid-install with rollback, and Unsafe on a failed rollback;
  - enter, including stale and not-active;
  - release, including double, stale, RSP in slot, live continuation and wrong CR3;
  - intervening modification → Unsafe, without restoring over it;
  - **64 acquire/enter/release cycles**, after which the page tables are byte-identical to the boot tree.

**Mutations:** **37/37** header mutations rejected by behaviour; a compile error does not count as a rejection.

**Source-order gate:** guard classification at offset 3085 precedes the IRQ gate (9913) and the single recover return (10506). `run_package` contains neither `new uint8_t[kRuntimeStackBytes]` nor `delete[] runtime.stack`.

**Full hosted regression:** `hosted\final`, on commit `ba67d175`.

| Runner | Result |
|--------|--------|
| boot-page-tables, bsp-apic-base-probe, bsp-apic, bsp-xapic-admission, context-switch, cpu-capabilities, per-cpu, processor-inventory, protected-task-contract, memory-foundation, pic-ack, native-elf-security-policy | PASS |
| exception-entry (CPU7C1) | PASS |
| kernel-page-editor (CPU7D1) | PASS, 34/34 mutations |
| kernel-guard-pages (CPU7D2) | PASS, 25/25 mutations |
| native-elf-stack (CPU7D3) | PASS, 108 checks, 37/37 mutations |

All 16 runners exit 0. The same result was obtained on the pre-commit tree (`hosted\wip`).

## 10. Actual assembly and page-table evidence

The object and link gate (`test-amd64-native-elf-stack.ps1 -KernelObjectDirectory -KernelBinary [-ExpectDiagnostic]`) and the CPU7D2 stack-frame gate (`Check-amd64-stack-frames.ps1`) ran on all 9 lanes. **All 18 gates pass** (`gates.log`).

**What the gates checked in every lane:**
- `native_elf_call.o`: two `sub $0x20,%rsp`, one `pushfq`, one `popfq`, and all three slot symbols.
- `native_elf_baremetal.o`: exactly one acquire, enter and release call.
- `interrupt_stacks.o`: one `runtime_stack_owns`.
- The diagnostic object and `main` call are present only in the `rs-*` lanes.
- Linked slot: guard 0x4000, usable 0x20000, page-aligned, inside BSS.
- Stack frames: 2,016 RSP descents, 26 over 4 KiB, maximum 10,200, no dynamic descents.

**Page-table evidence from the guest (TCG rs-lifecycle):**
- Each acquire logs `holes=0x4 hole-leaf=0x…7BB25202 cr3=0x7E5AA000 verify=holes,usable,neighbours`.
- Each release logs `holes-restored=0x4 leaf=0x7BB25003`.
- The same pattern appears on WHPX (`0x7BF26202` → `0x7BF26003`).

## 11. TCG controlled-guard qualification

Default-off lanes: `RUNTIME_STACK_DIAGNOSTIC=1/2/3`. Every TCG run uses `-d int,guest_errors,cpu_reset`.

**tcg2-rs-lifecycle (mode 1)** prints `runtime-stack-lifecycle=passed cycles=0x4 recovered-faults=0x1 peak-bytes=0x18028 reuse=sequential`.
- **Cycles:**
  1. normal;
  2. normal;
  3. an ordinary `#UD`, recovered with `GX_ERROR_FAILED` (`0xFFFFFFFC`) and vector 6;
  4. normal.
- **In every cycle:**
  - the entry RSP equals the expected `top-0x28` (8 mod 16);
  - the recovery RSP (`0x22B90860`) is outside the slot;
  - `if-before=1 if-after=1`;
  - a stale copy of the lease is refused for both release and enter.
- **Exceptions and PIT:** exactly one host `v=06`, no `#PF` or `#DF`, and the PIT heartbeat continued to `0x4B0`.

**tcg3-rs-overflow (mode 2)** is a push loop on the slot with recovery armed:
- **Host:** `v=0e e=0002 SP=0x22bc1000 CR2=0x22bc0ff8`, then `check_exception 0xe→0xe`, then `v=08`.
- **Guest:** `[CPU-FATAL] #DF … interrupted-stack=native-elf-runtime` and `[CPU7D3] runtime-stack-guard-hit via=double-fault … slot=in-use address=0x22BC0FF8`.
- **After the fault:** the emergency frame is on IST3, all six canaries are ok, and the kernel prints `halted=1`. There is no triple fault and no return to the caller.

**tcg4-rs-read (mode 3)** reads `guardBase+0x800` with recovery armed:
- **Host:** one `v=0e e=0000 CR2=0x22bbd800`, and no `#DF`.
- **Guest:** `runtime-stack-guard-hit via=page-fault`, then `[NATIVE-ELF-FAULT] guard-hit … recovery=refused`, then a halt.

**Regression lanes:**
- tcg1-stock;
- tcg5-guard-overflow (CPU7D2 `#PF→#DF`);
- tcg6-cpu7b3-gp (`x2apic-reserved-msr-gp=delivered vector=13`);
- tcg7-integrated-diag (CPU7C1 selftest, CPU7C3 PIC ack and CPU7C2 nesting all passed; the PIC oracle shows **1,353 deliveries, 0 mismatches**);
- tcg8-page-editor-diag (`page-editor-diagnostic=passed`).

All matched their expected markers. Each TCG run shows the 10 firmware `CPU Reset` lines of the baseline.

## 12. WHPX gameplay and lifecycle qualification

All runs boot the WHPX acceptance mode with `-d guest_errors,cpu_reset`. **No runtime-stack fault was deliberately caused under WHPX, and no RDMSR `#GP` experiment was repeated.**

| Run | Lane | Evidence |
|-----|------|----------|
| whpx1-stock | stock | guards active, slot reserved; desktop, pointer and Start menu work; PacMan acquire gen 1 → 260 frames, 13 input events → `exit result=0x0` → release ok, holes restored → `lifecycle PASS` |
| whpx2-stock-relaunch | stock | two PacMan launches in one boot, generations 1 and 2, each released ok; `lifecycle PASS` ×2; desktop is clean after the second exit |
| whpx3-cpl3-control | cpl3 | CPL3 three cycles passed (§13); PacMan `lifecycle PASS` |
| whpx4-page-editor-diag | page-editor-diag | `page-editor-diagnostic=passed first-failure=none`; PacMan `lifecycle PASS` |
| whpx5-integrated-diag | integrated-diag | CPU7C1, CPU7C3 and CPU7C2 diagnostics passed; PacMan `lifecycle PASS` |

- **Measured PacMan stack peak:** 0x1620 (5,664) bytes of the 128 KiB, the same in every launch.
- **PIT:** the heartbeat ran to `0x33F4` (`0x40D8` in the relaunch run) with no fatal or fault markers.
- **CPU Reset:** each WHPX run logs 4 lines, the WHPX baseline.
- **Screenshots:** converted to `png\` (33). They show the desktop, Start menu, PacMan before and after input, the second PacMan and the desktop after exit.

## 13. CPL3 regression results

`whpx3-cpl3-control` reports three cycles:
- each cycle is `entry` (CS 0x23, SS 0x1B, RSP `0x7F8000003FF0`), then a `trap origin=CPL3 vector=0x80 kernel-stack=verified CR3=restored`, then `exit … result=0x2A cleanup=verified state=reaped`;
- the run ends with `[CPL3] status=passed cycles=3`.

The protected-task-contract hosted runner passes. The CPU7D2 guards on RSP0 and the lifecycle stack are installed in this lane, as the boot `[CPU7D2] guard name=task-lifecycle-stack … leaf=…202` line shows.

## 14. QAC classifier and watchdog disposition

- **Watchdog self-test:** `RESULT=PASS`. The watchdog withdrew its own-token client and left the decoy running.
- **Every guest (16 in total: 13 formal and 3 development):**
  - admitted only when QAC reported 0 QEMU processes and 0 sessions;
  - given a unique `gxos-cpu7d3-…` token and an independent hard deadline;
  - shut down by QMP `quit` (`{"return": {}}`);
  - left 0 owned processes; no forced termination and no QMP error;
  - ISO hash unchanged after the run.
- **No other workstream's guest was touched.**
- **Formal classifier:** `Get-QacS22R10GuestResult` (empty lines filtered) returned **`INCOMPLETE`** for all five WHPX runs: "No existing PacMan gameplay PASS/FAIL marker was observed." See `qac\classifier-results.txt`.
  - This is the same honest result as CPU7D2. No `[PACMAN-SMOKE]` marker was added or fabricated.
  - The gameplay and lifecycle verdict rests on the kernel's own `lifecycle PASS` and runtime-stack lines and on the screenshots.

## 15. Build and artifact identities

All lanes were built from `ba67d175` in clean clones. The flags are probe/gp/inventory/cpl3/entry-selftest/stack-isolation/pic-ack/page-editor/guard-page/runtime-stack.

| Lane | Flags | Build | Kernel bytes | Kernel sha256 | ISO sha256 |
|------|-------|-------|--------------|---------------|------------|
| stock | 0/0/0/0/0/0/0/0/0/0 | 4c04c52e | 2,892,256 | `311005cbb311915a…` | `4f67e38dec57e26a…` |
| rs-lifecycle | …/0/1 | d5e89d32 | 2,897,472 | `053912720ed28541…` | `f1c58c4c53c9267a…` |
| rs-overflow | …/0/2 | aa43a601 | 2,893,304 | `718dbe090c277610…` | `bcc3c81446481c17…` |
| rs-read | …/0/3 | 3edcfd58 | 2,893,304 | `f6b7d9265ccd198b…` | `81f197b980cd08da…` |
| guard-overflow | …/1/0 | 25727213 | 2,881,656 | `938f4867cb132cf7…` | `673aa573a55a01cf…` |
| page-editor-diag | 0/0/0/0/0/0/0/1/0/0 | 6b800e40 | 2,931,952 | `2ec1db31cfb4881…` | `5e1502fdb7759de3…` |
| integrated-diag | 0/0/0/0/1/1/1/0/0/0 | d0cafa9f | 2,920,200 | `46c807f7aa2f44e4…` | `2b1efc0e1b8d9f53…` |
| cpu7b3-gp | 1/1/0/0/0/0/0/0/0/0 | 1fcb8736 | 2,909,200 | `a10e062329537fdf…` | `e6602be69a4e99a8…` |
| cpl3 | 1/0/1/1/0/0/0/0/0/0 | ef639310 | 2,932,152 | `fee8e2ef725122f9…` | `31a02ed8d95bca50…` |

- **Full hashes:** `identities.json`.
- **Artifacts:** every ISO is 90,245,120 bytes and every lane clone is clean.
- **PacMan package ELF:** sha256 `eeb544bbb2e2574eeaed7bb7f0bad61ea24f6945231b7757223a225b30b8e1cc`.
- **Protected artifacts:** `protected-before.json` and `protected-after.json` each hold 50 hashes, with 35/35 matching the CPU7D2 record; the two lists are identical.

## 16. Remaining safety limitations

- **Not isolation:** Native ELF applications still run in ring 0 with full kernel access.
  - The guard turns ordinary stack overflow into a deterministic fail-stop instead of silent corruption of adjacent kernel memory.
  - It does not protect against wild writes, deliberate privileged operations or an application that never returns. An unresponsive application still hangs the desktop.
- **Fail-stop, not survival:** a guard hit halts the kernel. Surviving a stack overflow would need ring-3 execution or a per-app address space.
- **Virtual alias only:** the identity alias of the guard and stack frames stays mapped and writable, as for CPU7D2. Closing it needs its own safety audit.
- **BSP only:** with one processor there is no shootdown; edits use a local `invlpg`.
- **WHPX is held to the non-faulting path:** guard faults were proven on TCG only.
- **Frame size of applications:**
  - The 16 KiB guard is sufficient for the shipped PacMan ELF (largest descent 10,544 bytes).
  - Application ELFs are not gated at package time. A future app with a frame of 16 KiB or more, or with `alloca`, could step over the guard.
- **One runtime at a time:** the slot assumes the existing single-runtime model. Concurrent Native ELF runtimes would need more slots.
- **Unguarded mode:** if the slot cannot be planned (CPU7D2 guards inactive, or a layout rejection), launches run unguarded on the same exclusive slot, with explicit log lines. This did not occur in any lane: every lane logged `slot=reserved`.

## 17. Recommended CPU7D4 scope

1. Add a package-time stack-frame gate for Native ELF applications, with the same rules as the kernel gate (no descent of 15,360 bytes or more, no dynamic descents). Reject packages that fail it.
2. Audit and close the identity-alias write path for the guard frames (CPU7D2 and CPU7D3) behind a separate safety review.
3. Add a watchdog or cooperative-yield contract for unresponsive Native ELF applications, as distinct from stack containment.
4. Plan the ring-3 Native ELF migration: a per-app address space with a CPL3 stack and guard, which would let a stack overflow be survived rather than fail-stopped.
5. Add a QAC-visible PacMan gameplay marker through the established acceptance process, so the formal classifier can return PASS.

## Outcome

**Outcome A — NATIVE_ELF_STACK_GUARD_QUALIFIED.**
- **Allocation:** the runtime stack comes from a proven-exclusive, page-aligned slot.
- **Guard handling:** its real non-present guard is installed, verified, entered and restored through the transactional editor for every launch.
- **Hosted:** tests and 37 mutations cover the state machine.
- **TCG:** shows normal lifecycle with recovery and IF preserved, `#PF → #DF` containment, and a classified direct `#PF` with recovery refused.
- **WHPX:** PacMan launch, gameplay, exit and relaunch pass, with the CPL3, CPU7D1, CPU7D2 and CPU7C regressions intact.

This outcome concerns stack-overflow containment only. It does **not** mean that ring-0 Native ELF code or unresponsive applications are isolated from the kernel.

## Repository result

See the commit log on `origin/CPU_IMPROVEMENTS`. The implementation is `ba67d175`, and this report is the following commit.
