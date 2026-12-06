# S22R34 Processor-State Architecture

**Classification: DIAGNOSTIC — NOT PUBLIC RELEASE**

This note records the AMD64 processor-state contract added to the S22R32 single-CPU scheduler. The work starts from `9634a89dcc377e8f90d260482b4a132e333316f2` on branch `main`. It remains a fixed diagnostic path; it does not enable arbitrary Native ELF execution, production CPL3 applications, SMP, or kernel-wide preemption.

## Runtime feature policy

The kernel requires the architectural x87/SSE foundation before enabling the S22R34 path: CPUID FXSR, SSE, and SSE2; CR4.OSFXSR; and CR0.EM/TS clear. If XSAVE is not both supported and enabled, the task state uses FXSAVE/FXRSTOR for the legacy x87/SSE state. The fallback does not claim AVX support.

The XSAVE path is selected only after CPUID reports XSAVE and OSXSAVE and CR4.OSXSAVE is set. The runtime enables only XCR0 components x87 and SSE (`0x3`), with AVX/YMM (`0x7`) added when CPUID.AVX and the required XCR0 bits are available. It rejects masks outside that bounded set. The state size comes from CPUID leaf `0xD`, subleaf 0 for the enabled mask; XSAVE storage is 64-byte aligned. The fallback uses the architectural 512-byte FXSAVE area with 16-byte alignment.

The kernel does not infer OS support from CPUID alone and does not issue XGETBV before OSXSAVE is enabled. Optional XSAVE save variants are not used. AVX is reported as usable only when its CPU and XCR0 requirements pass.

## Ownership and switching

Each S22R32 task slot owns generation-bound processor-state metadata: address, allocated and capacity sizes, enabled component mask, format, identity, generation, and initialization state. The backing buffers are kernel-owned and mapped supervisor-only through the task address spaces. The active S22R34 diagnostic uses eager state switching: save the outgoing task before kernel work can disturb its state, validate the incoming task’s storage, and restore only the selected runnable task’s image. A terminal task’s image is not restored over its survivor.

The selected state format and enabled mask are shared as a CPU plan; storage ownership and saved state remain per task. Initialization uses a legal explicit state image. Invalid size, alignment, generation, identity, format, mask, or address-space ownership rejects the transition.

## Kernel and compiler contract

Kernel and interrupt-handler compilation disables MMX/SSE compiler code generation, uses no red zone, and keeps the existing freestanding ABI rules. The assembly save/restore boundary therefore owns vector-state transitions explicitly. This is a constraint on the diagnostic kernel build, not a general guarantee about future kernel code.

The diagnostic payload uses actual x87, SSE, MXCSR, and conditionally AVX instructions in CPL3. Task A and task B use distinct values and expected outputs. The test checks the state after timer-driven task switches and does not substitute host-side register arrays for processor execution.

## FS/GS ownership

Each S22R34 task has generation-bound user FS and GS bases. Before kernel C++ runs on a user-originated IRQ, the entry path captures the outgoing bases and installs the kernel bases. Before returning to CPL3, the scheduler writes the selected task’s bases. The user-entry assembly saves the kernel bases, loads DS/ES/FS/GS selectors, then writes the selected task FS/GS MSRs; this ordering matters because loading FS/GS selectors can replace their bases.

The diagnostic requires nonzero low canonical user bases and matching task identity/generation. The ordinary diagnostic-off entry path retains zero user FS/GS bases. S22R34 uses interrupt gates and does not introduce SWAPGS or a SYSCALL/SYSRET path.

## Qualification boundary

The implementation is gated behind `S22R34_PROCESSOR_STATE_DIAGNOSTIC` and requires the accepted S22R33 diagnostic baseline. Hardware evidence, exact guest feature exposure, task-entry observations, fault/cancellation regressions, and whole-system continuation are recorded separately in [the guest qualification report](RELEASE_S22R34_EXTENDED_STATE_GUEST_QUALIFICATION.md). No guest pass or public-release status follows from this architecture description alone.

## S22R34R1 closeout — 2026-12-04

The selector-order correction is present in the current source and in the identified diagnostic ELF. User-entry assembly saves the kernel FS/GS bases, loads DS/ES/FS/GS selectors, writes the task-owned FS/GS base MSRs, then builds the CPL3 IRETQ frame. The selected task bases are restored again on scheduler return; the kernel exit path loads kernel selectors before restoring kernel FS/GS bases. The offline source audit and candidate hash checks passed.

A fresh AMD64 Public Preview default-off kernel build passed with all CPL3 and S22R30-S22R34 diagnostic switches set to zero. Its compile log contains no S22R34 diagnostic symbol and no AVX compiler flag. The fresh diagnostic-on stack build emitted 163 GCC stack-usage records; the resulting ELF matches the identified candidate ELF. These are offline results and do not replace managed-guest evidence.

The current R1 disposition is QAC_UNAVAILABLE. The live coordinator did not answer status, reservation, or queue queries, so the corrected ISO has no fresh guest result. The current guest evidence and exact remaining qualification limits are recorded in [the S22R34 extended-state qualification report](RELEASE_S22R34_EXTENDED_STATE_GUEST_QUALIFICATION.md). S22R34 remains diagnostic-only and does not authorize production Native ELF multitasking or SMP.

## S22R34R1 managed-guest follow-up — 2026-12-05

This follow-up supersedes the 2026-12-04 live-QAC status above; earlier failed guest attempts remain historical. The checked-out `main` base was `36b396fcc834a5dd976439c19a4c1f2e9d360776`, parent `079212c87b0809bbab6e1f6cdc89ea8e2371af0f`. The validated source delta used for the guest candidate had SHA-256 `7bb7b3d81abb82ef623c088e56254ded88b79293a83ad14f22aa19a26e931339`.

Attempt 14 accepted Gates A–D on the trace-enabled diagnostic candidate ISO (SHA-256 `4cea913328ead8388fd616bd7f5673810d7f5d1e87c9d97718ac8398a9d07ef8`). The guest reported CPUID.XSAVE=1, OSXSAVE=1, XCR0 `0x7`, enabled components `0x1f`, XSAVE mask `0x7`, a 832-byte area aligned to 64 bytes, and AVX enabled. Per-task save/restore and distinct FS/GS bases were observed across real switching. The state isolation scenarios ended with zero state leaks and frames at baseline. The run used one vCPU, `qemu64,+xsave,+avx`, UEFI, a read-only ISO, no networking, and a writable disposable data-image clone. The prior accepted ISO (SHA-256 `8076911a7b2b12bd0ed548fe44aee2f12e5865aaf16562dbda555a13bbd6e199`) remained unchanged.

The fresh Public Preview default-off build passed with the diagnostic defines disabled. Its ELF and PE hashes are `111ed019e21a9d3e12b55865021a66322b6b9fea5bdd5e7fe0a6fc2d207c82ae` and `c7cd0e15cb12c2f5eb1d0f87e9ff6984aa6a524b37a85ccc6c86555224aba3a9`; the inspected ELF had no relocations, imports, or S22R34/XSAVE instructions. Native ELF security and the focused memory, task, scheduler, exception, timer, RAMDISK, FAT/VFS, and data-policy regressions passed. The stack report is a per-function and assembly-entry audit, not a whole-kernel call-chain proof; unrelated high-stack paths remain as previously recorded.

The result qualifies the diagnostic processor-state foundation only for the observed single-vCPU XSAVE/AVX profile. It does not qualify the FXSAVE fallback, general Native ELF multitasking, SMP, or public release. Gate E input, guest-originated shutdown, and a known-content guest save/readback remain open; see the current attempt record in [the guest qualification report](RELEASE_S22R34_EXTENDED_STATE_GUEST_QUALIFICATION.md).

### Final Gate E follow-up — attempts 16–18

The later QAC runs repeated Gates A–D, exercised the keyboard path, and launched/exited the existing Nexgen PacMan Native ELF app through its F12 shortcut. PIT and desktop rendering continued afterward. Settings/mouse interaction remains unverified; an ACPI power-button request did not shut down the guest, and known-content persistence was not tested. Attempt 18 ended with owner-authorized host cleanup and a clean QAC release. The current details and exact limits are in [the extended-state guest qualification report](RELEASE_S22R34_EXTENDED_STATE_GUEST_QUALIFICATION.md).
