# SECURITY3G-R10R1 Final RFLAGS Guest Qualification

**Outcome: `SECURITY3G_R10R1_TIMER_PREEMPTION_ACCEPTED`**

The positive AMD64 guest preserved both tested RFLAGS patterns through genuine PIT timer preemption and application resumption. The original CPU-state workload, service and desktop progress, lifecycle cleanup, and unsupported-CPU rejection also passed. This accepts the controlled Native ELF pilot under the documented RFLAGS mask; it does not broaden scheduler preemption eligibility.

## Repository and candidate provenance

- Repository: `D:\dev\guideXOSServer_SECURITY_SETTINGS`
- Branch: `SECURITY_SETTINGS`
- R10R1 starting local HEAD and candidate source base: `2dac1fd8bf91fa4691295e41a9ce302da739d9b3` (the local QAC-deferral report commit).
- `origin/SECURITY_SETTINGS` at qualification start: `0024a2a9da6aa46915eef56646d05957b58d9b90`.
- The kernel and original R10 implementation were reused. The candidate source manifest confirms all 175 recorded kernel link-input hashes; no kernel rebuild was made.
- The accepted pilot was rebuilt with Clang 22.1.8 for `x86_64-unknown-elf`, 32 workload passes, 50,000,000 RFLAGS-loop iterations per pattern, and `-fPIC`. The CMake source hash recorded in the candidate manifest is `eb1d93a74692acacaeb699ef390eb4c490b47b22ad5317d873176c6d268478bb`.

The frozen R10 pilot had been compiled with `-fno-pic -fno-pie`. Its first guest run relocated the ELF from link VMA `0x200000` to runtime base `0x659000`; `to_hex` still read its static digit table at the old absolute address `0x2004a0`. That run emitted malformed results and ended the pilot with `0xFFFFFFFA`, so it provided no RFLAGS qualification. QMP cleanup captured the failure screenshot, shut down the verified child, and returned QAC to zero reservations. The frozen R10 candidate was preserved.

The smallest repair changed only the pilot's two CMake compile-option branches to `-fPIC`; the kernel, RFLAGS assembly, and scheduler code were not changed. The rebuilt disassembly addresses the digit table through RIP-relative references and has no absolute image-address memory operands. The focused regression [scheduler_preemption_pilot_pic_contract_test.ps1](../tests/scheduler_preemption_pilot_pic_contract_test.ps1) builds the real pilot in isolation and verifies both CMake branches and the generated machine code. It passed, producing pilot SHA-256 `1a6370d7c2d60fc90b338c70f49aa3ff08c49dc4dafa56614ee1e29614282038`.

| Accepted candidate artifact | SHA-256 |
|---|---|
| Kernel ELF | `3c8f269c26aebbf0de415c7df6b6818bf7977975ba437941e13da18baef0fd25` |
| PIC pilot ELF | `1a6370d7c2d60fc90b338c70f49aa3ff08c49dc4dafa56614ee1e29614282038` |
| 52-file ESP tree | `773c0d9d32af82e18f2dae64fa1308dd4e96ba654d2387cb2648c6973af5052d` |
| OVMF x86_64 CODE | `33090cc07675baa5190d9f1e84bf5176b33bcbfa9bacac522961150cdb6dbb2a` |
| OVMF VARS template | `5d2ac383371b408398accee7ec27c8c09ea5b74a0de0ceea6513388b15be5d1e` |
| QEMU 11.0 executable | `a930e028f93d0fa47e4d58bdad2432f7466dc2b6af0ae376f77ef7a298ffdd02` |
| QAC CLI | `1b0911d84d9adb833e003e72fb373f0770a93fe3e1a5d197e0e090717c50d7ec` |

The candidate manifest is `out/validation/security3g-r10r1/candidates/rflags-loop-32-pass-pic/candidate-manifest.json` (SHA-256 `0c838cd425196197a8b3e912168043fa91397a9a01c4702deee45025cfddbccc`). Its source manifest is `candidate-source-manifest.json` (SHA-256 `eb09da0b379386efb858086c9bcc94f1e90ee4188dffcef081a3fb51d64e478d`). Both positive and negative runs used separate ESP copies and fresh writable VARS copies; the ESP trees stayed unchanged and each VARS copy changed during boot.

## QAC admission and guest runs

At admission, QAC coordinator PID `24008` was online. The authoritative status/list/queue showed zero managed sessions, reservations, queued requests, managed QEMU, and foreign QEMU. QAC ownership and the direct QEMU child identity were revalidated before QMP commands in both qualification runs.

| Run | Reservation / owner PID | Verified QEMU child / QMP port | Configuration | Result |
|---|---|---|---|---|
| `positive-rflags-loop-32-pass-20261213T181746Z-5daf3322` | `b1c1396c41374a408f856a24cf364084` / `24320` | `36608` / `53391` | `pc,accel=tcg`, `-smp 1`, `-m 1024M`, `-cpu max` | `SECURITY3G_R10R1_POSITIVE_GUEST_PASS` |
| `negative-rflags-loop-32-pass-20261213T181912Z-a3849096` | `97602c529e654779988847eef8e3e7a5` / `35340` | `10436` / `53411` | Same machine, memory, and SMP; `-cpu qemu64` | `SECURITY3G_R10R1_NEGATIVE_CPU_PASS` |

Both QEMU and QAC CLI exit codes were `0`. The positive run attempted QMP `system_powerdown` after the pilot returned, then used QMP `quit` after the ACPI shutdown timeout. The negative run used QMP `quit` after unsupported-CPU rejection evidence. QAC inspect reported each reservation `Released`; after both runs the authoritative coordinator showed zero reservations, zero queued requests, zero managed sessions, and zero QEMU processes.

## Positive RFLAGS and timer-preemption result

The guest reported `cpuState=xsave`, `XCR0=0x7`, and `0x340` (832) XSAVE bytes. Scheduler initialization and its self-test passed. The tested RFLAGS mask was `0xAD5` (CF, PF, AF, ZF, SF, OF, IF); no claim is made that every raw RFLAGS bit was independently tested.

| Pattern | Original | Initial | Final | Restored | In-loop IRQ0 | Timer switches | Resumptions | Result |
|---|---:|---:|---:|---:|---:|---:|---:|---|
| 1, expected masked `0x255` | `0x246` | `0x257` (`& 0xAD5 = 0x255`) | `0x257` (`& 0xAD5 = 0x255`) | `0x246` | 17 | 17 | 17 | PASS |
| 2, expected masked `0xA90` | `0x246` | `0xA92` (`& 0xAD5 = 0xA90`) | `0xA92` (`& 0xAD5 = 0xA90`) | `0x246` | 13 | 13 | 13 | PASS |

For both patterns the saved-RIP instrumentation counted IRQ0 inside the measured `LOOP` interval (`0x65BE89` to `0x65BE8B`). Each in-loop IRQ produced a timer switch and completed resumption; the loop interval was the same flag-neutral `E2 FE` instruction followed immediately by `PUSHFQ`, as verified in the R10 disassembly. DF was clear, IF was enabled for the probe, both masked values matched, and the permitted original flags were restored. These counts establish preemption during each measured interval, rather than timer activity in surrounding callbacks.

The R9 scheduler context guarantees also held in this guest. Four timer-resumption samples reported a saved SP of `0x66CAB8` inside the pilot stack `[0x65D470, 0x66D470)`, valid continuation RIP `0x211745` within kernel `.text` (`[0x101000, 0x29AEE0)`), valid saved context, and intact guards.

## Workload, useful progress, and lifecycle

- The original workload completed 32 passes and `0x0F424000` iterations with checksum `0xE9B4358A6BD589A0`.
- GPR proof mask was `0xFF`; XSTATE proof mask was `0x3`. The guest reported the bounded checksum, XMM6, and YMM6 proofs passed. IF was `0x200` at entry, mid-workload, and exit.
- During non-yielding work, PIT ticks, IRQ0 dispatches, and scheduler timer interrupts each increased by `0x3A4`, with `chainConsistent=yes`. There were 231 preemption decisions, timer-driven switches, and application resumptions; 231 trusted dispatches; 462 desktop pumps; and zero voluntary yields. Four service-progress events were recorded during application suspension.
- A QMP key event was accepted, and the pilot lifecycle reported one input event after work. Desktop input callbacks during the measured workload were zero, so this run does not claim keyboard or mouse responsiveness.
- The pilot returned normally with exit result `0`, `schedulerState=Completed`, stack released, fault kind zero, and no voluntary yields. The managed execution record reported `resourcesReleased=yes` and `schedulerStackReaped=yes`; exactly one completion line was recorded. The desktop remained running after pilot return; the captured [post-pilot screenshot](../out/validation/security3g-r10r1/runs/positive-rflags-loop-32-pass-20261213T181746Z-5daf3322/desktop-after-pilot.png) shows the desktop.

## Negative CPU result

With `-cpu qemu64`, the guest reported `XCR0=0`, zero XSAVE bytes, and `scheduler initialize result=unsupported`; scheduler-backed polling was disabled after the boot qualification failure. The package was discovered, but no pilot launch occurred and no preemption-success marker was emitted. The debug log contained no invalid-opcode or triple-fault indication. QEMU exited safely with status `0`, and QAC released the reservation. The current R10 kernel's unsupported-CPU behavior is therefore qualified independently of the inherited R9 result.

## Evidence and qualification limits

The authoritative positive evidence is in `out/validation/security3g-r10r1/runs/positive-rflags-loop-32-pass-20261213T181746Z-5daf3322/`; the negative evidence is in `out/validation/security3g-r10r1/runs/negative-rflags-loop-32-pass-20261213T181912Z-a3849096/`. Each contains `launch.json`, `run-result.json`, `serial.log`, `qmp-transcript.jsonl`, QAC logs, and a fresh VARS copy. The focused PIC regression build and generated ELF are under `out/validation/scheduler-preemption-pilot-pic-contract/`.

One intermediate PIC guest run had correct in-guest measurements but the harness missed its completion marker because an end-of-line expression matched raw CRLF serial data; that run was left partial and is not counted. The serial parser was normalized, and the desktop-progress acceptance check was tied to the emitted `desktopPumpsDuringWork` count and matching PIT/IRQ0/scheduler deltas. The final positive run above was captured and evaluated by the corrected runner. The earlier failed frozen-candidate run and this intermediate run remain preserved, not substituted for the final pass.

R10 offline checks and R9 historical measurements remain separate inherited evidence; only the runs listed above are fresh R10R1 guest results. The accepted comparison remains limited to mask `0xAD5`. No broader Native ELF preemption policy change was made. The one input callback limitation is recorded above. SECURITY3G-R10R1 closes the identified RFLAGS qualification gap for the controlled pilot and supports formal SECURITY3G acceptance under this contract. Do not begin SECURITY3H automatically.
