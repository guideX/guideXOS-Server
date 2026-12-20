# RECOVERY9 acceptance

**Offline checkpoint complete. Native qualification pending. Outcome A is not achieved.**

The candidate is an AMD64 diagnostic build with one-shot hardware triggers. Production REXX remains disabled, the shell returns 127, and `REXX_INTEGRATION` defaults to 0. No release ISO was created or published.

## Results

| Scope | Result |
| --- | --- |
| Default-off PE/ELF and diagnostic PE/ELF | PASS |
| Default symbol gate and diagnostic build gate | PASS |
| Shell RC 127 | PASS, hosted bridge regression |
| R5 entry equivalence outside diagnostic blocks | PASS, source comparison |
| Guard read and invalid-opcode sites | PASS, linked instruction inspection |
| CPL0 #PF, CR2, error, RIP, RSP, selectors, IST4 and terminal policy | NOT_RUN |
| #DF on IST5 | NOT_RUN |
| General #UD on IST3 | NOT_RUN |
| Same-IST nested entry and terminal capture | NOT_RUN |
| NMI on IST6 | NOT_RUN, QMP injection available in principle |
| #MC on IST7 | NOT_RUN, no qualified injection mechanism configured |
| Other nesting, entry/release windows, IRET and different-IST interleaving | NOT_RUN |
| CPL3 exit and fault recovery, RSP0 and 0x80 | Hosted contracts PASS, native NOT_RUN |
| Native ELF policy and task lifecycle | Hosted contracts PASS, native NOT_RUN |
| IRQ routing and timer | Hosted contracts PASS, native NOT_RUN |

The coordinator reported one existing acceptance reservation in **Recovery Required** with no recorded child identity. Its owner was reported exited. QAC reported zero QEMU processes. Admission was refused, the reservation was preserved, and no QEMU process was launched. There was no RECOVERY9 reservation to release or child to clean up. See the [preflight record](evidence/recovery9/qac-preflight.json).

## Candidate and evidence

- Baseline `4264e0cfa869da5eb261b250dcab85835aca5b72`, branch `codex/rexx-recovery9` in `D:/gx-r9`.
- Git full integrity check passed with existing dangling objects. Existing worktrees and commits were preserved.
- Native PE SHA-256 `9106b44133c9970b3deb9e1fa6ab74e4b558b21ff73a1b80432964ed264a5767`.
- Native ELF SHA-256 `efecb2bf911775ed27dbd81df6e0196be26591ad72b1af3e12730d1caf670feb`.
- Private ESP tree SHA-256 `12e8ea0d28709ac8e6b5aa43d0e77e1bc3c29c081788227420a161dd0396f068`.
- [Build manifest](evidence/recovery9/builds.json) records source-file hashes, compiler versions, commands, binary hashes and map hashes. Source hashes describe the exact checkout bytes used for the build.
- [Media manifest](evidence/recovery9/media.json) records every staged file and firmware hash. The bootloader, ramdisk and application files were copied from the existing R5 proof ESP into a new private directory. Their original build provenance was not independently reproduced.
- [Offline verification](evidence/recovery9/offline-verify.json), [hosted tests](evidence/recovery9/), and [scorecard](REXX_RECOVERY9_SCORECARD.json).

## Diagnostic design

`REXX_NATIVE_QUALIFICATION=1` requires AMD64 and `REXX_INTEGRATION=1`. It selects a separate assembly source. The normal R5 entry remains unchanged. The diagnostic assembly differs in its conditional, stack-free serial reporting on the terminal nested path.

The guard test reserves the guarded supervisor stack and reads its unmapped page at CPL0. The observer checks the actual landing address, CR2, error code, exact instruction address, interrupted RSP and selectors. The existing guard policy then halts without interpreter cleanup.

The double-fault test makes the #PF IDT gate non-present immediately before the guard read. A #NP during #PF delivery is expected to produce #DF. The guest is disposable and must never resume. The #DF saved RIP is recorded and is architecturally undefined. The #UD test executes UD2. The nested test executes a second UD2 during the first exception's dispatch and checks the terminal owner gate and IST3 landing. No software INT is used to claim hardware exception delivery.

NMI and #MC can be observed only while their one-shot gates are armed. The wait is bounded by PIT ticks and a spin limit. The QAC runner supports QMP NMI injection when available. No machine-check injection mechanism is configured. A serial marker alone does not establish injection provenance or QAC ownership.

## Compatibility and forward port

Remote `main` was inspected at `798ba6aa64aa510e293937c2088c6495864942e4` in a separate bare audit repository. No merge was performed. Remote `integration/rexx-recovery8` was `edde2c1ea1d93361bbd024ddacee8326b0fdb159`. See the [file comparison](evidence/recovery9/mainline-audit.json).

Main has the protected-task and Native ELF contracts, with differing interrupt and task implementations. It lacks the R5 IST entry, guarded REXX stack and IST configuration header. A forward port must reconcile the R5 entry and TSS setup, guarded mappings and ownership, build selection, and the native exception continuation with current main.

Main's task contract includes TerminationRequested and Quiesced states and scheduler selection rules. Its interrupt implementation tracks user-entry stack identity and generation. Its protected-task implementation also contains extended processor state and protected resource syscall paths. Preserve those contracts along with IRQ routing, RSP0, the 0x80 exit gate and selector layout. Reconcile exception recovery with main's task transitions and reaping, then repeat native qualification.

The R5 synchronous normal-stack bound of 68,304 / 1,048,576 bytes is inherited and was not re-audited here. IST qualification concerns separate allocations. It provides no full 1 MiB bound.

## Reproduction

With the pinned Mbed TLS dependency installed and the MinGW/NASM toolchain on PATH, run from the repository root

```powershell
python -B scripts/build-rexx-recovery9.py --prefix recovery9-new
python -B scripts/verify-rexx-recovery9.py --default-pe kernel/build/recovery9-new-default/bin/kernel.pe --native-pe kernel/build/recovery9-new-native/bin/kernel.pe
```

The build requires fresh output directories. The PE linker timestamp can change the PE hash on rebuild. Stage a private media directory with `scripts/stage-rexx-recovery9.py` using an explicit boot ESP template, firmware and the new ELF. Never reuse a writable guest directory across scenarios.

The QAC runner checks availability before requesting acceptance mode. It uses a fresh private copy, one vCPU, bounded waits and QMP cleanup restricted to the verified QAC child. Run each of `pf`, `df`, `ud`, `nested`, `nmi` and `compat` separately after QAC becomes available. Its guest-driving and cleanup paths remain untested on a live guest in this checkpoint. The `mc` scenario explicitly reports NOT_RUN.

```powershell
python -B scripts/run-rexx-recovery9-qac.py --qac <qac-cli.exe> --qemu <qemu-system-x86_64.exe> --media <private-media> --output <new-run-directory> --scenario pf --execute
```

Review serial, QAC ownership and release, child exit, and candidate hashes together. The [QMP reference](https://www.qemu.org/docs/master/interop/qemu-qmp-ref.html) describes the input and NMI commands. Remaining R5 gaps include faulting IRET, NMI blocking, entry and release windows, timer handoff and SMP. The current design supports a single CPU.
