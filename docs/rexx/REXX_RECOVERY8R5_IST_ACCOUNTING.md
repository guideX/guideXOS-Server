# RECOVERY8R5 offline IST accounting

R5 closes the offline nesting and fixed-top reuse model for the audited AMD64 opt-in images. The model assumes a single CPU, completed architectural IST delivery, valid mappings and the Win64 calling convention. It does not qualify native delivery. See [native gaps](REXX_RECOVERY8R5_NATIVE_GAPS.md).

## Entry protocol

All 32 exception and 16 PIC IRQ targets use [the R5 entry assembly](../../kernel/arch/amd64/rexx_ist_entry.asm). Each configured 16,384-byte IST reserves its top 256 bytes for disposable landing. Hardware and the stub occupy 176 bytes, including the normalized vector/error pair and 15 GPRs. The two existing GPR orders remain intact. IST1 contains the retained work frame and downward C++ calls. The timer diagnostic uses IST2 for IRQ0 work. IST3 through IST7 contain landing frames only.

A fixed IST top is reused by hardware before the handler can execute. The entry therefore copies an admitted frame below the landing area before calling C++. A delivery during the entry assembly is rejected using its saved CPL and RIP, including the interval before the owner compare-exchange and the interval after release. CPL1 and CPL2 are unsupported and rejected. Outside the entry assembly, an atomic nonblocking owner check rejects overlap during C++ dispatch and the synchronous scheduler switch. The terminal path publishes at most one record and halts without calling C++, releasing ownership or returning.

An interrupt during the initial save can overwrite the incomplete landing frame. Its saved RIP identifies the entry range, so the interrupted entry cannot resume. During dispatch the retained frame and all downward work remain below the landing area. The return path restores from that copy. Native ELF and protected-task handoffs load their saved non-IST stacks before jumping. The protected handoff's flags push uses one word on the resumed stack. The direction flag is cleared before copying and calling C++; IRET restores the saved flags on the return route.

## Capacity

The figures include the full 256-byte reservation, retained 176-byte frame, 32-byte Win64 home space, return slot and conservative transitive compiler charges. The timer switch retains the original work stack while the scheduler uses its separate stack.

| Stack or route | Ordinary opt-in | PF diagnostic | Timer diagnostic |
| --- | ---: | ---: | ---: |
| IST1 exception work | 1,104 | 1,088 | 1,120 |
| IST1 IRQ work | 824 | 824 | 824 |
| IST2 IRQ0 work | absent | absent | 920 |
| IST2 at scheduler switch | absent | absent | 776 |
| IST3 general exception landing | 256 | 256 | 256 |
| IST4 page fault landing | 256 | 256 | 256 |
| IST5 double fault landing | 256 | 256 | 256 |
| IST6 NMI landing | 256 | 256 | 256 |
| IST7 machine check landing | 256 | 256 | 256 |
| Separate scheduler stack | absent | absent | 320 |

Each IST has 16,384 bytes. Same-top nested deliveries reuse the landing area, and the terminal stub adds no pushes or calls. Repeated terminal entries cannot accumulate work frames under the model. The scheduler stack is independently 16,384 bytes. The [normal synchronous REXX bound](evidence/recovery8r5/normal.json) remains 68,304 of 1,048,576 bytes. These bounds describe separate allocations.

## Verification

The auditor verifies the reviewed NASM source and both emitted text variants, all stub saves and restores, relocation positions and targets, and the actual relocated entry bytes in the linked PE. It checks stack alignment and non-overlap, GCC callgraph and stack-usage agreement, linked COMDAT selection, machine prologues and call edges. Reviewed indirect targets cover registered IRQ handlers, frame-owner callbacks and the timer scheduler switch. The entry text is deliberately pinned so any assembly change requires review.

The offline model checks all 2,304 ordered vector pairs per profile and 11 phase classes, or 12 for the timer profile. It checks early and late entry rejection, busy rejection, privilege rejection, terminal capture states and byte-level landing overwrites. The five negative controls reject altered relocations, altered linked bytes, the wrong profile, a missing RIP guard and overlapping work storage. This model treats architectural delivery as complete and precise at an instruction boundary. It does not simulate a processor.

[Ordinary](evidence/recovery8r5/optin.json), [PF](evidence/recovery8r5/pf.json), [timer](evidence/recovery8r5/timer.json), [build manifest](evidence/recovery8r5/builds.json) and [negative controls](evidence/recovery8r5/runs/negative-controls.txt) contain the evidence.

## Reproduction

Build each profile in a fresh directory from `kernel` with GCC stack reports enabled and a linker map. The [build manifest](evidence/recovery8r5/builds.json) records the flags. For example, from the repository root after building the ordinary profile

```powershell
python -B scripts/audit-rexx-ist-stack.py --object-dir kernel/build/recovery8r5-optin/obj --link-map D:/gx-r8r5-evidence/optin.map --image kernel/build/recovery8r5-optin/bin/kernel.pe --profile optin --output D:/gx-r8r5-evidence/optin.json
python -B scripts/test-rexx-ist-nesting.py --object kernel/build/recovery8r5-optin/obj/arch/rexx_ist_entry.o --image kernel/build/recovery8r5-optin/bin/kernel.pe
python -B scripts/audit-rexx-compile-stack.py --object-dir kernel/build/recovery8r5-optin/obj --output D:/gx-r8r5-evidence/normal.json
```

Build the separate `rexx-compile-stack-audit` make target for the normal proof. The auditor also requires `objcopy`, `objdump` and `nm` from the matching toolchain.
