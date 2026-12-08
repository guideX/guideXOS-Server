# S22R35 Processor Compatibility Qualification

**Result: FXSAVE_FALLBACK_GUEST_VERIFIED**
**XSAVE/AVX regression: PASS**
**General Native ELF readiness: not established by this report**

## Provenance and scope

The starting integration checkout was main at 0ad340eb6e003c589d4de3efc93d2a9bb1f0de88, also verified as the live GitHub main tip. S22R35 qualification work was performed in the isolated codex/s22r35 worktree. The processor contract change is commit 59c257ed; lifecycle and persistence diagnostics are commit d5d51322. The existing dirty PHYSICAL1 work in the main checkout was kept separate and was not modified.

S22R34's accepted XSAVE/AVX guest result and ISO remain the baseline. The accepted ISO SHA-256 is 4cea913328ead8388fd616bd7f5673810d7f5d1e87c9d97718ac8398a9d07ef8.

## FXSAVE selection contract

The shared AMD64 extended-state contract chooses XSAVE only when CPUID advertises XSAVE, the OSXSAVE capability is present, CR4.OSXSAVE is set, and the requested XCR0 mask is valid. Otherwise it selects the legacy FXSAVE format, with the x87 and SSE state mask (0x3), 512-byte state area, and 16-byte alignment. XGETBV is used only when OSXSAVE makes it legal. AVX is enabled only when CPUID and XCR0 both permit it.

The fallback requires FXSR, SSE, and SSE2, OSFXSR enabled, and CR0.EM/TS clear. A zero FXSAVE-reported MXCSR mask uses the architectural fallback mask 0x0000FFBF; task MXCSR values are checked against the effective mask. State records bind the storage address, format, mask, task identity, and generation. The kernel initializes legacy state before task entry, saves/restores on the production timer-driven task path, and retires state with its owning task. State buffers remain supervisor-owned. Hosted contract tests cover feature selection, legality, alignment, MXCSR handling, and generation-bound storage.

## Actual guest CPU profile

The decisive managed QAC 2.0 run was S22R35-FXSAVE-LIFECYCLE-20261208T010424Z-5e46a971, reservation c0f7e55f386d48efab39d0e7b08ba908. It used QEMU TCG with qemu64,-xsave,-avx, one vCPU, UEFI, no network, a read-only diagnostic ISO, and a disposable writable data image. Guest-reported state, not the requested QEMU flags, confirmed the profile:

| Property | Guest report |
| --- | --- |
| FXSR / SSE / SSE2 | 1 / 1 / 1 |
| XSAVE / OSXSAVE / CR4.OSXSAVE | 0 / 0 / 0 |
| CR4.OSFXSR | 1 |
| CR0.EM / CR0.TS | 0 / 0 |
| XGETBV | blocked |
| XCR0 | 0 |
| Selected format | FXSAVE |
| State mask / size / alignment | 0x3 / 512 bytes / 16 bytes |
| AVX / compiler SIMD | unavailable / disabled |
| MXCSR reported/effective | 0xFFFF / 0xFFFF |
| Task MXCSR patterns | 0x1F80 and 0x3F80 |

The independent WHPX run S22R35-FXSAVE-LIFECYCLE-20261208T003933Z-0e8980ce exposed XSAVE, OSXSAVE, CR4.OSXSAVE, and AVX with XCR0 0x7. The guest selected XSAVE and reported an 832-byte, 64-byte-aligned area. The runner correctly classified that run as an XSAVE regression, not FXSAVE qualification. S22R34 task-state and isolation diagnostics passed in that run.

## Protected task, fault, and cancellation results

In the FXSAVE guest, two tasks with separate CR3 roots and generations 16 and 17 alternated on the real timer-driven production switching path. Each performed 18 state saves and restores, entered the kernel through int 0x81, and retained separate x87/SSE/MXCSR patterns, FS/GS bases, and TSS.RSP0 stacks. Entry diagnostics verified the task CR3, supervisor mapping, stack canary, and IRETQ return path. Integer workload checks matched their expected values.

The FXSAVE fault scenario faulted task 0x00523620 (generation 19) with a real CPL3 page fault. Survivor 0x00523621 (generation 20) retained its state and completed the expected result 42. Save/restore counts were 20 each; state leaks were zero and frame accounting returned to baseline.

The cancellation scenario ran non-cooperative task 0x00523630 (generation 22) beside survivor 0x00523631 (generation 23). IRQ0 budget cancellation retired the non-cooperative task without an IRETQ back into it. The survivor completed result 42; state leaks were zero and frame accounting returned to baseline. A subsequent normal CPL3 result-42 task also completed.

S22R34 task state, real kernel entry, and S22R33 fault/cancellation isolation markers all remained PASS. The fresh XSAVE-capable WHPX run is regression evidence; the previously accepted S22R34 ISO was not rebuilt or replaced.

## Stack and ABI observations

The task-owned RSP0 stacks remain 16 KiB with canaries. Extended-state buffers are separately allocated rather than placed on temporary entry stacks. Observed compiler stack usage includes 3,448 bytes for the CPL3 lifecycle path, 3,592 bytes for the CPL3 gate, 11,528 bytes for Settings Display with 4,856 bytes of remaining guarded stack, and 11,912 bytes for Legacy Display with 4,472 bytes remaining.

The int 0x81 entry consumes 192 bytes for 15 saved GPRs, the x64 shadow area, and the privilege-transition frame; the C frame is 160 bytes. Scheduler handoff saves eight nonvolatile registers (64 bytes), with a 40-byte scheduler shadow/return area. These are path observations, not a whole-kernel nested call-chain bound.

## Build and hosted verification

Both source builds came from clean source commit d5d51322efd2ac301183ca5e181de18c73d2c84f.

- Default-off public-preview candidate ISO: SHA-256 2d3693d96a40c49a4a140f54353512519571f042777f12beaf90e171253b72be; build ID 6235a001-0000-4000-8000-000000000006. It uses only -DGXOS_PUBLIC_PREVIEW_SECURITY_PROFILE.
- Diagnostic QAC candidate ISO: SHA-256 8ff7ee1a0589d273e32be360beccc13729964821210bde91b976f1067976d33a; build ID 6235a001-0000-4000-8000-000000000009. Its diagnostic flags are recorded in D:\CodexArtifacts\S22R35\artifacts\S22R35-diagnostic-qac.manifest.json. Kernel symbol audit passed.
- Toolchain: GCC 15.2.0 MinGW-W64, GNU ld 2.46.0, NASM 2.16.03.

The final hosted suite passed the extended-state, multitask scheduler, protected-task, timer-preemption, task-termination, exception-recovery, and memory-foundation/lifecycle contracts. The extended-state hosted test passed both before and after the guest run. These ISO files are candidate artifacts; neither is a public release.

## Gate disposition

Gates A (XSAVE/AVX regression), B (FXSAVE-only guest), and C (FXSAVE fault/cancellation isolation) are **PASS**. This qualifies the protected-task processor-state foundation on the tested one-vCPU QEMU TCG profile. It does not qualify SMP, physical hardware, arbitrary Native ELF workloads, or production general-purpose CPL3 multitasking.