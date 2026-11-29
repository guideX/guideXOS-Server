# DOTNET_RECOVERY3-R2 — CPU7C2 Exception-Entry Integration and NativeAOT Fault Compatibility

November 29, 2026 (Pacific)

## Outcome

**A — `DOTNET_RECOVERY3_R2_EXCEPTION_ENTRY_ACCEPTED`** (source- and hosted-qualified; not guest-qualified).**

.NET Support now contains CPU Improvements' CPU7C2 exception entry behind a dedicated opt-in profile, `EXCEPTION_ENTRY_PORT=1`. The profile brings:

- the 32 corrected exception stubs;
- the 176-byte normalized frame;
- CPU7C2's six separated stacks (IRQ on IST1, NMI on IST2, #DF on IST3, #MC on IST4, plus the software-selected exception and nested-fatal stacks);
- the nesting guard, canaries and fatal latch;
- a C++ dispatcher that resumes exactly one thing: a NativeAOT expected page fault accepted by the existing hook.

Every other exception fail-stops with a report.

The production profile is unchanged: same objects, same IDT, same `page_fault_stub` and the same R1 TSS (§G). Nothing in either profile can enter CPL3, and no vector 0x80 gate exists.

**No guest qualification is implied.** Nothing here ran on a processor. Hosted tests run the real assembly at CPL3 on the host, with simulated IST switches. No QEMU boot or QAC reservation was made.

## A. Starting state

| Item | Value |
| --- | --- |
| Repository / branch | `E:\dev\guideXOSServer_DOTNET_SUPPORT`, `dotnet-recovery2` |
| HEAD at start | `7431fe28c15b2f3e3b482bac9a907ad0a1a7d1f3` ("record RECOVERY3-R1 git closeout"). R1 implementation `bf1a36c9` is its parent. |
| Upstream | `origin/dotnet-recovery2`. HTTPS `git ls-remote` on GitHub: `refs/heads/dotnet-recovery2 = 7431fe28`, so the owner's R1 push is confirmed. There were no commits after `7431fe28`. |
| Other heads (HTTPS) | `v1.1_DOTNET_SUPPORT = 97dc7b0d` (untouched); `CPU_IMPROVEMENTS = 95065ba2`; `main = b22803be` |
| Worktree at start | Clean |
| SSH from this shell | `git ls-remote origin` → `Permission denied (publickey)`. This is the same known limitation as R1, not evidence that anything is unpushed. |
| Ignored dependencies | `third_party/mbedtls` and `out/dotnet/**` were not modified. New build outputs went into fresh `recovery3-r2-*` directories only. |

No reset, clean, rebase, merge, stash, checkout or force-push was used.

## B. Upstream provenance

| Source | Identity | Use |
| --- | --- | --- |
| CPU Improvements | `E:\dev\guideXOSServer_CPU_IMPROVEMENTS`, `CPU_IMPROVEMENTS` at `95065ba2397d6725a6eeba8c13a65aadf22fc8d2` (CPU7C2 report). `1939b3b1` is the CPU7C2 implementation and `12403097`/`c290d203` are CPU7C1. HEAD equals `origin/CPU_IMPROVEMENTS`. | Read-only. |
| Main Integration | `E:\dev\guideXOSServer`, `main` at `1135bbb70510b98478b2e6d88bc0bc652e2c6c22` (S22R30), behind the remote `b22803be`. Two untracked S22R30 docs belong to another workstream. | Read-only; read for the neutral header and the FS/GS exit order |

**Concurrent upstream work.** During R2 the CPU Improvements worktree gained uncommitted CPU7C3 edits from another workstream (PIC acknowledge: `interrupts.cpp`, `interrupts.h`, `Makefile`, `nic.cpp`, `system_service_bridge.cpp`, and new `pic8259.h` and `test-amd64-pic-ack.ps1`). They were not touched.

Everything R2 copied is identical to the committed `95065ba2` blobs (`git diff HEAD` is empty for those paths). The CPU7C2 `interrupts.cpp` fragments that R2 reproduces were re-checked against `git show 95065ba2:kernel/core/interrupts.cpp`: the IRQ guard, the IRQ stub, IST publication and gate verification.

Files read in full: `docs/CPU_IMPROVEMENTS_CPU7C1.md` and `CPU7C2.md`; `exception_entry.asm`, `interrupt_stacks.h/.cpp` and `native_elf_fault.h`; the CPU7C2 parts of `interrupts.cpp`; and the test, probe and script. Also read: the R1 report and implementation.

| File | CPU7C2 blob | .NET R2 |
| --- | --- | --- |
| `kernel/arch/amd64/include/arch/interrupt_stacks.h` | `c8ed9e4a` | **`c8ed9e4a`, byte-identical** (the hosted script checks this) |
| `kernel/arch/amd64/exception_entry.asm` | `2dcf3d0d` | Adapted: a header, the build gate and three symbol renames only (§H) |
| `kernel/arch/amd64/interrupt_stacks.cpp` | from `1939b3b1` | Adapted: frame type, boot-stack foreign range, no diagnostic hooks |
| `tests/amd64_exception_entry_{test.cpp,probe.asm}`, `scripts/test-amd64-exception-entry.ps1` | from `1939b3b1` | Adapted and extended (§F) |
| `kernel/core/include/kernel/native_elf_fault.h` | from `12403097`/`1939b3b1` | Not copied. Its generic part is in `amd64_exception_frame.h` (§C). |

## C. Shared contract

### Neutral header: status

- **Main has one.** S22R29 (`ce4d4a98`) added `kernel/core/include/kernel/amd64_exception_contract.h` (`kernel::amd64_exception::NormalizedFrame`, blob `89adbe00`), and Main's `native_elf_fault.h` became an alias of it.
  - It has the same 176-byte layout and the CPU7C1-corrected error-code table.
  - It has **no CPU7C2 classifier** (only `normalized_frame_valid`: vector < 32 and a synthetic error equal to 0).
  - It names the CPU's last two words `userRsp`/`userSs` and says they exist only at CPL3. In 64-bit mode the CPU always pushes SS:RSP (Intel SDM 6.14), which is CPU7C2's view.
  - It carries Main's CPL3 recovery contract.
- **CPU Improvements has none.** The CPU7C2 frame, table and classifier still live in `native_elf_fault.h` next to the Native ELF policy.

.NET therefore adds `kernel/core/include/kernel/amd64_exception_frame.h` (`kernel::amd64_exception_entry`). It is the smallest generic contract:

- the frame;
- `kExceptionHardwareErrorCodeMask` and `exception_vector_has_hardware_error_code`;
- the selectors, derived from the shared `amd64_protected_task_contract.h` and `static_assert`ed to CPU7C2's literals;
- `classify_exception_frame` with its status names;
- canonical-address validation;
- the dispositions.

It uses its own namespace so it can never collide with Main's header.

| Contract item | Value | Enforcement |
| --- | --- | --- |
| Saved GPRs | 15: rax rcx rdx rbx rbp rsi rdi r8–r15 at 0–112 | `static_assert`; hosted push/pop-order checks |
| Vector | byte 120 | `static_assert`; asm `GXOS_FRAME_VECTOR 120` |
| Error code | byte 128. Hardware error code for 8, 10–14, 17, 21, 29, 30; synthetic 0 otherwise | Mask, classifier; independent table in the test; stub-shape checks |
| CPU frame | RIP 136, CS 144, RFLAGS 152, RSP 160, SS 168; 176 bytes | `static_assert` |
| Classification | vector < 32; error-word rules (#DF/#AC zero); CS 0x08 with SS 0x10/0, or CS 0x23 with SS 0x1B; RFLAGS bit 1 set, VM clear, bits 22–63 zero; canonical RIP/RSP | Same code as CPU7C2 |
| Dispositions | 0 resume, 1 recover, anything else fail-stop. .NET names `kExceptionDispositionFailStop = 2` explicitly. | asm, policy, test |

**Equivalence evidence** (hosted script §5):

- Against CPU7C2's `native_elf_fault.h`: field offsets, size, mask and dispositions are equal at compile time, the table is equal for vectors 0–63, and `classify_exception_frame` agrees on 114,240 swept frames. `CPU7C2_EQUIVALENCE checks=114304 failures=0`.
- Against Main's `amd64_exception_contract.h`: the layout literals match and `exception_has_error_code` matches the table for vectors 0–31. `MAIN_EQUIVALENCE checks=32 failures=0`.

**Upstream proposal.** CPU Improvements should publish one neutral header, for example `kernel/arch/amd64/include/arch/exception_frame.h`. It would contain the CPU7C2 frame (with `rsp`/`ss` names), the mask, the classifier and the dispositions. CPU7C2's `native_elf_fault.h`, Main's `amd64_exception_contract.h` and .NET's `amd64_exception_frame.h` would then each become an include plus their own policy. The .NET header is written to be replaced by that file without code changes beyond the namespace.

### Ownership

| Owner | R2 artifacts |
| --- | --- |
| CPU Improvements | `exception_entry.asm`, `arch/interrupt_stacks.h` (identical), `interrupt_stacks.cpp`, the IST assignment and the IRQ-stub shape. .NET carries adapted copies and must converge back. |
| Main Integration | Nothing new. The protected-task lifecycle is still not ported. |
| .NET Support | `amd64_exception_dispatch_policy.h` and `exception_dispatch.cpp` (the expected-PF policy), `amd64_exception_port_foundation.h` (TSS validation for the port profile), and the build gate |

## D. Implementation

### Files

| File | Status | Notes |
| --- | --- | --- |
| `kernel/arch/amd64/exception_entry.asm` | new (adapted) | 32 stubs, common, nested, secondary and emergency entries, the stacks and the state words. `%error` unless `GXOS_ENABLE_EXCEPTION_ENTRY_PORT`. |
| `kernel/arch/amd64/include/arch/interrupt_stacks.h` | new (identical) | Stack contract, layout/IST validators, canaries, `vector_ist()` |
| `kernel/arch/amd64/interrupt_stacks.cpp` | new (adapted) | Publication, layout report, canary query, the three fatal reporters, `gxos_amd64_irq_depth` |
| `kernel/arch/amd64/exception_dispatch.cpp` | new | `gxos_amd64_exception_dispatch`: reads CR2 first, builds the environment, calls the shared policy, reports and fail-stops. It defines the recovery words, which are always 0. |
| `kernel/core/include/kernel/amd64_exception_frame.h` | new | The neutral contract (§C) |
| `kernel/core/include/kernel/amd64_exception_dispatch_policy.h` | new | The whole dispatch decision, a pure function shared with the harness (§E) |
| `kernel/core/include/kernel/amd64_exception_port_foundation.h` | new | `build_tss` / `validate_tss` for the CPU7C2 IST table. The R1 header is untouched. |
| `kernel/core/interrupts.cpp` | modified | Port-profile code only, all under `#if defined(GXOS_ENABLE_EXCEPTION_ENTRY_PORT)`. Production tokens are unchanged (§G). |
| `kernel/Makefile` | modified | `EXCEPTION_ENTRY_PORT` switch and source filtering |
| `tests/amd64_exception_entry_test.cpp`, `tests/amd64_exception_entry_probe.asm`, `scripts/test-amd64-exception-entry.ps1` | new (adapted, extended) | §F |

### Assembly

The entry is CPU7C2's, unchanged in every instruction. For a .NET reader:

- **Stubs.** Error-code vectors (8, 10–14, 17, 21, 29, 30) do `push N; jmp`. All others do `push 0; push N; jmp`. Vectors 2, 8 and 18 jump to `gxos_amd64_emergency_common`; the rest jump to `gxos_amd64_exception_common`. #MF (16) has no error code; #AC (17) and #CP (21) do.
- **Common entry.**
  - It pushes 15 GPRs, runs `cld`, then `mov r12,rsp`.
  - It checks the latch, the depth and whether the frame is already on the exception stack, all before any stack switch.
  - It claims depth 1 and records the active frame.
  - It moves RSP to the 16-aligned top of `gxos_exception_stack` minus 32 bytes (shadow space), with RCX = frame, then calls the dispatcher and then the canary check.
- **Resume.** `mov rsp,r12`; release the active frame and depth; 15 pops; `add rsp,16`; IRETQ.
- **Recovery.** Switch to the recorded RSP, release, jump. The recovery words are 0 in .NET, so this path fail-stops.
- **Anything else, a corrupt canary or a zero continuation.** `cli; hlt` with depth still claimed.
- **Nested entry.** `lock cmpxchg` on the latch, then a report on the nested-fatal stack, then a fail-stop. It never writes the interrupted stack.
- **Emergency entry (NMI, #DF, #MC).** It stays on its IST stack, claims the latch, reports and halts without IRETQ. An NMI during another fatal path is counted and IRETQs. Any other secondary fatal halts silently.
- **FS/GS.** The entry never loads FS/GS selectors, never touches their base MSRs and never runs SWAPGS (assembly check and runtime check, §F).

### Stacks, TSS and IDT (port profile only)

| Entry | Gate IST | Stack | Size |
| --- | --- | --- | --- |
| PIC IRQ 32–47 | 1 | `gxos_amd64_irq_stack` | 16 KiB |
| Ordinary exceptions (0–31 except 2, 8, 18) | 0 | frame on the interrupted stack, C++ on `gxos_exception_stack` | 16 KiB |
| Rejected nested exception | (software) | `gxos_amd64_nested_fatal_stack` | 8 KiB |
| NMI (2) | 2 | `gxos_amd64_nmi_stack` | 8 KiB |
| #DF (8) | 3 | `gxos_amd64_double_fault_stack` | 8 KiB |
| #MC (18) | 4 | `gxos_amd64_machine_check_stack` | 8 KiB |
| Future CPL3 exit | 0 (TSS RSP0) | none in R2; RSP0 stays 0 | — |

IST5–IST7 are 0. Each stack is page aligned, with one **mapped** 4 KiB separator before it and one after the last. These are not guard pages, and overflow is detected after the fact by the 8-word canaries.

Order in `gdt_init` (port):

1. `interrupt_stacks::prepare_and_publish` validates the linked layout. It checks alignment, the contract sizes, no overlap, the separators, and no overlap with the boot stack. It then writes the canaries and computes IST1–7.
2. `amd64_exception_port::build_tss`.
3. `validate_gdt` (R1, unchanged) plus `amd64_exception_port::validate_tss`. That checks the reserved fields, RSP1/RSP2 = 0, IOPB closed and **RSP0 = 0**. IST1–4 must be present, 16-aligned, equal to the published table and distinct; IST5–7 must be zero.
4. LGDT, LTR, then the R1 readback checks and the port TSS validation again.

Any failure prints `[EXC] exception-entry-port=FAILED stage=… reason=…` and halts before any gate exists.

`init()` (port):

- It installs the 32 exception gates with `vector_ist(v)` and the 16 PIC gates on IST1.
- Vector 14 is `exception_stub_14`; `page_fault_stub` is not compiled.
- After LIDT and before STI, `exception_port_verify_idt` checks:
  - SIDT;
  - every gate 0–47 (offset, selector 0x08, type 0x8E, IST, reserved);
  - that every exception stub lies inside `gxos_amd64_exception_entry_begin..end`;
  - **that every gate 48–255 is not present, which includes 0x80**;
  - the TSS against both `ist_table_matches` and the port validator.

It prints the CPU7C2 `[CPU7C2] interrupt-stacks=verified …` line and `[EXC] exception-entry-port=installed … gate0x80=absent cpl3-entry=disabled recovery=none`. Any mismatch halts.

### PIC compatibility

The port uses CPU7C2's (and Main S22R28's) Microsoft x64 IRQ stub: 9 volatile pushes, `sub $32`, `cld`, `mov ecx,N`, call, then the mirror image and IRETQ.

`irq_dispatch` gains CPU7C2's depth check and IRQ-stack canary check, which fail-stop through `gxos_amd64_irq_nesting_fatal`. These things are unchanged:

- PIC remap, masks and EOI (after the handler, as before);
- interrupt gates, so IF stays 0 during dispatch;
- handler registration;
- the STI point.

There is no LAPIC, IOAPIC, AP, SMP or preemption work.

**Pre-existing production defect (unchanged by request).** The production MinGW IRQ stub reserves `sub $40`. On entry the CPU leaves RSP at 8 mod 16, and 72 bytes of pushes make it 0 mod 16, so `sub $40` calls `irq_dispatch` with RSP at 8 mod 16. That violates the Microsoft x64 ABI, and the stub also has no `cld`. Main S22R28 (`14be308b`) changed exactly these lines from `sub/add $40` to `$32`, and CPU7C1 added `cld`.

The kernel is built with `-mno-sse`, which is probably why this has stayed latent. It should be corrected in production when the port profile is guest-qualified, not silently in R2.

### Build gate

| Profile | How | Contents |
| --- | --- | --- |
| Production | `EXCEPTION_ENTRY_PORT` unset or 0 | Unchanged from R1. `exception_entry.asm`, `exception_dispatch.cpp` and `interrupt_stacks.cpp` are **filtered out of the source lists**, not compiled empty, so no new objects and no `.rdata$zzz` idents enter the link. |
| Exception-entry port | `make … EXCEPTION_ENTRY_PORT=1` | Adds `-DGXOS_ENABLE_EXCEPTION_ENTRY_PORT` to CFLAGS **and** ASFLAGS, and adds the three port sources |
| Guard rails | Makefile, C++ and NASM | `$(error)` for: a value other than 0/1; non-amd64; combination with `CPL3_DIAGNOSTIC=1`; the define smuggled through `EXTRA_CFLAGS`. `#error` in `interrupts.cpp` for non-amd64, for the CPL3 combination and for a non-MinGW ABI. `%error` in the asm without the define. |

The port profile cannot be combined with the R1 CPL3 diagnostic in R2. That combination would need the CPU7C2 IST table together with the RSP0 transition stack and the 0x80 gate, which is lifecycle work (§K).

## E. NativeAOT compatibility

### Historical contract (from source)

- **Hook.** `kernel::interrupts::set_expected_page_fault_handler(h)` / `clear_…` / `dispatch_expected_page_fault(cr2, error, rip, &resume)`, in `interrupts.h`. The header says the hook is "used only by bounded VM tests" and "Normal boots never install this hook."
- **Only installer.** `kernel/core/native_virtual_memory_qemu_test.cpp`, compiled with `GXOS_NATIVE_VIRTUAL_MEMORY_QEMU_TEST`. This is the NativeAOT PAL virtual-memory adapter probe.
  - It arms one fault: address, write and protection bits, and instruction length.
  - It calls a helper with exactly one faulting `mov` in kernel text, and accepts iff the fault is armed, CR2 matches, W matches and P matches.
  - It returns `faultRip + length`, and disarms only after the helper returns.
  - It does not check the RIP or U, and it is not one-shot.
- **No other user.** The managed runtime, the runtime pack and `nativeaot_application.cpp` use no page-fault hook; a repository-wide search finds no other CR2 consumer. NativeAOT's TLS bridge (`kGsBaseMsr = 0xC0000101`, `installTls`) depends only on the GS base being preserved.
- **Old path.** `page_fault_stub`, MinGW variant, runs on the interrupted stack:
  - It saves 9 volatile GPRs, then `sub $40` (aligned, because the error code makes the CPU frame 48 bytes).
  - It calls `exception_dispatch(14, error, rip, rflags)`. That reads CR2, then:
    - hook accepts → return the resume RIP;
    - otherwise → `handle_page_fault()` prints and halts.
  - A non-zero return is written over the saved RIP, then the stub pops, runs `add $8` and IRETQ.
  - A zero return goes to `cli; hlt`.
  - There is no `cld`, no frame check and no RIP check.

### New path (port profile)

Vector 14 → `exception_stub_14` → `gxos_amd64_exception_common` (exception stack, DF=0) → `gxos_amd64_exception_dispatch` → `decide_exception`.

`gxos_amd64_exception_dispatch` captures CR2 first. The environment's hook is **the same `dispatch_expected_page_fault` function**, so old and new paths consult the identical hook.

`decide_exception` resumes only if every step passes:

1. The frame classifies as valid.
2. The vector is 14. Anything else is `UnhandledVector`, a fail-stop.
3. CS = 0x08. CPL3 origin is unsupported in R2.
4. `gxos_amd64_irq_depth == 0`. Faults during PIC dispatch are refused, as CPU7C2 refuses Native ELF recovery there.
5. The error code contains only P, W and I/D. U, RSVD, PK, SS, SGX and the high bits are refused.
6. CR2 is canonical.
7. The hook exists and returns true, called exactly once with (CR2, frame error code, frame RIP).
8. The resume is non-zero, canonical, inside `__guidexos_native_executable_start..end` (the kernel image .boot–.text), and ≠ the faulting RIP.
9. Then and only then `frame->rip = resume`, and the disposition is resume. The asm IRETQs with every GPR, RSP, RFLAGS, CS and SS as the CPU saved them.

Any failure fail-stops with `[PageFault] …` (the legacy first line) and `[EXC] … outcome=<reason> action=fail-stop`. The policy writes the frame in exactly one place (script check), and never returns the recovery disposition.

**Agreement and tightening.** For every input the existing hook can accept, the old and new paths produce the same hook arguments, resume RIP, GPRs, RFLAGS and RSP (§F). Steps 3–6 and 8 are fail-closed tightenings. None of them rejects anything the QEMU probe hook can accept: its faults are CPL0 kernel reads and writes of canonical addresses, its resumes are in kernel text and it is never called from IRQ context.

One forward-compatibility note: a future NativeAOT hook that resumes **inside a managed image** (outside kernel text) would be refused by step 8. The allowed range must then be extended to registered trusted code images, deliberately.

No managed exception translation, no general recovery, and no user-mode exception handling are claimed.

### Stop condition

The brief required stopping before the new vector-14 path if the old contract could not be preserved. It is preserved (§F), so the port profile installs `exception_stub_14`. The production profile still uses `page_fault_stub`.

## F. Hosted tests

Toolchain: MinGW-w64 `g++` 15.2.0, NASM 2.16.03, binutils 2.46, PowerShell 7.

### `scripts/test-amd64-exception-entry.ps1`

```
pwsh -NoProfile -File scripts/test-amd64-exception-entry.ps1 -OutputDirectory <dir> `
  -ProductionObjDir <prod>\obj -PortObjDir <port>\obj `
  -ProductionKernel <prod>\bin\kernel.elf -PortKernel <port>\bin\kernel.elf
```

The final run used the built objects and kernels from §G, with output in `E:\CodexArtifacts\guideXOSServerV1.1_DOTNET_SUPPORT\recovery3-r2\hosted-final`:

```
checks=4212 failures=0                          (harness: real assembly + policy)
CPU7C2_EQUIVALENCE checks=114304 failures=0
MAIN_EQUIVALENCE checks=32 failures=0
UPSTREAM interrupt_stacks.h identical=True
HARNESS_CHECKS=4212 HARNESS_FAILURES=0
SCRIPT_CHECKS=201 SCRIPT_FAILURES=0
PRODUCTION_KERNEL_SHA256=47A45D091D1A3A463410691924655D3A19150BCA32749BF5ADAEFD38629F068F
PORT_KERNEL_SHA256=923B66A764E4B00AAFFA284CA49A2D61118AC61666978B1BAC45B7496B9CAF89
AMD64_EXCEPTION_ENTRY_HOSTED=PASS total_checks=4413
```

The 201 script checks cover:

- the asm refusing to assemble without the define;
- the legacy stub text and the `exception_dispatch` case-14 shape;
- the emitted and linked assembly (all 32 stub shapes and targets; common, nested, secondary and emergency entries; no FS/GS/MSR/SWAPGS in the entry);
- the linked stack symbols;
- upstream equivalence;
- six `make` gate runs: a value of 2, the CPL3 combination, the smuggled define and x86 are each rejected, and the default and port profiles are accepted;
- the Makefile filtering;
- source gates: no `gxos_amd64_enter_user` caller, no 0x80 gate or `0xEE`, verification before STI, the dispatcher using the existing hook, no recovery disposition, a single frame write;
- protected paths unchanged since `7431fe28`: `nativeaot_application.*`, `native_virtual_memory_qemu_test.cpp`, `interrupts.h`, `syscall.cpp`, `protected_task.asm`, the R1 headers, `runtime/`, `tools/dotnet/runtime-pack`, `samples/managed`;
- the GS-base bridge still present;
- built artifacts:
  - production IRQ stubs `sub rsp,0x28` without `cld`, and `page_fault_stub` present;
  - port IRQ stubs `sub rsp,0x20; cld; mov ecx,N`, with no `page_fault_stub` and no inline exception stubs;
  - the port `exception_entry.o` disassembling identically to the hosted object;
  - the kernel symbol sets: 32 vs 0 exception stubs, the twelve port symbols, `page_fault_stub` only in production, and no CPL3 entry/exit symbols in either kernel.

The harness is compiled with `g++ -std=c++14 -O2 -Wall -Wextra -Werror -DGXOS_BARE_METAL -mno-red-zone -fno-exceptions -fno-rtti`. It links:

- the production `exception_entry.asm`, assembled with `-DGXOS_ENABLE_EXCEPTION_ENTRY_PORT`;
- the probe;
- the legacy `page_fault_stub`, which the script extracts verbatim from `interrupts.cpp`, after checking that it equals the R1 text line for line.

| Group | Coverage |
| --- | --- |
| CPU7C1 (kept) | Classification of all 32 vectors against an independent table (#MF none, #AC/#CP present). Frame validation incl. shifted #MF/#AC/#CP frames. Resume of the 29 ordinary vectors with DF 0 and 1: frame address, all 15 GPRs saved and restored, saved RSP, DF clear in the dispatcher, dispatcher entry RSP 8 mod 16 at the exact shadow-space placement, exact IRETQ cleanup, DF restored, depth/active frame during and after. Recovery and its stack. Fail-stop for recovery without a continuation and for unknown dispositions. |
| CPU7C2 layout | The linked stacks are valid, aligned, sized, disjoint and inside the separated block; the state words are off-stack. Rejection of: a shared IRQ/exception stack, misalignment, a wrong size, a missing separator and a foreign overlap. The IST1–4 table, with rejection of the pre-CPU7C2 IST1, a missing NMI IST, #DF sharing NMI, and IST6 in use. `vector_ist` for all 256 vectors. Canary write and corruption detection. |
| Exception during IRQ | #BP/#GP/#PF taken on the real IRQ stack: frame on the IRQ stack, dispatcher on the exception stack, every live IRQ word unchanged, exact resume |
| Nested rejected | Three outer/nested pairs raised from inside the dispatcher: fail-stop, never resumed, one report naming the active frame, active and dispatcher frames intact, report and halt on the nested-fatal stack, latch. Also: depth 0 with the frame on the exception stack, a pre-claimed depth, and a corrupt canary. |
| Emergency | NMI/#DF/#MC with DF 0 and 1: no dispatch, one report, frame at the IST top, GPRs, DF clear, 16-aligned call with shadow space, report and halt on its own IST, latch. NMI during fatal (counted, IRETQ, full restore). Secondary #DF/#MC/#GP/#BP after the latch (silent, first latch kept). |
| .NET dispatch policy | All 32 vectors through `decide_exception`: only #PF resumes and only on an accepted hook; never the recovery disposition; RIP/hook untouched otherwise. Seven malformed-frame classes rejected with the frame untouched and no hook call. Every outcome named. |
| .NET expected PF: positive | Four inputs the QEMU hook supports (NP read, NP write, RO write, protection read), through **both** the legacy stub and stub_14 + policy. Each path calls the hook exactly once with identical CR2/error/RIP. The RIP is replaced by exactly faultRip+2. The policy never writes CS/SS. GPRs, RFLAGS and RSP are identical after both paths. No claim is left. DF is clear and the ABI is aligned. |
| .NET expected PF: negative | 14 cases (below), plus invalid frames through the real stubs (host CS; a #PF entered without its error word), double handling (one-shot hook: the first delivery is accepted once, the second fail-stops), and no hook installed |
| .NET FS/GS | FS/GS selectors and the GS-based TEB self pointer are unchanged across resume of #BP/#GP/#PF and across an accepted expected PF |

Negative expected-PF cases. Each one asserts fail-stop, the named outcome, the exact number of hook calls, an unreplaced RIP, and that the claim is kept. "old" means the legacy stub was executed too and also refused to resume.

| Case | Outcome | Old path |
| --- | --- | --- |
| Wrong CR2 | hook declined | halts |
| Wrong error code (W, P) | hook declined | halts |
| Wrong faulting RIP, strict hook | hook declined | halts |
| Missing recovery target (true, 0) | resume missing | halts (stub `jz`) |
| Noncanonical recovery target | resume noncanonical | *would resume*: tightened |
| Recovery target outside kernel text | outside text | *would resume*: tightened |
| Wrong faulting RIP outside text, QEMU-model hook | outside text | *would resume*: tightened |
| Recovery target = faulting RIP (re-fault loop) | resume is fault RIP | *would loop*: tightened |
| Noncanonical CR2 | CR2 noncanonical | tightened |
| U bit / RSVD bit in the error code | error unsupported | tightened |
| CPL3 origin | user origin | tightened |
| Fault during PIC dispatch | during IRQ | tightened |

**Harness limits.**

- It runs at CPL3 on Windows, so the frame's CS/SS are the host's. In policy mode the fixture substitutes 0x08/0x10 (or 0x23/0x1B) for the decision only, then restores them, and checks that the policy never wrote them.
- CR2 is injected.
- IST switches are simulated by the harness moving RSP.
- Fail-stop paths end at their real `cli`, which raises a privileged-instruction exception that a vectored handler maps to the harness. It recognizes only the production fail-stop labels and the legacy stub's own `cli`.
- **This is hosted execution of the real assembly, not processor exception delivery.**

### Mutations (all must build and then fail)

| Mutant | Result |
| --- | --- |
| asm: no depth guard | 1 failure |
| asm: no latch guard | 6 failures |
| asm: IRQ stack aliased to the exception stack (shared-stack aliasing) | 1,253 failures |
| asm: emergency path resumes | 12 failures |
| asm: latch claimed with XCHG instead of LOCK CMPXCHG | 2 failures |
| asm: no exception-stack canary check | 1 failure |
| asm: old #MF error-code classification (error-code table) | crash 0xC0000005 |
| asm: no `cld` | 36 failures |
| asm: resume drops 8 instead of 16 bytes (stack cleanup) | crash 0xC0000005 |
| asm: #PF stub without its error word (.NET) | crash 0xC0000005 |
| policy: no kernel-text check on the resume RIP | crash 0xC0000409 |
| policy: resume may equal the faulting RIP | crash 0xC0000409 |
| policy: hook decline ignored | 5 failures |
| policy: no frame classification | 13 failures |
| policy: no IRQ-context check | 6 failures |
| policy: no CPL3-origin check | 6 failures |
| policy: no CR2 check | 2 failures |
| policy: any vector resumes | 31 failures |

Every mutant built, and all 18 were detected at run time. The script fails if a mutant does not build or passes.

A crash exit counts as detection. `0xC0000005` is an access violation from a wrong resume; `0xC0000409` is a fail-fast after one.

### Other suites

| Suite | Result |
| --- | --- |
| `scripts/test-amd64-privilege-foundation.ps1` (R1, unmodified) with the R2 production objects and kernel | PASS: `SCRIPT_CHECKS=78 LOGIC_CHECKS=349`, `total_checks=427`. In the production-only configuration there are no diagnostic-kernel checks, so the figure differs from R1's 436, which included the CPL3 diagnostic artifacts. The production kernel hash matches R1. |
| `scripts/test-amd64-protected-task-contract.ps1` (shared S22R28, unmodified) | PASS (exit 0) |

## G. Build qualification

All builds were fresh and isolated under `out\dotnet\c188-external-app-identity\recovery3-r2-*-20261129T161936Z`, from the R2 working tree on `7431fe28`. They used the recovered dependency profile (Mbed TLS 4.1.0 / TF-PSA-Crypto 1.1.0 from `cac8f3d6`) and PowerShell 7.

| Build | Command | Result |
| --- | --- | --- |
| Production kernel | `pwsh -NoProfile -File scripts/dotnet/build-c188-production-kernel.ps1 -BuildRoot out\dotnet\c188-external-app-identity\recovery3-r2-kernel-20261129T161936Z` (unmodified script, 49 production features) | **PASS.** All script checks passed. `kernel.elf` is 2,390,400 bytes, **SHA-256 `47A45D091D1A3A463410691924655D3A19150BCA32749BF5ADAEFD38629F068F`, byte-identical to RECOVERY3-R1.** 425 warnings, the same count as R1; none in R2 files. |
| Exception-entry port kernel (link only, never booted) | `mingw32-make -C kernel ARCH=amd64 EXCEPTION_ENTRY_PORT=1 BUILD_DIR=../out/dotnet/c188-external-app-identity/recovery3-r2-excport-20261129T161936Z EXTRA_CFLAGS=<the same 49 -D features> -B` (PATH without `sh.exe`, as the production script does) | **PASS.** Exit 0, 425 warnings, none in R2 files. `kernel.elf` is 2,417,808 bytes (+27,408), SHA-256 `923B66A764E4B00AAFFA284CA49A2D61118AC61666978B1BAC45B7496B9CAF89`. |
| Managed NativeAOT production | `pwsh -NoProfile -File scripts/dotnet/build-c188-production-nativeaot.ps1 -BuildRoot out\dotnet\c188-external-app-identity\recovery3-r2-nativeaot-20261129T161936Z` | **PASS.** `HostLogProof.elf` SHA-256 `2B616CF294E39B94586301F2360C0FBCB50C7127FF1C058E8DCBC576448C02C9`, 2,183,168 bytes, the same size as R1/RECOVERY2C. |

**Production identity.** Every object of the production build is byte-identical to R1's, including `core/interrupts.o` and `arch/syscall.o`, and the object set is the same. The resulting `kernel.elf` hash is identical. The production execution path is therefore unchanged at the binary level, not merely by inspection.

**NativeAOT identity.** The image hash differs from R1 (`D9986182…`). After normalizing the MSVC anonymous-namespace hash, `HostLogProof.map` differs from R1's only in the link timestamp and the linker's temporary-file GUIDs. Every section and symbol address is identical. This is the known missing `/Brepro` metadata, not executable change, and the managed build consumes no file changed in R2.

**Symbols and relocations.** The hosted script checks the kernel symbol tables (§F). In the linked harness every stub, entry and stack relocation resolves to the expected symbol. The port kernel's `exception_entry.o` disassembly, including relocations, equals the hosted object's.

**Dependencies.** MinGW-w64 g++ 15.2.0, NASM 2.16.03, GNU binutils 2.46, PowerShell 7, and the Mbed TLS 4.1.0 / TF-PSA-Crypto 1.1.0 profile reconstructed in RECOVERY2/`cac8f3d6` (unchanged).

## H. Deviations from CPU Improvements

| Area | CPU7C2 | .NET R2 | Why |
| --- | --- | --- | --- |
| Activation | Always on | `EXCEPTION_ENTRY_PORT=1` only. Asm `%error`, Makefile and C++ guards. | Production must keep its behaviour until guest qualification |
| Dispatcher symbol | `gxos_native_exception_dispatch(const NativeExceptionFrame*)` | `gxos_amd64_exception_dispatch(ExceptionFrame*)` | No Native ELF runtime in .NET. Non-const because an accepted expected PF edits RIP (CPU7C1's self-test intercept also edits RIP). |
| Recovery words | `gxos_native_fault_recovery_rsp/rip` (Native ELF continuation) | `gxos_amd64_exception_recovery_rsp/rip`, always 0, never selected | No continuation exists in .NET R2; the asm path is kept verbatim so it can converge |
| Dispatcher policy | Native ELF recovery, CPU7C1/CPU7C2 self-test intercepts, else fail-stop | Expected-PF resume only, else fail-stop (§E) | .NET's only authorized recovery |
| Frame header | `native_elf_fault.h` | `amd64_exception_frame.h`, same layout, table and classifier; `FailStop = 2` named | §C. A neutral header is proposed upstream. |
| `interrupt_stacks.cpp` | Foreign range = TSS RSP0 stack; diagnostic hooks | Foreign range = boot stack; no `STACK_ISOLATION_DIAGNOSTIC` | The port cannot link RSP0 (no CPL3 combination). The guest-only diagnostics are not ported. |
| TSS | IST fields written, then `ist_table_matches` | Built by a port validator before LTR, after LTR and after LIDT (RSP0 must be 0, distinct IST1–4, IST5–7 zero); R1's validator untouched for production | R1 fail-closed policy extended to the CPU7C2 table |
| IDT verification | Gate IST values and the TSS | Plus SIDT, offsets, selector, type and reserved for 0–47, stub range, and **every gate 48–255 absent (incl. 0x80)** | No user-exit gate may appear by accident |
| 0x80 gate | Installed in the CPL3 lane | Never; the CPL3 combination is a build error | Lifecycle not ported |
| SysV IRQ stub | Present | Port profile is MinGW-only (`#error`) | The .NET kernel is MinGW; the exception entry is Microsoft x64 only |
| Probe IDT (CPU7B3) | Uses `vector_ist` | Not present in .NET | Not ported |

## I. Residual risks

- **Guest-unverified.** No real #PF, NMI, #DF or #MC was delivered to the port kernel. There is no evidence yet that the port profile boots, reaches the desktop or runs NativeAOT applications. Real IST switching, real TSS IST reads and real IRETQ from IST1 are untested in .NET.
- **Mapped separators, not guard pages.** An overflow is detected afterwards by a canary, and only at the next check (after each dispatch). The kernel's identity alias also maps every stack writable.
- **Fatal paths** use polled serial output only. They are hosted-tested, not guest-tested. #DF and #MC were never raised in any guest, even upstream. NMI is fatal in every state.
- **IRQ nesting** is detected after IST1 has already been reloaded. Prevention relies on IF=0 during dispatch.
- **Production is unchanged, including its limits.**
  - Every vector except 14 still has a not-present gate, so any #GP/#UD/#DE triple-faults.
  - The IRQ stub's 8-byte call misalignment and missing `cld` remain (§D).
  - The port profile fixes all three but is not qualified.
- **Expected-PF tightening** may need a deliberate extension for a future managed-image resume (§E).
- **Task lifecycle is incomplete.** There is no RSP0 transition stack, no 0x80 gate, no protected-task lifecycle, no task address space, no frame owner and no context-switch ABI fix. The CPL3 and port profiles cannot be combined.
- **Cross-branch FS/GS exit order** (§12 of the brief):
  - Main fixed it in S22R29 `ce4d4a98`: the exit stub now reloads `0x10` into DS/ES/FS/GS **before** the two `wrmsr` (IA32_FS_BASE, IA32_GS_BASE).
  - **CPU Improvements `95065ba2` is not fixed.** Its `protected_task.asm` lines 166–184 still `wrmsr` FS/GS base, call the dispatcher, then `mov fs, ax` / `mov gs, ax`, which zeroes the restored bases.
  - .NET keeps its R1 correction (bases rewritten after the selector reload; R1 asm check still passes).
  - Minimal upstream patch for CPU Improvements: move its `mov ax,0x10` / `mov ds..gs, ax` block (lines 180–184) to directly after the `cld` that follows the 15 GPR pushes. That puts it before the FS-base `wrmsr`, matching Main `ce4d4a98` lines 205–218, with no other change.
  - Keep this visible for the lifecycle port.

## J. Git synchronization

Generated kernels, objects, managed artifacts and hosted outputs under `out/` and `E:\CodexArtifacts` are not committed. Only source, tests, scripts and this report are.

See the Git closeout section at the end of this report for the commit IDs and the push result.

## K. Next milestone — memory-owner and task-address-space seam (bounded)

**RECOVERY3-R3A** is hosted only, adds no new execution path, and needs no QAC.

1. Port Main S22R28/S22R29 `physical_frame_owner.{h,cpp}` and `task_address_space.{h,cpp}` unchanged where possible. Use a .NET `FrameOwner::TaskArena` provider: one contiguous reservation from `address_space.cpp` at init, instead of BootInfo v3.
2. Port `tests/amd64_memory_foundation_test.cpp` and its script. Show:
   - frame ownership transitions and double-free and foreign-owner rejection;
   - task-root CR3 construction that shares the kernel half;
   - mapping of user pages U/S=1 only inside the task range;
   - teardown returning every frame.
3. Keep it behind a new switch, separate from both `EXCEPTION_ENTRY_PORT` and `CPL3_DIAGNOSTIC`. No CR3 load, no user mapping in the live tables, no RSP0 arming.
4. In parallel, as a separate authorized step: guest-qualify `EXCEPTION_ENTRY_PORT=1` in QEMU/QAC, then adopt it (and the IRQ-stub fix) as the production default.
5. Only after both: RECOVERY3-R3B. That is `protected_task.cpp`, the RSP0 transition stack combined with the CPU7C2 IST table, the 0x80 gate, the FS/GS-correct exit, and the context-switch ABI fix.

## Final engineering questions

1. **Does .NET Support now contain the corrected CPU7C2 exception-entry infrastructure?** Yes, in the opt-in `EXCEPTION_ENTRY_PORT=1` profile. The entry is CPU7C2's, instruction for instruction (three symbol renames), and the stack contract header is byte-identical. The production profile does not include it.
2. **Are all 32 vector frames and error-code contracts correct?** Yes, by hosted evidence.
   - The shape of every stub is checked, as is its target.
   - The classification is checked against an independent table; #MF has no error code, #AC and #CP have one.
   - All 29 ordinary vectors are executed through resume with full frame, GPR, DF, alignment and cleanup checks.
   - The three emergency vectors are executed through their halt path.
   - The classifier agrees with CPU7C2 on 114,240 frames.
3. **Are IRQ, exception, NMI, #DF and #MC stack ownership rules compatible with CPU Improvements?** Yes: IST1 IRQ, IST0 plus the software exception stack, the nested-fatal stack, IST2 NMI, IST3 #DF, IST4 #MC and IST5–7 unused. The layout header is identical, and the gates and TSS are verified against it at boot. There is one extra .NET rule: no other gate may be present.
4. **Does the new dispatcher preserve NativeAOT's expected-PF behavior?** Yes, for every input the existing hook can accept: same hook, same arguments, same resume, same register and stack state. The new path is strictly fail-closed elsewhere (§E). Not guest-verified.
5. **Is the normal production execution path unchanged?** Yes, at the binary level: the production `kernel.elf` is byte-identical to RECOVERY3-R1 (`47A45D09…068F`), with every object identical. Its known limitations are unchanged too: not-present gates except #PF, and the IRQ-stub alignment (§I).
6. **Can the opt-in diagnostic build safely initialize without permitting CPL3 execution?**
   - By construction and build evidence: it links no CPL3 entry or exit, no 0x80 gate and no RSP0 stack, and it verifies that no gate beyond 0–47 exists before STI.
   - It cannot be combined with `CPL3_DIAGNOSTIC`.
   - Whether it initializes on a real CPU has not been tested.
7. **Which shared interfaces still need upstream convergence?**
   - a neutral exception-frame header (§C);
   - the dispatcher and recovery symbol names;
   - CPU Improvements' FS/GS exit order (§I);
   - a shared, validated TSS builder for the CPU7C2 table;
   - `interrupt_stacks.cpp`'s foreign-range input (a parameter instead of a hard-coded RSP0);
   - the IRQ-stub fix for .NET production.
8. **What is the smallest safe next step toward S22R28 protected-task lifecycle integration?** RECOVERY3-R3A (§K): the frame owner and task address space with hosted tests only. Guest qualification of this port profile runs as a separately authorized step.
9. **Are all commits safely synchronized with GitHub?** See the Git closeout section below.

## Git closeout

- **Implementation commit:** `71d798c1` "RECOVERY3-R2: integrate CPU7C2 exception entry behind EXCEPTION_ENTRY_PORT".
  - It contains the source, tests, script and this report.
  - `git diff --cached --check` was clean.
  - The committed `arch/interrupt_stacks.h` blob is `c8ed9e4a`, identical to CPU Improvements.
- **Closeout commit:** this section.
- **Push: failed from this shell.** `git push origin dotnet-recovery2` returned `fatal: Could not read from remote repository` (SSH publickey), the same limitation as R1. HTTPS `git ls-remote` afterwards still shows `refs/heads/dotnet-recovery2 = 7431fe28`.
- **Pending local commits:** `71d798c1` and this closeout commit, both on `dotnet-recovery2`. They are preserved locally. Nothing was force-pushed or rewritten, and no other branch was touched.
- **Owner action:** from a terminal with working GitHub credentials, run `git -C E:\dev\guideXOSServer_DOTNET_SUPPORT push origin dotnet-recovery2`. Then confirm with `git ls-remote origin refs/heads/dotnet-recovery2`.
- Per the brief, the next milestone (RECOVERY3-R3A) must not start until the owner confirms synchronization.
