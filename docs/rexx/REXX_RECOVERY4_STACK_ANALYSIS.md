# RECOVERY4 stack analysis

**Assessment date:** 2026-12-03  
**Source revisions:** integration parent e442a0096cd16d17e68409c2535f8fb21db095bb; recovered REXX f2877f322dc391eb5677e5ec80c8653b1b3542cd  
**Decision:** the 1 MiB stack is a provisional capacity. A complete cumulative bound is not established, so it is not an execution-safety proof.

## Fresh compiler record

The opt-in AMD64 kernel was rebuilt from the integration checkout with REXX enabled and GCC stack reporting enabled. The successful command and full output are in evidence/recovery4/freestanding-stack-audit-posix.log. The build used x86_64-w64-mingw32 GCC/G++ 15.2.0, NASM, C11 for the recovered interpreter, C++14 for kernel adapters, -O2, -ffreestanding, -mno-red-zone, -mno-mmx, -mno-sse, -mno-sse2, -mno-stack-arg-probe, -fno-stack-check, -fno-stack-protector, and -fstack-usage -fcallgraph-info=su. The optional CPL3 fault-recovery and timer-preemption diagnostics were off. The kernel PE and ELF links both completed.

Current per-function .su and .ci reports for all REXX objects plus VFS, interrupt, Native ELF, memory-foundation, and protected-task objects are copied under evidence/recovery4/stack-usage. The interpreter CLI, compiler, parser, and VM .su files match the RECOVERY3 records byte-for-byte. The interpreter source commit is unchanged.

Largest REXX-defined frames in the fresh report:

| Function | Frame bytes |
| --- | ---: |
| rexx_compiler_compile | 6,368 |
| rexx_decimal_multiply | 6,368 |
| rexx_decimal_add | 5,392 |
| rexx_cli_execute_source | 5,344 |
| rexx_decimal_divide | 1,760 |

Callback and adapter examples from the same build are 48 bytes for shell_rexx_address_dispatch, 128 bytes for rexx_run_on_private_stack, 320 bytes for guidexos_rexx_vfs_open, and 720 bytes for kernel::vfs::open. kernel::vfs::read is 64 bytes and close is 96 bytes. The dispatch graph continues from the address callback into write_rexx_kernel_version and kernel output services; not every external service is bounded by the REXX translation-unit report.

## Cumulative path and phase analysis

Interpreter work is phase-separated: source load and parsing/compiler recursion complete before VM execution; error cleanup and teardown follow those phases. Parser/compiler maxima therefore do not all coexist with VM routine, DO, and INTERPRET frames. The RECOVERY3 internal estimate summed conservative recursive-SCC contributions across those separate phases. It remains 110,272 bytes for REXX-defined frames; it is intentionally not reduced in RECOVERY4 because a fresh correlated, path-specific maximum was not derived.

The current 1,048,576-byte capacity is 9.51 times that internal estimate, leaving 938,304 nominal bytes (89.47 percent) before other paths. This is only arithmetic against the interpreter-internal envelope. It is not the remaining safety margin: shell entry, production output, VFS and allocator callees, external compiler/runtime callees, ABI shadow space, assembly switch frames, and fault entry are not all included in the envelope.

GCC emitted 44 __indirect_call edges in the current REXX call graphs. They include output, stream/VFS, data-stack, built-in, and host-service function pointers. Concrete production callback targets are exercised by hosted tests, but those graphs do not provide a bounded stack for every target or for reentrant calls. External runtime and kernel callees also remain outside the REXX-only SCC calculation.

Recursion limits remain source-enforced: parser/compiler nesting limits are 128; VM routine depth is 64, DO depth is 64, and INTERPRET depth is 16. Guards reject before the corresponding recursive descent or VM depth increment. These limits bound interpreter recursion dimensions, but they do not bound callback recursion, kernel service internals, or asynchronous event entry.

## Interrupt and exception cost

In the selected integration baseline, IRQs use IST1 and a separate kernel IRQ stack. They do not consume the active REXX stack. Exceptions use IST0. REXX would execute at CPL0, so an exception first creates its hardware frame on the current REXX stack; the normalized stub then pushes the vector/error words and 15 GPRs before switching to the dedicated exception-dispatch stack. That is approximately 160 bytes for an exception without a hardware error code or 168 bytes with one, before the dispatch stack switch. The frame is bounded in size but can arrive at any interpreter depth. The private heap allocation has no production guard page or remaining-stack check, so this asynchronous cost cannot be proven safe near the lower boundary.

## Measurements and decision

The production switch harness measured 13,712 bytes for the CLI callback case and 80,704 bytes during deep error unwinding. These are observations from finite inputs, not worst-case bounds. The hosted test uses protected pages; the kernel allocation uses a 64-byte low canary and a high-water fill scan. A canary reports damage after the call and does not prevent an overflow from corrupting adjacent heap memory.

The selected capacity is a conservative implementation starting point, not a qualified execution budget. Keep the production shell gate at RC 127 until callback/external paths, nested callback policy, exception entry, and a preventive overflow boundary have a defensible cumulative bound.
