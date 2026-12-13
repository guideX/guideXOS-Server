# RECOVERY7 emergency exception entry

**Status:** opt-in IST routing and bounded fatal policies are implemented; hosted contract checks pass. Hardware delivery, nested-event behavior, and emergency-stack consumption were not tested in a native kernel.

**Source commits:** `9d77eaa76b015fa2a9baacf307674f1881999f80` (IST routing and fatal policy), `e0891c98ee7b5eef056398d1d72571d2b3358dd7` (contract and stack-usage evidence).

## TSS and IDT arrangement

The existing IST1 exception-dispatch stack remains 16 KiB and continues to host the C++ exception dispatcher. In the opt-in RECOVERY7 profile, five additional 16 KiB static kernel BSS stacks receive aligned TSS tops:

| Entry | TSS IST | Purpose |
| --- | ---: | --- |
| Existing exception dispatcher | 1 | Existing C++ dispatcher stack |
| General CPU exception | 3 | Other vectors 0–31 |
| #PF | 4 | Page fault emergency entry |
| #DF | 5 | Double fault emergency entry |
| NMI | 6 | Non-maskable interrupt entry |
| Machine check | 7 | Machine-check entry |

The IDT assigns those IST indices only to exception vectors. IRQ routing is unchanged (IST1, or the existing S22R30 timer profile's IST2 for IRQ0). The DPL3 vector `0x80` gate remains IST0, and TSS.RSP0 setup is unchanged. No S22R34 Mainline RSP0 or xstate code was copied.

An IST switch makes the processor save SS:RSP even for same-CPL entry. The stub's normalized frame remains 176 bytes with vector/error/RIP/CS/RFLAGS/RSP/SS offsets `120/128/136/144/152/160/168`. The C++ contract now says those final SS:RSP words are available on a privilege transition or IST switch. The stub saves GPRs and its normalized frame on the per-vector emergency stack, then changes RSP to the existing IST1 dispatcher stack before calling C++.

## Terminal and recovery policies

- #PF whose saved CS is CPL0 and whose CR2 is in the active REXX lower guard is logged with CR2/RIP on the dispatcher stack, then interrupts are disabled and the kernel halts. It never runs interpreter cleanup or returns through the exhausted stack.
- #DF takes IST5, records a bounded message on the dispatcher stack, disables interrupts, and halts.
- A nested exception fails the existing atomic dispatcher admission check, records the nested vector/error/RIP/CS into fixed storage, disables interrupts, and halts without C++ cleanup.
- NMI, machine check, and other same-CPL exception entries start on their configured IST. Other vectors retain the existing dispatcher behavior.
- CPL3 protected-task fault continuation and Native ELF dispatch remain in the pre-existing paths after the RECOVERY7 guard check.

## Qualification boundary

The memory-foundation unit test checks vector-to-IST selection, 16-byte TSS top alignment, preservation of RSP0/IST1/IST2, and guard-address classification. Existing hosted exception, protected-task, CPL3-fault-gate, and Native ELF security-policy contracts pass. `evidence/recovery7/exception-stack-audit/` records compiler reports for the interrupt initializer and exception dispatcher.

No test delivered a real #PF/#DF/NMI through the modified IDT, exercised the assembly stub on hardware, or measured stack high-water on IST3–IST7. The individual compiler frames do not bound the serial/fault-record service call chain. Therefore this is an implemented offline foundation, not native exception-entry qualification.
