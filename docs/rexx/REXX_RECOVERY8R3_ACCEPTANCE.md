# RECOVERY8R3 acceptance

**Outcome B — partial.** Conditional front-end graph estimates were
produced. A complete production normal-stack bound and emergency-stack
qualification remain open. The shell returns RC 127 and
`REXX_INTEGRATION=0` remains the default.

See [normal stack](REXX_RECOVERY8R3_NORMAL_STACK.md) and
[emergency stacks](REXX_RECOVERY8R3_EMERGENCY_STACK.md).

## Verification

- Bundle restored at `2b147175935a45edd1c29d268a1b0f4ec2c7f6bd`.
  Git full integrity check passed.
- Five stack-auditor tests passed, including unknown frames, uncapped
  cycles, rejection-frame accounting and indirect-call rejection.
- Fresh Linux GCC 14.2 Microsoft-ABI comparison compiled 20 units.
  Preserved MinGW GCC 15.2 reports were analyzed separately.
- Hosted production-profile entry gate passed 33 checks. The private
  stack rejection test and hosted parse/compile smoke passed.
- Hosted compile smoke passed ASan with leak detection disabled because
  the container does not support LeakSanitizer, and passed UBSan.
- Hosted memory foundation, exception contract, protected-task,
  timer contract and Native ELF security policy tests passed.
- Full RECOVERY8R2 Win64 ownership, wrong-stack, stale-permit,
  concurrent admission, allocation-failure and stack-switch tests were
  not rerun. Their baseline evidence remains in RECOVERY8R2.
- Full RX37, CLI and full sanitizer suites were not rerun. The earlier
  4,203 assertions and 28/28 CLI results remain baseline evidence.
- Both opt-in and default-off production build attempts stopped at the
  missing Mbed TLS dependency/profile. This environment also lacks
  MinGW and NASM. PE/ELF builds and default-off symbol checks remain
  unverified for this checkpoint.

No QAC, QEMU, guest boot, release ISO or Mainline merge was performed.
No production execution or shared kernel contract was changed.

## Next gate

Rebuild with the actual pinned MinGW production toolchain and dependency
profile. Close the launcher, enabled VM/service targets and assembly
edges before certifying a normal bound. Resolve emergency dispatcher
and IRQ stack reuse separately. Native exception delivery remains a
separate controlled qualification.
