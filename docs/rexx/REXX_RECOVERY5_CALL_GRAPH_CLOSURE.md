# RECOVERY5 call-graph closure

**Assessment:** partial. The emitted indirect calls are inventoried, but their complete target stacks and reentry paths are not closed. Shell execution remains disabled with RC 127.

## Evidence scope

The integration report set was rebuilt from branch integration/rexx-recovery5 at base 5647d5c78168ff3b13aed298cd31f2d4806c52aa with GCC/G++ 15.2.0, AMD64 freestanding flags, -O2, -fstack-usage, and -fcallgraph-info=su. It contains 14 REXX C/C++ translation units. Fresh REXX .su files match the RECOVERY4 copies byte-for-byte.

The compiler emitted 37 __indirect_call records: 36 in the ten REXX C units and one in the C++ private-stack adapter. They correspond to 27 distinct source expressions; some GCC graph records repeat one expression in multiple graph contexts. A separate compile of the current REXX_SUPPORT source at f2877f322dc391eb5677e5ec80c8653b1b3542cd emitted 36 C records. That source snapshot is a cross-check, not an integrated kernel build: rexx_builtin.c, rexx_cli.c, and rexx_cli.h differ from the integration snapshot.

RECOVERY4 documented 44 indirect-call records. Neither fresh report set reproduces 44. The seven-record discrepancy is unresolved. The exact .su/.ci inputs are preserved under evidence/recovery5/stack-usage.

## Emitted indirect-call inventory

| Translation unit and source line | Records | Callback or target family | Target closure |
| --- | ---: | --- | --- |
| rexx_builtin.c:4685 | 1 | RexxBuiltinContextFunction | Descriptor-selected built-in handlers are repository code; their downstream calls still need inclusion in a path bound. |
| rexx_builtin.c:4688 | 1 | RexxBuiltinFunction | Same built-in descriptor table; no arbitrary shell target is selected here. |
| rexx_cli.c:54 | 1 | RexxVMOutputCapabilityReader via RexxOutputHost | Optional host-supplied callback. The kernel shell entry is disabled. |
| rexx_data_stack.c:48 | 1 | RexxDataStackDeallocate | Per-stack function pointer; production VM uses REXX allocator wrappers, while the API permits injected allocators. |
| rexx_data_stack.c:76 | 1 | RexxDataStackAllocate | Same allocator contract. |
| rexx_data_stack.c:150 | 1 | RexxDataStackDeallocate | Same allocator contract. |
| rexx_os_io.c:272 | 1 | VFS open operation | Process-global operations table. Bare-metal default reaches the kernel VFS bridge; the public setter permits replacement. |
| rexx_os_io.c:275 | 1 | VFS close after failed open | Same process-global operations table. |
| rexx_os_io.c:283 | 1 | VFS size operation | Same process-global operations table. |
| rexx_os_io.c:305 | 1 | VFS read operation | Same process-global operations table. |
| rexx_os_io.c:319 | 2 | VFS close during cleanup | Same source expression appears twice in the compiler graph. |
| rexx_os_io.c:390 | 2 | ADDRESS dispatcher | Same callback is represented through the dispatcher and VM adapter graph contexts. Registration is process-global; null returns RC 127. |
| rexx_output.c:172 | 1 | RexxOutputWriter | Host-supplied output callback; kernel target writes through the shell output service. |
| rexx_output.c:190 | 1 | RexxOutputFlusher | Optional host callback; no kernel stack ceiling is recorded. |
| rexx_private_stack.cpp:35 | 1 | RexxPrivateStackEntry | Public helper entry pointer. The helper is link-visible, but shell execution currently returns before invoking it. |
| rexx_vm.c:415 | 1 | RexxVMClockReader | Per-VM injected clock source. |
| rexx_vm.c:1670 | 1 | RexxVMOutputCapabilityReader | Per-VM callback; setter guards some mutation/reentry but not arbitrary external stack depth. |
| rexx_vm.c:2051 | 1 | Byte-stream resolver | Per-VM provider; callback-active guard detects same-VM callback recursion. |
| rexx_vm.c:2152 | 1 | Byte-stream resolver | Per-VM provider. |
| rexx_vm.c:2204 | 1 | Byte-stream seeker | Optional per-VM provider callback. |
| rexx_vm.c:2230 | 1 | Byte-stream reader | Per-VM provider. |
| rexx_vm.c:2391 | 9 | Trace output writer | Nine graph records reference one source expression and callback field. |
| rexx_vm.c:2493 | 1 | Environment-aware ADDRESS dispatcher | Per-VM host callback. A kernel adapter function restricts commands to KERNEL/version, but the disabled shell command currently does not call the interpreter. |
| rexx_vm.c:2498 | 1 | Legacy command dispatcher | Per-VM host callback. |
| rexx_vm.c:3519 | 1 | PULL input reader | Per-VM host callback; arbitrary embedder target is not stack-bounded here. |
| rexx_vm.c:6139 | 1 | SAY output writer | Per-VM host callback. |
| rexx_vm.c:6141 | 1 | SAY newline output writer | Same callback as previous row, separate call expression. |

## Fixed targets, configurable targets, and gaps

The built-in descriptor table limits the code targets of built-in dispatch. The remaining callback families are host or kernel service boundaries. Per-VM ownership reduces accidental sharing of VM state, but the provider implementations and any nested calls they make are outside the REXX .su graph. VFS operations and the low-level ADDRESS dispatcher are process-global mutable registrations. The REXX allocation shim also keeps unsynchronized global live-allocation counters.

The default bare-metal VFS callback path is known: guidexos_rexx_vfs_open/size/read/close enter kernel::vfs. The report measures selected wrapper frames (320 bytes for open, 48 for read, and 48 for close) and kernel::vfs frames (720 for open, 64 for read, and 96 for close). These are per-function frames, not complete bounds for their lower-level filesystem and allocator calls. Output eventually enters the kernel shell output service; a bound for the complete console path is not established.

The shell ADDRESS adapter accepts only the KERNEL environment and exact lowercase version command. The shell REXX command itself emits the disabled message and returns 127 before calling the interpreter. Therefore the production shell currently exposes no live callback chain into REXX. That fail-closed fact is a reachability restriction, not proof that the link-visible callback APIs are safe to enable.

## Closure decision

The generated edges are enumerated, but dynamic target implementations, nested callback behavior, SMP ownership, all downstream kernel/library frames, the 44-versus-37 record discrepancy, and asynchronous exception cost are not closed into one cumulative path. Do not treat this inventory as an execution-safety proof. Keep REXX_INTEGRATION opt-in and shell execution at RC 127.
