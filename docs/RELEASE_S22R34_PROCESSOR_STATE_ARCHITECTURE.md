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
