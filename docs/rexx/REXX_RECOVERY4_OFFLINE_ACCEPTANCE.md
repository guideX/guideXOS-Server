# RECOVERY4 offline acceptance

**Assessment date:** 2026-12-03  
**Outcome:** **B — Partial**

Invocation-owned stack switching, hosted ownership/ABI tests, integrated callback regressions, the current source RX37 suite, selected AMD64 lifecycle contracts, and a fresh opt-in freestanding build passed. The complete cumulative stack bound and preventive kernel overflow boundary remain unqualified. Production shell execution therefore remains disabled with RC 127.

## Stack and execution gate

| Gate | Result | Evidence and limit |
| --- | --- | --- |
| Invocation-owned stack | PASS, implementation present | New synchronous AMD64 assembly switch and per-call heap allocation. Each call owns a distinct 1 MiB stack; allocation, repeated calls, nesting, and cleanup are tested. |
| Microsoft x64 ABI | PASS, hosted | 16-byte call-site alignment, 32-byte shadow space, all eight nonvolatile GPRs, and exact original RSP restoration pass through production assembly. SIMD is disabled by selected build flags; XMM state is not preserved or probed. |
| Capacity and cumulative bound | INCOMPLETE | Capacity is 1,048,576 bytes. The 110,272-byte internal REXX envelope leaves 938,304 nominal bytes, but callbacks, external callees, exception entry, and preventive overflow protection are not included in a complete proof. |
| Callback stack observations | PASS as measurements | CLI callback case: 13,712 bytes. Deep error unwind: 80,704 bytes. Neither is a worst-case bound. |
| Nested/reentrant policy | PARTIAL | Nested helper calls use independent allocations and pass. Production callback-triggered interpreter reentry and concurrent SMP invocations were not separately qualified. |
| Interrupt interaction | PARTIAL | IRQs use IST1 and a separate stack. Exceptions use IST0 and consume approximately 160–168 bytes on the CPL0 REXX stack before the normalized stub switches stacks. The heap stack has no guard page or remaining-space check. |
| Production shell gate | DISABLED_RC_127 | shell_cmd_rexx does not call the REXX CLI. The opt-in build prints the qualified-until-bound message and returns 127. Default build remains REXX_INTEGRATION=0. |

## Separately requested regression checks

### Source-current REXX hosted suite

RX37 passed in a separate clone of REXX_SUPPORT at f2877f322dc391eb5677e5ec80c8653b1b3542cd: 4,203 assertions, 28/28 CLI cases, and current RX32 VALUE and RX35 EXTERNALS fixtures. The RX37 cumulative run also covers the existing external-stack, resource-limit, and allocation-failure cases. Regina was unavailable and remains NOT_RUN.

The first attempt in the original recovered-source checkout stopped before compilation because its saved guard expects 31 historical root .obj/.pdb artifacts and 28 are absent. The fail-closed report is preserved under evidence/recovery4/source-hosted-rx37-original-guard-failure.txt. No tracked source was changed. The isolated clone used a fresh manifest for its three existing root artifacts; its before/after guard passed. The failed original attempt created an untracked build/rexx failure-evidence directory, which remains preserved in that checkout.

### Sanitizers

The RX37 MSVC AddressSanitizer and clang-cl UndefinedBehaviorSanitizer runners each stopped at rx1_cli. Its build succeeded, but its first run returned exit code 1 with empty stdout and stderr. No later sanitizer targets ran, so neither suite is reported as passing. These are source-interpreter runs and do not instrument the RECOVERY4 shell bridge or stack-switch assembly. Bridge-specific sanitizers remain NOT_RUN because the configured MinGW sanitizer runtime is unavailable and the hosted ASan/UBSan run did not complete.

### Private-stack and callback regressions

The RECOVERY4 private-stack test passed using the production assembly switch, protected hosted stack pages, repeated and nested calls, callback-error unwind, allocation failure, cleanup, alignment, shadow space, GPR preservation, and exact RSP restoration. Its deep-unwind scan measured 80,704 bytes. The hosted guard pages do not represent the kernel heap mapping.

The RECOVERY3 bridge test passed after being updated to call the real CLI callback and VFS bridge on the production private stack. The allowed ADDRESS KERNEL version command returned RC 0; denied/malformed commands and version-service failure returned RC 127. VFS open/read/short-read/not-found/other-error/path-bound/close cases passed with host mocks. The observed CLI private-stack high-water was 13,712 bytes. No live guest VFS access is claimed.

### AMD64, memory-owner, CPL3, and system-service contracts

| Check | Result | Scope |
| --- | --- | --- |
| Voluntary AMD64 context-switch ABI | PASS | Hosted alignment, shadow space, repeated context switches, and eight nonvolatile GPRs; no guest scheduling claim. |
| AMD64 memory foundation | PASS | Hosted frame ownership, rollback, permissions, shared mappings, and repeated teardown. |
| AMD64 exception recovery | PASS | Normalized frames, error-code classes, CPL, identity, CR3, continuation, preservation, and unsafe recovery rejection. |
| Protected-task contract | PASS | Publication, exception-time ownership, kernel restore, deferred reaping, and result checks. |
| Timer-preemption contract | PASS | Hosted IRQ0 frame, eligibility, task-state, and IF policy contract only; diagnostics are off in the selected build. |
| CPL3 fault-recovery gate | PASS | Hosted diagnostic gate only; no CPL3 guest was launched. |
| System-service bridge | PASS | Device 14/14, storage 15/15, aggregate 82/82. |

The regression commands used the exact source files and compiler arguments from the repository scripts, with binaries written under build/recovery4/kernel-regressions. Individual console logs are in evidence/recovery4. The broad native-filesystem executable was NOT_RUN in this phase; the REXX VFS adapter cases were run with mocks.

### Freestanding and build isolation

The clean opt-in AMD64 build completed with REXX_INTEGRATION=1, GCC 15.2.0, NASM, stack-usage and call-graph output enabled, and optional CPL3/timer diagnostics off. Both PE and ELF linked. kernel.elf SHA-256: 4fcb41f746fcfd03aa3aadc83acbc0b454ac44c2f54a287767288a2f1dc0acc1. kernel.pe SHA-256: 4e27ba1f5388d6b82271faf55fecd708ea99017fcf263b8b19f11ec304ccec6e. The raw build record is freestanding-stack-audit-posix.log.

The default Makefile value remains REXX_INTEGRATION=0, and the earlier dry-run contained no REXX objects. No release script, package allowlist, default Server build, or Mainline source was changed. A first make invocation using the Windows shell branch failed before compilation because the configured GNU make shell interpreted Windows if commands; the successful isolated build used OS=Linux for the supported POSIX command branch. Its diagnostic is retained in freestanding-stack-audit.log.

## Repository ownership and synchronization

Integration checkout: E:\dev\guideXOSServer_REXX_INTEGRATION, branch integration/rexx-recovery3, starting HEAD e442a0096cd16d17e68409c2535f8fb21db095bb. GitHub showed the branch at that exact SHA during preflight. Mainline remains separate: active checkout D:\dev\guideXOSServer at 9634a89dcc377e8f90d260482b4a132e333316f2, branch main. It has uncommitted protected-task, exception, and extended-state work plus the untracked scripts/.extract_lines_tmp.py; RECOVERY4 did not edit any of it. The S22R31 commit remains in its ancestry. GitHub showed integration/rexx-recovery3 at the starting SHA during both preflight and the pre-commit check. The completed commits are intended for a normal non-force push after the final ancestry check; delivery reports the resulting remote SHA.

## Remaining gates and next acceptance prerequisites

1. Derive a phase-correlated cumulative bound through interpreter recursion, concrete output/VFS/allocator services, external callees, nested callbacks, ABI frames, and error cleanup.
2. Bound same-CPL exception entry at every stack depth and establish a kernel-side preventive guard or enforceable remaining-stack budget. The canary is diagnostic only.
3. Decide and test production reentrancy/concurrency behavior before allowing a callback to start another interpreter.
4. Complete a sanitizer run that reaches all targets, then add sanitizer coverage for the host bridge where supported. Current ASan/UBSan runs fail at rx1_cli and do not cover the bridge.
5. Only after the offline gates pass, separately authorize QAC/native guest acceptance. RECOVERY4 ran no QAC, QEMU, guest boot, or release packaging.
