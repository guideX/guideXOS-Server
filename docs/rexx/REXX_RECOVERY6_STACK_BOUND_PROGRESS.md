# RECOVERY6 cumulative stack-bound progress

## Current conclusion

The previous 110,272-byte REXX-only envelope remains a historical estimate, not a certified maximum. RECOVERY6 closes the single-owner admission edge and identifies the concrete default VFS and shell ADDRESS candidates. It does not derive a complete cumulative bound across recursive interpreter phases, kernel services, callback dependencies, and exception entry. There is no qualified headroom number for the 1 MiB stack.

## Current frame evidence

RECOVERY6 rebuilt the freestanding AMD64 REXX objects with GCC `-fstack-usage` and `-fcallgraph-info=su`. The current reports contain 318 function records across 15 REXX C/C++ translation units. The largest frames remain:

| Function | Static frame bytes |
| --- | ---: |
| `rexx_compiler_compile` | 6,368 |
| `rexx_decimal_multiply` | 6,368 |
| `rexx_decimal_add` | 5,392 |
| `rexx_cli_execute_source` | 5,344 |
| `decimal_integer_operation` | 3,424 |
| `binary_decimal` | 2,400 |
| `rexx_decimal_power` | 2,288 |
| `rexx_builtin_random.part.0` | 2,272 |
| `rexx_decimal_divide` | 1,760 |
| `compare_values.constprop` | 1,744 |

New and relevant current integration frames include `rexx_run_on_private_stack` 128 bytes, its entry thunk 8 bytes, each atomic gate operation 8 bytes, `shell_cmd_rexx_line` 128 bytes, `shell_cmd_rexx` 48 bytes, `shell_rexx_address_dispatch` 48 bytes, `rexx_os_read_file_ex` 160 bytes, and VFS bridge open/size/read/close at 320/8/48/48 bytes. These are per-function static compiler reports. They do not sum to a call-path maximum. The full `.su` and `.ci` output is in `evidence/recovery6/stack-audit/`.

## Phase status

| Phase | Supported observations | Bound status |
| --- | --- | --- |
| Argument parsing and source loading | `guide_rexx_main_internal` 272 bytes; `rexx_cli_execute_source` 5,344; `rexx_os_read_file_ex` 160. Bare-metal VFS bridge frames are reported separately above. | The individual frames and default target are known. Resolver/VFS internals, allocator internals, and combined call path are not included in a proven total. |
| Parsing and compilation | `rexx_compiler_compile` 6,368; parser/compiler source ceilings are 128. | Recursive SCC path is not freshly correlated with all compiler-generated frames and caller phases. The historical 110,272 envelope is not promoted to a bound. |
| VM and routines | `rexx_vm_execute` is 992 bytes; routine and DO nesting ceilings are 64; INTERPRET is 16. | VM call paths, error-condition recursion, and nested compile/execute combinations are not a complete maximum. |
| Numeric built-ins | Decimal multiply 6,368, decimal add 5,392, integer operation 3,424, divide 1,760, and power 2,288. Built-ins are selected from an immutable table of 61 descriptors. | Target identity is closed. Input-dependent loops and the maximum caller/builtin recursion path have not been converted to one stack ceiling. |
| Callback and downstream services | Production shell entry is currently unreachable. If enabled later, the default VFS and exact ADDRESS KERNEL candidate are identified; optional input, clock, capability, and byte-stream providers are absent. | Kernel VFS, resolver, allocator, output, and exception service stacks are not cumulatively bounded. Caller-supplied optional targets remain unsupported. |
| Error unwinding and teardown | Synchronous callback context and allocation cleanup are tested; invocation gate remains owned through stack measurement and free. | Error output and cleanup call paths have no phase-correlated cumulative report. |
| Switch and asynchronous entry | The assembly switch reserves 32 bytes of Microsoft x64 shadow space and performs a normal call/return; the call/return adds an 8-byte return address. Current wrapper frames are reported. IRQs use IST1. | Exceptions use IST0 and initially consume the interrupted stack. Normalized frame/register-save cost is approximately 160 bytes without an error code and 168 with one, but arbitrary-depth safety is not established. |

## Measurements are not maxima

Hosted private-stack tests observed 80,832 bytes in the MinGW harness, 88,664 in the MSVC ASan harness, and 82,304 in the clang-cl UBSan harness. The bridge test observed 13,224 bytes. Earlier RECOVERY4 measurements were 80,704 bytes for deep error unwind and 13,712 for the CLI callback case. These are harness-specific finite high-water readings; they do not establish an interpreter or kernel upper bound.

The IRQ stack is a separate 16 KiB IST1 stack in the ordinary AMD64 build. CPU exceptions default to IST0; the CPU frame and normalized stub writes therefore occur on the active REXX stack before the stub switches to the exception-dispatch stack. The existing #PF path prints and halts, but this does not make a stack-guard fault safe. See `REXX_RECOVERY6_STACK_PROTECTION_DESIGN.md`.

## Acceptance boundary

The non-reentrant gate closes simultaneous private-stack invocations and callback reentry through that entry. It does not close direct exported-CLI calls, downstream kernel frame depth, or asynchronous entry. The 110,272-byte number is retained only to document the prior method; subtracting it from 1 MiB would not yield usable safety margin. Production execution remains disabled.
