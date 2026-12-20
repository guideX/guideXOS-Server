# RECOVERY8R4 offline IST stack accounting

The audited AMD64 images fit the **16,384-byte IST allocations for one IRQ or exception delivery**. The largest charge is 672 bytes on IST1 in the timer diagnostic. The result includes hardware entry, assembly saves, Win64 call space and all reachable synchronous callees for the three build profiles. Native delivery and nesting remain open. [Native qualification gaps](REXX_RECOVERY8R4_NATIVE_GAPS.md).

| Stack and route | Ordinary opt-in | #PF diagnostic | S22R30 timer diagnostic |
| --- | ---: | ---: | ---: |
| IST1 exception dispatch | 656 bytes | 656 bytes | 672 bytes |
| IST1 maskable IRQ | 504 bytes | 504 bytes | 568 bytes for IRQ1–15 |
| IST2 IRQ0 | Absent | Absent | 664 bytes |
| IST3 general exception entry | 176 bytes | 176 bytes | 176 bytes |
| IST4 #PF entry | 176 bytes | 176 bytes | 176 bytes |
| IST5 #DF entry | 176 bytes | 176 bytes | 176 bytes |
| IST6 NMI entry | 176 bytes | 176 bytes | 176 bytes |
| IST7 #MC entry | 176 bytes | 176 bytes | 176 bytes |
| Separate S22R30 scheduler stack | Absent | Absent | 320 bytes |

IST1 retains at least 15,712 bytes of capacity in the audited single-delivery profiles. IST2 retains 15,720 bytes. The entry stacks IST3–7 each retain 16,208 bytes. These figures measure space from each independent stack top. [Ordinary proof](evidence/recovery8r4/ist-optin.json), [#PF proof](evidence/recovery8r4/ist-pf.json), [timer proof](evidence/recovery8r4/ist-timer.json).

## Hardware and assembly

Long-mode IST delivery starts at the configured stack top and saves SS, RSP, RFLAGS, CS and RIP in five eight-byte slots. Error-code exceptions use one more slot. The audit checks the linked alignment and non-overlap of stack storage and checks all 32 exception and 16 IRQ stubs in each profile. [AMD64 APM, Volume 2](https://www.amd.com/content/dam/amd/en/documents/processor-tech-docs/programmer-references/24593.pdf#page=98), [Intel SDM, Volume 3A, section 7.14.2](https://cdrdv2-public.intel.com/835781/325462-sdm-vol-1-2abcd-3abcd-4.pdf#page=3299).

- Exception stubs add a vector, 15 GPRs and a synthetic zero only when the CPU supplies no error word. Both forms produce 176 bytes on the selected IST3–7 stack. R4 corrects vector 16 (#MF) to synthesize the zero. The inherited #MF stub omitted it and produced a frame one word short. The verifier rejects the inherited object. [Intel #MF error-code specification](https://cdrdv2-public.intel.com/671200/325462-sdm-vol-1-2abcd-3abcd.pdf#page=3242), [entry disassembly](evidence/recovery8r4/machine/optin-entry.txt), [negative test](evidence/recovery8r4/runs/auditor-negative-final.txt).
- An exception admitted to C++ starts a separate 40-byte Win64 call boundary at the aligned IST1 top. The nested terminal stub stays on its entry stack and has no additional call or push. IRETQ uses the restored entry frame. Native ELF and protected-task recovery jump after loading their saved non-IST RSP. The protected-task flags push is one word on the resumed stack.
- The ordinary IRQ stub charges 40 hardware bytes, 72 software-save bytes and 40 call bytes on IST1. The timer-profile IRQ stub charges 40, 136 and 40 bytes on its configured IST. Its normalization leaves RSP aligned before the call.
- At the scheduler transition, the timer IRQ0 chain reaches 520 bytes on IST2, including the switch's eight pushes and incoming return slot. The scheduler starts on its own aligned stack with a separate 40-byte call boundary. The maximal IST2 route is the synchronous timer diagnostic failure path, independently of the scheduler's 320-byte bound. [Timer entry](evidence/recovery8r4/machine/timer-irq0.txt), [scheduler switch](evidence/recovery8r4/machine/timer-scheduler.txt).

## Callee closure

The verifier follows the optimized GCC graph from IRQ dispatch and exception dispatch. It also walks the fixed S22R30 scheduler callback for the timer build. It rejects reachable missing or nonstatic frames and unbounded call cycles. The walks cover 33, 33 and 40 compiled frames in the ordinary, #PF and timer profiles, respectively. Each charge includes the GCC frame plus an extra eight-byte return allowance, and retains callers across sibling-call edges. Sequential calls take the maximum of their charges. The assembly boundary charges include the return slot as well, yielding a conservative allowance.

- The linked IRQ registration imports and call sites close the handler set to PIT, PS/2 keyboard, PS/2 mouse, NIC and COM2. The IRQ bound conservatively allows each of these handler costs wherever a handler table call can occur. Only IRQ0 can take the timer-specific continuation. The ordinary maximum is IRQ dispatch through PS/2 mouse processing. NIC receive and COM2 request processing happen outside the audited handler calls.
- The exception maximum passes through protected-task fault recording, rejection logging and port I/O. Frame-owner callbacks resolve to the AMD64 critical-section enter and leave functions installed at boot. The enter routine's inline `pushf` and `pop` add one transient eight-byte charge beyond the compiler frame. Guard and #DF terminal branches, Native ELF diagnostics, clipboard tracing, and protected-task success and failure all appear in the dispatcher graph. [Critical-section disassembly](evidence/recovery8r4/machine/owner-critical-flags.txt).
- The PE map identifies the selected COMDAT copy of inline serial routines. The audit reconciles GCC stack-usage and callgraph records with the COFF prologues and the emitted instructions. It checks named references against the reported edges and resolves the reviewed IRQ table, owner callbacks and off-stack scheduler transition separately. Serial polling and device loops can extend time in the handler without accumulating new calls. [Build flags](evidence/recovery8r4/build-commands.txt), [compiled frames](evidence/recovery8r4/frame-reports), [link evidence](evidence/recovery8r4/machine).

## Reproduce

Run from `kernel` with the pinned dependency already available. Use a fresh build directory for each profile.

```powershell
$buildDir = 'build/recovery8r4-verify-optin'
$mapFile = "$buildDir/bin/kernel.map"
mingw32-make -j8 ARCH=amd64 REXX_INTEGRATION=1 "BUILD_DIR=$buildDir" SHELL=cmd.exe '.SHELLFLAGS=/d /s /c' 'EXTRA_CFLAGS=-fstack-usage -fcallgraph-info=su' "LDFLAGS=-Tarch/amd64/linker.ld -no-pie --image-base=0x100000 -Map=$mapFile"
python -B ../scripts/audit-rexx-ist-stack.py --object-dir "$buildDir/obj" --link-map $mapFile --image "$buildDir/bin/kernel.pe" --profile optin --output "$buildDir/ist-accounting.json"
```

For the timer profile, add `CPL3_DIAGNOSTIC=1 CPL3_FAULT_RECOVERY_DIAGNOSTIC=1 S22R30_TIMER_PREEMPTION_DIAGNOSTIC=1` and pass `--profile timer`. For the separate #PF diagnostic, append `-DGXOS_REXX_RECOVERY8_PF_DIAGNOSTIC` to `EXTRA_CFLAGS` and pass `--profile pf`. Each certificate records the hashes of its full GCC inputs and PE image.
