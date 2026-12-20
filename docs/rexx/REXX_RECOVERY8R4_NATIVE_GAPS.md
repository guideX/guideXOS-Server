# RECOVERY8R4 native delivery and nesting gaps

**Native qualification remains open.** R4 closes offline stack capacity for an isolated delivery into an initialized AMD64 IDT and TSS. Sufficient byte capacity for each route leaves same-top reuse and asynchronous interleaving as separate correctness questions. [Offline accounting](REXX_RECOVERY8R4_IST_ACCOUNTING.md).

| Area | Remaining qualification |
| --- | --- |
| Entry layout under real delivery | Verify the descriptor route, actual SS:RSP and saved RIP, error word, entry alignment, DF at the C++ boundary, and GPR/flags restoration. Include a real hardware #MF delivery for the corrected no-error entry. The ordinary IRQ and exception stubs rely on the interrupted direction flag. The diagnostic IRQ stub explicitly clears it after saving the frame. |
| IST1 IRQ and exception overlap | IRQs occupy IST1 directly. The exception-dispatch bit protects entry against another dispatcher. It does not track an IRQ already using IST1. Verify behavior when an IRQ handler faults and the exception stub selects the same IST1 top. |
| IST3–7 same-top reuse and nesting | Exercise two vectors sharing IST3, faults during entry or terminal logging, same-IST reuse, and NMI/#MC interleaving. A nested frame can overlap an earlier frame before software tests the admission bit. Also qualify the gate-clear and restore window, and multicore use of the current static stacks. |
| #PF and #DF terminal policy | Establish native #PF guard matching using CR2 and the saved interrupted RSP, plus #DF delivery and secondary faults during terminal handling. The optional #PF diagnostic arms a guard read from its originating stack. A fault from the normal REXX private stack remains a separate scenario. |
| Timer IRQ0 and recovery handoffs | Verify native IRQ0 routing to IST2, scheduler switch and return, interrupted state and IF restoration. Establish the native Native ELF and protected-task recovery destinations and the lifetime of the resumed stacks. The existing Native ELF diagnostic computes its reported interrupted RSP from the address of the saved-RSP slot. Its use in recovery classification needs native qualification. |

The hosted exception, timer, guarded-memory, protected-task and Native ELF policy tests exercise their contracts with simulated entry. The disposable Win64 probe child exercises a process-level access violation. Native IDT/TSS delivery and asynchronous stacking remain uncovered by those tests. [Current test transcripts](evidence/recovery8r4/runs).
