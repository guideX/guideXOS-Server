# REXX RECOVERY3 — Source Import

## Provenance and manifest

The recovered REXX_SUPPORT tree at f2877f322dc391eb5677e5ec80c8653b1b3542cd is the authoritative source. Before copying, a 23-entry file manifest recorded source path, source commit, Git blob, SHA-256, destination path, whether the destination existed, adaptation, and resulting destination SHA-256. All 23 destinations were absent before import. The manifest is docs/rexx/evidence/recovery3/source-import-manifest.json.

The imported set is ten freestanding C translation units; eleven headers; and the historical shell adapter source/header. The hosted-only rexx_main.c is intentionally excluded.

### Interpreter translation units

- rexx_lexer.c, rexx_parser.c, rexx_compiler.c, rexx_data_stack.c, rexx_vm.c
- rexx_builtin.c, rexx_numeric.c, rexx_output.c, rexx_os_io.c, rexx_cli.c

### Headers

- rexx_builtin.h, rexx_cli.h, rexx_compiler.h, rexx_data_stack.h, rexx_lexer.h, rexx_numeric.h
- rexx_os_io.h, rexx_output_capability.h, rexx_output.h, rexx_parser.h, rexx_vm.h

### Historical shell adapter

- kernel/shell/rexx_shell_cmd.cpp
- kernel/shell/rexx_shell_cmd.h

## Source adaptations

Four files were adapted for current Mainline boundaries; the manifest records each exact destination hash and rationale.

- rexx_builtin.c adds a local bounded byte-search helper because Mainline's freestanding string.h does not declare memchr. This does not change a built-in or language behavior.
- rexx_cli.c and rexx_cli.h add an invocation-owned ADDRESS dispatcher entry point and local bounded NUL scans. Existing CLI entry points remain available.
- kernel/shell/rexx_shell_cmd.cpp uses the current shell services, implements the strict ADDRESS KERNEL version gate, and returns RC 127 for the rexx shell command until private-stack qualification is complete.

No interpreter built-in was added or recategorized. The RX38 inventory remains 75 built-ins: 61 implemented, 7 not implemented, 5 partial, 1 not assessed, and 1 deliberately not implemented. RX38 production C/header source was unchanged from RX37; the RECOVERY2 report and RX37 suite remain the source-supported interpreter qualification.

## Preserved interpreter functionality

The imported interpreter retains lifecycle and error cleanup, numeric and string operations, variables and routines, the VM-owned data stack, QUEUE/PUSH/PULL/PARSE PULL/QUEUED, VALUE, RANDOM, EXTERNALS, output capability metadata, optional host-provider interfaces, and existing resource limits. Relevant source ceilings include 16 MiB script input, parser/compiler nesting of 128, VM routine depth 64, DO depth 64, and INTERPRET depth 16. The production integration does not install an input provider or stream provider. The kernel build selects the GXOS_BARE_METAL VFS implementation; hosted stdio fallback is not linked into the kernel.

The fresh hosted RX37 cumulative run against the recovered f287 source passed, with 4,203 focused assertions and 28/28 CLI cases. ASan and UBSan each passed all 36 build/run targets. Regina differential execution remained unavailable: 196 cases were not run. These qualify the recovered interpreter source, not Server runtime integration.