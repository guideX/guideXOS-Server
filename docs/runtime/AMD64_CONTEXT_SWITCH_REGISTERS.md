# AMD64 context switch: lost callee-saved registers

**Fixed in `d68e39c4`. Verified hosted, and in one guest boot of the task-arena fixture kernel.** Notes also passed one guest boot on the production kernel with this fix. **That kernel, `A31962E9...EAC9`, is the accepted production kernel since 2026-12-25.**

## Defect

The kernel is built with MinGW, so it follows the Windows x64 calling convention: a call must preserve `rsi`, `rdi` and `xmm6`-`xmm15` as well as `rbx`, `rbp` and `r12`-`r15`. `switch_context` saved only the last group.

In the R3B3 guest boot, a resumed joiner used a stale `rsi` and wrote "Running" into the exiting worker's thread record. The join was then refused. The full chain is in `docs/dotnet/DOTNET_RECOVERY3_R3B3_STOPPABLE_FINALIZER_WORKER.md`.

## Fix

The Windows x64 frame grows from 64 to 240 bytes and holds all of them. The kernel itself does not use SSE, but managed code does, so the `xmm` registers are included. The System V build is unchanged. Static assertions tie the structure to the offsets used in the assembly.

MXCSR and the x87 control word are not switched. Every thread uses the same values today.

## Verification

The hosted scheduler rig used Windows fibers, which preserve every register and hid this defect. It now runs the kernel's own `context_switch.cpp` on the kernel's own thread stacks.

| Suite | Result |
| --- | --- |
| Context switch: `scripts/test-kernel-context-switch.ps1` | Fixed 4/4. Before the fix 0/4. 36/36 mutants caught, one per register save and restore |
| Thread exit | Fixed 7/7, 4/4 mutants caught |
| Worker gate | 15/15 cases, 15/15 mutants. Script checks 23/24 |
| R3B2 | 52/53, 18/18 mutants |
| R3B1 | Adapter 406/406, ledger 2326/2326, window 15/15. Script checks 138/141 |
| R3A4 | 101/103 |
| R3A5 Notes, C188R11 | 67/67, 7/7 |
| Mutex and stack-bounds smoke | PASS; stack-bounds with `-SkipFullKernelBuild` |

The seven failing checks were known pins: the worker gate and R3B2 each pinned the old production hash, and five pin superseded sources. The two hash pins were updated on acceptance; the other five remain.

**Still simulated in hosted tests:** the timer, the interrupt flag and CR3.

## Kernels

Both built from clean `d68e39c4`.

| Kernel | SHA-256 | Guest |
| --- | --- | --- |
| Task-arena fixture | `EFDDB4B5EE0777551D61659BA76EF9BE4D97851965E370F425E97BA975C99F7A` | Booted once, PASS |
| Production | `A31962E9848AFAC1409FC509FE2A138DAB524923A80952ECC69E1A10F351EAC9` | Notes boot, PASS 13/13. **Accepted** |

It replaces the earlier candidate `BA26A965...3373`, which has the defect. Against the previously accepted `1252F46B...96A7`, which also has it, only `core/process.o` and `arch/context_switch.o` differ, apart from one build timestamp. 
In production code, only the NativeAOT worker path creates kernel threads. Whether Notes ever resumes a blocked thread has not been checked.

## Notes on the new production kernel

One QAC-managed boot on 2026-12-25, no retry. Run directory: `recovery3-r3b3-notes-guest-20261225T140834Z`. It repeats the accepted R3A5 run with the same bootloader, ramdisk, input, runner and evaluator. Only the kernel differs.

| Item | Previous kernel `1252F46B...96A7` | New kernel `A31962E9...EAC9` |
| --- | --- | --- |
| R3A5 milestones M1-M13 | PASS | **PASS** |
| Typed text | 16 changes, `len=111 caret=31` | Same |
| Arena used at launch and at the end | 58,880 bytes | Same |
| Managed callbacks | 56 | Same |
| Peak boot stack | `0x32F0` | Same |
| 45 s stability window | Passed | Passed |

Ignoring numbers and timer messages, the serial logs have the same lines. The one exception is a line that a timer message split in the accepted log. The reservation was released and no QEMU was left running.

**What this does not show.** The log does not record thread switches, so this is evidence that Notes did not regress, not that Notes exercised the repaired switch or the thread-exit fix. The fixture boot is the guest evidence for the switch.

## Acceptance

Accepted by the repository owner on 2026-12-25. The pinned hash was updated in `scripts/test-dotnet-r3b2-task-arena.ps1` and `scripts/test-dotnet-r3b3-worker-gate.ps1`.

| Check after the update | Result |
| --- | --- |
| R3B2 suite | **PASS 53/53**, 18/18 mutants |
| Worker-gate suite | **PASS 24/24**, 15/15 mutants |
| Worker-gate suite given the previous kernel | Fails the hash check, as it should |
| Second production build | Byte-identical, `A31962E9...EAC9` |

Earlier reports name `1252F46B...96A7` as the accepted kernel. They describe their own time and were not changed.
