# REXX RECOVERY2 — Mainline Compatibility Audit

**Read-only source snapshot:** `E:\dev\guideXOSServer`
**Mainline HEAD:** `ab212fd4363324e62f588f4d718270b77782c44f`
**GitHub `main` at audit start:** same SHA
**Recovery disposition:** comparison only; no integration checkout created.

## Repository state and ownership

The observed Mainline HEAD is the `Finalize S22R29R1 guest acceptance record` commit. The checkout was clean at initial preflight; a later audit observed local modifications in `scripts/run-qac-s22r10-uefi.ps1` and `tests/qac_s22r10_uefi_launcher_test.ps1`. RECOVERY2 did not edit those files. The local worktree list showed no dedicated S22R29 worktree, and the checkout does not establish who owns the two uncommitted changes. The recorded QAC owner for the completed S22R29R1 guest session was `LEON2_RDT\guideX (PID 17836)`; the acceptance record says its reservation was released. That historical session owner is not asserted to be the current owner of Mainline changes.

Treat `ab212fd...` as the current comparison snapshot, not as the future integration baseline. Recheck GitHub `main`, Mainline worktree status, and owner approval when the filesystem gate is resolved. RECOVERY2 made no changes to this checkout.

## Current S22R29R1 acceptance

The latest committed record, `docs/RELEASE_S22R29R1_CPL3_FAULT_RECOVERY_GUEST_ACCEPTANCE.md`, is classified `PREFAULT_FILESYSTEM_READINESS_BLOCKED`; fault recovery is not accepted. The actual managed guest mounted `/` and `/Apps`, discovered PacMan, rendered the desktop, and ran three normal CPL3 tasks that exited through vector `0x80` with result 42 and verified cleanup. Before fault injection, `/Documents` and `/AppData` failed with `[USERDATA] mount=failed reason=data-device-missing`. The fault gate then reported blocked, so no #PF, #UD, #GP, repeated fault, or post-fault task ran. The guest shut down normally and its QAC reservation was released. No persistence success is claimed.

The next Mainline prerequisite is to diagnose and qualify the missing data-device discovery/mount, then rerun the S22R29 acceptance sequence through its fault tests. Until that passes, do not begin integration source work or choose a permanent integration base.

## Existing Mainline implementation and gaps

| Concern | Current Mainline source observation | REXX consequence |
| --- | --- | --- |
| REXX presence | No root `rexx_*.c/.h`, `kernel/shell/rexx_shell_cmd.*`, or REXX command registration is present at this Mainline snapshot. | Import the surviving engine and adapt its shell adapter; no full interpreter rewrite is needed. |
| Shell dispatch | `kernel/core/shell.cpp` contains the current command parser/dispatcher; it recognizes commands such as `version`, but has no REXX command path. | Add a narrow REXX registration/dispatch hook. Put `ADDRESS KERNEL` validation before any unrestricted shell execution callback. |
| CPL3 selectors / TSS | `kernel/core/interrupts.cpp` defines GDT, 64-bit TSS, user selectors, and TSS `RSP0` setup for the diagnostic entry stack. `kernel/arch/amd64/protected_task.asm` enters CPL3 and handles vector `0x80`. | Shared kernel state exists, but it does not provide the REXX interpreter’s private stack or lifecycle. Keep ownership separate. |
| Exception frame | `kernel/core/include/kernel/amd64_exception_contract.h` defines a normalized frame and validates vector/error-code layout. `kernel/core/interrupts.cpp` exception stubs normalize hardware error/no-error forms, save GPRs, and switch C++ dispatch to a fixed 16 KiB stack. | Preserve this current contract; REXX callbacks must not assume an unnormalized hardware frame. |
| IRQ/exception stacks | IDT IRQ gates are installed with IST1. Exception gates use default IST0; exception stubs switch to the fixed software dispatch stack after entry. TSS has IST1 configured to that same 16 KiB stack. No dedicated NMI or double-fault IST assignment was found. | Historical “split IRQ/exception IST” and dedicated NMI/DF behavior are not established by this source. Reconcile intentionally and test nested/critical entries before sharing stacks. |
| ABI and context switching | `kernel/arch/amd64/context_switch_asm.asm` preserves Microsoft x64 nonvolatile GPRs and has a separate kernel-task context contract; it does not save interrupt frames/RFLAGS. Exception stubs reserve shadow space and align their dispatch stack. IRQ stubs are separate entry paths. | Do not use the voluntary switch routine as an interrupt-frame switch. Audit all relevant call-entry alignments, shadow space and clobber sets. |
| Native ELF fault recovery | `kernel/core/native_elf_baremetal.cpp`, `kernel/core/interrupts.cpp` and the exception contract implement a constrained recovery path with saved-frame and lifecycle ownership. | Do not route synchronous REXX execution through Native ELF recovery or reuse its saved task frame. REXX needs a distinct stack and invocation owner. |
| VFS | `kernel/core/include/kernel/vfs.h`: `open(path, OPEN_READ)` returns a `uint8_t` handle (`0xFF` on failure), `file_size` returns signed 64-bit size, `read` returns signed 32-bit count/error, `close` returns `Status`; path capacity 256, open handles 32. | Rebuild the REXX bridge against these exact APIs; bound source size and close on all paths. |
| Allocation | `kernel/core/cxx_runtime.cpp` has a 512 MiB AMD64 fixed free-list heap and paired kernel allocation/free paths. | Use an explicit checked C allocator bridge; validate failure injection and release pairing. Heap existence does not establish REXX per-invocation isolation. |
| Build | Mainline `kernel/Makefile` compiles wildcard core/shell/architecture files and has current Mbed TLS profile gates. It has no REXX C source list. The recovered RX38 Makefile provides a tested AMD64-only REXX list and freestanding C flags. | Add only the ten REXX C units and dedicated C rule/flags; retain Mainline’s current build/dependency contracts. |
| Release | Current release profiles `ServerV03PacManOnly` and `ServerV03PublicPreviewPacManOnly` package only `PacMan`. | REXX is a built-in kernel shell command; keep package allowlists unchanged. |

## Decision

Mainline contains significant CPL3, exception-frame, VFS, allocator, and shell infrastructure, so several historical repairs overlap with current code. Their exact behavior is not interchangeable: IRQ/exception stack routing and NMI/double-fault handling still need an explicit audit, and the acceptance guest has not exercised the fault sequence. With the current dirty Mainline worktree and open data-volume gate, the safe next phase is Mainline readiness closure followed by a new isolated integration checkout at a freshly verified stable SHA.
