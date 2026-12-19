# RECOVERY8R3 emergency stacks

**Outcome B.** No complete emergency-stack bound or native exception
qualification has been established. No guest was launched.

| Stack | Entry and use | Capacity assessment |
| --- | --- | --- |
| IST3 | General exception entry | Normalized frame is 176 bytes; nested entry and dispatch remain open. |
| IST4 | #PF entry | Same frame size; guard classifier and terminal path run on IST1 after the switch. Native same-CPL delivery remains untested. |
| IST5 | #DF entry | Same normalized layout; terminal dispatcher path still uses IST1. |
| IST6 | NMI entry | Same entry layout; asynchronous arrival and same-IST reentry remain open. |
| IST7 | Machine-check entry | Same entry layout; machine-check delivery and nesting remain open. |
| IST1 | C++ exception dispatcher and ordinary IRQs | Shared 16 KiB stack. Dispatcher, serial paths and IRQ handlers lack a closed cumulative bound. |
| IST2 | Optional timer diagnostic IRQ stack | Separate 16 KiB diagnostic capacity; not qualified here. |

The long-mode entry contract includes the CPU-saved stack state on
IST entry even at CPL0. The stubs normalize the error-code slot, save
15 GPRs and switch to the aligned IST1 top with 32 bytes of Win64
shadow space before calling the dispatcher. Allow up to 15 bytes for
alignment in an entry-only budget. That arithmetic does not prove
hardware delivery or cover the dispatcher.

The active flag is checked after the hardware frame and register pushes.
A nested exception selecting the same IST can overwrite the earlier
entry frame before the check. The nested path halts. The flag also
protects exception dispatch, while normal IRQs use IST1 without setting
that flag. A synchronous exception during an IRQ could reuse the IST1
top while the IRQ is live. Interrupt-gate IF behavior alone does not
exclude faults, NMI or machine check. These cases need architectural
review and controlled native qualification.

The preserved Win64 GCC graph for `gxos_native_exception_dispatch`
reaches unresolved architecture helpers, file-clipboard tracing and an
indirect-call placeholder. The `irq_dispatch` graph reaches an indirect
handler and port-I/O helpers. See
`evidence/recovery8r3/preserved-win64-emergency-audit.json` for symbols.
The graph covers all branches, so some unresolved paths are outside the
terminal guard/#DF branches. A tighter path proof needs source-enforced
branch restrictions and complete serial/handler callees. The Linux
comparison lacks the same platform assembly paths and cannot qualify
Win64 delivery.

A further source review item is the dispatcher calculation of
`interruptedRsp` as the frame address plus the user-RSP offset.
With IST entry this address describes the entry frame, whereas the
saved interrupted RSP is in the frame. Review the impact on CPL0 Native
ELF stack-range recovery before any native acceptance. No shared
exception, paging, TSS, scheduler or xstate code was changed here.
