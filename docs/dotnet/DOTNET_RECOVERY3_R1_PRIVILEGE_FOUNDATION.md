# DOTNET_RECOVERY3-R1 — S22R28 Protected-Task Foundation: AMD64 Privilege Contracts and TSS Integration

November 28, 2026 (Pacific)

## Outcome

**A — `DOTNET_RECOVERY3_R1_FOUNDATION_ACCEPTED`.**

The .NET Support kernel now installs the shared Main S22R28 / CPU Improvements GDT/TSS layout on the bootstrap CPU. It validates that layout before and after loading it, and it halts if any check fails. The shared contract header is byte-identical to Main and CPU Improvements. The adapted entry/exit assembly is assembled and linked only in an opt-in CPL3 diagnostic profile, and nothing in any profile can enter CPL3.

The hosted regression passes (436 checks, 0 failures), and three deliberate mutations are each caught. The production kernel, the diagnostic-profile kernel and the managed NativeAOT production build all pass.

**No guest qualification is implied.** Nothing here ran on a processor. No QEMU boot or QAC reservation was made.

## A. Starting Git state

| Item | Value |
| --- | --- |
| Repository | `E:/dev/guideXOSServer_DOTNET_SUPPORT` |
| Branch / HEAD | `dotnet-recovery2` at `cac8f3d6fb949971e460b6f767c633e07249769c` ("adopt Main's Mbed TLS 4.1.0 / TF-PSA-Crypto 1.1.0 profile") |
| Upstream | `origin/dotnet-recovery2` = `cac8f3d6`, confirmed with HTTPS `git ls-remote` on GitHub. Ahead/behind 0/0. |
| Recovery commits present | `2b2113fb`, `4c334ab3`, `da070af8`, `cac8f3d6`, all on the remote |
| `v1.1_DOTNET_SUPPORT` | Untouched at `97dc7b0d`, both locally and on GitHub |
| Worktree at start | Clean (`git status --short` empty) |
| Ignored dependencies | `third_party/mbedtls` (the bootstrap-reconstructed tree from RECOVERY2), `third_party/stb` (tracked blob), and `out/dotnet/**` build roots. None were modified. New outputs went into fresh directories only. |
| Remote heads observed | `main` = `ab212fd4`, `CPU_IMPROVEMENTS` = `38693e65`. Main has advanced since RECOVERY2, but S22R28 `14be308b` is still an ancestor. |
| Prior identities | Production kernel `9C50B233…22ACC` (RECOVERY2C, reproducible). Managed `HostLogProof.elf` `AD7027D1…` / `F0120D66…` (not byte-reproducible; see RECOVERY2). |

No reset, clean, rebase, stash or checkout was used.

Reports read: `DOTNET_RECOVERY2_BUILD_AND_PROTECTED_TASK_PORT_PLAN.md` (including the RECOVERY2b/2c continuations and the Mbed TLS re-baseline), `DOTNET_ISOLATION1_AMD64_USER_TASK_CONTAINMENT.md`, `NATIVEAOT_ARCHITECTURE_AND_APPLICATION_ISOLATION_REVIEW.md`, and CPU Improvements `CPU_IMPROVEMENTS_CPU7C1.md`.

## B. Upstream comparison

| Source | Identity |
| --- | --- |
| Main Integration S22R28 | `14be308b7282a2131b0f124eeccd662a5378014d` (read from this repository's object store) |
| CPU Improvements | `E:\dev\guideXOSServer_CPU_IMPROVEMENTS`, branch `CPU_IMPROVEMENTS`, HEAD `38693e65b85d97b3cb17d38b86afbc77b86c21d3` (CPU7C1 report). Clean, equal to `origin/CPU_IMPROVEMENTS`. Read-only; nothing was modified there. |

Shared file blobs:

| File | S22R28 | CPU Improvements | .NET R1 |
| --- | --- | --- | --- |
| `kernel/core/include/kernel/amd64_protected_task_contract.h` | `f10ea950` | `f10ea950` | **`f10ea950` (copied byte-for-byte)** |
| `tests/amd64_protected_task_contract_test.cpp` | `a6edb662` | `a6edb662` | **`a6edb662`** |
| `scripts/test-amd64-protected-task-contract.ps1` | `20d233e2` | `20d233e2` | **`20d233e2`** |
| `kernel/arch/amd64/protected_task.asm` | `441ddf76` | `1ee274e6` (S22R28 + CPU7C1 `cld`) | `ac521d5b` (adapted from `1ee274e6`; see §G) |
| `kernel/core/include/kernel/protected_task.h` | `0dc37570` | `0dc37570` | not ported (it declares `run_cpl3_diagnostic`, which is not ported) |

### What the shared implementation actually does

| Concern | S22R28 / CPU Improvements source |
| --- | --- |
| Selectors | `0x08` kernel code, `0x10` kernel data, `0x1B` user data (index 3, RPL3), `0x23` user code (index 4, RPL3), `0x28` TSS |
| GDT | `GDTEntry s_gdt[7]`: flat descriptors built with limit `0xFFFFF`. Access bytes are `0x9A`/`0x92`/`0xF2`/`0xFA`. Flags are `0x20` for both code descriptors, `0x00` for kernel data and `0xC0` for user data. The 16-byte TSS descriptor is written as type 9 (available), limit 103. |
| TSS | `TSS64 s_tss` (104 bytes, packed, `static_assert`ed equal to `Tss64Layout`). `iomapBase = sizeof(TSS64)` (no bitmap). RSP0 is 0 until `set_user_entry_stack()` writes the asm-owned `gxos_amd64_user_entry_stack_top`. IST1 is the 16-aligned top of `gxos_exception_stack[16 KiB]`. IST2/IST3 are set only by the CPU7B2 probe build. |
| Loading | `lgdt`, far return to `0x08`, data selectors `0x10`, `ltr 0x28`, then `str` readback plus a check that the descriptor became busy (`0x8B`) |
| IDT | 32 exception stubs at IST0 (gate `0x8E`). **PIC IRQ gates use IST1.** Vector `0x80` is a DPL3 gate (`0xEE`) when `GXOS_ENABLE_CPL3_DIAGNOSTIC` is defined. |
| CPL3 entry | `gxos_amd64_enter_user`: saves the nonvolatile registers and the kernel continuation (RSP/RIP/RFLAGS), `cli`, saves FS/GS bases and zeroes them, loads `0x1B` into DS/ES/FS/GS, builds the IRETQ frame (`0x1B`, RSP, `0x02`, `0x23`, RIP), scrubs all GPRs, then `iretq` |
| Cooperative return | DPL3 `int 0x80` → `gxos_amd64_user_exit_stub`. It pushes 15 GPRs (the layout of `UserExitFrame`), `cld` (CPU7C1), restores the FS/GS bases, and calls `gxos_amd64_user_exit_dispatch`. That dispatcher validates CS/SS/RIP/RSP/op/magic/RFLAGS and CR3. The stub then reloads selectors `0x10` and jumps to the saved continuation. |
| Ownership | One static task descriptor and state machine. The S22R27 `TaskAddressSpace` and `physical_frame_owner` are fed by the BootInfo v3 arena. |
| ABI assertions | The contract test pins `Tss64Layout` (104 bytes; RSP0 @4, IST1 @36, IOPB @102) and the `UserExitFrame` offsets (RDI @64, RAX @112, RIP @120, user RSP @144). CPU7B2 also asserts IST2 @44 and IST3 @52. |

### CPU Improvements findings applied

| Finding | Source | R1 treatment |
| --- | --- | --- |
| Missing `cld` before C++ in IRQ, exception and CPL3-exit entries | CPU7C1 §5 | The adapted exit stub keeps CPU7C1's `cld`, and the hosted check asserts it. .NET's IRQ and `page_fault_stub` entries are unchanged in R1 (§I). |
| `#MF`/`#AC`/`#CP` error-code classification, and `add rsp,8` on resume | CPU7C1 §2–3 | Not applicable yet. .NET installs no exception stubs except vector 14. Adopted as RECOVERY3-R2 (§I). |
| Shared IST1 nesting (exception common entry and PIC IRQs share `gxos_exception_stack`) | CPU7C1 §10 / CPU7C2 | **Not copied.** .NET R1 publishes IST1 in the TSS exactly as the shared layout does, but routes **no** gate through it. The IRQ gates stay at IST0. |
| NMI/#DF/#MC without dedicated stacks; IST2/IST3 reserved for emergency entry | CPU7B2, CPU7C1 §10 | IST2/IST3 stay zero, and the validator rejects any non-zero IST2–IST7. A .NET double-fault stack must use IST3 once CPU7C2 defines it. |
| Context-switch preservation (S22R25 eight nonvolatile GPRs) | RECOVERY2 §D row 9, Astra review finding 4 | Not changed in R1 (scope). Recorded as a dependency in §I. |
| LAPIC/PIC/PIT/timer ownership | CPU5–CPU7B1 | Untouched. No APIC MMIO or MSR access was added. |

## C. Implementation

### Files

| File | Status | Origin / ownership |
| --- | --- | --- |
| `kernel/core/include/kernel/amd64_protected_task_contract.h` | **new, byte-identical** | Shared contract. Main/CPU Improvements own it, and .NET must not edit it locally. |
| `kernel/core/include/kernel/amd64_privilege_foundation.h` | new | .NET. A pure, header-only expression of S22R28's `gdt_init`, `set_tss_descriptor`, `segment_descriptor_matches` and `tss_descriptor_matches`, plus fail-closed validators. Temporary until CPU Improvements publishes a shared equivalent. |
| `kernel/core/interrupts.cpp` | modified | The amd64 `gdt_init` is rewritten on top of the foundation header. The 32-bit x86 path is unchanged. New query functions are added. |
| `kernel/core/include/kernel/interrupts.h` | modified | Declarations for `privilege_foundation_valid`, `privilege_foundation_fault`, `user_selectors_valid`, `set_user_entry_stack`, `clear_user_entry_stack` and `user_exit_gate_valid`. The names match Main's `protected_task.cpp` forward declarations. |
| `kernel/arch/amd64/protected_task.asm` | new, adapted | From CPU Improvements `1ee274e6`; three changes, listed in §G. Main owns the lifecycle. |
| `kernel/arch/amd64/amd64_privilege_contract.inc` | new | NASM `%define`s for the contract values. The hosted test checks them against the C++ header. |
| `kernel/core/protected_task_foundation.cpp`, `include/kernel/protected_task_foundation.h` | new | Diagnostic profile only: the continuation slots the assembly references, a fail-closed 0x80 dispatcher, and a readiness report. The file compiles to nothing in the default profile. |
| `kernel/arch/amd64/syscall.cpp` | modified | STAR SYSRET base changed from `0x18` to `0x10`, matching Main S22R28. With the shared layout, `0x18` would have produced SYSRET CS `0x2B` (the TSS) and SS `0x23`. `syscall::init()` has no caller in the .NET kernel, so EFER.SCE stays off and this is a latent fix, not a behavior change. |
| `kernel/Makefile` | modified | The `CPL3_DIAGNOSTIC` switch (§C below), plus NASM `-Iarch/amd64/` and an `.inc` dependency. |
| `tests/amd64_privilege_foundation_test.cpp`, `scripts/test-amd64-privilege-foundation.ps1` | new | Hosted regression (§E) |
| `tests/amd64_protected_task_contract_test.cpp`, `scripts/test-amd64-protected-task-contract.ps1` | new, byte-identical | Shared S22R28 regression |

### GDT/TSS contract as installed

```
index  selector  descriptor            meaning
0      0x00      0000000000000000      null
1      0x08      002F9A000000FFFF      kernel code, DPL0, L=1
2      0x10      000F92000000FFFF      kernel data, DPL0
3      0x1B      00CFF2000000FFFF      user data, DPL3
4      0x23      002FFA000000FFFF      user code, DPL3, L=1, D=0
5-6    0x28      base(&s_tss), limit 103, type 9 -> 11 after LTR, DPL0, G=0
TSS:   RSP0=0 (disarmed)  RSP1=RSP2=0  IST1=top(gxos_exception_stack)  IST2..7=0  IOPB=104 (none)
```

These are the same bytes that S22R28's `set_gdt_entry` produces. The hosted test asserts the literal values.

`gdt_init()` on amd64:

1. Builds the TSS and GDT through `build_tss` and `build_gdt`. Writing the descriptor as "available" makes a repeated `init()` safe, because LTR of a busy descriptor raises #GP.
2. **Pre-load validation.** `validate_gdt(…, busy=false)` and `validate_tss`. On failure it halts before anything is loaded, leaving the firmware GDT live.
3. `lgdt`, far return to `0x08`, data segments to `0x10` (as before), then `ltr 0x28`.
4. **Post-load validation.** It reads back `str` and `sgdt`, then runs `validate_loaded_state` (TR `0x28`, GDTR base and limit 55, CPU index 0), `validate_gdt(…, busy=true)` and `validate_tss` again.
5. Any failure calls `privilege_foundation_fail_stop`, which prints `[PRIV] foundation=FAILED reason=<name> action=halt` and then runs `cli; hlt` forever. On success it prints `[PRIV] foundation=valid cpu=0 gdt=7 tr=0x0028 iopb=closed rsp0=disarmed ist1=exception-stack ist2=reserved ist3=reserved`.

The IDT is unchanged: all-zero gates, PIC IRQs 32–47 at IST0, and `page_fault_stub` on vector 14.

### Feature gates

| Profile | How | Contents |
| --- | --- | --- |
| Default / production | `CPL3_DIAGNOSTIC` unset or `0` | GDT/TSS foundation and its queries. `protected_task.asm` is removed from `ASM_SOURCES`. `protected_task_foundation.cpp` is empty. `set_user_entry_stack()` always returns false. `user_exit_gate_valid()` returns false. |
| CPL3 diagnostic | `make … CPL3_DIAGNOSTIC=1` | Adds `-DGXOS_ENABLE_CPL3_DIAGNOSTIC` to both CFLAGS **and** NASM. Links the entry/exit assembly and the 16 KiB transition and lifecycle stacks. `init()` calls `report_foundation_readiness()`, which halts if the selectors, the transition stack or the linked entry are missing. Otherwise it prints `[CPL3] foundation … execution=disabled reason=task-address-space-not-ported`. |
| Guard rails | Makefile | `-DGXOS_ENABLE_CPL3_DIAGNOSTIC` in `EXTRA_CFLAGS` is a hard `$(error)`, so the C++ and assembly sides cannot disagree. Values other than 0 or 1, or non-amd64, are also errors. `protected_task.asm` starts with `%ifndef GXOS_ENABLE_CPL3_DIAGNOSTIC %error`. |

**Never callable in R1.** No C++ file declares or calls `gxos_amd64_enter_user`. `run_cpl3_diagnostic` is not ported. No vector `0x80` gate is installed. The diagnostic exit dispatcher halts. RSP0 can be armed only inside the diagnostic profile, only with the exact asm-owned transition stack, only on CPU 0 and only after the foundation validated, and nothing calls it.

### Ownership and BSP-only assumptions

- The GDT, TSS, exception stack and transition stacks are kernel-image `.data`/`.bss`. Nothing is mapped user-accessible.
- All validators take a logical CPU index, and `validate_loaded_state` and `rsp0_request_valid` reject any value other than 0. A future per-CPU TSS (CPU Improvements) replaces the single `s_tss` and passes the real index. The .NET kernel has no AP startup.

## D. Safety analysis

| Property | Mechanism | Evidence |
| --- | --- | --- |
| User code cannot use kernel selectors | Kernel descriptors are DPL0, and the user frame is built only from the contract's `0x1B`/`0x23` | Logic test: DPL and type bits for every entry. Asm test: the IRETQ frame immediates. |
| TSS cannot be loaded from user mode | The TSS descriptor is DPL0, and LTR is CPL0-only | Logic test (DPL, S=0, type 9/11) |
| No I/O from CPL3 | `iomapBase = 104` (≥ limit + 1, so no bitmap) and user RFLAGS IOPL = 0 | Logic test: `IomapOpen` rejected for 0 and 103. Contract test: `kUserRflags = 0x02`. |
| RSP0 is never a wild pointer | RSP0 = 0 at boot, and `Rsp0Armed` is rejected unless it equals the owned transition-stack top in the diagnostic profile | Logic test: 6 RSP0 cases and 9 request cases |
| IST stacks are bounded | IST1 must be the 16-aligned top of the owned 16 KiB stack. IST2–IST7 must be 0. | Logic test: missing, misaligned, inside, below, above, too-small and reserved-slot cases |
| Descriptor corruption fails closed | Pre- and post-load validation, then halt | 18 single-bit GDT mutations, each mapped to its fault |
| An incomplete CPL3 path cannot run | Makefile and NASM gates, no C++ caller, no 0x80 gate, halting dispatcher | Hosted source and symbol checks, and the production kernel symbol table (§E) |
| NativeAOT TLS survives a future exit | The exit stub rewrites the FS/GS base MSRs **after** reloading the selectors | Asm-order check, and a mutation that removes it is caught |
| Kernel stack use | The fail-stop uses only the current stack. No new stack switch in the default profile. | — |

**Residual risk, unchanged and documented:**

- Every exception vector other than #PF (14) still has a zero (not-present) IDT gate. Any #GP, #UD or #DE therefore becomes #NP, then #DF, then a triple fault. This predates R1 and is the main input to R2.
- The TSS is now live, but no gate uses IST, so hardware never reads IST1. RSP0 is read only on a CPL change, and none can occur.

## E. Hosted verification

All runs were on the host with MinGW `g++` 15.2.0, NASM 2.16.03 and binutils 2.46. Hosted checks are source and logic evidence, **not processor execution**.

### `scripts/test-amd64-privilege-foundation.ps1`

The final run was against the built kernels: `-ProductionObjDir/-DiagnosticObjDir/-ProductionKernel/-DiagnosticKernel`. Output is in `E:\CodexArtifacts\guideXOSServerV1.1_DOTNET_SUPPORT\recovery3-r1\hosted-final`.

```
AMD64_PRIVILEGE_FOUNDATION checks=349 failures=0
SCRIPT_CHECKS=87 SCRIPT_FAILURES=0
AMD64_PRIVILEGE_FOUNDATION_HOSTED=PASS total_checks=436
```

The test compile command is `g++ -std=c++14 -O2 -Wall -Wextra -Werror -fno-exceptions -fno-rtti tests/amd64_privilege_foundation_test.cpp`.

| Group | Checks |
| --- | --- |
| Layout and ABI | TSS size and every field offset (RSP0 4, IST1 36, IST2 44, IST3 52, IST7 84, IOPB 102). `UserIretFrame` 40 bytes. `UserExitFrame` 160 bytes with 15 GPR offsets and the CPU-frame offsets. GDT count 7 and limit 55. STAR SYSRET base `0x10` gives `0x23`/`0x1B`. IST numbering 1/2/3. |
| Selectors | Values, RPL, and index-to-selector agreement |
| Descriptors | For three TSS bases (low, canonical-high and a live address): present, DPL, S, type, L/D, base 0, the S22R28 literal encodings, agreement with `flat_segment_descriptor`, and TSS base, limit, type, S=0, G=0 and the reserved upper dword. The available/busy states are checked both ways, plus 18 single-bit mutations, a wrong base, a short count and a null pointer. |
| TSS | Build defaults. RSP0 policy (6). IOPB (open at 0 and 103, closed at 104 and 0xFFFF). IST1 (7). Reserved IST slots (3). Reserved fields and RSP1/RSP2 (4). Null. An unaligned stack base. |
| Loaded state | TR (0, `0x2B`), GDTR limit and base, and non-BSP CPU |
| RSP0 requests | 9 accept/reject cases |
| Fault names | Every enumerator has a name; unknown values are handled |
| Shared contract | `test-amd64-protected-task-contract.ps1` (unmodified S22R28): PASS, test executable `12478c8f…cc57` |
| Asm/C++ agreement | All 11 `.inc` defines equal the C++ values |
| Assembly | Refuses to assemble without the define. Assembles with it. IRETQ frame order and immediates. Exactly one IRETQ. `cli`. User DS load. FS/GS save. All 15 GPR scrubs. Exit-stub push order equal to `UserExitFrame`. `cld` immediately after. Dispatcher call. Kernel `0x10` reload. FS/GS base restore after the selector reload. `popf` last. No IRETQ in the exit stub. Transition stack in BSS. |
| Source gates | No C++ caller of `gxos_amd64_enter_user` or `run_cpl3_diagnostic`. No 0x80 gate and no `0xEE`. Page-fault gate and expected-PF dispatch unchanged. IRQ gates IST0. Fail-stop, LTR/STR/SGDT present. Makefile default 0, filter-out and smuggling guard. `nativeaot_application.cpp/.h`, `runtime/`, `tools/dotnet/runtime-pack` and `samples/managed` all unchanged since `cac8f3d6`. The NativeAOT GS-base bridge (`kGsBaseMsr = 0xC0000101u`) is present. |
| Built artifacts | Both `interrupts.o` contain `lgdt`, `ltr` and `sgdt`. `protected_task.o` is absent in production and present in diagnostic. Production `kernel.elf` has no `gxos_amd64_enter_user` or exit dispatcher; the diagnostic kernel has both. Both have `gxos_exception_stack`. |

**Mutation checks.** Each was run on a temporary copy and then restored; `git status` was verified afterwards.

| Mutation | Result |
| --- | --- |
| Remove the .NET post-selector FS/GS restore (Main's order) | FAIL: "FS/GS base MSRs restored after the selector reload" |
| Remove the CPU7C1 `cld` | FAIL: "exit stub clears DF immediately after the GPR saves" |
| Set `GXOS_USER_CODE_SELECTOR` to `0x2B` in the `.inc` | FAIL: `.inc` comparison and IRETQ-frame check |

The other existing CPU Improvements runners (exception entry, per-CPU, APIC, boot page tables, memory foundation) test files that .NET does not have. They are not portable to this branch yet.

## F. Production compatibility

| Build | Command | Result |
| --- | --- | --- |
| Production kernel | `pwsh -NoProfile -File scripts/dotnet/build-c188-production-kernel.ps1 -BuildRoot out\dotnet\c188-external-app-identity\recovery3-r1-kernel-20261129T001939Z` (unmodified script, 49 production features) | **PASS.** All script checks passed (identities, no dev markers, freestanding flags, ELF64). `kernel.elf` **SHA-256 `47A45D091D1A3A463410691924655D3A19150BCA32749BF5ADAEFD38629F068F`**. 425 warnings, the same count as RECOVERY2; none are in the changed files. |
| CPL3 diagnostic kernel (link only, never booted) | `mingw32-make -C kernel ARCH=amd64 CPL3_DIAGNOSTIC=1 BUILD_DIR=… EXTRA_CFLAGS=<same 49 features> -B` → `recovery3-r1-cpl3diag-20261129T002001Z` | **PASS.** Exit 0, 425 warnings. `kernel.elf` SHA-256 `CDA3930FC2CA0A92F260803E441F0D2C02AAF7563C133B36A67DFB9CFE11AD57`. |
| Managed NativeAOT production | `pwsh -NoProfile -File scripts/dotnet/build-c188-production-nativeaot.ps1 -BuildRoot …\recovery3-r1-nativeaot-20261129T002217Z` | **PASS.** `HostLogProof.elf` SHA-256 `D9986182…DFAC1`, 2,183,168 bytes, the same size as RECOVERY2C. The link map has identical addresses; it differs only in the MSVC anonymous-namespace hash and timestamps (the known missing `/Brepro`). The managed build consumes no kernel header changed here. |

**Object-level comparison** of the production kernel with RECOVERY2C (`9C50B233…`, same sources minus R1): only `core/interrupts.o` and `arch/syscall.o` differ, as intended. `core/protected_task_foundation.o` is new (empty in this profile). `arch/boot.o` differs only in its COFF timestamp bytes, which also differ between the two RECOVERY2C runs. All other objects, including every NativeAOT, runtime and Mbed TLS object, are byte-identical.

**NativeAOT behavior preserved, from source analysis:**

- `installTls` still writes IA32_GS_BASE at application launch, after `interrupts::init()`. `gdt_init` reloads FS/GS selectors exactly as before.
- The expected-PF hook and `page_fault_stub` are untouched.
- Managed identities are checked by the production script.
- The TSS adds no runtime behavior while no CPL change or IST gate exists.
- **This has not been demonstrated on a guest.**

## G. Differences from Main

| Area | Main S22R28 / CPU Improvements | .NET R1 | Why |
| --- | --- | --- | --- |
| GDT storage | `GDTEntry s_gdt[7]` plus helper writes | `uint64_t s_gdt[7]` built by `build_gdt()` | Same bytes, and makes the exact encoding hostable |
| Validation failure | Sets `s_user_selectors_valid=false` and continues | Halts with a named reason | R1 requirement: never continue with an invalid descriptor state |
| Readback | `str` plus busy byte | `str`, `sgdt` base and limit, the full GDT (busy) and the TSS revalidated | Stricter |
| IRQ gates | IST1 (shares the exception stack) | IST0 | Avoids the documented CPU7C2 nesting defect |
| `gxos_exception_stack` | 16 KiB, top masked | 16 KiB, `alignas(16)` and masked | — |
| Vector 0x80 | Installed in the CPL3 build | Not installed | No exit dispatcher or task is ported |
| `protected_task.asm` | Always assembled | Diagnostic profile only; `%error` otherwise | R1 gating requirement |
| Asm constants | Literals | `amd64_privilege_contract.inc`, checked against C++ | No unvalidated duplication |
| Exit-stub FS/GS | Bases restored, then selectors reloaded, which zeroes the bases | Bases restored again after the selector reload | **Defect in the shared code:** it would erase the kernel GS base (the NativeAOT TLS bridge) on every CPL3 exit. Main's kernel does not depend on a non-zero GS base, so S22R28R1 could not see it. This should be reported upstream to Main / CPU Improvements. |
| STAR | `0x10` | `0x10` | Now matches |
| Lifecycle, `physical_frame_owner`, `task_address_space`, BootInfo v3, `native_elf_fault.h`, exception stubs | Present | **Absent** | Out of scope for R1 |

The remaining dependencies are listed in §I.

## H. Git synchronization

See the final section of this report for the commit ID and the post-push remote verification. Generated kernels, objects and managed artifacts under `out/` and `E:\CodexArtifacts` are not committed.

## I. Next milestone — RECOVERY3-R2

**RECOVERY3-R2 covers exception-entry correctness and the memory-owner seam.** It stays diagnostic-gated, with no CPL3 entry and no QAC.

1. **Adopt CPU7C1's exception entry as a shared component, not a fork.**
   - Bring in `kernel/arch/amd64/exception_entry.asm` (32 stubs, common entry with `cld`, explicit dispositions, the `add rsp,16` resume).
   - Bring in the 176-byte `NativeExceptionFrame` with `classify_exception_frame` and `kExceptionHardwareErrorCodeMask`. On CPU Improvements these live in `native_elf_fault.h`. .NET needs only the frame, mask, disposition and classification part, so ask CPU Improvements to split those into a neutral header (for example `amd64_exception_frame.h`) instead of copying the Native ELF header.
   - Install the 32 gates at IST0. This removes today's not-present-gate triple-fault path.
   - Bring in `tests/amd64_exception_entry_test.cpp`, `amd64_exception_entry_probe.asm` and `scripts/test-amd64-exception-entry.ps1`, and run them against .NET's objects.
2. **Reconnect the NativeAOT expected-PF hook through the new dispatcher.**
   - Vector 14 goes through the common entry. The .NET dispatcher calls `dispatch_expected_page_fault(cr2, error, rip, &resume)` first, and returns the CPU7C1 resume disposition with `frame->rip = resume` only when the hook accepts.
   - Retire `page_fault_stub` only after a hosted test shows identical resume behavior.
   - Add `cld` to .NET's PIC IRQ stubs, as CPU7C1 did.
3. **Keep IRQs at IST0** until CPU7C2 defines nesting-safe stacks. Reserve IST3 for #DF and IST2 for NMI, and populate them only from the CPU7C2 design. Until then, the R1 validator keeps them zero.
4. **Memory-owner seam (design and hosted tests only).**
   - Port `physical_frame_owner.{h,cpp}` and `task_address_space.{h,cpp}` from `bc2acf5a`/S22R28 with a .NET `FrameOwner::TaskArena` provider: a contiguous reservation from `address_space.cpp` at init, instead of BootInfo v3.
   - Port `tests/amd64_memory_foundation_test.cpp`. No user mapping is activated yet.
5. **Report the FS/GS exit-order defect** (§G) to Main / CPU Improvements, so the shared `protected_task.asm` converges and .NET can drop its local variant.
6. Defer to RECOVERY3-R3: `protected_task.cpp` (lifecycle and exit dispatcher), the 0x80 gate, the context-switch ABI fix (RSI/RDI/XMM6–15, Astra review finding 4), and then RECOVERY4/5 guest qualification.

**Smallest safe next step:** item 1 alone, behind a diagnostic switch first, with the hosted exception-entry suite passing on .NET objects.

## Final engineering questions

1. **Does .NET Support now have a compatible AMD64 GDT/TSS privilege foundation?** Yes, in source and build. It installs the shared 7-slot GDT and 104-byte TSS on the BSP, validates them before and after LTR, and halts on any inconsistency. It has not been executed on a processor yet.
2. **Are the selector, TSS and IST contracts aligned with Main and CPU Improvements?** Yes. The contract header is byte-identical (`f10ea950`), and the descriptors are bit-identical to S22R28's. The TSS fields and offsets match, and the IST numbering is preserved (IST1 is the exception stack; IST2/IST3 are reserved and kept zero). One intentional difference: IRQ gates stay at IST0 instead of IST1.
3. **Does the existing trusted NativeAOT functionality remain intact?** By source and build evidence, yes. The managed production build passes; NativeAOT, runtime and runtime-pack sources are unchanged; every non-interrupt kernel object is byte-identical to RECOVERY2C; and the TLS and expected-PF paths are untouched. Guest confirmation is still required.
4. **Can the diagnostic foundation compile without enabling unsafe CPL3 execution?** Yes. `CPL3_DIAGNOSTIC=1` links the entry/exit assembly and the transition stacks, but there is no caller, no 0x80 gate and a halting dispatcher. The readiness report states `execution=disabled`.
5. **Which exception-entry corrections should be adopted next?**
   - CPU7C1's `exception_entry.asm` and 176-byte frame, which bring:
     - the error-code table (#MF without a code; #AC and #CP with one);
     - `cld`;
     - the `add rsp,16` resume;
     - explicit dispositions;
     - frame classification.
   - `cld` in the .NET IRQ stubs.
   - Routing the NativeAOT expected-PF hook through the common dispatcher.
   - Not yet: CPU7C2 nesting and IST stacks.
6. **What is the smallest safe step toward a complete protected-task lifecycle?** RECOVERY3-R2 item 1: install all 32 corrected exception gates (closing the triple-fault path) with the hosted CPU7C1 suite passing. Then the task-arena frame owner, then the lifecycle and exit gate.
7. **Are all successful recovery changes committed and pushed to GitHub?** See below.

## Git closeout

- Implementation commit: `bf1a36c9` "RECOVERY3-R1: adopt shared S22R28 GDT/TSS privilege foundation" (source, tests, scripts and this report). `git diff --check` was clean. The shared files' committed blobs were verified: `f10ea950`, `a6edb662`, `20d233e2`.
- Closeout commit: this section.
- **Push: failed.** `git push -u origin dotnet-recovery2` returned `Permission denied (publickey)` / `Could not read from remote repository`. This is the same SSH failure as RECOVERY2; earlier recovery commits were pushed from the owner's own terminal. HTTPS `ls-remote` confirms `origin/dotnet-recovery2` is still `cac8f3d6`.
- **Pending local commits:** `bf1a36c9` and the closeout commit that follows it on `dotnet-recovery2`. They are preserved locally, and nothing was force-pushed or rewritten. Per §10 of the assignment, RECOVERY3-R2 must not start until these are pushed and the remote shows them.
- Owner action: from a terminal with working GitHub credentials, run `git -C E:\dev\guideXOSServer_DOTNET_SUPPORT push origin dotnet-recovery2`.
