# REXX RECOVERY3 — Offline Qualification

**Qualification window:** 2026-11-29

**Baseline source:** Mainline 7df44761eeaf7bbc93662b21a82fb651e63bcf12 and REXX_SUPPORT f2877f322dc391eb5677e5ec80c8653b1b3542cd

The Mainline regression matrix ran against b22803be... immediately before the isolated checkout fast-forwarded to 7df44761.... GitHub comparison confirms the one intervening commit changed only docs/RELEASE_S22R30_PREEMPTION_GUEST_QUALIFICATION.md; tested kernel/build source is identical. A new freestanding build was then produced from the exact 7df baseline.

## Results

| Area | Result | Evidence and limit |
| --- | --- | --- |
| Recovered REXX hosted RX37 cumulative suite | PASS | 4,203 focused assertions, 28/28 CLI cases, local fixtures passed. Coverage includes the VM-owned data stack/QUEUE operations, VALUE, EXTERNALS, resource limits, and allocation-failure cases. Regina differential 196 cases NOT_RUN because Regina is unavailable. RX38 production source is unchanged from RX37. |
| Recovered REXX ASan | PASS | 36/36 build/run targets using MSVC AddressSanitizer. |
| Recovered REXX UBSan | PASS | 36/36 build/run targets using LLVM clang-cl UndefinedBehaviorSanitizer. These sanitize interpreter hosted suites. |
| Recovery3 bridge and ADDRESS policy | PASS | Hosted test invokes the actual CLI callback; validates RC 0/127, exact allowlist, malformed inputs, and callback side effects. Shell command itself remains disabled. |
| Recovery3 allocator | PASS | Hosted test covers calloc zeroing/overflow, realloc preservation and failure, free accounting, and kernel-heap allocation failure. |
| Bridge-specific sanitizers | NOT RUN | MinGW ASan/UBSan builds could not link because the matching sanitizer runtime libraries are absent. This does not turn the hosted bridge tests into sanitizer results. |
| Script VFS bridge | PASS, mocked | Verifies cwd resolution, OPEN_READ, bounded path, short reads, last_open_status not-found handling, other errors, and close. No guest VFS execution. |
| AMD64 timer-preemption contract | PASS | Hosted source contract only; no hardware interrupt or guest preemption claim. |
| AMD64 memory foundation / CPL3 lifecycle | PASS | Ownership, rollback, permissions, mappings, repeated teardown, fault cleanup and post-fault result checks passed with simulated CPU entry. |
| Protected-task contract | PASS | Hosted contract executable passed. |
| Exception recovery contract | PASS | Normalized frame, error classes, CPL, task identity, CR3, continuation, preservation, and unsafe-recovery rejection passed. |
| CPL3 diagnostic gate | PASS | Hosted gate test passed; no guest execution. |
| Microsoft x64 voluntary context switch | PASS | Alignment, shadow space, repeated switches, and nonvolatile GPR checks passed; not a private REXX stack proof. |
| Native ELF security policy | PASS | PacMan-only authorization/rejection cases passed; rejected packages did not reach entry. |
| System service bridge | PASS | Device 14/14, storage 15/15, aggregate 82/82. |
| App Model default-handler regression | PASS | 54/54 checks and 100 reload/open cycles. |
| Release build integrity | PASS | 37 assertions. Release/package scripts were not changed. |
| Mbed TLS profile | PASS | Pinned Mbed TLS 4.1.0 / TF-PSA-Crypto 1.1.0 profile and three patch inputs verified. |
| Freestanding AMD64 kernel | PASS | Fresh isolated full make all from baseline 7df, REXX opt-in, 13 REXX objects; both PE and ELF linked. |

## Build evidence

The fresh build used kernel/build/recovery3/amd64-7df-clean1. kernel.elf SHA-256 is 4d015717e0aa5cf59c6b2bd6d24b5f2b9e28d93e1023b3307b62204202999b82d; kernel.pe SHA-256 is fc6558f2d80decdb3ff0a34dcda23b3899039ce993d0f8f8a3b9ddfe8fedd023. The build log is docs/rexx/evidence/recovery3/freestanding-build-7df.log. The build inherited Mainline freestanding/security/AMD64 flags, used C11 for REXX C, kept S22R30_TIMER_PREEMPTION_DIAGNOSTIC off, and linked scoped REXX allocator/VFS symbols. A default-path Make dry-run confirmed no REXX objects and no S22R30 timer diagnostic macro. Kernel binaries and disposable test executables remain in ignored build directories.

Stack-use measurements and their limits are in REXX_RECOVERY3_KERNEL_ABI_RECONCILIATION.md and evidence/recovery3/stack-usage/. The internal call-graph envelope does not qualify a 64 KiB private stack, so the shell command remains gated off.

## Not run and not claimed

- No QAC, QEMU, managed guest, or native REXX execution was launched in RECOVERY3.
- No guest acceptance or release readiness is claimed for this rebuilt integration.
- The private REXX stack switch, complete cumulative call-chain bound, and real production callback execution remain unqualified.
- Durable file writes, additional exception vectors, SMP, and general timer preemption remain outside this phase.
