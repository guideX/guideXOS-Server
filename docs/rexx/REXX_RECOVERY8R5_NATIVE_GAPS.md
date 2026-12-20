# RECOVERY8R5 native qualification gaps

**Native delivery remains unqualified.** The [offline proof](REXX_RECOVERY8R5_IST_ACCOUNTING.md) covers the reviewed single-CPU entry protocol under explicit architectural assumptions. Production execution stays disabled at RC 127 and `REXX_INTEGRATION=0`.

| Area | Remaining native qualification |
| --- | --- |
| IDT and TSS | Verify actual descriptor routing, loaded TSS, IST alignment, mapped writable storage and hardware SS:RSP/RFLAGS frames at CPL0 and CPL3. Exercise real error-code and no-error deliveries, including #MF. Software INT to an error-code vector is outside the frame contract. |
| Entry and return | Verify register and DF preservation, Win64 call alignment, IRETQ restoration, and the saved RIP/CS used by the early and late guard. Qualify faults during hardware frame construction and IRET, where delivery semantics may differ from a completed entry. |
| Nesting | Exercise IRQ-to-exception, exception-to-IRQ, same-IST reuse, different-IST delivery, NMI and #MC interleaving, and faults in capture and release windows. Validate processor-specific NMI blocking and unblocking, including faulting IRET behavior. Overlap is terminal by design. |
| Emergency policy | Verify CR2 and error-code validity for guard faults, #DF delivery, mapped terminal storage and behavior if terminal capture itself faults. The first capture may remain in the writing state if interrupted. |
| Recovery | Verify the native ELF and protected-task saved continuations, restored selectors and MSRs, flags and resumed-stack lifetime. Confirm the PF diagnostic reports the landing address and saved interrupted RSP. |
| Timer | Verify IRQ0 on IST2, the synchronous scheduler switch and return, and the lifetime of the retained frame through the switch. |
| Multiprocessor | Static IST allocations and the shared gate support the modeled single CPU only. Per-CPU TSS, stacks, ownership and capture storage require design and qualification before SMP use. A global gate cannot prevent hardware writes on another CPU. |

The entry assumes all other kernel code respects the reserved IST storage and does not modify the owner or capture words. The separate CPL3 exit gate uses RSP0 and remains outside this IST protocol. Its interaction with asynchronous delivery also needs native verification.

No QAC, QEMU, guest boot, release ISO or Mainline merge was performed.
