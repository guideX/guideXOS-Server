# CPU Improvements — CPU7C2 AMD64 Interrupt Stack Isolation and Nested Exception Safety

- Date: 2026-11-28 (Pacific)
- Branch: CPU_IMPROVEMENTS
- Result: **Outcome A — INTERRUPT_STACK_ISOLATION_QUALIFIED**, within the limits in §12. PIC dispatch, ordinary exception dispatch, nested-exception reporting, NMI, #DF and #MC now each own a separate stack. An exception taken during PIC dispatch resumed in a real TCG guest with the IRQ frames intact. A nested exception raised inside the dispatcher was rejected and fail-stopped in a real TCG guest with the active frame and the dispatcher frames intact. A host-injected NMI was handled on the NMI stack. CPU7C1 and CPU7B3 requalified, and the stock, CPU7B3, CPL3 and stack-diagnostic lanes kept desktop, input, PacMan, PIT and the CPL3 cycles under WHPX.

Read this as Outcome B if "qualified" must include a hardware guard page or a real #DF/#MC delivery. There is no guard page (§4), and #DF and #MC were not raised in a guest, as the brief requires. Their entry is covered by the hosted execution of the production stubs and by the emitted-assembly checks only.

## 1. Starting state

- `E:\dev\guideXOSServer_CPU_IMPROVEMENTS`, branch `CPU_IMPROVEMENTS`, HEAD `38693e65b85d97b3cb17d38b86afbc77b86c21d3`, equal to `origin/CPU_IMPROVEMENTS` (public HTTPS `ls-remote`). Worktree, ignored files and stash were empty. It is the only worktree.
- The four required reports were read. Evidence under `E:\CodexArtifacts\CPU7B3-20261126` and `E:\CodexArtifacts\CPU7C1-20261127` was read in place and not modified (hashes in §11). CPU7C2 output is under `E:\CodexArtifacts\CPU7C2-20261128`.
- Environment: PowerShell 7.7.0 is still installed. QEMU 11.0.0. QAC 2.0.0 was online with no sessions or reservations at the start. D: was not used.
- Nothing was reset, cleaned, rebased or force-pushed.

## 2. Stack ownership: before and after

### Before (CPU7C1, `38693e65`)

| Entry | CPU selects | Hardware frame and saved GPRs | C++ runs on | Problem |
| --- | --- | --- | --- | --- |
| PIC IRQ 32–47 | IST1 = top of `gxos_exception_stack` (16 KiB) | top of that stack | same stack | shared with exception dispatch |
| Ordinary exceptions 0–31 | IST0 (current stack; TSS RSP0 from CPL3) | interrupted stack | RSP reset to the top of `gxos_exception_stack` | an exception during IRQ dispatch, or inside the dispatcher, overwrote live frames |
| NMI, #DF, #MC | IST0, same common entry | interrupted stack (possibly broken) | `gxos_exception_stack` | no emergency stack; a #DF from a bad stack had nowhere safe to go |
| CPL3 exit 0x80 | TSS RSP0 (`gxos_amd64_user_entry_stack`, 16 KiB) | RSP0 | RSP0 | correct; unchanged |
| CPU7B3 probe IDT | NMI IST2 / #DF IST3 on private 4 KiB stacks; #GP IST0 | — | none (asm only) | IST2/3 existed only in the probe build |
| Native ELF recovery | via the ordinary entry | app stack | exception stack | jumps to the recorded kernel continuation |

### After (CPU7C2)

| Entry | CPU selects | Frame + GPRs | C++ runs on | Nesting rule |
| --- | --- | --- | --- | --- |
| PIC IRQ 32–47 | **IST1 = `gxos_amd64_irq_stack`** (16 KiB) | top of the IRQ stack | IRQ stack | Interrupt gates keep IF=0, so IRQs cannot nest. `irq_dispatch` still checks `gxos_amd64_irq_depth`; a second entry would already have overwritten the first frame, so it fail-stops. The IRQ-stack canary is checked after each dispatch. |
| Ordinary exceptions | IST0 (unchanged) | interrupted stack (IRQ stack, kernel stack, app stack, or RSP0 from CPL3) | **`gxos_exception_stack`** (16 KiB), only at depth 0 | The common entry claims `gxos_amd64_exception_depth` before switching stacks. Depth 1, a set fatal latch, or a frame already on the exception stack means a rejected nested entry (§5). |
| Rejected nested exception | IST0 | below the active frames | **`gxos_amd64_nested_fatal_stack`** (8 KiB) | report and fail-stop; never resumed |
| NMI (2) | **IST2 = `gxos_amd64_nmi_stack`** (8 KiB) | top of the NMI stack | NMI stack | fatal, no IRETQ, so the CPU keeps NMIs blocked |
| #DF (8) | **IST3 = `gxos_amd64_double_fault_stack`** (8 KiB) | top of the #DF stack | #DF stack | fatal |
| #MC (18) | **IST4 = `gxos_amd64_machine_check_stack`** (8 KiB) | top of the #MC stack | #MC stack | fatal |
| CPL3 exit 0x80 | TSS RSP0, IST0 | unchanged | unchanged | unchanged |
| CPU7B3 probe IDT | NMI IST2, #DF IST3 (now the live NMI/#DF stacks), #GP IST0 | — | none | the probe IDT and the live NMI/#DF gates are never loaded at the same time, and the emergency stop uses no stack |
| Native ELF recovery | through the ordinary entry | app stack | exception stack | depth is released after RSP moves to the recorded kernel stack; recovery is refused if `gxos_amd64_irq_depth` is set |

The ten questions from the brief, answered for the new design:

1. and 2. The CPU selects the IST in the gate for NMI, #DF, #MC and PIC IRQs, TSS RSP0 for any CPL3→CPL0 entry through an IST0 gate, and the current stack otherwise.
3. and 4. The hardware frame and the 15 saved GPRs (the 176-byte `NativeExceptionFrame`) stay where the CPU put them: the interrupted stack for ordinary vectors, and the IST top for emergency vectors.
5. C++ runs on the exception stack (ordinary), the nested-fatal stack (rejected nesting), the IRQ stack (PIC), or the vector's own IST stack (NMI, #DF, #MC).
6. Only NMI and #MC can interrupt code with IF=0. They use their own stacks. An ordinary exception on any of these stacks is handled by the depth and latch rules.
7. Same-IST reentry: IRQs cannot reenter (IF=0, detected anyway). NMI cannot reenter because no IRETQ ever runs after a fatal NMI. A second #DF is a triple fault, and a second #MC while MCIP is set is a shutdown, both architecturally. An NMI arriving while a #DF/#MC/nested report runs uses IST2, a different stack; it is counted and IRETQs so that report can finish.
8. Overflow detection is software only: 8-word canaries at the bottom of each stack, a separator page between stacks, and the depth/frame-location checks in the common entry.
9. No guard pages (§4).
10. The added 64 KiB of stacks plus 28 KiB of separators did not change the boot page-table count (§4).

## 3. IDT, TSS and IST assignments

| Vector(s) | Gate | IST | Stack |
| --- | --- | --- | --- |
| 0, 1, 3–7, 9–17, 19–31 | 0x8E, DPL0 | 0 | interrupted (dispatch on exception stack) |
| 2 NMI | 0x8E | 2 | NMI |
| 8 #DF | 0x8E | 3 | double-fault |
| 18 #MC | 0x8E | 4 | machine-check |
| 32–47 PIC | 0x8E | 1 | IRQ |
| 0x80 (CPL3 lane only) | 0xEE, DPL3 | 0 | TSS RSP0 |

TSS: IST1–IST4 as above, IST5–IST7 zero, RSP0 unchanged (zero until the CPL3 lane publishes `gxos_amd64_user_entry_stack_top`). Seven IST slots exist; four are used and no two stacks share a slot.

Publication order, in `gdt_init`: validate the linked layout → write canaries → fill IST1–7 → install the TSS descriptor → LGDT → LTR. Gates are written later, and LIDT happens after that. Directly after LIDT the kernel checks every exception gate, every PIC gate and gate 0x80 against `vector_ist()`, and the TSS against the layout, then prints `[CPU7C2] interrupt-stacks=verified …`. A mismatch fail-stops before STI. All guest lanes printed `verified`.

## 4. Stack allocation and mapping

The stacks are `.bss` in `exception_entry.asm`: one 4 KiB-aligned block, a separator page before every stack and a trailing one.

| Stack | Bytes | Stock kernel (linked) |
| --- | ---: | --- |
| exception | 16,384 | 0x22839000–0x2283D000 |
| nested-fatal | 8,192 | 0x2283E000–0x22840000 |
| irq | 16,384 | 0x22841000–0x22845000 |
| nmi | 8,192 | 0x22846000–0x22848000 |
| double-fault | 8,192 | 0x22849000–0x2284B000 |
| machine-check | 8,192 | 0x2284C000–0x2284E000 |

The block runs 0x22838000–0x2284F000 (92 KiB). The boot stack (`stack_bottom` 0x22834000–0x22838000) ends at the first separator. TSS RSP0 (`gxos_amd64_user_entry_stack` 0x2284F030–0x22853030) and the lifecycle stack follow the nesting-state words. These are link (virtual) addresses; the guest log shows the runtime addresses the kernel reports, which differ by build only.

- Page and stack alignment: every base and top is 4 KiB aligned, so every IST top is 16-byte aligned. Checked by `validate_layout` at boot and by the hosted test against the real object.
- Capacity: 16 KiB for C++ dispatch (unchanged from CPU7C1) and IRQ dispatch, 8 KiB for each report path. The fatal reports use only polled COM1 output.
- Lifetime: static, for the life of the kernel.
- Overlap: the boot validator rejects overlap with each other and with TSS RSP0. The kernel image span is supervisor-only, and the task arena and Native ELF images are allocated elsewhere.
- **Guard pages: none.** The loader maps the whole kernel image, including `.bss`, present, writable and supervisor with 4 KiB pages, plus a physical identity alias of the same frames (CPU4). A real guard page would need both aliases unmapped and a page-table change, which the brief excludes. The separators are mapped. An overflow lands in a separator and is detected afterwards by the canary of the overflowed stack. It is not prevented. The identity alias means no stack is protected against a stray write through the alias either.
- Page-table budget: every CPU7C2 boot reported `Page tables built … (606/1024 pages)`, the same count as CPU7C1. The `.bss` growth stayed inside the existing 2 MiB windows.
- No MMIO mapping and no page-table change was made.

## 5. Nested-entry and fatal-path contracts

**Ordinary common entry.** After the 15 GPR pushes and `cld`, with R12 = frame and before any other write:

1. latch ≠ 0 → nested path;
2. depth ≠ 0 → nested path;
3. frame inside `gxos_exception_stack` → nested path (covers lost state and the window before the guard);
4. otherwise set depth = 1 and record the active frame, switch to the exception stack top (16-aligned, 32 bytes of shadow space), call the dispatcher, then check the exception-stack canary.

Resume: `mov rsp,r12` first, then release the active frame and depth, pop, `add rsp,16`, IRETQ. Recovery: switch to the recorded kernel RSP first, then release, then jump. Any other result or a corrupt canary: fail-stop with depth still claimed.

The only stack writes before the guard are the stub's pushes. If those fault (a bad stack), the CPU raises #DF, which runs on IST3.

**Nested path.** It claims the fatal latch with `lock cmpxchg` (only if it is still zero; otherwise this is a secondary fatal). It switches to the nested-fatal stack and calls `gxos_amd64_nested_exception_fatal(nested, active)`, which prints both frames, the stacks they are on and the canaries, then halts. Nothing at or above the nested frame is written.

**Emergency path (NMI, #DF, #MC).** It runs on the IST stack and saves the normalized frame. If the latch is set and this is an NMI, it counts the NMI and IRETQs. Otherwise it claims the latch with `lock cmpxchg`, aligns the stack below the frame, calls `gxos_amd64_emergency_fatal` and halts without IRETQ. A second fatal entry of any kind records `gxos_amd64_secondary_fatal_vector` and halts without reporting. The latch keeps the first vector. No path allocates, locks, enables interrupts or recovers. #MC does not read MCA MSRs or touch MCIP. If CR4.MCE is clear (not changed here), a machine check is a shutdown and never reaches this path.

**PIC.** `irq_dispatch` fail-stops on depth ≠ 0 or on a corrupt IRQ canary, through `gxos_amd64_irq_nesting_fatal` (same latch). EOI placement and spurious handling are unchanged.

## 6. Implementation

Commit `1939b3b1` "CPU7C2: isolate AMD64 interrupt and exception stacks":

- `kernel/arch/amd64/exception_entry.asm`: stack storage, nesting state, guarded common entry, nested and secondary fatal paths, emergency stubs for 2/8/18 and the emergency entry. The 32 stub shapes and the 176-byte frame are unchanged.
- `kernel/arch/amd64/include/arch/interrupt_stacks.h` (new): the ownership contract, layout/IST validators, canaries and the vector→IST table, shared with the hosted test.
- `kernel/arch/amd64/interrupt_stacks.cpp` (new): boot publication, layout report, canary check, the three fatal reporters and the IRQ depth counter.
- `kernel/core/interrupts.cpp`: IST publication before LTR, per-vector ISTs, post-LIDT verification, IRQ nesting/canary guard, the probe IDT uses `vector_ist()`, and the opt-in CPU7C2 diagnostic. The old shared `gxos_exception_stack` definition and the probe-only NMI/#DF stacks are removed.
- `kernel/core/native_elf_baremetal.cpp`: recovery is refused while PIC dispatch is active.
- `kernel/Makefile`: `STACK_ISOLATION_DIAGNOSTIC=1|2` (requires `EXCEPTION_ENTRY_DIAGNOSTIC=1`). Mode 1 raises one INT3 from the first PIT IRQ0 dispatch and must resume. Mode 2 then raises a second INT3 whose intercept raises a third inside the dispatcher, which must fail-stop. The stock build contains none of it.
- Tests: `tests/amd64_exception_entry_test.cpp`, `tests/amd64_exception_entry_probe.asm`, `scripts/test-amd64-exception-entry.ps1`.

No SMP, AP start, LAPIC/IOAPIC, preemption, EOI or spurious-IRQ, BootInfo, Native ELF ABI or cross-branch change. TSS RSP0 and the CPL3 exit path are unchanged.

## 7. Hosted regression results

`scripts/test-amd64-exception-entry.ps1` assembles the production `exception_entry.asm` (including its stacks) and runs it at CPL3: **3,787 checks, 0 failures.** IST switches are simulated by the harness moving RSP to the IST top. A fail-stop path ends at its real `cli`, which raises a privileged-instruction exception. A vectored handler accepts only the two production fail-stop labels and returns to the harness. This is not hardware delivery.

| Group | Covers |
| --- | --- |
| CPU7C1 (kept) | error-code classification of all 32 vectors, frame validation, resume of the 29 ordinary vectors with DF 0/1 (frame, GPRs, saved RSP, DF clear in the dispatcher, 8 mod 16 entry, shadow space, exact cleanup, DF restored), recovery, plus new: depth 1 during dispatch, depth/active frame cleared on resume and before the recovery jump, fail-stop for recovery without a continuation and for unknown dispositions |
| layout | linked stacks valid, aligned, sized, disjoint, inside the separated block; state words off-stack; rejection of shared IRQ/exception stack, misalignment, wrong size, missing separator and foreign overlap; IST1–4 table and rejection of the pre-CPU7C2 IST1, a missing NMI IST, #DF sharing the NMI stack and a stray IST6; vector→IST for all 256 vectors; canary write and corruption detection |
| exception during IRQ | #BP, #GP, #PF with the interrupted RSP inside the real IRQ stack: frame on the IRQ stack below the interrupted RSP, dispatcher on the exception stack, every live IRQ-stack word above unchanged, exact resume |
| nested rejected | three outer/nested pairs raised from inside the dispatcher: path = fail-stop, never resumed, no second dispatch, one report naming the active frame, active frame and dispatcher marker unchanged, nested frame on the exception stack below them, report and halt on the nested-fatal stack, latch = nested vector; also depth-0-but-on-exception-stack, a pre-claimed depth, and a corrupt canary |
| emergency | NMI/#DF/#MC with DF 0/1: never reach the dispatcher, one report, frame at the IST top, GPRs, DF clear, 16-aligned call with shadow space below the frame, report and halt on its own IST stack, latch; NMI during fatal (counted, IRETQ, full restore); secondary #DF/#MC/#GP/#BP after the latch (no report, first latch kept) |

**Mutation check.** Each known-bad variant of the production file must fail, and all nine do: no depth guard, no latch guard, IRQ stack aliased to the exception stack (1,158 failures), emergency path resuming, latch overwrite with XCHG (the first harness run found this in my own code; it was fixed to `lock cmpxchg` before the commit), no canary check, the old #MF/#AC classification, no `cld`, and `add rsp,8` on resume (the last two crash, as in CPU7C1).

**Earlier suites.** All eleven earlier `scripts/test-amd64-*.ps1` runners pass: boot page tables (incl. 1,024-page budget), BSP APIC, APIC-base probe (6 groups, CPU7B3 matcher), xAPIC admission, context switch, CPU capabilities, memory foundation, per-CPU, processor inventory and protected-task contract. The Native ELF security policy test passes (`failures=0 nativeEntryCalls=4`). Logs are in `hosted\`.

## 8. Emitted and linked assembly

From the production object and from the linked harness, where relocations resolve to symbol names:

- the stubs are `push 0; push N; jmp` or `push N; jmp`; 2, 8 and 18 jump to `gxos_amd64_emergency_common` and all others to `gxos_amd64_exception_common`;
- the common entry: 15 pushes, `cld`, `mov r12,rsp`, then latch, depth and exception-stack bound checks, all before the depth claim. No RSP change and no CALL before the claim. Exactly two CALLs (dispatcher, canary check). The resume is `mov rsp,r12`, release active frame, release depth, 15 pops, `add rsp,0x10`, one IRETQ. Recovery is `mov rsp,rcx` before releasing depth and `jmp rdx`;
- the nested entry: `lock cmpxchg` on the latch, `lea rsp` to the nested-fatal top, one CALL, no IRETQ/RET, no write to the interrupted stack;
- the emergency entry: never moves RSP off its IST stack, `lock cmpxchg`, one CALL, and one IRETQ only on the counted NMI-during-fatal path;
- the fail-stops are `cli; hlt; jmp`;
- the CPL3 exit stub is unchanged.

With `-KernelObjectDirectory` on the stock lane, the IRQ stubs in `interrupts.o` still have `cld; mov ecx,N` before the call and end in IRETQ. The lane's `exception_entry.o` disassembles identically to the hosted object. In the linked kernels, every guest-reported RIP maps to the expected symbol (§10).

## 9. Kernel and ISO identities

All lanes are independent full clones at `1939b3b1`, built with `create-release-iso.ps1 -ReleaseProfile ServerV03PacManOnly -RequireCleanWorktree -BootstrapTools`. Every ISO is 90,245,120 bytes.

| Lane | Flags (probe/GP/inventory/CPL3/entry/stack) | Build ID | Kernel ELF bytes / SHA-256 | ISO SHA-256 |
| --- | --- | --- | --- | --- |
| Stock | 0/0/0/0/0/0 | 5d68d6cc-0fe6-4c2a-bb18-bb18ee0a2d00 | 2,851,528 / 940c15575652aa80658f28c5be8cffa4742c6fed0bf58a1ae934153f164f753a | 82360be7f9ca87d1a4edbecfcb60bf314f3ecf4e5a1bd84590710f6f45a7eedd |
| CPU7B3 GP diagnostic | 1/1/0/0/0/0 | 1f804afb-c371-4b43-8361-67142872ff42 | 2,868,488 / fd3518d5ad307b6f368ff63b36fa0586759c8900cd3672d2fbb3be02186f74f5 | 9a8193a49ee901491a3f524d6d56a0b66d45c899bbd36f34d7c55902ee300beb |
| CPU7C1 entry self-test | 0/0/0/0/1/0 | f082ab5b-74e2-4389-9791-1c36c50288e1 | 2,857,136 / 517462ef28880fdfc6338bbd5f10354d4f4b085d690b5d832ef6a3d05e6d1b48 | ed789e811fc3c665ed1b4466aa4fe373b56a0faf5fb7e8b91bdcec62a12b6ec8 |
| CPL3 control | 1/0/1/1/0/0 | 5c406463-4a93-43b5-85e1-e7adae138fdb | 2,895,528 / 525d154f2d4af79c2c7b3e1a4ffb418d197fa786b609373ea19f39fc2a2762e8 | 263b605f17bda7393e993ab34018fe8f1eb3eca8427e71d91ea1cec5a8d0350d |
| CPU7C2 stack diagnostic 1 | 0/0/0/0/1/1 | c4378f66-d13f-4e5d-b982-4bb19f4da56b | 2,866,432 / c5448d1310cf6b6552f3ba83f352cf73cedd4416444a4bf4b161ead4e872ce34 | ea391324f11e42d9d67f0a67a67faf0759f48e486337d70fa1a1982f8abb8698 |
| CPU7C2 stack diagnostic 2 | 0/0/0/0/1/2 | 5709f58b-e411-4f5a-b82e-4283f5d8648d | 2,862,448 / 6055691b52fe98dad5cd2c9124f2b9cf993fd6bac045afc2bd978f74117c32f1 | 1e15c6c57a299eacda750fad55ea8a9c9e51dce1b981dd517ca2ac953a756850 |

## 10. Guest qualification

Every run used one disposable QAC guest with read-only OVMF and ISO, `-smp 2 -m 2048M`, no network and no writable disk. Logs are under `guest\<run>\`.

### TCG (host `-d int` as independent evidence)

| Run | Lane | Host `-d int` | Guest result |
| --- | --- | --- | --- |
| tcg1-stock | Stock + `inject-nmi` over QMP | one `v=02 … cpl=0 IP=0008:23ffc1 SP=0010:22b81c58` | Boot, desktop, PIT heartbeats to 0x5DC, `interrupt-stacks=verified`. The NMI report: `frame-stack=nmi report-stack=nmi interrupted-stack=other`, frame at the NMI top (0x22B91F50), all six canaries ok, `halted=1`. The interrupted RIP 0x23FFC1 is the instruction after HLT in `kernel::arch::amd64::halt` (idle loop, boot stack) |
| tcg2-cpu7b3-gp | CPU7B3 GP | exactly one `v=0d e=0000 i=0 cpl=0 IP=0008:246fce SP=0010:22b85970` | `[CPU7B3] x2apic-reserved-msr-gp=delivered … continuation=0x246FDE reached=1 integrity=0x7 result=suppressed cleanup=clean`; 0xFFFFFFFF not delivered; follow-up `0xFEE00900`; CPU7B1 one online. 0x246FCE/0x246FDE are `gxos_amd64_apic_base_rdmsr`/`_fault` in that kernel |
| tcg4b-entry-selftest | CPU7C1 self-test | one `v=03 … IP=0008:2461fb` (INT3 before `bp_resume`) and one `v=0d e=0000 … IP=0008:24630c`, both at `SP=0010:22b82a40` | `bp-entry=resumed … gprs=0x7FFF`, `gp-entry=delivered … gprs=0x7FFF`, `exception-entry-selftest=passed`, PIT heartbeats |
| tcg3-stack-diag1 | Stack diagnostic 1 | CPU7C1's `v=03` and `v=0d`, then `v=03 … IP=0008:175a77 SP=…:22b91e78` (inside IRQ dispatch) | CPU7C1 passed. `irq-exception-nesting=resumed probe-stack=irq frame-stack=irq dispatcher-stack=exception exception-depth=1 irq-depth=1 irq-sentinel=intact depth-after=0 canaries=intact`, then `passed` and further heartbeats. 0x175A78 is `gxos_cpu7c2_bp_resume` |
| tcg5b-stack-diag2-nested | Stack diagnostic 2 | the three above, then `v=03 … IP=0008:175a77` again (outer) and `v=03 … IP=0008:175a90 SP=…:22b88ea8` (nested, on the exception stack) | IRQ test passed. Outer armed at frame 0x22B90DC0 (IRQ stack), dispatcher RSP 0x22B88EB0. `[CPU-FATAL] nested-exception … nested-frame-stack=exception active-frame-stack=irq report-stack=nested-fatal`, `active-preserved=below-nested`, `[CPU7C2] nested-exception=fail-stopped active-frame=intact dispatcher-sentinel=intact sentinel-stack=exception … resumed=0`, depth 1, IRQ depth 1, latch 4 (#BP), all canaries ok, `halted=1` |

Under CPU7C1's design the tcg3 case would have reset RSP to the top of the stack holding the IRQ frames, and the tcg5b case would have reset it over the active dispatcher frames. In both cases, the frame and sentinel checks above are what would detect that.

QEMU TCG reports SS=0 for the CPL0 frames taken while the IRQ stack (IST1) was active. The kernel frame check already accepts a null SS at CPL0.

### WHPX regressions

| Run | Result |
| --- | --- |
| whpx1-stock (acceptance mode) | `interrupt-stacks=verified`, desktop, Start menu, pointer, F12 PacMan (score 220 in `pacman-after-input`), left/up input, Escape. `exit result=0x0 fault=none frames=0xEA inputEvents=0xD`, `lifecycle PASS`, 133 PIT heartbeats, no fault |
| whpx2-cpu7b3-gp | Both qualification reads not delivered, suppressed and clean (the known QEMU 11.0.0 WHPX behaviour). Follow-up `0xFEE00900`, CPU7B1 one online, PacMan `exit result=0 fault=none inputEvents=0xD`, `lifecycle PASS`, 133 heartbeats |
| whpx3-cpl3-control | CPU3 roster 2 descriptors, 1 online. Three CPL3 entries at CS 0x23/SS 0x1B with vector 0x80 traps (`kernel-stack=verified CR3=restored`), `[CPL3] status=passed cycles=3`. PacMan `exit result=0 fault=none inputEvents=0xD`, `lifecycle PASS`, 133 heartbeats |
| whpx4b-entry-selftest | `bp-entry=resumed` identical to TCG (hardware-assisted #BP delivery), `gp-entry=not-delivered rdmsr-returned=1`, `passed`, heartbeats |
| whpx5b-stack-diag1 | CPU7C1 as above, then `irq-exception-nesting=resumed … frame-stack=irq dispatcher-stack=exception … irq-sentinel=intact` and `passed`: hardware-assisted #BP delivery inside PIC dispatch. Then desktop, PacMan `exit result=0 fault=none inputEvents=0xD`, `lifecycle PASS`, 133 heartbeats |

No lane logged a kernel fault, a malformed frame, a user fault, an unexpected reset or shutdown. The three `CPU Reset` lines in each `qemu-debug.log` are QEMU's normal start-up resets.

**QAC classifier.** `Get-QacS22R10GuestResult` returned `INCOMPLETE: No existing PacMan gameplay PASS/FAIL marker was observed.` for whpx1, whpx2, whpx3 and whpx5b (`qac\classifier-results.txt`). These kernels emit no `[PACMAN-SMOKE]` marker. The gameplay results above are independent serial, QMP and screenshot evidence, not formal acceptance. I did not use the formal S22R10 runner, because with an INCOMPLETE classifier it cannot shut the guest down without recording a FAIL (the CPU7C1 incident).

I did not repeat a WHPX reserved-MSR #GP qualification; it remains impossible with QEMU 11.0.0.

## 11. QAC shutdown and reservation disposition

Every guest ran through `tools\run-guest.ps1`:

- It names the guest with a unique `-name gxos-cpu7c2-<run>-<id>` token.
- It refuses to start while QAC has any session or QEMU process.
- It withdraws its own QAC client if not admitted within 90 s.
- Before QEMU starts, it launches `tools\guest-watchdog.ps1` detached through WMI. The watchdog survives the runner and its terminal, and has a hard deadline (15–25 min).
- In process it tears down with QMP quit, then terminates the one verified PID after 60 s.

The watchdog acts only on the process whose command line carries that token and QMP port.

- The watchdog was tested before use:
  - `deadline-test-stock`: a real guest whose stop pattern never appears. The watchdog sent QMP quit at its deadline and the guest exited (`SHUTDOWN reason=host-qmp-quit`).
  - A dummy process: QMP refused, so the PID was re-verified and terminated.
  - These tests found and fixed a Windows PowerShell 5.1 array-unrolling bug in the watchdog's process match before any qualification run relied on it.
- Another workstream's guests (`guideXOS-TI4-Production-A`, `guideXOS-TI4-CPL3-Diagnostic-B`, Taskbar Integration 4) used QAC twice during this work. They were never touched.
  - Two of my sessions (`tcg4-entry-selftest`, `tcg5-stack-diag2-nested`) were queued behind them and never started a QEMU. I terminated only my own two QAC clients, verified by token, and QAC's queue returned to zero.
  - Runs `whpx4` and `whpx5` refused to start for the same reason. These four were rerun as `tcg4b`, `tcg5b`, `whpx4b` and `whpx5b`. Their empty or partial directories are kept.
- Every qualification run: QEMU exited through the in-process QMP quit, QAC exit 0, zero owned QEMU after, and the watchdog logged "guest exited before deadline". No forced termination was needed.
- Final QAC status: online, 0 QEMU processes, 0 sessions, 0 queued, 0 blocked. No CPU7C2 watchdog, QAC client or QEMU process remains.
- Protected hashes are unchanged:
  - CPU7C1 ISOs: stock `fbabad67…`, GP `18057d0e…`, CPL3 `754a3452…`, self-test `c2ba79cb…`.
  - CPU7B3 ISOs: GP `f3b0a3d5…`, CPL3 `4fdfbb1a…`.
  - OVMF `33090cc0…b2a`.
  - Every CPU7C2 ISO hash was the same before and after its runs.

## 12. Remaining limitations

- No hardware guard pages; overflow is detected after the fact by canaries, and the identity alias maps every stack writable (§4).
- #DF and #MC were not raised in a guest. Their entry, stack, latch and halt are covered by the hosted execution of the production stubs and by the assembly checks only. NMI was delivered for real (TCG, host-injected); NMI-during-fatal and secondary-fatal behaviour are hosted only.
- NMI is fatal in every state, as it effectively was before (the old dispatcher halted on it). There is no NMI-based watchdog or profiling contract.
- `irq_dispatch` detects a nested IRQ only after the CPU has reloaded IST1; prevention relies on IF=0 during dispatch, which no current handler changes.
- The exception-stack canary is checked after each dispatch, not continuously; a dispatcher overflow that corrupts the separator and then the stack below would be caught only by that check.
- WHPX cannot qualify RDMSR #GP with QEMU 11.0.0; the QAC classifier remains INCOMPLETE for want of a PacMan marker.
- The Native ELF recovery jump still continues with IF clear (unchanged since CPU7C1).

## 13. CPU7C3 prerequisites

- PIC acknowledgement: `irq_dispatch` still EOIs after every handler with no IRQ7/IRQ15 ISR check. CPU7C3 can rely on PIC dispatch owning the IRQ stack exclusively and on `gxos_amd64_irq_depth` being 1 throughout dispatch.
- Any change that runs a handler with IF=1 (nested IRQs) needs per-level IRQ stacks or IST0 for nested entries first; the current IST1 contract forbids it and fail-stops.
- APIC work must keep NMI on IST2 and decide NMI policy (fatal vs. watchdog) explicitly before routing LINT1/NMI sources.
- Branches with their own exception entry must adopt `exception_entry.asm`, its stacks and `arch/interrupt_stacks.h` together; the IST numbers 1–4 are now reserved.
- Guard pages would need a kernel-side remap of both aliases of the stack block and an extension of the CPU4 page-table checks.
