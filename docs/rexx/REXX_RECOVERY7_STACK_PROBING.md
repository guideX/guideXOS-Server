# RECOVERY7 compiler stack probing

**Status:** compiler mechanism and representative fixed/dynamic growth pass the hosted probe harness; the full kernel callback graph is not yet covered by a cumulative bound.

**Source commits:** `d00c2131720d9b4d1a37194db513191e7f85dc32` (opt-in compiler flags and probes), `e0891c98ee7b5eef056398d1d72571d2b3358dd7` (hosted exception and stack regression evidence).

## Selected compiler mechanism

The tested toolchain is `g++.exe`/`gcc.exe` from MinGW-W64 GCC 15.2.0, target x86_64, Microsoft x64 ABI. RECOVERY7 uses `-fstack-clash-protection` together with the kernel's `-mno-stack-arg-probe -fno-stack-check`. GCC emits repeated 4 KiB stack adjustments followed by memory touches. A residual partial page is also touched after dynamic allocation.

The probe disassembly in `evidence/recovery7/stack-probe-runtime/stack-probe-disassembly.txt` shows a 12 KiB fixed frame as three `sub rsp,0x1000` / `or [rsp],0` pairs. For dynamic `alloca`, it shows a loop subtracting 4 KiB and touching `[rsp+0xff8]`, followed by a touch for the residual. The harness grows a custom protected stack, verifies the Win64 entry alignment and shadow/stack arguments through an assembly callback, checks return values and RSP restoration, and confirms an inaccessible lower page terminates a child with `STATUS_ACCESS_VIOLATION`.

The standalone freestanding probe object has zero undefined symbols. PE inspection of the opt-in image reports empty Import Directory and Import Address Table entries. `nm -u` on the PE itself was discarded as an import check because it reports COFF symbol-table entries; the corrected note is `evidence/recovery7/final-image-import-inspection.txt`.

## Build scope and limits

The flag is applied to the ten REXX C translation units, REXX shell/VFS bridge and allocator units, and guarded-stack support. It is not imposed on every kernel translation unit: broad application of the flag triggered a GCC internal compiler error in unrelated `core/desktop.cpp`. The exception audit separately compiled `interrupts.cpp` and `native_elf_baremetal.cpp` with the flag and stack-usage output; it is recorded in `evidence/recovery7/exception-stack-audit/`.

The hosted probe proves emitted instructions for representative fixed and dynamic allocations. It does not prove every compiler-generated frame or every downstream kernel callback is probed. The current private-stack ABI harness validates the assembly switch and exact restoration but builds the legacy heap-backed harness path; it does not execute the kernel guarded mapper. The opt-in kernel build compiles that integration path, while the hosted memory harness tests the mapping API independently.

## Evidence and decision

Run `scripts/test-rexx-recovery7-stack-probes.ps1 -OutputDirectory docs/rexx/evidence/recovery7/stack-probe-runtime` to reproduce the compiler and hosted probe evidence. The freestanding object, generated assembly, disassembly, compiler version, and empty undefined-symbol report are retained there.

The probing mechanism is accepted for the selected REXX/runtime translation units. No claim is made that the entire shell, VFS, allocator, serial, or exception-service call graph has a complete per-path stack bound. That unresolved scope is detailed in `REXX_RECOVERY7_CUMULATIVE_STACK_BOUND.md`.
