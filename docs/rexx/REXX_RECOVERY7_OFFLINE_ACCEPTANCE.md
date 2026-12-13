# RECOVERY7 offline acceptance

**Outcome B — Partial.** The guarded mapping, frame ownership, selected compiler probes, and opt-in emergency IST arrangement are implemented and have focused hosted/build evidence. The complete REXX and exception call-path bounds remain unresolved, and no native exception delivery was run. REXX execution stays disabled.

**Implementation commits:** `03a62b16832c297d719b08a335c3c2142ed8fc6b`, `d00c2131720d9b4d1a37194db513191e7f85dc32`, `9d77eaa76b015fa2a9baacf307674f1881999f80`, `e0891c98ee7b5eef056398d1d72571d2b3358dd7`.

## Gate results

| Gate | Result | Evidence / boundary |
| --- | --- | --- |
| Repository ownership | PASS | Work started at published Recovery6 SHA `7874b4a025cca2bcb144ba7608243fb382045444`, tree `d6f990e2773ba15d93c7488d64746bd77bb4579e`. Mainline and original interpreter checkout remain separate. |
| Guarded mapping and owner | HOSTED PASS | `memory-foundation.log`: absent lower guard, supervisor W/NX leaves, shared mapping, owner accounting, collision and rollback, invalidation quarantine/retry, repeated allocation/teardown. |
| Compiler probing | SELECTED SCOPE PASS | Fixed and dynamic page probes, Win64 ABI/shadow-space test, protected page child fault, and no undefined symbols in standalone freestanding probe object. Does not cover every callback TU. |
| Emergency exception entry | IMPLEMENTED / HOSTED CONTRACT PASS | Vector/IST selection, aligned TSS tops, preserved RSP0/IST1/IST2, unchanged frame offsets, bounded fatal source paths. No native IDT event delivery or stack high-water test. |
| CPL3 and Native ELF contracts | HOSTED PASS | Exception recovery, protected-task, CPL3 fault-gate, timer contract, and Native ELF security-policy scripts pass. |
| REXX bridge/private-stack regressions | HOSTED PASS | Bridge and stack-switch harnesses pass. The private-stack harness verifies the switch/ownership contract on its host path; guarded memory is exercised separately. |
| Full RX37 hosted suite | RECOVERY6 BASELINE ONLY | 4,203 assertions and 28/28 CLI cases passed at the published Recovery6 baseline; not rerun as a Recovery7 suite. |
| ASan / UBSan | RECOVERY7 NOT QUALIFIED | The MinGW installation lacks `libasan` and `libubsan`; new bridge sanitizer binaries could not be produced. RECOVERY6 sanitizer results remain historical baseline evidence only. |
| AMD64 opt-in PE/ELF | PASS | Build log records `MAKE_EXIT=0`; PE SHA-256 `588a0697428161d77e32732ade0eb99f8c60d6b9ebbe9c9aec0182851fe4d95e`; ELF SHA-256 `91e09ba6fbd7f185b4765edca501798b01c7072589882f199d0820d4767458fb`. |
| Default-off isolation | PASS | `REXX_INTEGRATION=0` dry run has 1,201 lines and zero REXX sources/objects, RECOVERY7 defines, or stack-probe flag matches. |
| Cumulative stack bound | OPEN | Indirect callback targets, recursion/call composition, downstream services, error paths, exception-stack maximum, and safety margin are not closed. |
| Native guest qualification | NOT RUN | Explicitly outside RECOVERY7 authorization. |

## Operating boundary

The production REXX shell still exits with RC 127 before interpreter entry. No QAC, guest/native fault injection, release ISO, default enablement, or Mainline merge was performed. The opt-in integration build is evidence for compilation only.

The outcome is partial because source-level IST changes and hosted contract checks do not demonstrate actual CPU exception delivery, and because the cumulative stack budget and safety margin are not established. The next qualification step is to close the 41 indirect sites and full call-path/recursion composition, then seek separate authorization for controlled native testing of the exact published image, including guard #PF/#DF delivery and the preserved CPL3/Native ELF paths.

## Publication status

The local Recovery7 work is committed through `de755ba1b27efbaf3c1e80075e7e957bf5b5fbd1`. The non-force HTTPS push was denied with HTTP 403 for lack of repository write access; the configured SSH key was also rejected. The GitHub API could not find the local commit object. The remote `integration/rexx-recovery7` ref remains absent. No alternate API-generated commits were created because that would change the local commit identities.
