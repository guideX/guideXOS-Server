# RECOVERY8R3 acceptance

**The 1 MiB guarded stack has a closed static bound for the synchronous parser/compiler transaction.** The maximum charged use is 68,304 bytes with 980,272 bytes of headroom. The 16 KiB IST qualification remains partial. The production shell returns RC 127 and the default build excludes REXX integration. [Stack proof](REXX_RECOVERY8R3_STACK_BOUND.md), [IST gaps](REXX_RECOVERY8R3_IST_QUALIFICATION.md), [scorecard](REXX_RECOVERY8R3_SCORECARD.json).

| Check | Result |
| --- | --- |
| Freestanding GCC and binary reconciliation | Passed across 60 reachable static frames. The weighted graph and Win64 switch agree with the 68,304-byte bound. Four disposable negative verifier runs failed closed as expected. |
| Guarded ownership and production gate | Passed the Win64 ownership harness, including three concurrent wrong-stack attempts, two allocator callback phases and 17 allocation fault cases. The production-profile entry regression passed all 33 checks and the generic private-stack runner denied its callback. |
| Hosted integration and guarded-memory regression | Passed the integration bridge, exact RSP restoration, admission and unwind checks, fixed and dynamic stack probes, disposable guard-page child, RECOVERY7 mapping and protected-task checks, and exception and timer contracts. |
| AMD64 PE and ELF | Opt-in and default-off builds passed. The opt-in link excludes the audit object and both default-off symbol tables have zero REXX matches. Both produced ELF files match their corresponding R2 SHA-256 values. |

R3 uses the linked integration worktree `D:\gx-r8r3` on `codex/rexx-recovery8r3` from `2b147175935a45edd1c29d268a1b0f4ec2c7f6bd`. Its implementation commit is `b1617629df68d310a4c42fd3c1ba986d2a2d92e7`. The previous integration and R2 worktrees, original REXX and Mainline were preserved. QAC, QEMU, guest boot, release ISO and Mainline merge were outside this checkpoint. [Run transcripts](evidence/recovery8r3/runs), [binary hashes](evidence/recovery8r3/builds.json).
