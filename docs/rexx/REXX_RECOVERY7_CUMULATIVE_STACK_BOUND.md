# RECOVERY7 cumulative stack-bound progress

**Result:** no certified cumulative maximum or safety margin is available. This is the primary reason the offline result remains Outcome B.

**Audited source commits:** `03a62b16832c297d719b08a335c3c2142ed8fc6b`, `d00c2131720d9b4d1a37194db513191e7f85dc32`, `9d77eaa76b015fa2a9baacf307674f1881999f80`, `e0891c98ee7b5eef056398d1d72571d2b3358dd7`.

## Stack and source limits

The REXX mapping has 1,048,576 usable bytes and one inaccessible 4,096-byte lower guard. The high-water scan is an observation aid; it does not establish a worst case. The existing S22 exception dispatcher stack is 16 KiB. RECOVERY7 adds five independent 16 KiB IST stacks (IST3–IST7); those capacities do not increase the REXX stack's usable size.

The synchronous stack switch saves R12 on the original kernel stack, places the new RSP at the aligned 1 MiB stack top, reserves the required 32-byte Microsoft x64 shadow area, and executes `CALL` (8-byte return address). The entry observes `RSP % 16 == 8`; the assembly restores the exact saved caller RSP before teardown. These fixed ABI costs are understood, but they do not bound nested callees or compiler spills.

Current per-function compiler reports include:

| Function | Frame bytes |
| --- | ---: |
| `rexx_compiler_compile` | 6,368 |
| `rexx_decimal_multiply` | 6,368 |
| `rexx_decimal_add` | 5,392 |
| `rexx_cli_execute_source` | 5,344 |
| `decimal_integer_operation` | 3,424 |
| `rexx_vm_execute` | 992 |
| `rexx_run_on_private_stack` | 192 |
| `reserve_rexx_supervisor_stack` | 128 |
| `release_rexx_supervisor_stack` | 96 |
| `gxos_native_exception_dispatch` | 208 |
| `interrupts::init` | 112 |

The complete REXX/support audit contains 16 translation units, 327 function records, 16 call-graph files, and 41 unique unresolved indirect call sites (60 graph records). A separate audit covers the two guarded exception translation units. The source/compiler artifacts are in `evidence/recovery7/stack-audit/` and `evidence/recovery7/exception-stack-audit/`.

The interpreter enforces parser nesting 128, compiler nesting 128, routine depth 64, DO depth 64, INTERPRET depth 16, default instruction budget 1,000,000, parse source/work caps of 16 MiB, INTERPRET source cap of 65,536 bytes, and dynamic INTERPRET source cap of 262,144 bytes. These bound work and some recursion dimensions; they do not add up to a stack-byte maximum.

## Phase and path composition

Source reading and parser/compiler setup execute before VM dispatch in the normal CLI flow, but compiler recursion and error cleanup can coexist with their callers. VM routines, numeric built-ins, INTERPRET, output, and command callbacks execute on the private stack. Heap-backed parser/VM data structures do not consume stack directly, but their allocator/error paths can add call depth. A maximal function frame from each phase cannot simply be added: the actual call path, recursion SCCs, indirect target selection, and lifetime overlaps must first be resolved.

The machine-readable list `evidence/recovery7/stack-audit/indirect-call-sites.json` is the line-by-line unresolved edge inventory. Its open edges include:

- `AddressSpacePlatform` mapping, CR3, NX, invalidation, and critical-section callbacks used by guarded reserve/release.
- REXX VFS open/size/read/close and file-read capability callbacks.
- ADDRESS dispatch, CLI output/flush, VM output/clock/trace, command dispatch, parse/execute handlers, byte-stream I/O, and built-in dispatch.
- Interpreter entry through the private-stack callback.
- Downstream kernel VFS/resolver, allocator, output, and serial services, including error and cleanup paths.

Some direct exported CLI and shell entry points also bypass the narrow private-stack invocation path. These need either a closed stack path or an enforceable entry-depth budget. The current reports are per-function and do not close recursive SCCs or these callback/service continuations.

## Unresolved calculation

| Quantity | Status |
| --- | --- |
| Per-function frames for audited TUs | Measured with GCC 15.2.0 `-fstack-usage` |
| Representative compiler fixed/dynamic probes | Verified in hosted disassembly/runtime harness |
| Complete REXX phase maxima and recursion composition | Unresolved |
| VFS/allocator/output/serial downstream callback maxima | Unresolved |
| Error unwinding and direct exported CLI paths | Unresolved |
| Exception stack maximum and nested interrupt service reserve | Unresolved |
| Cumulative maximum bytes and explicit safety margin | Not calculated |

Do not reuse the historical `110,272 bytes` as a certified maximum. Do not infer a margin by subtracting it from 1 MiB. The finite hosted high-water result of 80,704 bytes is a regression sample only.
