# SECURITY3G-R9 Aligned ELF Loader Guest Qualification

**Outcome: `SECURITY3G_R9_PREEMPTION_PARTIAL`**

**Run date: 2026-12-01 Pacific (guest evidence timestamps are UTC on 2026-12-02)**

**Starting and tested source HEAD: `e325bbc349245b093a8e8449df7c97a9e4aa80db` (`SECURITY_SETTINGS`)**

## Result

The repaired Native ELF loader and the controlled timer-preemption pilot passed their positive guest run. The pilot loaded with its 4 KiB segment alignment intact, completed all 32 non-yielding passes, recorded 135 timer-driven switches and resumptions, preserved the tested GPR/SIMD state and checksum, made trusted-service and desktop-render progress, and completed normal scheduler cleanup. The separate `qemu64` guest safely rejected scheduler initialization before creating a scheduled context. Both QAC reservations were released with QEMU exit code 0.

The phase remains partial because the pilot samples only `RFLAGS.IF` at workload entry, midpoint, and exit; it does not compare the full RFLAGS value. The observations show IF stayed enabled (`0x200`) across the measured interval, but they do not establish preservation of the other flag bits.

The R8 telemetry field `continuation` is the saved return RIP, not a pointer to the stack frame. It was `0x2116C5`, in kernel text. The saved frame pointer was `0x66CCF8`, inside the pilot-owned stack, and the scheduler validates the saved frame bounds and return RIP before resuming. Thus the IRQ continuation frame remained on the owned stack; the numeric return RIP is expected to point to executable kernel text. A requirement that the RIP value itself be inside the stack would conflict with this return-address contract.

## Repository and candidate preflight

The D: checkout was the active repository and had the expected branch and HEAD. The local branch, `origin/SECURITY_SETTINGS`, and GitHub's `SECURITY_SETTINGS` ref all pointed to `e325bbc349245b093a8e8449df7c97a9e4aa80db` before this report was added. No source file changed during qualification, so both guest runs used source HEAD `e325bbc349245b093a8e8449df7c97a9e4aa80db`. The R9 documentation commit is the only repository change from this phase. The required ancestry was present: `05fc005d` (ELF load-bias alignment repair), `aabaac39` (R8 acceptance report), and `e325bbc3` (final R8 QAC snapshot). `git fsck --full --no-reflogs` passed. The primary worktree was the D: checkout; linked E: worktrees were inspected and left unchanged.

The R8 candidate's embedded `E:\dev\guideXOSServer_SECURITY_SETTINGS` paths are historical manifest values and were not rewritten. Candidate files were resolved and used under `D:\dev\guideXOSServer_SECURITY_SETTINGS`. The QAC CLI itself remained at its verified external `E:\dev\QAC` path; QEMU and OVMF remained under `C:\Program Files\qemu`. The positive and negative runs used copies of the candidate ESP and fresh writable VARS files.

The R8 candidate manifest SHA-256 is `CAC6B6FBB65E47FFE2399AC2F18C1B28D9F2CE4EB834C5E6E48C421CAA2ED87A`. Its recorded source patch SHA-256 is `2938E52B9EA8842AC73AA710A73436D5D860F2109965B993F252F8F44542FF12`, matching the validated candidate provenance. The patch base is `7812e254dfd6cebf82f0eb9175e2bc973d3641f5`; repair commit `05fc005de2e8d2cecf098130794d8cd099f1549d` is an ancestor of the tested source HEAD.

The manifest associates that patch with `kernel/core/native_elf_baremetal.cpp`, `kernel/core/include/kernel/native_elf_layout.h`, `kernel/core/native_scheduler.cpp`, and `tests/native_elf_layout_test.cpp`.

R9 reused the prepared candidate and did not rebuild it. This result does not claim a clean full build: the R8 report records that the complete make was blocked by an incomplete Mbed TLS profile and that the guest-proof kernel was linked from a verified existing object set with affected files recompiled.

| Artifact | SHA-256 |
| --- | --- |
| Corrected kernel | `51F34F84E4BFC43A2088F0B46BA30FB107B60661F1B38E133D35C0385B38B6EC` |
| 32-pass pilot ELF | `FB19B9E771F27FEE7D266DCDBAEAAA545980ED0033B2292A28808CB014DD6706` |
| Bootloader | `B80DB0395234B037C881A0A80BB9A12D9581ED8F112486C4C85DBFAA2C43F0EA` |
| Ramdisk | `8ABC0482C83C2C00D55377506BDE6C64F245BCFC2943788271CA64F7F18195FB` |
| 52-file ESP tree | `9A7A1D9DE24C633C41B6071064A2CFB583DD2837EA3C5EF67E4DD25F002435F2` |
| VARS template | `5D2AC383371B408398ACCEE7EC27C8C09EA5B74A0DE0CEEA6513388B15BE5D1E` |
| QEMU 11.0.0 executable | `A930E028F93D0FA47E4D58BDAD2432F7466DC2B6AF0AE376F77EF7A298FFDD02` |
| OVMF x64 CODE | `33090CC07675BAA5190D9F1E84BF5176B33BCBFA9BACAC522961150CDB6DBB2A` |

The positive and negative run ESP copies both retained the expected tree hash. Each writable VARS copy changed during boot, as expected.

## Positive guest run

QAC admitted the positive run exclusively under reservation `1cd91328fbed400ab18dda616ed12f3d`. The verified QAC CLI owner was PID `2964`; its managed QEMU child was PID `24136`, with QMP on `127.0.0.1:55795`. QEMU exited with code 0 and QAC marked the reservation `Released`. Final status showed zero QEMU processes, reservations, managed sessions, queued requests, or blocked requests.

The guest used QEMU 11.0.0 with `-machine pc,accel=tcg -smp 1 -m 1024M -cpu max`, OVMF x64 CODE, the candidate's 52-file ESP, and a fresh writable VARS copy. Serial evidence records UEFI boot, kernel entry, IDT/PIC and PIT initialization, scheduler initialization and self-test, Native ELF discovery, desktop startup, and launch of the pilot through the production Native ELF application launcher. The pilot ran as scheduler slot 2, runtime ID `0x3`, scheduler ID `0x27`.

The positive VARS copy changed from template SHA-256 `5D2AC383371B408398ACCEE7EC27C8C09EA5B74A0DE0CEEA6513388B15BE5D1E` to `466C5D3D6A6DDC2877D5FFDD031C826F21F3D81D8F4DF25AA920222FA9C0887C` during boot. The ESP tree hash remained unchanged.

### ELF alignment

The pilot ELF contains four `PT_LOAD` segments, each with `p_align=0x1000`; the file offsets and virtual addresses are congruent modulo that alignment. The guest load record reports `minVaddr=0x200000` and `relocatedBase=0x658000`, giving a load bias of `0x458000`, which is 4 KiB aligned. The `.rodata` section is at `0x203040` with 32-byte alignment; at runtime it is `0x65B040`, still 32-byte aligned. The guest passed the pilot load and ran beyond the previous faulting code. No `#GP`, `movaps` fault, or exception record appeared.

The loader reported four loaded segments and an app-owned stack. The guest did not print a separate runtime image-allocation address; the logs show normal managed-resource cleanup but do not expose an image base/owner pair.

### Timer preemption and saved context

At pilot BEGIN and END, the guest reported IF enabled, IRQ0 unmasked (`PIC master mask=0xF0`), the pilot in `Running` state and preemption-eligible, with no transition in progress. The interval counters were:

| Counter | Pilot interval |
| --- | ---: |
| PIT ticks | 540 (`0x21C`) |
| IRQ0 dispatches | 540 (`0x21C`) |
| Scheduler timer interrupts | 540 (`0x21C`) |
| Preemption decisions | 135 (`0x87`) |
| Eligibility rejections | 0 |
| Deferred requests | 0 |
| Timer-driven switches | 135 (`0x87`) |
| Application resumptions | 135 (`0x87`) |
| Trusted kernel dispatches during work | 135 (`0x87`) |
| Desktop pumps during work | 270 (`0x10E`) |
| Desktop input callbacks during work | 0 |
| Voluntary yields during work | 0 |

The independent boundary delta reports `chainConsistent=yes`: the PIT, IRQ0, and scheduler timer-interrupt deltas all match. The timer-resumption telemetry emitted four records at successful resumes. Each reports slot 2 and scheduler ID `0x27` for pilot runtime ID `0x3`, saved SP `0x66CCF8`, stack bounds `0x65D470..0x66D470`, headroom `0xF888`, `savedValid=yes`, and intact guards. The saved SP and frame are inside the pilot-owned stack; the saved return RIP `0x2116C5` is a kernel-text address, as required by the scheduler's saved-context validation. Timer-switch and resumption totals advanced through 2, 3, 4, and 5 in those sampled records; the pilot-interval result independently reports 135 each.

Four `service-progress-during-app-suspension` observations advanced trusted dispatch counts from `0xF1` through `0xF4`. The 270 desktop pumps occurred while the pilot was active and another scheduler context was current. The pump implementation polls input and calls `desktop::draw()` and `desktop::draw_cursor()`, so this is guest-side rendering progress rather than a QMP acknowledgement. A QMP screenshot taken after pilot completion shows the desktop still operating. No guest input callback was observed during the measured interval.

### Workload and CPU state

The pilot completed 32 passes and `0xF424000` iterations. Its deterministic checksum was `0xE9B4358A6BD589A0`. The result reports `gprMask=0xFF`; the pilot printed that checksum, XMM6, and YMM6 proofs passed. The guest scheduler reported XCR0 `0x7` and 832 enabled XSAVE bytes. The scheduler self-test passed its GPR, XMM/x87/MXCSR/AVX, stack-alignment, shadow-space, deferred-preemption, completion, and reaping checks.

The pilot records `RFLAGS.IF=0x200` at entry, midpoint, and exit. The pilot source masks RFLAGS to IF for those samples, so other flag bits were not independently compared. This is the remaining CPU-state evidence gap for acceptance.

### Lifecycle

The pilot returned normally with exit result 0, `entryStackVerified=yes`, `schedulerState=Completed`, `stackReleased=yes`, and `schedulerFaultKind=0`. Managed execution ID `0x3`, generation 1, ended with exit status 0, `resourcesReleased=yes`, and `schedulerStackReaped=yes`. One completion record appeared; no duplicate completion, double-free, stale runnable continuation, or scheduler fault was observed.

## Negative CPU run

Only after the positive pilot completed did QAC admit the negative run. Reservation `d9496531c0204bc780a25acbe043ad8b` had verified owner PID `18420`, managed QEMU child PID `17392`, and QMP endpoint `127.0.0.1:61279`. It used the same machine, memory, firmware, and ESP settings with `-cpu qemu64`, plus a separate fresh writable VARS copy.

QEMU's expanded `qemu64` CPU model reported `xsave=false`, `avx=false`, `xsaveopt=false`, `xsavec=false`, and `xsaves=false`. The guest reported scheduler initialization `unsupported` and XCR0 `0` with zero XSAVE bytes. No scheduled context was created, no pilot preemption result appeared, and the serial log and QEMU `guest_errors` log contain no invalid-opcode or triple-fault report. The QEMU child exited with code 0 and the QAC reservation was released.

The separate negative-run VARS copy started at the verified template hash and ended at `C957AE1F9C2D6A171245A72110EBEE8548B6EC2DC579C6A70B731AB539371F40` after boot; its ESP tree remained unchanged.

## Shutdown and evidence

For both guests, QMP `system_powerdown` was requested but did not terminate the guest. After a bounded wait, QMP `quit` was requested for the verified QAC-owned child. QEMU process termination, exit code 0, reservation release, and empty final QAC status/list/queue were verified. The QMP `quit` acknowledgement is not treated as a graceful ACPI shutdown.

The positive serial log, QEMU debug log, QMP transcript, post-pilot screenshot, QAC stdout/stderr, and run metadata are preserved under `out/validation/security3g-r9/runs/irq0-stack-fix-loader-aligned-positive-32-pass-20261202T034025Z-40e61bae/`. The negative serial log, QEMU debug log, QMP transcript, QAC stdout/stderr, VARS copy, and run metadata are preserved under `out/validation/security3g-r9/runs/negative-qemu64-20261202T035737Z-7bfd31f4/`. A structured evidence summary is at `out/validation/security3g-r9/r9-evidence-summary.json`.

The initial positive-run monitor failed to parse the QAC reservation row, so it did not attach its QMP client and kept observing after the pilot completed. A separate controller revalidated the reservation, owner, direct QEMU child, and loopback QMP listener before requesting shutdown. After QEMU exited, the monitor also failed while assembling its final JSON summary because of a local `err_lines`/`stderr_lines` name error. The raw serial and QAC logs were preserved; the QMP controller independently recorded shutdown, child termination, and reservation release, and the structured R9 evidence summary was rebuilt from those records. No candidate image or earlier R5–R8 evidence was overwritten.

## Acceptance and remaining scope

The ELF alignment repair, authentic timer-driven switching and resumptions, GPR/SIMD/checksum proofs, service and desktop-render progress, normal cleanup, and unsupported-CPU rejection passed on the controlled pilot. Full RFLAGS preservation remains unverified; the recorded `continuation` value is a kernel return RIP while its saved frame is on the pilot-owned stack. For those reasons this phase is `SECURITY3G_R9_PREEMPTION_PARTIAL`, not full timer-preemption acceptance.

The next focused qualification should compare full RFLAGS across timer resumption and retain the stack-frame-versus-return-RIP distinction in the acceptance wording. No SECURITY3H or SECURITY-VNC1 work was started. Native ELF applications remain kernel-privileged; these runs do not establish user-mode isolation, safe arbitrary forced termination, or recovery from kernel-memory corruption.
