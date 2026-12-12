# CPU Improvements — CPU7D2 AMD64 Kernel Stack Guard Pages

- Date: 2026-12-11 (Pacific)
- Branch: CPU_IMPROVEMENTS
- Workspace: `D:\dev\guideXOSServer_CPU_IMPROVEMENTS` (primary from CPU7D2 on); `E:\dev\guideXOSServer_CPU_IMPROVEMENTS` is kept untouched as the recovery checkout.
- Implementation commit: `06a08391` (CPU7D2: AMD64 kernel stack guard pages)
- Result: **Outcome A — STACK_GUARD_PAGES_QUALIFIED**, within the virtual-alias, single-processor and WHPX non-faulting limits stated in §5, §11 and §12.

**What was built:**
- Every fixed kernel stack now has a 16 KiB (4-page) guard directly below it, and every guard is an authorized non-present hole in the kernel virtual alias. That is 10 guards and 40 hole pages, installed through the CPU7D1 transactional editor (`page_editor::apply(ClearPresent)`).
- Stacks covered:
  - the boot/desktop stack;
  - the six CPU7C2 interrupt stacks (exception, nested-fatal, IRQ/IST1, NMI/IST2, #DF/IST3, #MC/IST4), plus a trailing guard above the block;
  - the TSS.RSP0 user-entry stack;
  - the protected-task lifecycle stack.
- **Install timing and failure policy:** install runs once in `interrupts::init()`, after the GDT, TSS and IDT checks and before the first `sti`. It is all-or-nothing:
  - if the editor rejects an edit, every applied hole is restored and the boot continues with an explicit `guard-pages=inactive` line;
  - an `Unsafe` editor result, or a failed restore, fail-stops the kernel.
- **Fault classification:** a guard hit is classified from CR2 on two paths, and the kernel always halts; it never recovers or resumes. The paths are:
  - `#PF` in `gxos_native_exception_dispatch`, before any recovery decision;
  - `#DF` on IST3, in the CPU7C2 emergency path.
- **Opt-in TCG lanes:** two default-off TCG lanes prove the hardware paths.
  - `GUARD_PAGE_DIAGNOSTIC=1` overflows the lifecycle stack and shows **`#PF → #DF on IST3`**. This is the first genuine #DF delivery in the project.
  - `GUARD_PAGE_DIAGNOSTIC=2` reads the boot guard and shows a classified `#PF`.

**Evidence:**
- **Hosted:** 76 new checks over the production editor and a loader-built page-table tree, with 25/25 header mutations rejected by behaviour. Every CPU1–CPU7D1 hosted runner passes, including the CPU7D1 editor's 34/34 mutations.
- **Emitted code:** an objdump gate proves that no RSP descent in any lane can step over a guard (largest 10,200 bytes; limit 15,360; no dynamic descents).
- **Guests:** 10 runs.
  - The stock kernel installs the guards on both TCG and WHPX and audits both aliases.
  - Both guard-hit lanes produce exactly the expected host exceptions.
  - The stock, CPL3, page-editor and integrated WHPX acceptance runs reach the desktop, Start menu and PacMan with input, and PacMan exits cleanly. These runs take 0 exceptions.
  - The PIC oracle shows 1,337 deliveries and 0 mismatches.

**Not covered:**
- The physical identity alias of the guard frames stays mapped and writable (§5).
- Guards are installed on the bootstrap processor only.
- WHPX never takes a guard fault; it is held to the non-faulting path.
- LAPIC MMIO, PAT/MTRR, SMP and PIC/PIT ownership are untouched.

## 1. Starting repository and artifact state

- **D: workspace:** verified before any change.
  - It is on branch `CPU_IMPROVEMENTS` at `0db53f2c` (CPU7D1 documentation) after the owner's `git pull`, and is the only worktree.
  - Its tree `d85cc4ab` equals the E: recovery checkout. `git fsck` is clean, the stash is empty and `out/` is preserved.
  - E: was not modified.
- **Remote check:** SSH from the agent shell still cannot authenticate, so the remote state was taken from the owner's pull. It is verified again over public HTTPS at the end (§Repository result).
- **Reports read:** CPU7D1 (in particular §14 and §16, which define this milestone), CPU7C2 and CPU7C4.
- **Protected artifacts:** 35 in total, hashed before testing:
  - the CPU7D1 protected list (24), which re-matched 24/24;
  - the five CPU7D1 lane ISOs and the five CPU7D1 lane kernels;
  - the CPU7D1 `identities.json`.
- **Tooling:** the CPU7D1 tools were copied to `E:\CodexArtifacts\CPU7D2-20261211\tools`, with their source hashes in `PROVENANCE-cpu7d1-tools.sha256`, and retargeted there.

## 2. Guard layout and size

**Why 16 KiB, not 4 KiB:**
- The kernel is compiled with `-mno-stack-arg-probe`, so a large frame is allocated by a single `sub rsp` with no touch of the intervening pages.
- A one-page guard is therefore skipped by any function whose frame exceeds 4 KiB, and the stock kernel has 26 such frames, the largest 10,200 bytes. There are no `alloca` or VLA descents.
- The guard is 16 KiB (`kGuardPages = 4`). The new gate `scripts/check-amd64-stack-frames.ps1` scans every `sub $imm,%rsp`, `add $-imm,%rsp` and `lea -imm(%rsp)`, and every register-sized `sub %reg,%rsp`, in the linked kernel. It fails if:
  - any immediate descent reaches `kMaxStackStepBytes = 16384 − 1024 = 15,360`; the 1 KiB margin covers the pushes made before a frame is allocated;
  - any dynamic descent exists.

**The 10 guards:**
- All guards are page aligned, in `.bss`, and end exactly at the base of their stack. The trailing guard starts exactly at the #MC stack top.
- The linked layout is checked at plan time and again in the hosted test.
- Addresses below are from the stock guest (`tcg1-stock`):

| # | Guard | Virtual range | Class |
| --- | --- | --- | --- |
| 0 | boot-stack | `0x22B84000..0x22B88000` | KernelStackGuard |
| 1 | exception-stack | `0x22B8C000..0x22B90000` | InterruptStackSeparator |
| 2 | nested-fatal-stack | `0x22B94000..0x22B98000` | InterruptStackSeparator |
| 3 | irq-stack (IST1) | `0x22B9A000..0x22B9E000` | InterruptStackSeparator |
| 4 | nmi-stack (IST2) | `0x22BA2000..0x22BA6000` | InterruptStackSeparator |
| 5 | double-fault-stack (IST3) | `0x22BA8000..0x22BAC000` | InterruptStackSeparator |
| 6 | machine-check-stack (IST4) | `0x22BAE000..0x22BB2000` | InterruptStackSeparator |
| 7 | interrupt-block-trailing | `0x22BB4000..0x22BB8000` | InterruptStackSeparator |
| 8 | tss-rsp0-stack | `0x22BB9000..0x22BBD000` | KernelStackGuard |
| 9 | task-lifecycle-stack | `0x22BC1000..0x22BC5000` | KernelStackGuard |

**Source changes:**
- `boot.asm`: a page-aligned 16 KiB guard reserve below `stack_bottom`. The 16 KiB boot stack is unchanged.
- `exception_entry.asm`: the CPU7C2 separators grow from 4 KiB to 16 KiB (`kSeparatorBytes`).
- `protected_task.asm`: the RSP0 and lifecycle stacks are now page aligned, each with its own guard. This resolves CPU7D1 §14 item 5: RSP0's bottom no longer shares a page with the block's state words.
- **Size:** the stock kernel image grows by 21,488 bytes (2,855,680 → 2,877,168).
- **Page tables:** the loader's table budget is unchanged (`0x25E` pages), because holes reuse the existing PTs.

## 3. Install sequence

`kernel/core/include/kernel/amd64_kernel_guard_pages.h` (freestanding, hosted-testable) has three parts.

**`build_plan`:**
- Validates the image, alignment, BSS containment, exact stack adjacency, and the absence of any guard/guard or guard/stack overlap.
- Produces one authorized region per guard: `{base, 4 pages, kernelPhysical + (base − imageBase), class, ClearPresent only}`.
- Lists the 40 hole addresses.

**`install`:**
- Requires the policy to point at exactly the plan's regions, and all 40 transactions to be idle.
- Applies `ClearPresent` hole by hole.
- On `Unsafe` it stops at once, with no further writes.
- On any other rejection it restores in reverse order and reports `Unsafe` if any restore is not `Restored`.

**`verify_installed`:** re-walks every hole and checks:
- the state, address and operation;
- that the entry equals the applied entry;
- the leaf index and the page-table chain.

`kernel/core/amd64_kernel_guard_pages.cpp` (kernel side, called from `interrupts::init`) then does the following:
1. **Platform:** uses the CPU7D1 diagnostic's platform: identity table access, a volatile leaf write, a local `invlpg`, and a `pushfq/cli` critical section. Its fail-stop prints `[CPU7D2] FATAL guard-pages fail-stop`.
2. **Protected ranges:** protects 15 ranges that no hole may touch:
   - kernel code, rodata and data;
   - all nine stacks;
   - the live IDT, GDT and TSS (from `sidt`, `sgdt` and `str`);
   - the CPU7C2 exception state words;
   - the guard state itself.
3. **Audits:** after install, re-audits both kernel aliases with the CPU4 `check_kernel_leaf_range`:
   - the **virtual alias** must contain exactly the 40 listed, marked holes;
   - the **identity alias** must contain none.
   It then runs `verify_installed`. Any audit failure restores the holes.
4. **Report:** prints one line per guard, then:

```
[CPU7D2] guard-pages=active count=0xA pages=0x28 guard-bytes=0x4000 max-step-bytes=0x3C00 virtual-audit=ok
         virtual-holes=0x28 identity-audit=ok checked=0x22ACC boot-stack-peak-bytes=0x2A10
         identity-alias=mapped-writable cpus=bsp-only
```

**Boot-stack peak:** `boot-stack-peak-bytes` is the boot stack's high-water mark when the guards are installed. It is found from the lowest non-zero qword (the loader zeroes BSS). In the stock guests it is 10,768 bytes of the 16 KiB.

**Idempotence:** `interrupts::init()` is reachable twice on the non-graphics path; the second call is a no-op.

**Without UEFI BootInfo:** the image inputs are missing, so the kernel logs `guard-pages=inactive reason=no-uefi-bootinfo` and continues unguarded. This is explicit and never silent.

**CPU7D1 diagnostic:** its whole-image virtual audits now pass the production holes (plus its own test page) as permitted holes. Inventory reports `guard-holes=0x28` and fails if the count differs.

## 4. Fault classification and fail-stop

**`#PF` (IST0, normal path):**
- `gxos_native_exception_dispatch` checks vector 14 against the guard plan, using CR2 and the plan's static data only. It does this after the CPL3 block and before any interrupted-RSP recovery.
- A hit prints:

```
[CPU7D2] guard-page-hit via=page-fault guard=<name> address=… guard-base=… rip=… rsp=… error=… policy=halt-no-recovery
```

  and then halts forever. A guard hit is never recovered, even if a runtime recovery point is armed.

**`#DF` (IST3):**
- **How it arises:** a real stack overflow writes the guard through `push`/`call` with RSP already in the guard. The `#PF` frame push then faults again, and the CPU raises `#DF` on IST3.
- **Report:** the CPU7C2 emergency path, already on the IST3 stack, reads CR2 and prints the same line with `via=double-fault`. It then prints the existing `[CPU-FATAL]` frame and state and halts without `iretq`.
- **No guard match:** `[CPU7D2] double-fault cr2=… guard=none` is printed instead.

**Classification:** an address is a hit only if it lies within a guard's 16 KiB range. An invalid plan matches nothing.

## 5. Identity alias decision

**Decision: accept virtual-only coverage.** The physical identity alias of every guard frame stays mapped and writable, and the boot line says so (`identity-alias=mapped-writable`).

**Why:**
- Stack overflow, which is the purpose of a guard, always runs through the kernel virtual alias, because RSP holds a virtual-alias address. The guards catch that path completely; the guest results in §8 show it.
- Closing the identity alias would need either:
  - a loader change that leaves the stack-block frames out of the identity range, or
  - a second authorized class with an identity-alias region in the editor.
  Both widen the CPU7D1 ownership contract, and neither improves overflow detection.
- The identity-alias audit still runs and still demands **no** holes. A future change that punches the identity alias without updating this decision fails the boot audit.

**Shown in the guest:** `GUARD_PAGE_DIAGNOSTIC=2` reads the identity alias of the boot guard frame successfully (`result=readable-virtual-only-coverage`). The same frame then faults through the virtual alias.

## 6. Hosted regressions and mutation tests

**New test** (`tests/amd64_kernel_guard_pages_test.cpp`, runner `scripts/test-amd64-kernel-guard-pages.ps1`):
- **Setup:** 76 checks against a real `PageTables::Build` tree with a 128-page image at `0x100000`. The production editor is used unchanged.
- **Groups:**
  - **plan and rejections:** misaligned, outside BSS, not adjacent, overlapping, and overlapping a stack;
  - **classify:** edges, between guards, and an invalid plan;
  - **install:** 40 holes, marker bit, frames kept, and both aliases audited;
  - **task root:** a copied PML4 sees the holes;
  - **all-or-nothing:** a frame mismatch at hole 17, a protected-range overlap, RSP on the RSP0 stack, and a 2 MiB PDE; each restores every earlier hole;
  - **Unsafe:** a wrong write-back stops after exactly 11 writes;
  - **policy binding, verify** (including leaf and table tampering) and **neighbour pages unchanged**.
- **Mutations:** 25 single-point header mutations, all **rejected by failing checks**; none was rejected only by a compile error.

**Updated test:** the CPU7C2 exception-entry test now checks the 16 KiB separator (`kSeparatorBytes == 16384`) and that a 4 KiB gap is rejected: 3,789 checks, 0 failures, all 9 mutations detected.

**All runners on the committed tree** (`hosted\final`, `hosted-run.log`):

| Runner | Result |
| --- | --- |
| boot-page-tables, bsp-apic(-base-probe), bsp-xapic-admission, context-switch, cpu-capabilities, memory-foundation, per-cpu, processor-inventory, protected-task-contract, native-elf-security-policy | PASS |
| exception-entry | PASS (3,789 checks, 9/9 mutations) |
| kernel-page-editor (CPU7D1) | PASS (34/34 mutations) |
| kernel-guard-pages (CPU7D2) | PASS (76 checks, 25/25 mutations) |
| pic-ack (CPU7C3) | PASS |

## 7. Emitted-code gates (every qualification lane)

Results for all seven lanes at `06a08391`:

| Gate | Result |
| --- | --- |
| Install call in `interrupts.o`, `set_boot_image` in `main.o`, `#PF` hook in `native_elf_baremetal.o`, `#DF` hook in `interrupt_stacks.o` | exactly 1 each, every lane |
| Guard object: CR writes / `wrmsr` | 0 / 0 |
| Guard object calls `invalidate_tlb_entry`; `arch.o` contains `invlpg` | yes |
| Diagnostic objects | absent in the five non-guard lanes; present and called from `main.o` only in `guard-overflow` / `guard-read` |
| RSP descents | 2,006–2,024 per lane, 26 over 4 KiB, max 10,200, dynamic 0 → PASS |

## 8. Guard-hit guest results (TCG, host `-d int`)

Both lanes are opt-in, TCG only, and run under the QAC watchdog.

**`tcg2-guard-overflow` (`GUARD_PAGE_DIAGNOSTIC=1`):**
- **Setup:** after the guards are active, the diagnostic switches to the lifecycle stack. Its guard is at `0x22BBF000`, the stack bottom at `0x22BC3000`. It then runs `cli` and `push` in a loop until the CPU stops it.
- **Host trace** (the complete exception list for the run):

```
check_exception old: 0xffffffff new 0xe
909: v=0e e=0002 i=0 cpl=0 IP=0008:0000000000246fdb SP=0010:0000000022bc3000 CR2=0000000022bc2ff8
check_exception old: 0xe new 0xe
910: v=08 e=0000 i=0 cpl=0 IP=0008:0000000000246fdb SP=0010:0000000022bc3000
```

- **Guest serial:**
  - the `#DF` frame is at `0x22BABF50`, inside the IST3 stack `0x22BAA000..0x22BAC000`;
  - `guard-page-hit via=double-fault guard=task-lifecycle-stack address=0x22BC2FF8`;
  - all six stack canaries are `ok`;
  - `[CPU-FATAL] halted=1`.
- No triple fault and no reset occurred after the halt. The CPU Reset count is the firmware's 10, as in every TCG run.

**`tcg3-guard-read` (`GUARD_PAGE_DIAGNOSTIC=2`):**
- The diagnostic first prints the boot guard leaf (`…202`: P=0, hole marker) and reads its identity alias successfully (§5).
- It then reads `guard + 0x800` through the virtual alias.
- **Host:** exactly one `v=0e`, at the diagnostic's read instruction.
- **Guest:** `guard-page-hit via=page-fault guard=boot-stack address=0x22B86800`, then halt.

These two runs are the first fault ever taken on an edited page, and the first genuine `#DF` delivery. CPU7D1 deliberately did neither.

## 9. Stock, CPL3 and integrated compatibility

| Run | Lane | Result |
| --- | --- | --- |
| tcg1-stock | stock | `guard-pages=active`, both audits ok; heartbeats to 0x190 (stop point); **0** host exceptions |
| tcg4-page-editor-diag | page-editor-diag | CPU7D1 diagnostic **passed**, `guard-holes=0x28`, final leaves original, writes 10, invlpg 9; 0 exceptions; heartbeats to 0x4B0 |
| tcg5-integrated-diag | integrated-diag | CPU7C1 self-test, CPU7C2 nesting and CPU7C3 spurious/genuine IRQ7/15 all passed; host exceptions exactly 2×#BP + 1×#GP. **PIC oracle: 1,337 deliveries, 1,336 master + 14 slave specific EOIs, 0 non-specific, 0 mismatches**, the same as CPU7D1 |
| tcg6-cpu7b3-gp | cpu7b3-gp | CPU7B3 x2APIC reserved-MSR #GP delivered and recovered; exactly 1 host #GP; heartbeats to 0x4B0 |
| whpx1-stock | stock | guards active; desktop, Start menu, pointer, PacMan input (score 210), clean exit, `lifecycle PASS`; 133 heartbeats to 0x33F4 |
| whpx2-cpl3-control | cpl3 | guards active; `[CPL3] status=passed cycles=3 nonfaulting=1`; PacMan `lifecycle PASS` |
| whpx3-page-editor-diag | page-editor-diag | guards active; CPU7D1 diagnostic passed; PacMan exit clean |
| whpx4-integrated-diag | integrated-diag | guards active; CPU7C markers as before, including the known WHPX `gp-entry=not-delivered rdmsr-returned=1`; PacMan exit clean |

**Behavioral change in stock:**
- The only intended change is the guard install and its report lines; nothing else may differ from CPU7D1.
- Against the CPU7D1 runs of the same lanes:
  - the WHPX runs show 0 exception vectors;
  - they show the same 4 CPU Reset lines and the same 76 QEMU guest-error lines, of identical kinds;
  - all four complete the acceptance script with 133 heartbeats; CPU7D1 had 133, 133, 122 and 126. The count follows the script's wall-clock time, not kernel behaviour;
  - the PIC oracle totals are identical.

**Formal classifier:**
- `Get-QacS22R10GuestResult` returned **`INCOMPLETE`** for all four WHPX runs: "No existing PacMan gameplay PASS/FAIL marker was observed." The output is in `qac\classifier-results.txt`.
- No marker was added or simulated. The gameplay evidence is the screenshots plus the serial lifecycle lines.

## 10. Kernel and ISO identities

**Build method:**
- Each lane was built in a fresh full clone at `06a08391`, clean after provisioning Mbed TLS, with `create-release-iso.ps1 -ReleaseProfile ServerV03PacManOnly -RequireCleanWorktree`.
- Flag order: probe/gp/inventory/cpl3/entry/stack/picack/page-editor/guard-page.

| Lane | Flags | Kernel SHA-256 | Kernel bytes | ISO SHA-256 |
| --- | --- | --- | --- | --- |
| stock | 0/0/0/0/0/0/0/0/0 | `560582ed01337e27464bc0bf3db7d4f5f1afd811b404297cabd611e184db0f04` | 2,877,168 | `57a23be6…092a` |
| guard-overflow | 0/0/0/0/0/0/0/0/1 | `c5c0c8304d09ab8fe5862f4eb02949c1ba5097eb56607e613d026ca1b792fe06` | 2,866,576 | `6c0f192d…f6239` |
| guard-read | 0/0/0/0/0/0/0/0/2 | `414bc74a46f3bc6910ccfcaea3e325a6c4f900993a1a3d6f607d1cd2fc02bc9a` | 2,870,600 | `da47e93b…8dd64` |
| page-editor-diag | 0/0/0/0/0/0/0/1/0 | `810bf759a1653ca2a4935841c49a66110df7848f48b45af186840ea467c1e7a1` | 2,917,184 | `50ad8ab0…f43a3` |
| integrated-diag | 0/0/0/0/1/1/1/0/0 | `914b46225483fbc04ec66d3ac7f8bb7251a5c59b818e19c1275bc0cfed9babd7` | 2,905,104 | `b94ff96f…f3ac9` |
| cpu7b3-gp | 1/1/0/0/0/0/0/0/0 | `d02f054add52b78ce4014c79c99a5ff28e2214fdf1e1a73962f028d220170d05` | 2,894,104 | `af467423…6c69c` |
| cpl3 | 1/0/1/1/0/0/0/0/0 | `3d28156b9c445ec03bbeb43376b2a7d8c468962c2f3c0bc08dd1d98530be97a5` | 2,921,152 | `55a8a44d…a9948e` |

**Notes:**
- The full hashes are in `identities.json`.
- All kernels differ from CPU7D1's, because guards are on by default.
- The guard lanes are smaller than stock (2,866,576 and 2,870,600 bytes against 2,877,168). They are separate builds: their image layout and section padding differ, and the diagnostic only adds a short call path.

## 11. QAC watchdog and teardown results

- **Watchdog self-test (no guest):** the token-A watchdog withdrew exactly its own dummy QAC client after the grace period and left decoy B running: `RESULT=PASS` (`watchdog-selftest.log`).
- **The ten guests:**
  - Each used a unique `gxos-cpu7d2-<run>-<hex>` token, a detached Windows PowerShell 5.1 watchdog with a hard deadline, a read-only ISO and OVMF, no network and no writable disk.
  - All ten matched their stop pattern.
  - QMP `quit` returned `{"return": {}}`, with no forced termination.
  - Every watchdog logged "guest exited before deadline". Owned QEMU processes after each run: 0.
  - The ISO hash was unchanged in every run.
- **Foreign guest:** a taskbar-workstream guest (`R3R1-production-taskbar`, WHPX) held QAC when testing began. It was not touched; the batch started only once QAC reported 0 QEMU processes and 0 managed sessions.
- **Protected artifacts:** 35 hashed before and after testing, all identical (`protected-before.json`, `protected-after.json`).

## 12. Limits

- **Single processor.** The holes are edited on the BSP with a local `invlpg`. Before any AP starts, a TLB shootdown and per-CPU stacks with their own guards are required. The `cpus=bsp-only` field in the boot line records this.
- **Virtual-alias coverage only** (§5).
- **WHPX non-faulting.**
  - WHPX boots with the guards installed and audited, but no guard fault was ever provoked under WHPX.
  - The `#PF → #DF` path is proven under TCG only.
  - The CPU7C1 WHPX `#GP` delivery limit still stands.
- **Fixed stacks only.** Native ELF application stacks and any future dynamically allocated kernel stack have no guard yet. Per-task guards need the editor to allocate or the loader to reserve guard frames.
- **The frame gate is static.** It bounds single descents in emitted code. It does not bound total depth, which the guard detects at run time.
- **PGE=0, PCIDE=0.** These are still required by the editor (CPU7D1 §14 item 8).

## 13. Remaining LAPIC mapping prerequisites

Unchanged from CPU7D1 §15. The guard work reuses the editor's authorization, walk, verify and rollback, but it does not create mappings, so LAPIC MMIO still needs:
- a platform reservation producer;
- a bounded mapping editor;
- PAT/MTRR cacheability;
- TLB shootdown before SMP.

LAPIC MMIO, IOAPIC, IPIs, SMP, preemption and the PIC/PIT ownership model are unchanged.

## 14. Next steps

1. Per-task kernel stacks with guards: the protected-task model and Native ELF kernel entry stacks.
2. Per-CPU guarded interrupt stacks and a TLB shootdown protocol, as a prerequisite for AP bring-up.
3. Optionally close the identity alias of the guard frames, if a later milestone needs physical-alias protection (§5).
4. LAPIC mapping work per §13.

## Outcome

**Outcome A — STACK_GUARD_PAGES_QUALIFIED.**
- Production kernels install 40 authorized guard holes below every fixed kernel stack before the first `sti`, and audit both aliases at boot.
- Overflow is proven to end in a classified, non-resuming fail-stop:
  - `#PF → #DF on IST3` for a real overflow;
  - a classified `#PF` for a direct guard access.
  Both are under TCG with host `-d int`.
- Hosted: 76 checks and 25/25 mutations. Emitted code: no descent can step over a guard. Regression: every runner passes, the PIC oracle is identical, and the stock, CPL3, page-editor and integrated WHPX acceptance runs show no change other than the guard lines.
- The identity alias stays writable (accepted), coverage is BSP only, and WHPX is held to the non-faulting path.
- The formal QAC classifier is honestly `INCOMPLETE`, because no PacMan marker exists. This does not affect the guard result, which rests on the kernel's own markers and the host-side exception evidence.

## Repository result

- `06a08391`: guard layout, freestanding planner/installer, kernel install and audit, `#PF`/`#DF` classification, opt-in diagnostic lanes, the hosted test and runner, the stack-frame gate, and the updated CPU7C2/CPU7D1 checks.
- A follow-up commit adds this report.
- **Tooling and evidence:** `E:\CodexArtifacts\CPU7D2-20261211`:
  - `tools\`, `hosted\`, `guest\`, `lanes\` and `qac\`;
  - `identities.json`, `protected-before.json`, `protected-after.json`, `watchdog-selftest.log`, `build-all.log`, `batch.log` and `hosted-run.log`.
- No force-push, rebase or merge to `main`.
