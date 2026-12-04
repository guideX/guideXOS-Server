# RECOVERY5 stack protection

## Current implementation

The opt-in AMD64 helper allocates one heap buffer per call, aligns its low address, writes a 64-byte canary, fills the 1 MiB usable stack with 0xA5, and switches stacks synchronously. After the callback returns, it scans the fill to measure high-water use, checks the canary, and frees the allocation.

The canary is below the usable stack and is checked only after return. The fill scan is measurement only. Either can report damage after an overrun has already written into adjacent heap state; neither prevents it. The stack allocation is not page-aligned as a protected region, has no inaccessible page, and has no remaining-capacity check at call boundaries.

The selected AMD64 flags include -mno-stack-arg-probe, -fno-stack-check, and -fno-stack-protector. The compiler therefore supplies no probing or canary enforcement for large frames. The largest measured REXX frame is 6,368 bytes. These flags and the heap backing make the current canary an after-the-fact diagnostic only.

## Interrupt and exception entry

In the integration IDT, CPU exception gates use the default IST value 0. Before the exception stub switches to gxos_exception_stack, same-CPL entry saves the hardware frame and the stub pushes two normalized words plus 15 GPRs on the interrupted RSP. This is approximately 160 bytes without a CPU error code or 168 bytes with one. An exception can arrive at any REXX stack depth.

Normal IRQ gates use IST1, whose TSS entry points to the 16 KiB gxos_exception_stack. The optional timer-preemption diagnostic gives IRQ0 IST2 and a separate 16 KiB timer stack. IRQ stack consumption is therefore separated by IST, but ordinary exception entry is not separated until after its initial frame and register saves.

A guard-page fault at a nearly exhausted CPL0 stack cannot be assumed recoverable with the current exception gates. The CPU and stub must first write the exception frame to the interrupted stack before the stub switches stacks. The page-fault path has no dedicated emergency IST in this configuration, and the exception-dispatch stack is reused only after those writes. A guard page alone would not close this failure path.

## Available page contracts

TaskAddressSpace provides an unmapped guard page for a CPL3 task stack. That contract is specific to task user mappings and does not back the REXX helper's heap allocation. The huge-page interface exposes 2 MiB and 1 GiB mappings; RECOVERY5 found no generic per-invocation CPL0 stack mapping with a protected low page that can be safely substituted here.

## Required before enabling

A future preventive design must establish all of the following before changing the shell gate:

1. A dedicated, page-aligned stack reservation with an inaccessible lower boundary, or a software/compiler-enforced stack budget that checks every entry and recursive boundary.
2. A separate emergency exception stack and IDT path that can receive a page-fault/double-fault frame without writing to the exhausted REXX stack, with defined halt or recovery behavior.
3. Stack-probe behavior compatible with the selected toolchain and all measured frames.
4. A complete cumulative budget that includes callback/service paths, the switch ABI, exception entry, and an explicit reserve.
5. Hosted boundary tests plus native acceptance of the actual paging/exception path.

RECOVERY5 changes no paging, exception, stack allocation, compiler flags, or shell command implementation. The production shell continues to return RC 127 before interpreter entry. The default build keeps REXX_INTEGRATION=0.
