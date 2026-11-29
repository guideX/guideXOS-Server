# REXX RECOVERY2 — Reconstruction Plan

**Decision:** conditional plan ready; defer production source integration.
**Proposed future checkout:** `E:\dev\guideXOSServer_REXX_INTEGRATION` (not created).
**Current Mainline comparison SHA:** `ab212fd4363324e62f588f4d718270b77782c44f` (not approved as final base).

## Entry gates

1. Mainline owner resolves the current local edits and confirms the intended integration base.
2. Diagnose the S22R29R1 `/Documents` and `/AppData` `data-device-missing` condition.
3. Rerun the accepted Mainline guest flow, including #PF, #UD, #GP, repeated-fault cleanup, post-fault tasks, shutdown, and filesystem/persistence checks. Record an exact source SHA and artifact identities.
4. Re-read current `main` from GitHub and create the dedicated integration worktree at that stable SHA. Keep `E:\dev\guideXOSServer` read-only.

## File-level import and adaptation matrix

The intended engine destination is the repository root, matching the recovered RX38 layout and its Makefile source references. The shell adapter is a separate, targeted import. No Mainline equivalent of the engine currently exists.

| RX38 source | Intended destination | Current Mainline equivalent / dependency | Action and verification |
| --- | --- | --- | --- |
| `rexx_lexer.c` | `rexx_lexer.c` | None; C11 runtime only | Import unchanged; compile under freestanding C flags; hosted lexer/parser regression. |
| `rexx_parser.c` | `rexx_parser.c` | None | Import unchanged; preserve parser allocation bounds and allocation-failure tests. |
| `rexx_compiler.c` | `rexx_compiler.c` | None | Import unchanged; verify generated VM program limits and compiler-error cleanup. |
| `rexx_data_stack.c` | `rexx_data_stack.c` | None | Import unchanged; preserve VM-owned stack behavior and RX30 stress tests. |
| `rexx_vm.c` | `rexx_vm.c` | None; calls host service callbacks | Import unchanged first; audit callback re-entry, error propagation, and interpreter-stack use. |
| `rexx_builtin.c` | `rexx_builtin.c` | None; uses builtin service/allocator APIs | Import unchanged first; test resource limits, optional input providers and fail-closed defaults. |
| `rexx_numeric.c` | `rexx_numeric.c` | None | Import unchanged; preserve numeric-context tests under production compiler flags. |
| `rexx_output.c` | `rexx_output.c` | None; output callback | Import unchanged; preserve capability metadata and output limits. |
| `rexx_os_io.c` | `rexx_os_io.c` | `kernel/core/include/kernel/vfs.h` | Adapt only the bridge to current handle/read/close API; enforce 256-byte path and bounded file size; close on every exit path. |
| `rexx_cli.c` | `rexx_cli.c` | None; exposes C entry points | Import unchanged except justified ABI adjustments; shell calls the services entry point, not hosted `main`. |
| `rexx_builtin.h` | `rexx_builtin.h` | None | Import with engine; compile all C units and adapter. |
| `rexx_cli.h` | `rexx_cli.h` | None | Import; verify exported function signatures and C/C++ linkage. |
| `rexx_compiler.h` | `rexx_compiler.h` | None | Import; verify type widths and allocation ownership. |
| `rexx_data_stack.h` | `rexx_data_stack.h` | None | Import; verify capacity and VM lifetime. |
| `rexx_lexer.h` | `rexx_lexer.h` | None | Import; compile and run lexer/parser fixtures. |
| `rexx_numeric.h` | `rexx_numeric.h` | None | Import; verify no compiler-specific ABI assumptions. |
| `rexx_os_io.h` | `rexx_os_io.h` | Mainline VFS API | Adapt callback declarations only if required; preserve bounded read/error contract. |
| `rexx_output_capability.h` | `rexx_output_capability.h` | None | Import; preserve validated capability flags and RX37 checks. |
| `rexx_output.h` | `rexx_output.h` | Shell output callback | Import; verify output capability boundaries. |
| `rexx_parser.h` | `rexx_parser.h` | None | Import; compile as C and C++ consumer. |
| `rexx_vm.h` | `rexx_vm.h` | Shell/runtime callback boundary | Import; verify exposed VM state lifetime and no cross-invocation references. |
| `rexx_main.c` | No kernel destination | Hosted executable entry point | Do not import into kernel; retain for host tests only. |
| `kernel/shell/rexx_shell_cmd.cpp` | New `kernel/shell/rexx_shell_cmd.cpp`; add its registration hook in `kernel/core/shell.cpp` | `kernel/core/shell.cpp` owns Mainline command parsing/dispatch; Makefile compiles `shell/*.cpp` | Import narrowly; connect current registration and `guide_rexx_main_with_services`. Do not copy the old shell wholesale. |
| `kernel/shell/rexx_shell_cmd.h` | New `kernel/shell/rexx_shell_cmd.h` | Current shell declarations | Adapt includes/registration only; avoid duplicate command ownership. |
| RX38 `kernel/Makefile` REXX source/flags | Targeted changes to Mainline `kernel/Makefile` | Wildcard C++ sources and current Mbed TLS profile | Add ten C files for AMD64 and a dedicated freestanding C rule; keep current Mainline dependency gates and release targets. |

## Required design decisions before implementation

### Invocation, stack and allocation ownership

- Use an isolated 64 KiB interpreter stack only after a fresh cumulative bound supports it. Include shell dispatch, REXX CLI, lexer/compiler, VM, built-ins, callbacks, allocator/VFS calls, any exception entry, alignment, redzones/guarding, and interrupt reserve. The historical 65,327-byte figure and 209-byte remainder are not evidence for the new call chain.
- Make stack switching explicit in the AMD64 layer, with documented Microsoft x64 ABI entry alignment and 32-byte shadow space. Preserve all required nonvolatile state. Do not reuse the Native ELF lifecycle stack, protected-task user stack, or interrupt frame as the REXX stack.
- Give each invocation an owner record. Ensure callback resources, VFS handles, compiled program, data stack, and runtime allocations are released on normal exit and every error/early-return path. The kernel allocator is shared; the REXX wrapper must check failure and free only its own allocations.

### Shell security and VFS

- Implement the archived `ADDRESS KERNEL` policy at the shell service boundary: exact lowercase `version`, optional ASCII spaces around the single command, no arguments; reject all other input with RC 127 before any general shell dispatcher runs. Add tests for case changes, tabs/non-ASCII whitespace, trailing arguments, empty command, and shell-side effects.
- Resolve script paths using the current shell’s path rules. Use VFS read-only open, validate signed `file_size`, enforce an explicit REXX source-size ceiling, read exactly the bounded length, handle short reads, and always close the handle. A missing `/Documents` mount is a Mainline acceptance failure, not a reason to create a REXX-specific fallback mount.

### AMD64 reconciliation

Preserve Mainline’s normalized exception contract, GDT/TSS layout, vector `0x80` protected-task exit, and Native ELF recovery invariants. Review the exact IRQ IST1 versus exception IST0/software-stack route; determine whether separate IRQ, exception, NMI, and double-fault stacks are required; validate nested entry and frame ownership. Reconstruct only missing or incompatible behavior. Do not import old RX39/RX40 kernel patches from memory.

### Build and release

Add ten AMD64-only C sources with a freestanding C configuration based on the qualified RX38 flags, adapted to Mainline include paths and flags. `rexx_main.c` stays hosted-only. Keep the current Mbed TLS source/profile selection, do not replace the kernel Makefile, and leave `ServerV03PacManOnly` / `ServerV03PublicPreviewPacManOnly` package lists PacMan-only.

## Qualification gates for the future integration

1. Hosted RX37 suites, allocation-failure/resource limits, ASan, UBSan, and source-current comparison.
2. Clean AMD64 freestanding compile/link with output ownership/preservation guards and exact source/object manifest.
3. Static audits for ADDRESS KERNEL allowlist, no hosted entry point, bounded VFS reads, allocation pairing, ABI alignment, register preservation, normalized exception frames, and stack bound.
4. Candidate-specific Mainline QAC guest acceptance, only after the authorized owner/reservation is available: normal REXX CLI script, output, VFS failure cases, allocation failure, clean runtime teardown, normal CPL3 baseline, accepted fault tests, and system/filesystem continuation.
5. Record exact source SHA, image hashes, guest evidence, owner/reservation lifecycle, and no public release promotion.

No source implementation, integration worktree, merge, QAC reservation, guest run, or release build was initiated during RECOVERY2.
