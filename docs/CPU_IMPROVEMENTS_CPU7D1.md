# CPU Improvements — CPU7D1 AMD64 Kernel Page-Protection Foundation

- Date: 2026-12-05 (Pacific)
- Branch: CPU_IMPROVEMENTS
- Implementation commit: `61d69fa2` (CPU7D1: transactional AMD64 kernel page editor foundation)
- Result: **Outcome A — PAGE_PROTECTION_FOUNDATION_QUALIFIED**, within the ownership, alias, active-root and single-processor limits stated in §4, §6 and §14.

**What was built:**
- A freestanding, header-only transactional editor for exactly one existing 4 KiB leaf of the kernel boot page tables: `kernel/core/include/kernel/amd64_kernel_page_editor.h`.
  - It supports two access-removing operations, **ClearWritable** and **ClearPresent** (a marked "authorized hole").
  - **restore** returns the exact original leaf.
- A CPU4 walker extension, `check_kernel_leaf_range`, that accepts a non-present leaf only when it is explicitly listed, carries the hole marker and keeps its frame.
- An opt-in guest diagnostic (`PAGE_EDITOR_DIAGNOSTIC=1`) that exercises the editor on a diagnostic-owned BSS page and reports the alias inventory of the CPU7C2 stack block.

**Evidence:**
- **Hosted:** 424 checks with real `PageTables::Build` trees, plus 34/34 mutations rejected by behaviour. Every other hosted runner passes.
- **Emitted code:** the stock objects contain no diagnostic and no call site. The diagnostic object writes no CR register, issues no `wrmsr` and holds no LAPIC constant. The dormant `syscall.cpp` PIC path has zero external references.
- **Guests:** the diagnostic passed in both QEMU TCG (with host `-d int`) and QEMU/WHPX.
  - 13/13 rejections left the leaves unchanged.
  - The TLB refill after `invlpg` was observed through the Accessed bit, and the stale translation in the control with `invlpg` suppressed was observed.
  - Hole, intervening-modification and scoped-exit transactions all restored their leaves; the page contents and the page-table count were unchanged.
  - No exception vector was delivered.

**Stock compatibility:** the stock, integrated-diag, CPU7B3 and CPL3 kernels are **byte-identical** to CPU7C4's.

**Not covered:**
- No guard page exists in any production or diagnostic kernel.
- No fault was ever taken on an edited page.
- The identity alias of the stack block is still writable.
- LAPIC MMIO, PAT/MTRR, SMP and TLB shootdown are untouched.

## 1. Starting repository and artifact state

- **Repository:** `E:\dev\guideXOSServer_CPU_IMPROVEMENTS`, branch `CPU_IMPROVEMENTS`, the only worktree.
  - HEAD `a25f5c93ab90b65bed075bcb0eb560ec61947324` (CPU7C4) equalled the remote. This was verified with public HTTPS `git ls-remote`, because SSH `git fetch` still hangs on the key passphrase.
  - The worktree, index and stash were clean.
- **Reports read:** RECOVERY, CPU4, CPU7B1, CPU7C1, CPU7C2, CPU7C3 and CPU7C4.
- **Prior evidence:** the CPU7C4 evidence under `E:\CodexArtifacts\CPU7C4-20261204` was read in place.
  - Its protected list (19 artifacts) was re-hashed and matched 19/19.
  - With the five CPU7C4 lane ISOs, 24 artifacts are protected.
  - `protected-before.json` and `protected-after.json` are byte-identical.
- **CPU7D1 output:** `E:\CodexArtifacts\CPU7D1-20261205`.
- **Environment:** the same as CPU7C4: PowerShell 7, QEMU 11.0.0, MinGW GCC 15.2.0, NASM 2.16.03, Python 3.12.10, QAC 2.0.0 and OVMF code `33090cc0…b2a`. QAC was idle (0 QEMU processes, 0 sessions) before every guest.
- Nothing was reset, cleaned, rebased or force-pushed. No other workstream's process or guest was touched.

## 2. Current AMD64 paging architecture

- **Paging mode:**
  - 4-level paging: CR4.LA57=0.
  - CR0.WP=1, CR4.PGE=0, CR4.PCIDE=0, EFER.NXE=1.
  - The diagnostic read back `cr0=0x80010033 cr4=0x668 efer=0xD00` in both TCG and WHPX.
- **Boot tree:**
  - The loader (`guideXOSBootLoader/paging.cpp`) builds one tree from a bounded arena: `kMaxTablePages` = 1,024.
  - Observed use: 606 pages (TCG) and 605 pages (WHPX). The difference comes from the firmware memory map.
  - Every ancestor and leaf is `P|W` only: no U, NX, G, PCD/PWT or PAT.
  - No 2 MiB or 1 GiB leaves are used.
- **Kernel mapping:**
  - The kernel is linked at virtual `0x100000`, in the lower half.
  - The loader maps `[0x100000, 0x100000 + KernelPhysicalSize)` to `KernelPhysicalBase`.
  - It also identity-maps physical memory, so every kernel frame is reachable a second time at its physical address. This is the "identity alias" (§3).
- **Page tables are reached by identity mapping.** A table page therefore cannot sit inside the kernel's virtual span: its identity address would resolve to kernel image bytes. The editor's `table_at` refuses such addresses.
- **Task roots:** protected-task roots (`create_task_address_space`) copy all 512 kernel PML4 entries.
  - They therefore share every kernel PDPT, PD and PT page, so a leaf edit is seen by every task root.
  - A PML4-level change would not propagate. The editor never makes one.
- **MMIO window:** the gated virtio-GPU MMIO mapper (`mmio.cpp`, window `0xFFFFC00000000000`) is not compiled in stock and is unrelated.

## 3. Physical and virtual alias inventory

The diagnostic audits both aliases of the whole kernel image with the extended CPU4 walker. In each guest it checked 0x22AB3 pages: `virtual-alias=ok` and `identity-alias=ok`, with every frame equal to `KernelPhysicalBase + offset`.

It then reports each page of interest. The table below shows the WHPX pe-diag lane; TCG has identical relative layout and different frames.

| Page | Virtual | Virtual leaf | Identity leaf | Notes |
| --- | --- | --- | --- | --- |
| boot stack top page (`stack_top`−1) | `0x22B90000` | `P W A D` | `P W` | current RSP page during the diagnostic; no separator below the boot stack |
| separator-before-exception | `0x22B91000` | `P W` | `P W` | CPU7C2 separator, writable in both aliases |
| exception stack bottom | `0x22B92000` | `P W A D` | `P W` | IST0 |
| separator-before-nested-fatal | `0x22B96000` | `P W` | `P W` | |
| nested-fatal stack bottom | `0x22B97000` | `P W A D` | `P W` | |
| separator-before-irq | `0x22B99000` | `P W` | `P W` | |
| IRQ stack bottom | `0x22B9A000` | `P W A D` | `P W` | IST1 |
| separator-before-nmi | `0x22B9E000` | `P W` | `P W` | |
| NMI stack bottom | `0x22B9F000` | `P W A D` | `P W` | IST2 |
| separator-before-double-fault | `0x22BA1000` | `P W` | `P W` | |
| #DF stack bottom | `0x22BA2000` | `P W A D` | `P W` | IST3 |
| separator-before-machine-check | `0x22BA4000` | `P W` | `P W` | |
| #MC stack bottom | `0x22BA5000` | `P W A D` | `P W` | IST4 |
| separator-trailing | `0x22BA7000` | `P W` | `P W` | |
| above block (state words) | `0x22BA8000` | `P W` | `P W` | **same page** as the TSS.RSP0 stack bottom |
| TSS.RSP0 (user-entry) stack bottom | `0x22BA8000` | `P W` | `P W` | `gxos_amd64_user_entry_stack_bottom` is 16-byte aligned, not page-aligned (`+0x30`) |
| diagnostic test page | `0x357000` | `P W A D` | `P W` | the only authorized page |

**Findings that matter for guard pages:**

1. Every CPU7C2 separator is mapped present and writable in **both** aliases. A separator is a software canary, not a hardware guard.
2. The identity alias stays writable even while the virtual alias is read-only.
   - Shown in hosted tests and in the guest: `identity-alias write-through-identity=visible-through-read-only-virtual result=writable-bypass`.
   - A virtual-alias guard therefore catches only accesses made through the virtual alias. Kernel stack overflow uses the virtual alias, so it would be caught. A stray write through a physical pointer would not.
3. The boot stack (`stack_bottom..stack_top`, 16 KiB) sits directly below `separator-before-exception` and has no separator under its own bottom.
4. The TSS.RSP0 stack begins on the page that also holds the stack-block state words. That page cannot become a guard without a layout change.
5. Accessed/Dirty are set on the virtual leaves of used stacks and clear on the identity leaves. The identity alias is not used for stack traffic.

## 4. Page-table ownership contract

- **Owner.** The boot tree belongs to the loader until `kernel_main` takes CR3. From then on the kernel owns it, and **only** the editor modifies a kernel leaf after boot. No allocator, mapper or task code in stock writes to it. `create_task_address_space` copies PML4 entries into a fresh root and never writes the kernel tree.
- **Positive authorization.** A page may be edited only if it lies inside an `AuthorizedRegion` of the caller's `Policy`.
  - The region names the frame the page must map, its `MappingClass` and the operations it permits.
  - The current permission bits never grant anything.
  - Classes: `DiagnosticTestPage`, plus `InterruptStackSeparator`, which is reserved for CPU7D2 and unused.
- **Protected ranges** are refused even inside a region:
  - kernel code, rodata and data;
  - the CPU7C2 interrupt-stack block;
  - the RSP0 and lifecycle stacks;
  - the current RSP page ±32 KiB;
  - IDT, GDT and TSS (found with `sidt`, `sgdt` and `str`);
  - the diagnostic's own state.
- **Run-time refusals:** the page containing RSP and the page below it, and any page whose frame is a table on the walk.
- **No allocation.** The editor never allocates, splits or extends a table. A missing ancestor, a large page or a non-4-KiB target is rejected, so the CPU4 1,024-page budget cannot change: `tables=0x25E` before and after in TCG, `0x25D` in WHPX.
- **Only removal.** The derived leaf is the original with W cleared (and optionally A), or with P cleared and the software marker bit 9 set. U, W, G, PCD, PWT and PAT are never set, NX is never cleared and the frame is never changed. An internal invariant re-checks this before any write.
- **Leaves refused as targets:** U, G, PAT, PCD/PWT, software bits 9–11, high-ignored bits 52–62, a frame other than the expected one, and an already-edited leaf (read-only, or a marked hole).

## 5. Transactional mapping editor API and implementation

Namespace `kernel::memory::page_editor` (header only, freestanding, compiled unchanged by the hosted test):

```
Status query  (const Policy&, const Platform&, uint64_t va, LeafView&)
Status apply  (Transaction&, const Policy&, const Platform&, uint64_t va, Operation, bool accessedProbe = false)
Status restore(Transaction&, const Policy&, const Platform&)
class  ScopedEdit  // restores on scope exit; Platform::failStop if that is unsafe
```

- `Platform` supplies these callbacks: `mapTable`, `readCr0`/`readCr3`/`readCr4`, `readEfer`, `readStackPointer`, `writeEntry`, `invalidatePage`, `enterCritical`/`leaveCritical` and `failStop`. The kernel binds them to the identity map, arch CR/MSR reads, a volatile store, `invalidate_tlb_entry` (`invlpg`) and pushfq/cli/popfq.
- **`apply`, in order:**
  1. Argument checks, then the transaction state: `Busy` if a transaction is already applied, `Unsafe` is sticky.
  2. 4 KiB alignment, then canonical form.
  3. Authorization: region, protected-range overlap, permitted operation.
  4. Enter the critical section. Check the paging mode (PG, PAE, LMA, ¬LA57, ¬PCIDE, CR3 equal to `Policy.kernelRoot`) and, for ClearWritable, require CR0.WP. Refuse the stack page.
  5. Walk: ancestors present, supervisor, writable, not NX, not PCD/PWT, not large. Refuse a table frame equal to the target frame.
  6. Run the leaf policy, derive the new leaf, check the invariant and record the transaction: walk tables, index, original, applied, expected frame.
  7. Write, `invlpg`, read back. Only A may have changed in the readback.
  8. On a bad readback, write the original, `invlpg` and verify, returning `RolledBack`. If that also fails, return `Unsafe`.
- **`restore`:**
  1. Re-check the root and re-walk. The walk must reach the same four tables and the same index.
  2. Require the leaf to equal the applied value. For ClearWritable, the A bit may have been set by hardware (D may not, since the page is read-only).
  3. Anything else is `InterveningModification`, and nothing is written.
  4. Otherwise write the original, `invlpg` and verify, giving `Restored`, or `Unsafe`.
  5. A second restore returns `AlreadyRestored`.
- **Status vocabulary:** 25 named values with `status_name()`, including `NotAuthorized`, `Protected`, `FrameMismatch`, `AlreadyEdited`, `WriteProtectDisabled`, `RootMismatch` and `InterveningModification`.

## 6. Active-root and TLB invalidation rules

1. Edits are made only while `CR3 & frame == Policy.kernelRoot`. Otherwise the result is `RootMismatch` (hosted, and guest `reject case=root-mismatch`).
2. Task roots share the kernel's lower-level tables, so they observe the edit without a separate write (hosted `multi-root`: shared-PT propagation). A deep-copied root would not. The hosted test documents that limitation, and no such root exists today.
3. CR4.PCIDE must be 0 and kernel leaves must not be global. Every CR3 load then flushes the previous root's translations, and an `invlpg` on the edited address, issued while that root is active, invalidates the only cached copy.
4. Ordering: write → `invlpg` → read back, all inside one interrupts-disabled section. Hosted `tlb-ordering` checks this order on the platform event log.
5. **Single processor only.** A local `invlpg` is not a shootdown. Any SMP bring-up must add an IPI shootdown before the editor may be used with more than one online CPU (§15).
6. **Guest evidence:**
   - **TLB refill:** the test leaf was made read-only with A cleared. After `invlpg`, one read set A again (`accessed-before-read=0 accessed-after-read=1`), proving the CPU re-walked the edited leaf.
   - **Negative control:** with `invlpg` suppressed, A stayed 0 (`result=stale-translation-used`) in both TCG and WHPX. The CPU used the stale translation, which shows the invalidation is necessary and not incidental. The control is informational: the editor restores the leaf and issues the invalidation afterwards.

## 7. Rollback and failure behavior

| Situation | Behavior | Evidence |
| --- | --- | --- |
| Any validation failure | Nothing written, nothing invalidated, transaction `Idle` | hosted groups 1–6; 13 guest rejections, `leaves=unchanged` |
| Write not visible on readback (dropped / wrong) | original rewritten, `invlpg`, verified → `RolledBack` | hosted `rollback` (DropFirst, WrongFirst) |
| Rollback itself fails | `Unsafe`, sticky; every later call refused | hosted `fail-closed` (AlwaysWrong, DropAll) |
| Leaf modified between apply and restore | `InterveningModification`, nothing written, modified leaf kept | hosted `intervening`; guest `tx-intervening ... leaf-kept=...662 restore-after-undo=restored` |
| Scope exit while applied | `ScopedEdit` restores | hosted `scoped`; guest `scoped-edit leaf-after-scope=...063` |
| Scope exit when restore is impossible | `Platform::failStop` (kernel: `[CPU7D1] FATAL page-editor fail-stop`, `cli; hlt`) | hosted `scoped` |
| Repeat apply on edited leaf | `AlreadyEdited` / `Busy` | hosted `repeat`; guest `second-apply=already-edited` |

## 8. CPU4 compatibility

- `check_boot_page_tables` (the CPU4 arena and capacity check) is unchanged.
- The new `check_kernel_leaf_range(root, virtualBase, pages, physicalBase, permittedHoles, holeCount, mapPhysical, ctx)` walks a range under the CPU4 rules:
  - ancestors must be present, supervisor, writable and not large;
  - a present leaf must be supervisor and writable, without PAT or the marker, and must map `physicalBase + offset`.
- A **non-present leaf is accepted only** if its address is in `permittedHoles`, it carries `kAuthorizedHoleMarker` (bit 9) and it keeps its frame. Otherwise the result is `UnexpectedHole` or `MalformedHole`.
- **Guest evidence:** with the test page holed, the audit returned `audit-permitted=ok holes=1`, `audit-unlisted=unexpected-hole at=0x357000`, `audit-kernel=ok kernel-holes=1` and `audit-identity=ok`.
- The CPU4 hosted runner still passes: 605 pages, aliases, self-map and failure cleanup.

## 9. Hosted regressions and mutation tests

**New:** `tests/amd64_kernel_page_editor_test.cpp`, driven by `scripts/test-amd64-kernel-page-editor.ps1`.

- **Fixture:** a real `PageTables::Build` tree in a 256-page host arena, with the kernel at `0x100000` over 32 pages and fake frames from `0x594CE000`.
- **Platform:** a recording platform with write-fault injection and an independent oracle walker.
- **19 groups, 424 checks, 0 failures:** lookup, alignment/canonical, ancestors, ownership, leaf policy, monotonic, commit, TLB ordering, rollback, fail-closed, intervening (including a dirty-on-clean case), repeat, active root, multi-root, alias, budget, CPU4 leaf audit, platform policy, scoped.
- **34 mutations, 34 rejected, each by a failing check rather than a compile error.** They cover the editor and the CPU4 header: a dropped `invlpg`, a missing root check, an accepted dirty restore, ignored hole markers, skipped protected ranges and similar.
- **Emitted-code checks**, run against the lane objects (`hosted\page-editor-*-objects.log`):
  - Stock: the diagnostic object is absent and `main.o` has no reference to it.
  - Diagnostic lane: the object calls `invalidate_tlb_entry`, whose body in `arch.o` contains `invlpg`; `cli` is present; `cr-writes=0`, `wrmsr=0`, `lapic-constant=0`.
  - Both lanes: the four dormant `kernel::arch::amd64::syscall::{init, init_interrupts, ack_irq, handle_interrupt}` symbols are defined in `syscall.o`, as confirmed with `nm`, and referenced by **no other object**.

**All runners** (`hosted\hosted-summary.json`) exit 0:

| Runner | Result |
| --- | --- |
| boot-page-tables | PASS (605 pages, aliases, failure cleanup) |
| bsp-apic, bsp-apic-base-probe, bsp-xapic-admission | 6/6/6 groups |
| context-switch, memory-foundation, protected-task-contract, per-cpu (7/7) | PASS |
| cpu-capabilities (8), processor-inventory (10) | PASS |
| exception-entry (CPU7C1, with its mutations) | PASS |
| pic-ack (CPU7C3, with its mutations and integration group) | PASS |
| kernel-page-editor | 424/0, mutations 34/34 |
| native-elf-security-policy | PASS, failures=0, nativeEntryCalls=4 |

## 10. Diagnostic guest results

The diagnostic runs after PIT/IRQ0 registration and before the CPL3 diagnostic. It edits only its own 4 KiB BSS page (`s_testPages`, the middle of three; the two neighbours are checked as unchanged). It never reads or writes the page while it is non-present.

| Check | TCG (`tcg1`, `-d int`) | WHPX (`whpx3`, acceptance input) |
| --- | --- | --- |
| Paging mode | WP=1 PGE=0 PCIDE=0 NXE=1, 4-level | same |
| Boot tables before / after | 0x25E / 0x25E | 0x25D / 0x25D |
| Alias audits (0x22AB3 pages each) | ok / ok | ok / ok |
| Rejections | 13/13 expected status, leaves unchanged | 13/13 |
| Read-only apply → restore | committed `…063→…041`, restored `…063`, again `already-restored` | same |
| TLB refill after `invlpg` | A 0→1 observed | observed |
| Control without `invlpg` | stale translation used | stale translation used |
| Identity alias | writable bypass (documented) | same |
| Hole apply → restore | `…262` (P=0, marker), audits as §8, contents intact | same |
| Intervening modification | refused, leaf kept, restored after undo | same |
| Scoped edit | restored on scope exit | same |
| Final | `leaves=original writes=10 invlpg=9`, **passed** | **passed** |
| Exceptions (vectors < 0x20) | **0** (host `-d int`) | 0 (QEMU log) |
| Boot after diagnostic | heartbeats to 0x4B0 | desktop, Start menu, PacMan, exit |

**The rejection cases:**
- unaligned and non-canonical addresses;
- the neighbour page;
- the identity alias of the test page;
- an unauthorized separator;
- the live exception stack;
- a separator inside the protected block;
- kernel text;
- the current stack;
- a frame mismatch;
- a disallowed operation and a disallowed probe;
- a root mismatch, using a mismatched policy root.

**WHPX gameplay:** in the pe-diag guest the `pacman-after-input` screenshot shows score 220 after input. Serial shows `exit result=0x00000000 … fault=none` and `lifecycle PASS window/resource cleanup complete`.

## 11. Stock and CPL3 compatibility

| Run | Lane | Result |
| --- | --- | --- |
| tcg4-stock | stock | heartbeats to 0x4B0, 0 exceptions, 10 CPU Reset lines (same as every CPU7C4 TCG run: firmware) |
| whpx1-stock | stock | desktop, Start menu, pointer, PacMan input, clean exit, `lifecycle PASS`; 133 heartbeats to 0x33F4 |
| whpx2-cpl3-control | cpl3 | `[CPL3] status=passed cycles=3`, CR3 restored, kernel stack verified; PacMan `lifecycle PASS` |
| tcg2-integrated-diag | integrated-diag | CPU7C1 `#BP` resumed and `#GP` delivered, self-test passed; CPU7C2 IRQ/exception nesting passed; CPU7C3 spurious IRQ7/15 and genuine IRQ7 (LPT1) and IRQ15 (IDE secondary) passed. PIC oracle: 1,337 deliveries, 0 mismatches, 0 non-specific EOIs. Host exceptions: exactly the 3 expected (2×#BP, 1×#GP) |
| whpx4-integrated-diag | integrated-diag | same CPU7C markers; `gp-entry=not-delivered rdmsr-returned=1` (the known WHPX limit; no new RDMSR #GP experiment was attempted); PacMan exit clean |
| tcg3-cpu7b3-gp | cpu7b3-gp | CPU7B3 x2APIC reserved-MSR #GP delivered and recovered; exactly 1 host #GP |

**Formal classifier:** `Get-QacS22R10GuestResult -ObservedSerialLines` was run on the non-empty serial lines (`qac\classifier-results.txt`). It returned **`INCOMPLETE`** for all four WHPX runs: "No existing PacMan gameplay PASS/FAIL marker was observed." No marker was added or simulated. The gameplay evidence is the screenshots plus the serial lifecycle lines, kept separate from the classifier.

## 12. Kernel and ISO identities

Each lane was built in a fresh full clone at `61d69fa2`, clean after provisioning Mbed TLS, with `create-release-iso.ps1 -ReleaseProfile ServerV03PacManOnly -RequireCleanWorktree`. The flag order below is probe/gp/inventory/cpl3/entry/stack/picack/page-editor.

| Lane | Flags | Kernel SHA-256 | Kernel bytes | ISO SHA-256 | vs CPU7C4 |
| --- | --- | --- | --- | --- | --- |
| stock | 0/0/0/0/0/0/0/0 | `291d2af2bd2bb8a1797bc44616b81b486ae2fe7d643ec3bb8610bd09a9aab046` | 2,855,680 | `4bfa2818…83fb` | **identical** |
| page-editor-diag | 0/0/0/0/0/0/0/1 | `13b069d9eabd40bd08a973a1859b38ad649428a6411393e0cee20852899d0913` | 2,900,816 | `5735960c…640f` | new |
| integrated-diag | 0/0/0/0/1/1/1/0 | `73ac9935022eda489e1a18cc2c307b303cd10b489115eee0b5644d727aadf359` | 2,883,616 | `bc7699c2…413c` | **identical** |
| cpu7b3-gp | 1/1/0/0/0/0/0/0 | `9d7c95101a0d9044d6f3c3625f6bc21e32f8946a2a64c00cf2c83c79cb986021` | 2,872,640 | `88cfccdb…7d16` | **identical** |
| cpl3 | 1/0/1/1/0/0/0/0 | `604bba85df01fd3ad067e5334141e5cb9bed930648ba7a696399a931d658e7b2` | 2,895,584 | `64a90979…32e3d8` | **identical** |

- The ISOs carry per-build identifiers, so ISO hashes differ from CPU7C4's even where the kernels match. The full hashes are in `identities.json`.
- The stock kernel matches CPU7C4 byte for byte. The CPU7D1 header and Makefile changes produce no code unless `PAGE_EDITOR_DIAGNOSTIC=1`, and the diagnostic source is filtered out of every other build.

## 13. QAC watchdog and teardown results

- **Watchdog self-test (no guest):** the watchdog for token A withdrew exactly its own dummy QAC client after the grace period and left decoy B running. Result: `RESULT=PASS` (`watchdog-selftest.log`).
- **The eight guests:**
  - Each used a unique `gxos-cpu7d1-<run>-<12 hex>` token, a detached Windows PowerShell 5.1 watchdog started through WMI with a hard deadline, a read-only ISO and OVMF, no network and no writable disk.
  - All eight matched their stop pattern.
  - QMP `quit` returned `{"return": {}}`, with no forced termination and no QMP error.
  - Each watchdog logged "guest exited before deadline". Owned QEMU processes after each run: 0.
  - QAC after each run: 0 QEMU processes, 0 managed sessions.
  - The ISO and OVMF hashes were unchanged in every run.
- **Protected artifacts:** 24 hashed before and after testing, identical.

## 14. Guard-page implementation prerequisites (CPU7D2)

The editor removes the mechanical risk: a single verified leaf edit with rollback, a CPU4 walk that accepts the hole, and an exact restore. These items remain before a production guard page:

1. **Authorize separators.** Populate `InterruptStackSeparator` regions from `gxos_amd64_interrupt_stacks_begin/_end` and the CPU7C2 layout constants: 7 separators, each with its own expected frame. Remove the separators (not the stacks) from the protected ranges only for those exact pages.
2. **Apply holes after the IDT/TSS are live and before interrupts are enabled.** Keep them for the life of the kernel, using raw `apply` rather than `ScopedEdit`. Re-audit with `check_kernel_leaf_range(permittedHoles = separators)` at the end of boot and on every later CPU4 audit.
3. **Identity alias.** Decide whether to close it. Either the loader's identity range excludes the stack-block frames, or the identity leaves of those frames are made non-present as well; that would need a second authorized class and an identity-alias region. Until then the guard catches overflow through the virtual alias only. That covers stack overflow, which is the purpose.
4. **Boot stack.** Add a page-aligned separator below `stack_bottom` in `boot.asm`, or move the boot stack into the block, so that a boot-stack overflow hits a hole instead of the trailing data below it.
5. **TSS.RSP0 stack.** Page-align `gxos_amd64_user_entry_stack_bottom` and the lifecycle stack, and give each a dedicated separator page. Today RSP0's bottom shares a page with the block's state words.
6. **Page-fault path.**
   - #PF runs on IST0. An overflow of the exception stack itself faults into its own separator, escalates to #DF and lands on IST3.
   - The #PF handler must classify "address within a guard page" and fail-stop with a dedicated marker, never resume.
   - #DF on IST3 must print and halt without touching the faulting stack.
7. **Genuine #DF qualification.** Add an opt-in, TCG-only controlled-overflow lane: recurse on a diagnostic stack placed directly above an authorized hole. Under host `-d int` it must show `v=0e` followed by `v=08` on the IST3 stack and the fail-stop marker. This is the first real #DF delivery; CPU7D1 deliberately did not attempt it. Hold WHPX to the non-faulting acceptance path unless the delivery is proven safe there.
8. **Budget and globals.** Keep PGE=0 and PCIDE=0, or extend the editor first: a global leaf needs a CR4.PGE toggle and PCIDE needs `invpcid`. The table budget is unaffected, because holes reuse existing PTs.

## 15. Remaining LAPIC mapping prerequisites

These are the CPU7B1 gates 3–6, as they stand after CPU7D1:

| Gate | State |
| --- | --- |
| Platform reservation of the LAPIC page | Not met. Needs a positive firmware/ACPI-derived reservation producer |
| Verified LAPIC MMIO mapping | **Foundation available**. The editor's rules (authorization, root, walk, verify, rollback) are reusable, but the editor intentionally cannot *create* mappings. A mapping editor needs a bounded table pool, and the CPU4 budget must account for it |
| Alias and permission correctness | **Partially met**. Alias inventory and audit exist. The LAPIC page must be mapped once, supervisor, NX, never identity-aliased writable-cached |
| Effective cacheability | Not met. PAT/MTRR are untouched; strong UC needs PCD/PWT, which the editor currently refuses, plus a PAT/MTRR producer |
| Safe rollback and teardown | **Met for leaf edits**. Needs extension to mapping creation and removal |
| TLB shootdown | Not met. The editor is valid only while one CPU is online |

LAPIC MMIO, IOAPIC routing, IPIs, SMP, preemption and the PIC/PIT ownership model are unchanged. The dormant `arch/amd64/syscall.cpp` PIC path was investigated and is unreachable: `amd64::syscall::init` has no caller, and the emitted-code gate proves zero external references. It does not conflict with CPU7C3's single EOI owner, so no source gate was added and stock stays byte-identical. If anything starts calling it, the new gate fails.

## 16. Exact next steps for CPU7D2

1. Add page-aligned guard separators below the boot stack and the RSP0 and lifecycle stacks (§14 items 4–5). Rebuild and confirm that only layout changes, with the CPU7C2 verifier updated.
2. Make the 7 CPU7C2 separators, plus the new ones, authorized `InterruptStackSeparator` holes at the end of early boot, through `page_editor::apply(ClearPresent)` on the kernel root. Re-audit them with `check_kernel_leaf_range` and print a single `[CPU7D2] guard-pages=active count=N` line.
3. Add #PF guard-page classification with a fail-stop marker, and #DF on IST3 fail-stop.
4. Add an opt-in TCG controlled-overflow lane that proves `#PF → #DF on IST3`, with host `-d int` and the QAC watchdog.
5. Decide on the identity alias of the stack block and document it: close it, or accept virtual-only coverage.
6. Re-run all hosted runners, the CPU7D1 mutations, stock and CPL3 WHPX acceptance, and the PIC oracle. In CPU7D2, stock *will* change (guards on by default); any departure from stock behavior other than the guard holes must be zero.

## Outcome

**Outcome A — PAGE_PROTECTION_FOUNDATION_QUALIFIED.**
- The bounded transactional 4 KiB editor is implemented and verified at four levels:
  - hosted: 424 checks and 34/34 mutations;
  - emitted code: stock is unaffected and the diagnostic contains no CR or MSR writes;
  - guest: TCG and WHPX both passed, with TLB refill and stale-translation evidence, 0 exceptions and every leaf restored;
  - regression: every CPU1–CPU7C4 runner, and byte-identical stock, integrated, CPU7B3 and CPL3 kernels.
- The ownership, restoration, alias (the identity alias stays writable), active-root (kernel root only; shared lower tables) and single-CPU TLB limitations are documented in §3, §4 and §6.
- Production stack guard pages and LAPIC MMIO remain disabled.
- The formal QAC classifier is honestly `INCOMPLETE`, because no PacMan marker exists. This does not affect the page-protection result, which rests on the diagnostic's own markers and the host-side evidence.

## Repository result

- `61d69fa2`: the page editor, the CPU4 leaf-range audit, the opt-in diagnostic, the hosted test and the runner.
- A follow-up commit adds this report.
- **Tooling and evidence:** `E:\CodexArtifacts\CPU7D1-20261205`:
  - `tools\`, `hosted\`, `guest\` and `qac\`;
  - `identities.json`, `protected-before.json`, `protected-after.json`, `watchdog-selftest.log`, `build-all.log`, `batch.log`.
- No force-push, rebase or merge to `main`.
