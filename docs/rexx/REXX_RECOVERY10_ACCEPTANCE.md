# RECOVERY10 acceptance report

## Outcome B — candidate prepared; execution remains disabled

RECOVERY10 contains the complete Mainline forward-port candidate and passed
the affected hosted regressions and fresh PE/ELF builds. The requested
complete normal-execution stack proof was not established. Therefore no
whole-execution byte bound or 1 MiB safety margin is claimed, and the
production gate remains closed.

## Repository identity and preservation

| Checkout | Branch / ref | Commit | Tree | Worktree state |
| --- | --- | --- | --- | --- |
| RECOVERY9R3 | `integration/rexx-recovery9r3` | `1392c7b5c2837d76f04f0bd708811e5d37729a42` | `c206c0fc1ec0fb1e42f8db3f4ad4cc78fca2adef` | clean; no untracked paths |
| Mainline checkout | `codex/s22r43r2` | `76609b19cb5e89dc07e6ad0dc6c23196e787051e` | `f74f7cbea15bea0eaa7ba6f07ea2643fc96be848` | clean; left untouched |
| Original REXX | `REXX_SUPPORT` | `f2877f322dc391eb5677e5ec80c8653b1b3542cd` | `dff7dc32a48c6526d37d9d5c22ebea5118cad4ac` | preserved; 8,244 pre-existing untracked paths |
| RECOVERY10 candidate | `integration/rexx-recovery10` | `6e261a791cefc3f25515dded7052ae275c9a1e16` | `5d0b7d36328dbdb0adf198e3c5b23864bacfe902` | isolated worktree; evidence/build files are ignored or under `docs/rexx` |

Git full fsck completed for all three starting repositories with no
corrupt/missing-object diagnostics. Dangling objects were left in place. The
RECOVERY9R3 acceptance report and evidence archive were preserved; its archive
SHA-256 remains
`e85100b2929a2b347ed4107be4db22473d832fb33e7cb3064016f6fa850792ec`.

Live Mainline was rechecked at `798ba6aa64aa510e293937c2088c6495864942e4`.
The live merge base is `7df44761eeaf7bbc93662b21a82fb651e63bcf12`; full
divergence is 32 RECOVERY9R3 commits and 42 Mainline commits (58 changed files,
11,943 insertions, 64 deletions on the Mainline side). The RECOVERY10 merge
commit has RECOVERY9R3 as first parent and live Mainline as second parent.
See [the compatibility decisions](REXX_RECOVERY10_MAINLINE_COMPATIBILITY.md).

## Build and stack evidence

Fresh MinGW builds passed for default-off PE/ELF, opt-in PE/ELF and the
RECOVERY9 native diagnostic PE/ELF profile. The pinned toolchain used GNU Make
4.4.1, MinGW GCC/G++ 15.2.0, NASM 2.16.03, GNU ld/objdump 2.46.0.20260210,
and Python 3.12.10. Mbed TLS and TF-PSA-Crypto were bootstrapped at the
repository-pinned commits. The opt-in build generated 187 object files, 181
`.su` reports and 181 `.ci` call-graph reports. Six assembly objects have no
compiler frame/call-graph report: `boot.o`, `context_switch_asm.o`,
`native_elf_call.o`, `protected_task.o`, `rexx_ist_entry.o` and
`rexx_private_stack.o`.

The existing compiler-current audit passed for the callback-free synchronous
lexer/parser/compiler/disposal continuation: 60 reachable static frames,
129 maximum parser/compiler activations in its reviewed counters, and a 40-byte
Win64 stack-switch charge. Its subset bound is 68,304 bytes of 1,048,576,
leaving 980,272 bytes for that subset only. This audit does not cover normal
VM execution. Those values are not the REXX execution bound or margin.

The whole execution call graph remains open across bytecode execution,
`INTERPRET`, routines and conditions; allocator and rejection/cleanup paths;
VFS, output, input, clock and ADDRESS services; callback/indirect targets;
assembly switch and interrupt frames; compiler-generated helpers; and
ABI-specific outgoing argument, alignment and shadow-space charges. Existing
depth limits (parser/compiler 128, routines/DO 64, INTERPRET 16) do not by
themselves close every recursion cycle or callback path. Until these targets
and paths are tied to the linked artifacts and bounded, the full normal stack
bound and margin are `null` and the audit fails closed.

## Regression results

- RECOVERY9R3 hosted ownership, guarded-memory, stack-switch, bridge,
  protected-task, timer and Native ELF policy regressions passed; the R9R2
  handoff check passed.
- Mainline extended-state, multitask scheduler, protected resource syscall,
  task termination, S22R33 continuation assembly and S22R36 INT 0x80 stack
  regressions passed.
- RX37 hosted/CLI passed with 28/28 CLI cases. Existing local fixture groups
  passed. ASan and UBSan passed. Regina differential execution was unavailable;
  196 differential cases are `NOT_RUN` for each sanitizer run.
- Default-off artifacts contain zero defined REXX symbols; opt-in PE and ELF
  each contain 393. Opt-in VM entry returns `RESOURCE_LIMIT`, and the shell
  returns RC 127. `REXX_INTEGRATION ?= 0` remains the default.
- Static RECOVERY9 artifact verification passed on the fresh default and
  native diagnostic PEs. No guest QAC run was performed for RECOVERY10.

## Native scope and production gate

RECOVERY9R3's declared historical PASS scope is retained: hardware #DF/IST5,
CPL0 #UD/IST3, nested same-IST3 terminal delivery, NMI/IST6 and a separate
CPL3 lifecycle compatibility profile. Because shared interrupt and protected
task assembly paths changed, this scope is not newly qualified on RECOVERY10.
`#MC`, different-IST nesting, entry/release windows, faulting IRET, NMI
blocking, SMP and the full normal REXX stack remain unqualified. IST bounds do
not establish the normal REXX stack bound. No QAC request was made because a
fresh exclusive admission was not available.

The shell stays at RC 127, `REXX_INTEGRATION=0` remains the default, and VM
execution remains disabled. No release ISO was built and no merge into
Mainline was made. Publication is limited to the new
`integration/rexx-recovery10` integration branch.

Machine results are in [the scorecard](REXX_RECOVERY10_SCORECARD.json) and
`evidence/recovery10/`. The evidence archive contains the raw compiler
reports, build and regression logs, source inventory, and artifact hashes.
Fresh PE/ELF and map files remain in the ignored `kernel/build/recovery10-*`
directories and are identified by SHA-256 in `build-manifest.json`.
