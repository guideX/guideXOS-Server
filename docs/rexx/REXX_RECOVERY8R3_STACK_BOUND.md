# RECOVERY8R3 normal-stack bound

**The synchronous AMD64 parser/compiler transaction is bounded by 68,304 bytes on the 1,048,576-byte guarded stack.** The calculated headroom is 980,272 bytes. This bound covers the callback-free lexer, parser, compiler and disposal transaction for the audited GCC 15.2.0 Win64 objects. It assumes a valid RECOVERY7 mapping, exclusive ownership, stable source bytes and a synchronous continuation. The production shell remains at RC 127 and the build default remains `REXX_INTEGRATION=0`. [Machine-readable proof](evidence/recovery8r3/stack-bound.json).

## Stack boundary

The opt-in kernel rules compile the parser, compiler, lexer, allocator and kernel memory routines with their regular freestanding flags. The audit adds a separate object for the fixed qualification continuation with the same architecture and stack-probe flags. This object omits permit observers and allocator fault callbacks. It stays outside the production link. The hosted ownership harness builds the same fixed continuation with its test instrumentation. Its CRT and test callbacks are outside the freestanding bound. [Compiler commands](evidence/recovery8r3/build-commands.txt), [kernel artifacts](evidence/recovery8r3/builds.json).

The launcher passes the concrete `invoke_compile` address in Win64 RDX. The NASM switch saves R12 and the original RSP on the originating stack, switches to the aligned usable top, reserves 32 bytes of caller shadow space and calls the fixed target. The audit charges 40 bytes for that sequence, including the return address. The post-switch root calls lexer initialization, owned parsing, owned compilation and owned AST disposal in sequence. The runner reserves and initializes the mapping before the switch. It measures, releases and retries cleanup of the mapping after restoring the original RSP. Those operations use the originating stack. [Launcher disassembly](evidence/recovery8r3/machine/rexx-audit-rexx_private_stack.txt), [switch disassembly](evidence/recovery8r3/machine/arch-rexx_private_stack.txt).

## Cumulative calculation

The audit starts from `invoke_compile` and follows GCC's optimized call graph through the kernel allocator and memory routines. It checks all 60 reachable frames across the transaction and public rejection roots against both GCC report formats, COFF unwind records and the emitted stack adjustments. It rejects a reachable missing or nonstatic frame, an unresolved GCC call target, and a reachable cycle without a depth charge. The object checks reconcile named local function references and link relocations with the GCC graph. Compiler-generated register calls use the graph's resolved callee sets. The NASM register call is checked separately against the launcher's compiled fixed target.

The walk charges each live frame its reported bytes plus eight extra bytes. The extra charge conservatively counts a return slot even where GCC already includes it. All call edges retain their callers in the model, including sibling jumps. At each state the walk takes the maximum over callees, since sequential calls release their stack frames before the next begins. 322,792 depth states were visited.

| Depth charge | Source rule | Charge in the walk |
| --- | --- | --- |
| Shared parser nesting | `rexx_parser_parse_clause` and `rexx_parser_parse_expression_internal` enter the same 128-level counter before descending. DO and SELECT also charge the counter. | Both guarded entries share 129 activations, including the rejecting frame. Ignoring extra DO and SELECT charges widens the bound. Clause-list and call-argument frames retain their own byte costs. |
| Compiler clause depth | `rexx_compiler_compile_clause_list` checks its own 128-level counter and retains its charge throughout clause emission. | 129 clause-list activations including rejection. |
| Compiler expression depth | `rexx_compiler_compile_expression` checks a separate 128-level counter. `rexx_compiler_emit_call` can stay live across argument compilation. | 129 expression activations including rejection, with the intermediate emit-call frames charged on the actual graph edges. |

The rejecting activation is allowed to take outgoing graph edges under the same remaining budgets. This deliberately overestimates paths that would return immediately after hitting a limit. It covers rejection diagnostics and captures the combined clause and expression prefixes without assuming that a single source program reaches all the modeled maxima. The source hashes in the verifier bind this reasoning to the reviewed counter and switch implementations.

| Component | Conservative bytes |
| --- | ---: |
| NASM private-stack call boundary | 40 |
| Fixed continuation frame, including the extra charge | 456 |
| Lexer initialization stage | 16 |
| Parser stage, including lexical errors, allocation and failure disposal | 60,576 |
| Compiler stage, including intermediate calls, allocation and chunk disposal | 67,808 |
| Owned AST disposal stage | 160 |
| **Total, with the maximum of the four stages** | **68,304** |

The maximizing compiler walk retains 129 clause-list frames, 129 expression frames and 130 emit-call frames. Its terminal path passes through symbol interning, capacity growth, realloc, free, kernel delete and heap coalescing. The graph also covers new, calloc, memcpy, memset, memcmp, error propagation, partial chunk cleanup and loop fixup cleanup. AST disposal walks the allocation list after the compiler returns. The compiler's 6,352-byte frame includes four register pushes and fixed stack allocations of `0x1000` and `0x8a8` plus the incoming return slot. Its probe touches the newly allocated page at RSP. The older 49,376-byte subtotal and hosted high-water measurements are outside the calculation. [Compiler probe instructions](evidence/recovery8r3/machine/compiler-probe.txt), [raw GCC reports](evidence/recovery8r3/reports).

This is a static bound for the audited synchronous transaction under the checked build flags. The VM, INTERPRET, VFS, output, clock, input and ADDRESS dispatch are outside its reachable graph. Native mapping and asynchronous entry still have separate qualification requirements. [16 KiB IST qualification gaps](REXX_RECOVERY8R3_IST_QUALIFICATION.md).

## Reproduce

From the `kernel` directory, use a fresh build directory with the pinned Mbed TLS dependency already available.

```powershell
mingw32-make -j8 ARCH=amd64 REXX_INTEGRATION=1 BUILD_DIR=build/recovery8r3-verify SHELL=cmd.exe '.SHELLFLAGS=/d /s /c' 'EXTRA_CFLAGS=-fstack-usage -fcallgraph-info=su' all rexx-compile-stack-audit
python ../scripts/audit-rexx-compile-stack.py --object-dir build/recovery8r3-verify/obj --output build/recovery8r3-verify/stack-bound.json
```

Disposable verifier runs confirmed rejection of a missing indirect target, an uncharged cycle, mismatched GCC reports and jointly altered GCC reports that disagree with the COFF prologue. [Negative verification transcript](evidence/recovery8r3/runs/proof-negative.txt).
