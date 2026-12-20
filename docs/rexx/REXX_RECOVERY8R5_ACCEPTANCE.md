# RECOVERY8R5 acceptance

**Offline IST nesting and same-stack reuse accounting passed** for the audited single-CPU model. Native delivery remains open. Production shell execution stays at RC 127 and `REXX_INTEGRATION=0`.

The opt-in entry reserves disposable landing space and copies admitted frames below it. The saved RIP/CPL check covers entry and release windows, and the atomic owner gate rejects overlapping dispatch. Nested entry takes a terminal path. [Accounting](REXX_RECOVERY8R5_IST_ACCOUNTING.md) and [native gaps](REXX_RECOVERY8R5_NATIVE_GAPS.md) describe the assumptions and limits.

| Check | Result |
| --- | --- |
| Offline IST proof | Passed for ordinary, PF and timer profiles, including 48 stubs, linked entry bytes and 2,304 ordered vector pairs per profile |
| Negative controls | Five passed |
| Normal REXX stack | 68,304 of 1,048,576 bytes, synchronous compile bound |
| AMD64 PE and ELF | All four profiles built, default-off has zero REXX or R5 entry symbols |
| Hosted contracts | Exception, timer, protected task, memory foundation, context switch, Native ELF policy and stack probes passed |
| REXX | Bridge, private-stack tests, 33 entry checks, ownership and 17 allocation fault cases passed |
| Sanitizers | LLVM hosted compiler and CLI tests passed with address and undefined sanitizers |
| Native qualification | Open |

The MinGW sanitizer libraries were unavailable. The full RX37 corpus was not rerun because its previous harness is not tracked in this checkout. The superseded RECOVERY4 private-stack harness failed to link against the current admission API. The current RECOVERY7 private-stack and RECOVERY8 ownership tests passed.

Baseline `5fd1d921307f0508ac75956ad913deeeb61d1d46`. Implementation `6d0f8c2b501509c0a0db2c23cc0bd20cb4460556` on `codex/rexx-recovery8r5`. The original REXX and Mainline checkouts were left untouched. Git integrity passed with existing dangling objects reported.

[Scorecard](REXX_RECOVERY8R5_SCORECARD.json) · [Build manifest](evidence/recovery8r5/builds.json) · [Test transcripts](evidence/recovery8r5/runs) · [Offline proofs](REXX_RECOVERY8R5_IST_ACCOUNTING.md)

QAC, QEMU, guest boot, release ISO and Mainline merge were outside scope.

Publication remains local. The HTTPS remote query reported integration at
`edde2c1ea1d93361bbd024ddacee8326b0fdb159` and no R5 branch. SSH
authentication failed, and the HTTPS push dry run could not obtain credentials
with prompting disabled. [Publication record](evidence/recovery8r5/publication.json)
