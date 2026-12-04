# RECOVERY5 offline acceptance

**Decision: Outcome B — Partial.** The integration remains safe to inspect and build opt-in. Runtime shell execution remains disabled with RC 127.

| Gate | Result | Evidence |
| --- | --- | --- |
| History and checkout isolation | PASS | New branch starts at published RECOVERY4 commit 5647d5c; prior local integration chain has a preservation ref. Mainline was read-only and unchanged. |
| Freestanding AMD64 opt-in build | PASS after linker selection | Full compile and PE/ELF link succeeded with installed ld. First attempt lacked the x86_64-w64-mingw32-ld alias and is preserved separately. |
| Fresh integration stack reports | PASS as compiler output | 14 REXX .su files match RECOVERY4 byte-for-byte; largest frame is 6,368 bytes. |
| Indirect-call inventory | PARTIAL | Fresh integration graph emits 37 records; current REXX_SUPPORT C reports emit 36; RECOVERY4 text says 44. The seven-record discrepancy remains unresolved. |
| Complete cumulative stack bound | INCOMPLETE | Prior 110,272-byte interpreter-only envelope is retained as an estimate. Callback, service, nested-entry, and asynchronous costs are not closed. |
| Preventive stack protection | FAIL / NOT PRESENT | Heap-backed 1 MiB stack, 64-byte canary and high-water scan only. No guard mapping, stack budget check, or safe exception-on-guard path. |
| AMD64 call/return ABI | PASS in RECOVERY4 hosted evidence | Production assembly passed alignment, shadow-space, eight nonvolatile GPR, and exact RSP restoration probes. RECOVERY5 did not rerun that harness. |
| Source RX37 hosted qualification | PASS | 4,203 RX37 assertions with zero failures; 28/28 hosted CLI cases and relevant RX32/RX35/RX37 fixtures passed. Three tracked root object hashes stayed unchanged. |
| AddressSanitizer RX37 | FAIL at first CLI smoke | All 36 targets built; rx1_runtime passed; rx1_cli --help exited 1 with empty stdout/stderr. Retained-binary replay reproduced the result. |
| UndefinedBehaviorSanitizer RX37 | FAIL at first CLI smoke | Same build/run boundary and empty output as ASan. No UBSan diagnostic captured. |
| Production reentrancy/concurrency | NOT QUALIFIED | Shell gate prevents entry; mutable process-global VFS/ADDRESS registrations and unsynchronized allocator counters remain. No production SMP gate exists. |
| Regina differential corpus | NOT RUN | Regina REXX was unavailable; the hosted runner records zero differential cases. |
| Default/release profile | SOURCE CHECK PASS; full default build not run | REXX_INTEGRATION defaults to 0 and is compiled only in the AMD64 opt-in conditional. No release profile was changed. |
| QAC, QEMU, guest boot, release ISO, Mainline merge | NOT RUN / OUT OF SCOPE | RECOVERY5 brief forbids these actions. |

## Runtime decision

Do not enable REXX_INTEGRATION in release profiles. Do not change shell_cmd_rexx. The command emits the disabled diagnostic and returns 127. The new evidence documents current limits; it does not turn measurements into a bound.

## Remaining gates

1. Reconcile the 44 versus 37/36 call-record discrepancy and regenerate a reviewed full call graph.
2. Derive a phase-correlated cumulative bound through the concrete callback and kernel service paths, including ABI and exception costs.
3. Add preventive exhaustion handling with a safe emergency exception path, or a complete software stack-budget mechanism.
4. Define and enforce a non-reentrant/SMP-safe production invocation policy.
5. Classify the sanitizer --help failure and complete later targets, then add bridge-specific sanitizer coverage.
6. Obtain separate authorization for QAC or native guest acceptance if required.
