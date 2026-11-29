# CPU Improvements — CPU7C3 PIC Acknowledgment Correctness and Spurious IRQ Handling

- Date: 2026-11-29 (Pacific)
- Branch: CPU_IMPROVEMENTS
- Result: **Outcome A — PIC_ACKNOWLEDGMENT_QUALIFIED**, within the limits in §13.
  - The AMD64 legacy 8259 path now has one acknowledgment owner, `pic8259::dispatch`, called from `irq_dispatch`.
  - The two duplicate EOIs (COM2 bridge, e1000 NIC) are gone, and so is the public `interrupts::eoi`.
  - IRQ7 and IRQ15 are classified from the In-Service Register before any handler runs.
  - In real TCG guests, an independent host-side QEMU PIC trace was checked against the contract for every delivery. It covered genuine IRQ0, 1, 3 (COM2), 7, 12 and 15, a genuine IRQ7 with no handler, and software-delivered IRQ7/IRQ15 classified against the real ISR. Every delivery received exactly the contracted EOIs.
  - CPU7B3, CPU7C1 and CPU7C2 requalified, and WHPX kept desktop, input, PIT, PacMan and the CPL3 cycles.

**What was not observed:** a hardware-generated spurious IRQ7 or IRQ15.
- QEMU 11.0.0 withdraws the CPU interrupt request when the PIC output drops, so its 8259 never runs an INTA cycle for a request that has vanished.
- The spurious paths were exercised in a guest by software `INT 0x27`/`INT 0x2F` against the real (emulated) controller's ISR. The host log marks these `i=1`.
- They were also exercised in the hosted 8259 model.
- Read this as Outcome B if "qualified" must include a controller-generated spurious interrupt.

## 1. Starting state

- `E:\dev\guideXOSServer_CPU_IMPROVEMENTS`, branch `CPU_IMPROVEMENTS`.
  - HEAD `95065ba2397d6725a6eeba8c13a65aadf22fc8d2` was equal to `origin/CPU_IMPROVEMENTS`, checked with public HTTPS `ls-remote`. SSH `git fetch` hangs on the passphrase prompt, as in CPU7C2.
  - The worktree, ignored files and stash were empty. It is the only worktree.
- The four required reports (RECOVERY, CPU7B3, CPU7C1, CPU7C2) were read.
- Evidence under `E:\CodexArtifacts\CPU7B3-20261126`, `CPU7C1-20261127` and `CPU7C2-20261128` was read in place and not modified (hashes in §12). CPU7C3 output is under `E:\CodexArtifacts\CPU7C3-20261129`. D: was not used.
- Environment:
  - PowerShell 7.7.0, QEMU 11.0.0, MinGW GCC 15.2.0.
  - QAC 2.0.0 was online with 0 QEMU processes, 0 sessions and 0 queued at the start.
- Nothing was reset, cleaned, rebased or force-pushed.

## 2. PIC EOI ownership audit (before CPU7C3, at `95065ba2`)

Searched in `kernel/core` and `kernel/arch/amd64`:
- writes to 0x20/0xA0 (literal, `kPICMaster/Slave`, `PIC1_CMD/PIC2_CMD`);
- `interrupts::eoi` callers;
- `register_irq` callers;
- any ISR/IRR or OCW3 use.

No code read the PIC command ports, and nothing used OCW3. MSI vectors (`msi.cpp`, base 48) have no IDT gates, so they cannot be delivered and nothing acknowledges them.

| Source | Handler (registered in) | Device-level acknowledgment | PIC acknowledgment before | Duplicate? |
| --- | --- | --- | --- | --- |
| IRQ0 PIT | `pit::irq_handler` (`main.cpp`) | none needed (PIT mode 2/3) | `irq_dispatch` → `eoi(0)` | no |
| IRQ1 PS/2 kbd | `ps2keyboard::irq_handler` | reads 0x64 / 0x60 | `irq_dispatch` | no |
| IRQ3 COM2 bridge | `system_service_bridge serialIrqHandler` | drains RBR (0x2F8) while LSR.DR | `irq_dispatch` **and** `interrupts::eoi(3)` in the handler | **yes: 2 master EOIs** |
| IRQ12 PS/2 mouse | `ps2mouse::irq_handler` | reads 0x64 / 0x60 | `irq_dispatch` (slave, master) | no |
| NIC line (PCI INTx, from config space) | `nic::irq_handler` (`main.cpp`, only if `irqLine < 16`) | reads e1000 ICR (clear on read) | `irq_dispatch` **and** `interrupts::eoi(irqLine)` in the handler | **yes: 2 slave + 2 master EOIs for a slave line** |
| IRQ7 / IRQ15 | none registered | — | `irq_dispatch` sent EOIs even when spurious | **wrong EOI** for spurious IRQ7; a spurious IRQ15 got an extra **slave** EOI |
| Unregistered genuine IRQ | none | — | `irq_dispatch` EOIs | correct |
| IRQ number ≥ 16 | impossible from the 16 stubs | — | `eoi()` sent a slave+master EOI for any number ≥ 8 | latent |
| `kernel/arch/amd64/syscall.cpp` `init_interrupts`/`handle_interrupt`/`ack_irq` | own PIC init and EOI | — | linked, **no callers** (`objdump` of the stock kernel shows no call to `amd64::syscall::init`, `init_interrupts`, `handle_interrupt` or `ack_irq`) | dormant |

Further findings:
- All EOIs were non-specific (0x20). With fully nested mode and IF=0 during dispatch this retires the dispatched IRQ, but a duplicate non-specific EOI retires whatever is next in service.
- The COM2 duplicate fires on every bridge byte burst.
- The NIC duplicate only fires when an e1000 is present and its line is below 16. The NIC is not attached in the qualification guests (`-net none`).
- `eoi(uint8_t)` was public, so any driver could add another one.

## 3. Corrected contract

`kernel/core/include/kernel/pic8259.h` (new, freestanding, shared with the hosted test) is now the only code that writes a PIC command port. `irq_dispatch` is:

```
enter(irq)       CPU7C2: depth != 0 -> fail-stop; depth = 1; CPU7C2 probe; first-10 log
classify(irq)    IRQ7: OCW3 0x0B, read 0x20, OCW3 0x0A   IRQ15: same on 0xA0   >=16: invalid
handler()        genuine only; count unhandled if none registered
acknowledge()    see table
leave(irq,cls)   bounded spurious/invalid log; CPU7C2: IRQ-stack canary, then depth = 0
```

| Interrupt | Handler | PIC EOI (OCW2 specific) |
| --- | --- | --- |
| real master IRQ 0–6 | runs | master `0x60\|irq` once |
| real IRQ7 (master ISR bit 7 set) | runs | master `0x67` once |
| spurious IRQ7 (bit 7 clear) | skipped | none |
| real slave IRQ 8–14 | runs | slave `0x60\|(irq−8)`, then master `0x62` |
| real IRQ15 (slave ISR bit 7 set) | runs | slave `0x67`, then master `0x62` |
| spurious IRQ15 (bit 7 clear) | skipped | master `0x62` only (the master accepted the cascade on IR2) |
| genuine, no handler | — | as for a real IRQ |
| IRQ number ≥ 16 | skipped | none |

Design decisions:

- **Specific EOI.** The 8259A specific EOI clears exactly the named in-service bit. It cannot retire a different in-service IRQ, even if a future change allowed nesting. The hosted test proves the difference: with ISR = IRQ3|IRQ7, a real IRQ7 leaves IRQ3 in service. The non-specific mutation fails this.
- **Configuration verified before relying on it.**
  - `program()` emits the unchanged ICW bytes: `0x11`, bases `0x20`/`0x28`, cascade `0x04`/`0x02`, ICW4 `0x01`, masks `0xFF`.
  - `static_assert`s require cascade mode, no AEOI and no special fully nested mode.
  - A `static_assert` ties `interrupts.cpp`'s port constants to the header.
  - The emitted ICW sequence in `init()` is instruction-for-instruction the CPU7C2 one (§7).
- **OCW3 state.** ICW1 leaves IRR selected. `read_isr` selects ISR, reads it, then restores IRR. Nothing else in the kernel reads a command port, so no assumption elsewhere changes. The IMR (data port) is unaffected by OCW3.
- **Ownership.** The IRQ depth stays 1 from before classification until after the last EOI. The canary check and depth release run after acknowledgment, unchanged from CPU7C2. No path enables interrupts.
- **Device handlers.** COM2 and NIC keep their device-level acknowledgment (RBR drain, ICR read) and no longer touch the PIC. `interrupts::eoi` is removed from `interrupts.h`. On SPARC it became a file-local function.

### Diagnostics

- `pic8259::AckCounters`, read through `interrupts::pic_ack_counters()`, counts:
  - genuine IRQs per line;
  - unhandled genuine IRQs;
  - spurious IRQ7 and spurious IRQ15;
  - master and slave EOI writes;
  - invalid IRQ numbers;
  - ISR reads and the last ISR values.
- The counters are plain words written only by the non-nested dispatcher on the single BSP.
- `counters_consistent()` checks the identities: `master_eoi = genuine + spurious15` and `slave_eoi = genuine slave`.
- Stock kernels print one bounded line for each of the first four spurious or invalid dispatches of each kind (`[IRQ] spurious irq=… isr=… handler=skipped eoi=…`). There is no other hot-path logging.
- `PIC_ACK_DIAGNOSTIC=1` (Makefile, amd64 only, in the rebuild stamp) prints the counters every 500 PIT ticks. It also runs the boot diagnostic in §9.

## 4. Implementation

Commit `86b46e9d` "CPU7C3: single-owner 8259 PIC acknowledgment and spurious IRQ7/15 handling":

- `kernel/core/include/kernel/pic8259.h` (new).
- `kernel/core/interrupts.cpp`:
  - `PicPortIo` and `PicDispatchPlatform`;
  - `pic_remap` → `pic8259::program`;
  - `irq_dispatch` → `pic8259::dispatch`, with the CPU7C2 guard moved unchanged into `enter`/`leave`;
  - counters and the bounded log;
  - the opt-in diagnostic;
  - the public `eoi` is removed.
- `kernel/core/include/kernel/interrupts.h`: no `eoi`; adds `pic_ack_counters()`.
- `kernel/core/system_service_bridge.cpp`, `kernel/core/nic.cpp`: the handler EOIs are removed.
- `kernel/Makefile`: `PIC_ACK_DIAGNOSTIC`.
- `tests/pic8259_ack_test.cpp`, `scripts/test-amd64-pic-ack.ps1` (new).

Unchanged: IDT/TSS/IST assignments, exception entry and frames, the IRQ stubs, PIT programming and ownership, PIC masks and their unmask order, BootInfo and the Native ELF ABI. No APIC, SMP or nesting change.

## 5. Hosted tests and mutations

`scripts/test-amd64-pic-ack.ps1` compiles `tests/pic8259_ack_test.cpp` against the production header: **628 checks, 0 failures.**

The test drives the production templates (`program`, `read_isr`, `classify`, `acknowledge`, `dispatch`) against a cascaded 8259A model, with:
- IRR/ISR/IMR state, the ICW state machine and OCW3 read selection;
- specific and non-specific EOI semantics;
- fully nested priority and cascade INTA;
- spurious INTA for both chips, including a vanished slave request after the master accepted IR2.

Every port access, handler call and enter/leave is logged in order. An independent oracle checks the exact ordered EOI writes, the OCW3 shape and port, handler count, and ordering. It also checks that all PIC I/O and the handler run with ownership held.

| Group | Covers (brief items) |
| --- | --- |
| program | exact pre-CPU7C3 ICW byte/port sequence, bases, cascade, no AEOI/SFNM, masks, IRR default (12) |
| real master/slave | every IRQ 0–15 except the cascade: one handler call, exact EOIs, both ISRs empty, IRR re-selected (1, 2, 12, 13) |
| irq7 | real (ISR 0x80) and spurious (no handler, no EOI); spurious leaves an in-service IRQ3 alone; a real IRQ7 retires bit 7, not IRQ3 (3, 4, 11) |
| irq15 | real; spurious with the master IR2 in service → master 0x62 only, slave untouched; the model's own vanished-slave INTA path (5, 6) |
| unhandled/invalid | genuine IRQ 0/5/7/10/15 with no handler are acknowledged and counted; 16, 17, 31, 255, 2³¹, 2³²−1: no I/O, no handler, unrelated ISR bits untouched (7, 10) |
| device ack | PS/2 and COM2-style handlers acknowledge via device ports only; the pre-CPU7C3 COM2 pattern is detected as a second master EOI (9) |
| ownership | enter first, leave last, never nested, released after spurious dispatch (8, 14) |
| counters | the consistency identities and their violations (15) |
| repeated activity | 200,000 random PIT/keyboard/mouse/COM2 deliveries with genuine and spurious IRQ7/IRQ15: every dispatch exact, ISRs empty, counters equal to the model's EOI tallies and to the delivered sequence (16) |

**Mutations.** Each known-bad copy of the production header must fail, and all 19 do, each with failing checks:
- non-specific EOI;
- no IRQ7 ISR check;
- IRR read instead of ISR;
- IRQ15 reading the master ISR;
- no OCW3 restore;
- spurious IRQ15 without its master EOI;
- spurious IRQ15 also EOIing the slave;
- master EOI before slave;
- slave IRQ without the master EOI;
- slave IRQ EOIing the wrong master level;
- duplicate master EOI;
- duplicate slave EOI;
- EOI for an invalid IRQ;
- spurious IRQ running the handler;
- handler before classification;
- EOI before the handler;
- EOI after ownership release;
- no EOI for an unhandled IRQ;
- missing slave-EOI count.

**Source ownership scan** (same script): 0 `interrupts::eoi` calls, no public `eoi`, and 0 direct command-port writes outside `pic8259.h`. The 4 dormant writes in `arch/amd64/syscall.cpp` are pinned, so a change there fails the scan.

**Earlier suites.** All twelve `scripts/test-amd64-*.ps1` runners pass, including the CPU7C2 exception-entry suite with all **3,787** checks and its nine mutations. The Native ELF security policy test also passes (`failures=0 nativeEntryCalls=4`). Logs are in `hosted\regressions`.

## 6. Emitted code and port I/O

From the stock lane's `interrupts.o` (`hosted\pic-ack-kernel-objects-stock`), `irq_dispatch`:

- genuine slave: `outb(0xA0, (irq&7)|0x60)` then `outb(0x20, 0x62)`; genuine master: `outb(0x20, irq|0x60)`;
- IRQ15: `outb(0xA0,0x0B)`, `inb(0xA0)`, `outb(0xA0,0x0A)`, `js` on bit 7 to the genuine path. Otherwise count, then `outb(0x20,0x62)` only;
- IRQ7: the same on 0x20; the spurious branch writes nothing;
- the handler call precedes every EOI site; there is no other 0x20/0xA0 write in `irq_dispatch`;
- the only other 0x20/0xA0 writes in `interrupts.o` are the two ICW1 writes in `init()`.

The `init()` PIC sequence (ports and values, including the 0x80 waits) is identical to the CPU7C2 stock object.

In the linked stock kernel:
- `kernel::interrupts::eoi` no longer exists (CPU7C2 had it at 0x175A70);
- `nic.o` and `system_service_bridge.o` have no EOI reference;
- `irq_dispatch` stays at 0x175A70.

## 7. Kernel and ISO identities

All lanes are independent full clones at `86b46e9d`, built with `create-release-iso.ps1 -ReleaseProfile ServerV03PacManOnly -RequireCleanWorktree -BootstrapTools`. Every ISO is 90,245,120 bytes, and every clone was clean after the build.

| Lane | Flags (probe/GP/inventory/CPL3/entry/stack/pic-ack) | Build ID | Kernel bytes / SHA-256 | ISO SHA-256 |
| --- | --- | --- | --- | --- |
| Stock | 0/0/0/0/0/0/0 | cce508ef-70fe-4738-8330-f09003c77ac2 | 2,855,680 / 291d2af2bd2bb8a1797bc44616b81b486ae2fe7d643ec3bb8610bd09a9aab046 | e71c16bab65dadb5855f80bd30ac47bdebe14f382e2c130fc0563023d76c7d33 |
| CPU7C3 PIC diagnostic | 0/0/0/0/0/0/1 | ad566f78-e11f-4069-a53f-d1fd9c27318f | 2,864,648 / 29c6534e0113131b0f0615cc506650ad5209f4600406d9fd153a1550a6973822 | 12822b7c53892838dbff1d25178de3ffaa25fae53e2fd1440528c7ee6d444c67 |
| CPU7B3 GP diagnostic | 1/1/0/0/0/0/0 | 2b35f407-ee43-4e47-8d99-3610dd5f8533 | 2,872,640 / 9d7c95101a0d9044d6f3c3625f6bc21e32f8946a2a64c00cf2c83c79cb986021 | 5ff6c5a5bd8836454933507a5254229e9cf61d41f5c55c5192b3d329c0133cf9 |
| CPU7C1 entry self-test | 0/0/0/0/1/0/0 | 79f40c96-1437-4caa-8cb3-40a782f93089 | 2,861,296 / 520f9347a21a037441ba0b021aad7c605d67c3ac68f857056ccb95a651f4c430 | b24905f8b9149e94f9f6921cbc80395a42a9766e8219053aad06487b92bc11cb |
| CPL3 control | 1/0/1/1/0/0/0 | 121e57f3-438a-4497-a61d-4f661f19aa27 | 2,895,584 / 604bba85df01fd3ad067e5334141e5cb9bed930648ba7a696399a931d658e7b2 | 9dfabf90a50a23d735970e4885ad52170da5871e7f64b052b8627e93c67ada71 |
| CPU7C2 stack diagnostic 1 | 0/0/0/0/1/1/0 | 9ad7df30-0369-46cb-ab3c-71fda3037a42 | 2,866,488 / 08a930c3eb131c7b08880eff025012ac52a64a1fcb851453c6d711841de6cd6b | 69b84499872f6511dc259d84d317a42badb5abc91a449128e24ba124e76f879b |

`identities.json` records the same values.

## 8. Guest method

Every guest ran through `tools\run-guest.ps1`, the CPU7C2 runner retargeted to CPU7C3:
- one disposable QAC guest with read-only OVMF and ISO;
- `-machine pc -smp 2 -m 2048M`, no network, no writable disk;
- a unique `-name gxos-cpu7c3-<run>-<id>` token;
- a refusal to start unless QAC has no session and no QEMU;
- a detached WMI-started watchdog (`tools\guest-watchdog.ps1`) with a hard deadline of 25 min;
- in-process QMP quit, then termination of the one verified PID after 60 s.

The watchdog only acts on the process whose command line has that token and QMP port.

Additions for this milestone:
- `-CdBus`/`-ExtraArgs`, used only by the diagnostic and COM2 runs;
- `tools\analyze-pic-trace.py`, which parses `-trace pic_interrupt,pic_ioport_write,pic_ioport_read` and the `-d int` lines. Each hardware INTA (`pic_interrupt`) and each software INT to vectors 0x20–0x2F (`i=1`) opens a record. The command-port EOI writes up to the next delivery must equal the contract, with the class decided from the ISR value actually read.

## 9. TCG qualification

| Run | Lane | Host-side evidence | Guest result |
| --- | --- | --- | --- |
| tcg1-pic-ack-diag | PIC diagnostic; CD on `ide.1`, `-parallel null` | PIC trace and `-d int`: `v=27 i=1` and `v=2f i=1` (software), then `v=27 i=0` ×2 and `v=2f i=0` (hardware INTA `pic_interrupt irq 7`, `irq 15`). Analyzer: 785 deliveries all exact (779 IRQ0, 1 IRQ12, 2 IRQ7, 1 IRQ15, software IRQ7 → no EOI, software IRQ15 → master 0x62 only), 0 non-specific EOIs; one final IRQ0 INTA was in flight at QMP quit | see below |
| tcg2-stock-devices | Stock + QMP mouse moves and keys | Analyzer: 1,479 deliveries all exact: 1,449 IRQ0, 13 IRQ1, 17 IRQ12; 1,479 master and 17 slave EOIs, 0 non-specific | PIT heartbeats to 0x578, no spurious/invalid line, no fault |
| tcg3-cpu7b3-gp | CPU7B3 GP | exactly one `v=0d e=0000 i=0 cpl=0 IP=0008:2474ce SP=0010:22b86970`; 0x2474CE is `gxos_amd64_apic_base_rdmsr` | `[CPU7B3] x2apic-reserved-msr-gp=delivered … continuation=0x2474DE reached=1 integrity=0x7 result=suppressed cleanup=clean`; `apic-base-msr=observed raw=0xFEE00900`; CPU7B1 one online; heartbeats |
| tcg4-entry-selftest | CPU7C1 self-test | `v=03 i=1` at 0x2466BB and `v=0d e=0000 i=0` at 0x2467CC, both `SP=0010:22b83a40` | `bp-entry=resumed`, `gp-entry=delivered`, `exception-entry-selftest=passed`, heartbeats to 0x320 |
| tcg5-stack-diag1 | CPU7C2 stack diagnostic 1 | CPU7C1's two, then `v=03 i=1 IP=0008:175a77 SP=0000:22b91e78` (inside IRQ dispatch, IRQ stack) | `irq-exception-nesting=resumed … frame-stack=irq dispatcher-stack=exception … irq-depth=1 irq-sentinel=intact depth-after=0 canaries=intact`, `passed`; 0x175A78 is `gxos_cpu7c2_bp_resume` |

All TCG lanes printed `[CPU7C2] interrupt-stacks=verified`.

**tcg1 diagnostic output:**

- `synthetic-spurious delivery=software-int vectors=0x27,0x2F isr-before=0x00/00 handler-calls=0` with Δspurious7=1, Δspurious15=1, Δmaster-eoi=1 and Δslave-eoi=0 → `result=classified-spurious`.
  - The stock bounded log printed `spurious irq=0x7 isr=0x00 handler=skipped eoi=none` and `spurious irq=0xF … eoi=master-cascade`.
  - The handlers for 7 and 15 were installed and were not called.
  - This is **software delivery**; only the ISR values driving the decision came from the controller.
- `genuine-irq7 source=lpt1 handled=1 unhandled=1 classify-isr=0x80 device-status=0xD9 isr-after=0x00` with Δgenuine7=2, Δunhandled=1 and Δmaster-eoi=2 → `result=acknowledged`.
  - These are two real parallel-port IRQ7s: the first was cleared by the handler's status read (device acknowledgment); the second had no handler and was still acknowledged.
- `genuine-irq15 source=ide-secondary drive-status=0x50 handled=1 classify-isr=0x80 device-status=0x58 isr-after=0x00/00` with Δgenuine15=1, Δslave-eoi=1 and Δmaster-eoi=1 → `result=acknowledged`.
  - This is a real ATAPI IDENTIFY PACKET interrupt from the secondary channel.
- `pic-ack when=diagnostic … genuine=3 unhandled=1 spurious7=1 spurious15=1 master-eoi=4 slave-eoi=1 isr-reads=5 consistent=1`, then `pic-ack-diagnostic=passed masks-restored=0xFF/FF`.
- After 500 PIT ticks: `irq0=0x1F4 irq12=1 … master-eoi=0x1F9 slave-eoi=2 consistent=1`.

**tcg6-stock-com2** (stock lane, COM2 on a host TCP socket). After the bridge printed `[SYSBRIDGE] initialized`, the host sent 216 noise bytes in 24 bursts. They carry no protocol magic, and the bridge discarded them (`receive reset reason=partial-request-timeout`).
- Analyzer: 3,576 deliveries, all exact: 3,551 IRQ0, 1 IRQ12, and **24 IRQ3, each with exactly one master `0x63`**. The pre-CPU7C3 handler would have produced two master EOIs per burst.
- 0 non-specific EOIs, no spurious or invalid line, no fault. PIT heartbeats reached 0xDAC.

QEMU TCG reports `CPU Reset` lines for OVMF's AP handling (10 per TCG run, the same as CPU7C2 `tcg1-stock`). They are in firmware context, before the kernel.

## 10. WHPX qualification

All three runs used QAC acceptance mode and `tools\input-acceptance.txt`: desktop, Start menu, pointer move, F12 PacMan, left/up input, Escape.

| Run | Result |
| --- | --- |
| whpx1-stock | `interrupt-stacks=verified`; desktop, Start menu and pointer screenshots; PacMan gameplay visible (score 220 after input, `pacman-after-input`); `exit result=0x0 requested=1 fault=none inputEvents=0xD`, `lifecycle PASS window/resource cleanup complete`; 132 PIT heartbeats |
| whpx2b-cpl3-control | CPU3 roster 2 descriptors, 1 online. Three CPL3 entries at CS 0x23/SS 0x1B, each with a vector 0x80 trap (`kernel-stack=verified CR3=restored`) and `result=0x2A cleanup=verified state=reaped`; `[CPL3] status=passed`. PacMan `exit result=0 fault=none inputEvents=0xD`, `lifecycle PASS`; 133 heartbeats |
| whpx3-stack-diag1 | CPU7C1 `bp-entry=resumed`, `gp-entry=not-delivered rdmsr-returned=1 cleanup=clean` (the known QEMU 11.0.0 WHPX MSR behaviour), `exception-entry-selftest=passed`. CPU7C2 `irq-exception-nesting=resumed … frame-stack=irq dispatcher-stack=exception` and `passed`. PacMan `exit result=0 fault=none inputEvents=0xD`, `lifecycle PASS`; 133 heartbeats |

- In every WHPX run, the desktop, PacMan and after-input frame hashes all differ.
- No WHPX run logged a kernel fault, user fault, spurious/invalid IRQ line, unexpected reset or shutdown.
- The four `CPU Reset` lines per WHPX log are QEMU start-up resets, the same count as CPU7C2 `whpx1-stock`.
- I did not repeat a WHPX reserved-MSR #GP qualification.

## 11. QAC classifier

`Get-QacS22R10GuestResult` (from `scripts/qac-s22r10-uefi.psm1`), applied to the non-empty serial lines of each WHPX acceptance run, returned:

```
whpx1-stock          classifier=INCOMPLETE reason=No existing PacMan gameplay PASS/FAIL marker was observed.
whpx2b-cpl3-control  classifier=INCOMPLETE reason=No existing PacMan gameplay PASS/FAIL marker was observed.
whpx3-stack-diag1    classifier=INCOMPLETE reason=No existing PacMan gameplay PASS/FAIL marker was observed.
```

The kernels emit no `[PACMAN-SMOKE]` marker, and none was added. The gameplay and lifecycle evidence in §10 is independent serial, QMP and screenshot evidence, not formal acceptance. As in CPU7C2, the formal S22R10 runner was not used, because it cannot shut down an INCOMPLETE guest without recording a FAIL.

## 12. Shutdown, reservations and preserved artifacts

- **Every qualification run** (tcg1–tcg6, whpx1, whpx2b, whpx3):
  - QEMU exited through the runner's QMP quit, with QAC exit 0 and 0 owned QEMU after;
  - no forced termination was needed;
  - the watchdog logged `guest exited before deadline` (9 of 9 watchdogs).
- **Another workstream** (`guideXOS-integration5-current-main-guest-a-production-…`) held QAC from 17:09 to about 19:50 UTC. It was never touched.
  - My first CPL3 attempt (`whpx2-cpl3-control`) was refused by the runner's busy-QAC preflight before any watchdog or QEMU started. Its evidence directory is empty and kept. It was rerun as `whpx2b`.
  - A runner quirk (a comma-joined `-Only` list matched nothing) made one batch start no guest at all. It was fixed and rerun.
- **Final state:** QAC online, 0 QEMU processes, 0 sessions, 0 queued, 0 blocked. No CPU7C3 watchdog, QAC client or QEMU process remains.
- **Protected hashes are unchanged** (`protected-before.json`, re-hashed after all runs: 13 of 13 equal):
  - CPU7C2 ISOs: stock `82360be7…`, GP `9a8193a4…`, self-test `ed789e81…`, CPL3 `263b605f…`, stack 1 `ea391324…`, stack 2 `1e15c6c5…`.
  - CPU7C1 ISOs: `fbabad67…`, `18057d0e…`, `754a3452…`, `c2ba79cb…`.
  - CPU7B3 ISOs: `f3b0a3d5…`, `4fdfbb1a…`.
  - OVMF `33090cc0…`.
  - Every CPU7C3 ISO hash was the same before and after its runs and at the end.

## 13. Remaining limitations

- **No hardware spurious IRQ was observed.** QEMU 11.0.0's i8259 never performs an INTA for a request that has vanished: lowering the line also withdraws `CPU_INTERRUPT_HARD`. The guest exercised the spurious classification with software INT against the real ISR, and the hosted model exercised the controller-side spurious INTA. A physical-hardware run, or an emulator that models INTR/INTA races, would close this.
- The NIC path is verified by source, object and the ownership scan only. No e1000 was attached, and `register_irq` ignores lines ≥ 16. PCI INTx sharing (one handler per line) is unchanged and out of scope.
- `arch/amd64/syscall.cpp` still contains an unreferenced second PIC init and non-specific `ack_irq`. They are linked but never called. The ownership scan pins them so they cannot grow unnoticed. Removing them is a separate cleanup.
- The 32-bit x86 build shares `interrupts.cpp` but was not built or tested.
- The counters are single-BSP, non-nested words. SMP or nested dispatch would need per-CPU counters or atomics.
- CPU7C2's limitations stand. The stack separators are software canaries, **not guard pages**, and the identity alias maps every stack writable. Unmapped guards belong to a future memory-protection milestone. `irq_dispatch` still detects nesting only after the fact.

## 14. Recommendations for CPU7C4 and APIC work

- **CPU7C4 (combined interrupt-system qualification):** run PIT, PS/2, COM2 and the PIC diagnostic together with CPU7C1/CPU7C2 diagnostics under one host-traced TCG guest. Use `analyze-pic-trace.py` as the oracle for every delivery, and add an exception taken during a slave IRQ.
- Retire or gate `arch/amd64/syscall.cpp`'s dormant PIC path before anything could call `amd64::syscall::init`.
- **Before LAPIC/IOAPIC routing:**
  - keep `pic8259.h` as the 8259 owner;
  - add a separate LAPIC EOI owner;
  - define the hand-over: mask all 8259 lines and take spurious vector 0xFF into the LAPIC SVR;
  - keep IST1 exclusive to non-nested dispatch.
- The PCI INTx→GSI routing must come from ACPI (_PRT), not from config-space `irqLine`.

## 15. Repository result

- Commits on `CPU_IMPROVEMENTS`: `86b46e9d` (implementation and tests) and this report.
- `86b46e9d` was already on `origin/CPU_IMPROVEMENTS` when I went to push it. The report commit is pushed normally.
- There was no force-push, rebase or merge to `main`.
- The tooling and evidence (`tools\`, `hosted\`, `guest\`, `qac\`, `identities.json`, `protected-before.json`) are under `E:\CodexArtifacts\CPU7C3-20261129`.
