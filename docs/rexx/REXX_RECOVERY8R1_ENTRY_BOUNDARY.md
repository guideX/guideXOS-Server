# RECOVERY8R1 entry boundary: partial checkpoint

Base: `edde2c1ea1d93361bbd024ddacee8326b0fdb159`. The current kernel profile remains disabled. The additional parser and compiler guards reject every direct call in `GXOS_BARE_METAL && GXOS_REXX_INTEGRATION`; they do not provide an enabled, invocation-owned profile.

| Entry or continuation | Source and calling context | Current kernel-profile disposition |
| --- | --- | --- |
| Shell | `kernel/shell/rexx_shell_cmd.cpp`, `shell_cmd_rexx` | Returns 127; no private stack or parser. |
| CLI and embedders | `rexx_cli.c`, `guide_rexx_main_internal` and public wrappers | Returns 127 before source read, interpreter, or host callbacks. |
| Direct parser | `rexx_parser.c`, `rexx_parser_init`, `rexx_parser_parse` | Init still lexes two tokens; parse rejects before AST allocation. Hosted callers remain supported. |
| Direct compiler | `rexx_compiler.c`, `rexx_compiler_compile` | Rejects before chunk allocation. Hosted callers remain supported. |
| VM and INTERPRET | `rexx_vm.c`, `rexx_vm_execute`, `compile_interpret_source`, `execute_interpret` | VM execute rejects; INTERPRET would invoke the same parser and compiler inside the VM continuation if enabled. It is not qualified. |
| Routine execution and error recovery | `rexx_vm.c`, VM dispatch and condition handling | Behind rejected VM execute; future recursive depth, unwind, and callbacks require analysis. |
| Callback reentry | `kernel/shell/rexx_invocation_gate.cpp`, `rexx_private_stack.cpp` | Private-stack entry rejects; registration shares a nonblocking gate. The gate is a busy bit, not proof that a given caller owns it or runs on the guarded stack. |
| Direct cleanup | `rexx_parser_free_ast` and `rexx_bytecode_chunk_free` | Public cleanup remains callable. AST cleanup is recursive; callers supplying ASTs are not covered by the new parse guard. Do not treat all parser-related operations as bounded by the guards. |
| Diagnostics and tests | `tests/rexx_recovery8_entry_gate_test.c`, hosted compiler test | The former exercises kernel-profile rejection; the latter exercises normal hosted compilation. Neither proves native CPU behavior. |

## Architectural boundary still required

No production invocation can currently satisfy an owner/stack contract: the private-stack runner deliberately returns `ExecutionDisabled`, and the existing single global busy bit cannot distinguish the owner from another CPU, interrupt, or callback. Treating a set busy bit as authorization would permit a bypass. A future design must bind entry to a live invocation and the actual execution context/stack, cover reentry and teardown, and preserve hosted APIs. INTERPRET must be included without permitting arbitrary nested owners. Do not remove the present guards until that contract and cumulative budget are qualified.

The kernel-profile entry-gate test passed 31 checks, including direct parser/compiler rejection and null output; the private-stack gate test passed. A hosted lexer/parser/compiler smoke test passed. These tests do not exercise authorized kernel parser/compiler entry, recursion ceilings, allocation failure, callback reentry, concurrency, or native faults. Existing RECOVERY8 untracked evidence is not part of this checkpoint.
