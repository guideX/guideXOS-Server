# RECOVERY8R4 acceptance

**Offline single-delivery accounting is closed for the audited 16 KiB IST stacks.** IST1 peaks at 672 bytes, timer IST2 at 664 bytes, and each exception entry stack at 176 bytes. The separate timer scheduler stack peaks at 320 bytes. Native delivery and nesting remain open. The synchronous 1 MiB REXX compile transaction still bounds to 68,304 bytes. [IST proof](REXX_RECOVERY8R4_IST_ACCOUNTING.md), [native gaps](REXX_RECOVERY8R4_NATIVE_GAPS.md), [scorecard](REXX_RECOVERY8R4_SCORECARD.json).

The offline disassembly check exposed an omitted synthetic error word for vector 16. R4 changes #MF to the no-error-code stub and verifies the compiled frame across all three opt-in profiles. [Intel’s #MF error-code specification](https://cdrdv2-public.intel.com/671200/325462-sdm-vol-1-2abcd-3abcd.pdf#page=3242), [object evidence](evidence/recovery8r4/machine/optin-entry.txt).

| Check | Result |
| --- | --- |
| Ordinary, #PF and timer IST proofs | Passed all 48 entry stubs per profile, compiler and machine frame checks, callback closure and linked stack placement. |
| Verifier rejection cases | The inherited #MF object, an unresolved indirect edge, an extra registration site, and the wrong diagnostic image all failed closed. |
| Normal 1 MiB stack proof | Fresh R4 run returned 68,304 bytes. The factored auditor also reproduced the R3 certificate from its original object set byte-for-byte. |
| Hosted contracts | Exception, timer, protected-task, Native ELF policy, guarded-memory and stack probes passed. |
| REXX gates and bridge | Production-profile entry checks passed 33/33. The generic runner denied its callback. Guarded ownership and all 17 allocation-fault cases passed, along with the bridge and its shell RC 127 check. |
| AMD64 PE and ELF | All four build profiles passed. Default-off PE and ELF contain zero REXX symbols. The opt-in links exclude the audit launcher. |

Production execution remains disabled at RC 127, with `REXX_INTEGRATION=0` by default. R4 starts from `24eae68afd2457e55e6099187a0dbb3274d88fe9`. Its implementation commit is `c4b42bafbf9787816739e1b2581deed0b4e2d074` on `codex/rexx-recovery8r4` in `D:\gx-r8r4`. The prior worktrees, original REXX and Mainline were preserved. QAC, QEMU, guest boot, release ISO and Mainline merge were outside this checkpoint. [Run transcripts](evidence/recovery8r4/runs), [binary evidence](evidence/recovery8r4/builds.json).
