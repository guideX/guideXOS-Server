# REXX RECOVERY2 — Lost Integration Inventory

**Basis:** RX38 source checkout plus RECOVERY1 reconciliation and archived task records. RX39/RX40 source commits are transcript-only identifiers; their Git objects and integration checkout were not recovered. This inventory distinguishes known historical descriptions from source verified in the surviving RX38 tree.

## Unavailable integration history

| Recorded work | Recorded commit | Evidence status |
| --- | --- | --- |
| RX39R3 integration source | `e15e220314f884e28d79a6ad0c9f406ba908628c` | Archived transcript only; object unavailable |
| RX39R3 final preservation HEAD | `d9d473675e2f74128bc99e2945475da45404b021` | Archived transcript only; object unavailable |
| RX39R6 `ADDRESS KERNEL` gate | `9f75b934013c4ab0ad7478d457535672dd496593` | Archived transcript says this changed only `kernel/shell/rexx_shell_cmd.cpp`; object unavailable |
| RX39R7 QAC qualification report | `3c4e18ed34d53b98cde1be39fdfbc465da97c392` | Transcript only; object unavailable |
| RX40R2 integration source checkpoint | `96deb004a947fd96a993e0806b1fea75d1d886b8` | Transcript only; object unavailable |
| RX40R2 report-only commit | `914bf993184983ca118cb018f3d573a206606d77` | Transcript says nine report/evidence files, no source change |
| RX40R2R1 reconciliation HEAD | `8cbc4d4af9249f3126da2c047bfb3df7679b6864` | Transcript only; object unavailable |

The old RX39R7 record names ISO SHA-256 `a0dd72417f2abcdeb5af9c89485577deba684d815303b60857cababcf21b8291`. Its artifact is not present and its guest result applies only to that exact image. It is not qualification evidence for a reconstructed candidate.

## Functionality to recover or reconcile

| Area | What the historical integration required or recorded | RX38 survival / present status |
| --- | --- | --- |
| Interpreter core | Ten freestanding C translation units and eleven public headers, AMD64-only kernel inclusion | Survives on `REXX_SUPPORT`; unchanged production source from RX37. Mainline currently has no REXX C/H files. |
| Shell registration | `rexx` command adapter, argument tokenization, script path resolution, output/clock callbacks, runtime entry | `kernel/shell/rexx_shell_cmd.cpp/.h` survive in RX38. Mainline has no REXX registration; its current dispatcher is `kernel/core/shell.cpp`. Adapt the adapter to current shell contracts. |
| Initialization and teardown | Initialize per invocation, release runtime state and callback resources on every exit path | No RX39/RX40 implementation source survives. Define a bounded lifecycle in the new adapter; verify normal, syntax-error, allocation-failure, I/O-error and callback-error exits. |
| Private interpreter stack | Historical integration requirement: a dedicated 64 KiB interpreter stack with stack switching | Integration source is unavailable. RX38’s historic native stack bound (65,327 bytes plus 209 bytes remainder) is stale; do not treat it as a current proof. Reconstruct stack ownership and compute a fresh cumulative bound. |
| Allocation wrappers | Bridge interpreter allocation to kernel-owned allocation with failure handling and correct free pairing | RX38 engine exposes allocation hooks/test coverage, but no recovered proof of the old kernel wrappers. Mainline has a fixed kernel heap and `kernel_alloc`/`kernel_free` in `kernel/core/cxx_runtime.cpp`; add an explicit REXX allocator bridge with ownership and exhaustion checks. |
| VFS script input | Read scripts through kernel VFS; bound path, size, handle lifetime and read errors | RX38 `rexx_os_io.c` carries the C-side bridge contract. Mainline provides handle APIs in `kernel/core/include/kernel/vfs.h`; adapt to `open(OPEN_READ)`, `file_size`, `read`, `close`, 256-byte maximum path and 32 open handles. |
| Host command policy | `ADDRESS KERNEL` permits only exact lowercase `version`, optional ASCII spaces, and no arguments; reject every other command with RC 127 before unrestricted shell dispatch | RX38 has the language-level ADDRESS support and current shell callback, but the archived RX39R6 gate is absent from the surviving adapter. Reconstruct the strict check at the host boundary and test case, whitespace, trailing args, NUL, and unauthorized dispatch. |
| AMD64 call ABI | Historical repair included call alignment, 32-byte shadow space and register preservation | Mainline has Microsoft x64 context/exception paths and explicit shadow-space use in exception and user-exit stubs. IRQ and exception entry paths differ; audit call alignment and preservation before REXX uses any shared path. |
| Exception frames and IST | Historical repair included normalized hardware error/no-error frames, IRQ/exception IST separation, dedicated NMI and double-fault ISTs | Mainline already has a normalized AMD64 exception frame and a software switch to a 16 KiB dispatch stack. Current IRQ IDT gates use IST1; exception gates use IST0 and switch in their stubs; one IST stack is configured. No separate NMI/DF IST assignment was found. Preserve and reconcile the current contract; do not transplant unavailable patches. |
| Native ELF recovery | Historical compatibility repair covered exception-frame use during Native ELF fault recovery | Mainline has `native_elf_fault` and shared exception-dispatch recovery logic. Keep REXX stack ownership distinct; prove any callback or exception path cannot recover using another task’s saved frame. |
| Build and release | Compile freestanding C units only for AMD64; retain existing supported package profile | RX38 Makefile has the AMD64 source set and dedicated C flags. Mainline build is wildcard-based and uses a different Mbed TLS profile contract. Integrate additively. Mainline release profiles remain PacMan-only; do not add a Native ELF package. |

## Source set verified in RX38

The ten kernel C units are `rexx_lexer.c`, `rexx_parser.c`, `rexx_compiler.c`, `rexx_data_stack.c`, `rexx_vm.c`, `rexx_builtin.c`, `rexx_numeric.c`, `rexx_output.c`, `rexx_os_io.c`, and `rexx_cli.c`. The hosted executable entry `rexx_main.c` is intentionally excluded from the kernel.

The eleven headers are `rexx_builtin.h`, `rexx_cli.h`, `rexx_compiler.h`, `rexx_data_stack.h`, `rexx_lexer.h`, `rexx_numeric.h`, `rexx_os_io.h`, `rexx_output_capability.h`, `rexx_output.h`, `rexx_parser.h`, and `rexx_vm.h`.

No archived integration commit, ISO, or missing D: object file was recreated in RECOVERY2.
