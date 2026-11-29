# S22R31 Non-Cooperative Termination Guest Qualification

Outcome: **NONCOOPERATIVE_CPL3_TERMINATION_GUEST_VERIFIED**

The opt-in, integer-only diagnostic task was forcibly stopped by kernel policy after timer preemption. It did not return, fault or request exit. The kernel abandoned its IRQ context, entered the saved kernel lifecycle continuation, restored kernel CR3, reaped the task off-stack, returned frame accounting to baseline, ran a fresh CPL3 result-42 task, and continued the desktop. This result does not establish general-purpose application termination or full extended CPU-state support.

Guest-requested shutdown and durable post-termination writes were **not qualified**. The desktop Settings interaction and a successful mouse click were also not qualified.

## 1. Source and Git provenance

- Candidate source branch: `main`
- Candidate source commit: `dfe5a2a995db701fe5949a6308c1274aac4aa50d`
- Candidate source tree: `d1e0146701d71caceaf6d223ced81058cf5aa3fe`
- Accepted S22R30 documentation base: `7df44761eeaf7bbc93662b21a82fb651e63bcf12`
- S22R30 implementation: `1135bbb70510b98478b2e6d88bc0bc652e2c6c22`
- Accepted S22R30 diagnostic ISO SHA-256: `4ac47c8276950ffa36d3cf5d49228e8c100ae9e0aed2c57279371bbd6f2ebf9c` (unchanged)

The candidate includes the Gate A ordering correction. It verifies root, `/Apps`, disposable user-data mounts, package discovery and desktop readiness before starting any CPL3 cycles. Three normal result-42 tasks and S22R30 timer-preemption must pass before the S22R31 loop is reachable.

## 2. Candidate artifact and build identity

Candidate ISO:

`E:\CodexArtifacts\S22R31\candidate-diagnostic-dfe5a2a9\artifacts\guideXOS-S22R31-CPL3-TERMINATION-DIAGNOSTIC-NOT-PUBLIC-RELEASE.iso`

Classification: **DIAGNOSTIC — NOT PUBLIC RELEASE**

| Component | Size / identity |
| --- | --- |
| Source | `dfe5a2a995db701fe5949a6308c1274aac4aa50d` |
| Pinned Mbed TLS | 4.1.0 @ `0fe989b6b514192783c469039edd325fd0989806` |
| Pinned TF-PSA-Crypto | 1.1.0 @ `29160dd877d29658279fd683b2ae57b320ddcf09` |
| Compiler / linker / assembler | g++ 15.2.0 / GNU ld 2.46.0.20260210 / NASM 2.16.03 |
| Loader, AMD64 UEFI BootInfo v3 | SHA-256 `ac55ce9ed59f09ab4489b944fab31176b97691f1702c5da4150655fc1455772d` |
| Default-off kernel ELF | SHA-256 `e50a784e76a04f01e676df28bd5cf72bb56096b5dd2921200a063d94abe9d7e6` |
| Opt-in termination kernel ELF | SHA-256 `e346df7825df75debdb303254e6228311c7ea4163d962bb62120b2b46b7fafee` |
| RAMDISK | 67,108,864 bytes; SHA-256 `ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05` |
| Embedded ESP | 90,177,536 bytes; SHA-256 `2b1ee32395b6edd93c19149fa64f4e7fe1fdf6abffde29ec34c7f90677b85fbc` |
| ISO | 90,245,120 bytes; SHA-256 `09c25c851d4ce88296abf43e236a49564220bf3252de42343f8c49916725d83c` |

Both default-off and S22R31 freestanding symbol audits passed without imports or relocations. ESP creation/verification and ISO raw verification passed; the ISO is UEFI El Torito, no-emulation. The accepted S22R30 ISO and its embedded ESP remain unchanged.

## 3. S22R30 preemption behavior retained

The S22R30 workload remains a separate finite, non-yielding integer task. In Run 2, 100,000,000 iterations completed with checksum `0x05F5E100`. PIT and IRQ0 each advanced by six, and the guest emitted `[S22R30-WORKLOAD-RESULT] ... status=PASS`. Four scheduler entries/resume commits preceded S22R31 termination. The S22R30 path keeps its IST2 IRQ stack, independent scheduler stack, full diagnostic GPR preservation and valid interrupt-frame `IRETQ` resumption.

## 4. Cancellation lifecycle and kernel policy

The protected-task lifecycle is `Created -> Ready -> Running -> TerminationRequested -> Quiesced -> Reaped`; existing normal `Exited` and recoverable `Faulted` paths remain. Terminal tasks are excluded from selection and resumption. A request binds task identity and generation, requires the active descriptor and owned address-space root to match, validates a CPL3 IRQ0 context on IST2, confirms the continuation and reaper ownership, and rejects duplicate/stale/corrupt conditions by named predicate.

The request is kernel-owned. It is armed only for the S22R31 diagnostic class and is committed on the fourth validated CPL3 user IRQ0 after the three earlier scheduler resume commits. The user loop cannot issue a privileged cancellation request and has no syscall, yield, flag check, fault or normal exit path.

## 5. Interrupt-to-continuation behavior

The IRQ path captures the normalized interrupted context and validates task identity, generation and CR3 ownership. PIC IRQ0 EOI is complete before the request commits. On cancellation, the kernel changes task state, records the request and progress, marks resumption forbidden, clears the active-task pointer and does not return through the interrupted frame.

The assembly transition restores kernel CR3, kernel selectors and kernel FS/GS bases, loads the saved kernel lifecycle RSP/RIP, restores the saved kernel RFLAGS and jumps to the existing continuation. It fabricates no interrupt frame and performs no `IRETQ` to the task. The lifecycle continuation resumes after the original user-entry call, validates kernel CR3 and stack ownership, and only then reaps.

## 6. CPU-state policy and limitations

The verified diagnostic is integer-only. The IRQ contract preserves 15 GPRs plus RIP, RSP, RFLAGS, CS and SS. The task uses sanitized RFLAGS and zero user FS/GS bases; the kernel transition restores kernel FS/GS bases. Kernel and diagnostic builds disable MMX/SSE/SSE2 generation. No per-task x87/MMX/SSE/AVX/XSAVE state policy or general CPUID/XCR0 contract exists. S22R31 therefore does not authorize arbitrary application preemption or arbitrary Native ELF execution. Define aligned XSAVE storage, supported XCR0 state, save/restore rules and per-task FS/GS ownership before broadening that scope.

## 7. Stacks, CR3 and off-stack reaping

IST2, scheduler, lifecycle continuation and user-entry stacks retain 16 KiB contracts. The handoff abandons the active IRQ/IST frames and does not reclaim the IRQ or scheduler stack. The lifecycle continuation is verified active before cleanup. Kernel CR3 is restored before the task root and page tables are destroyed. Shared kernel mappings remain intact.

The `.su` report contains 163 function records. Key frames include the lifecycle `run_one_cycle` at 992 bytes, IRQ handler at 176, `irq_dispatch` at 128, ownership validation at 112, `cleanup_task` at 144 and S31 readiness at 784. Assembly shadow-space and return-address costs are included in the focused 751-byte IRQ/logging and 663-byte ownership-path estimates. The guest used QEMU `-smp 2`; nested NMI and concurrent SMP behavior were not stress-tested. Whole-kernel high-stack warnings remain, including 10,272 bytes in display-configuration startup restore; no whole-kernel stack-safety claim is made.

## 8. Hosted regression results

The focused termination contract passed valid/invalid requests, state transitions, duplicate cancellation/reap, stale IDs and generations, reused descriptors, terminal scheduler exclusion, context ownership, continuation selection, CR3 checks, off-stack reaping, cleanup failures and repeated lifecycle fixtures. The assembly audit confirms restored kernel state and no fabricated interrupt return.

The AMD64 memory-foundation path passed production frame ownership/rollback, normal exit, #PF/#UD/#GP recovery and subsequent normal task execution. Protected-task, timer-preemption, exception-recovery, context-switch ABI and CPL3 fault-gate tests passed. Native ELF security, RAMDISK/FAT/VFS/UserDataVolume, persistence, Settings and desktop model/runtime regressions passed. Hosted evidence does not substitute for the following guest results.

## 9. Guest run and QAC ownership

Run ID: `S22R31-CPL3-TERMINATION-20261129T125000PST-R2`
QAC: guideXOS QAC 2.0.0, acceptance reservation `0dfa31039ead4e9f81f5b0d0049a1d8e`
QEMU: 11.0.0 (`v11.0.0-12122-ga4bb4b10c9`), UEFI firmware SHA-256 `33090cc07675baa5190d9f1e84bf5176b33bcbfa9bacac522961150cdb6dbb2a`

Immediately before admission, QAC status/list/queue showed an online coordinator, zero managed sessions, zero QEMU processes, zero foreign processes, zero reservations and an empty queue. The candidate ISO was read-only, network was disabled, and a fresh disposable user-data copy was attached as `ide-hd` with stable serial `GXOS-DATA-V1`. QEMU started paused; QMP `query-status` and `query-block` verified the paused guest and exact ISO/data paths before `cont`. An acceptance request queued behind this reservation while Run 2 was active; it was not modified. The run then closed and released its own reservation. Final read-only QAC status showed zero managed sessions, reservations, queue entries and QEMU processes.

## 10. Gate A — baseline

Passed. Serial evidence confirms UEFI BootInfo v3; read-only root FAT32; `/Apps` resolved to the root; `GXOS-DATA-V1` discovered at `ide-hd`; `/Documents` and `/AppData` FAT32 mounts; the expected volume marker; PacMan manifest/executable discovery; desktop initialization; three non-faulting result-42 CPL3 cycles; CR3/frame baseline; and the finite S22R30 timer-preemption workload. The corrected startup gate prevented diagnostic entry until these checks succeeded.

## 11. Gate B — controlled timer cancellation

Passed. Serial evidence records:

- `[S22R31-WORKLOAD] ... mode=non-cooperative infinite=1 exit-path=none` for task `0x00523100`, generation `0x00000005`.
- Cancellation source `kernel-irq0-budget`, the fourth eligible user IRQ0, three prior resume commits, `eligibility=PASS`, `decision=TERMINATE`, `resume=forbidden`, `eoi=complete`.
- A nonzero private counter at request and the same value at continuation: `0x00000000019E147E`.
- `[S22R31-CANCEL] acknowledged ... state=Quiesced ... kernel-CR3=restored ... IRQ0-EOI=complete IRETQ-to-task=0 user-exit-dispatches=0`.
- `[S22R31-REAP] result=PASS ... state=Reaped active-task=0 active-CR3=kernel ... code-data-stack=freed page-tables=freed ... frames=baseline shared-kernel-mappings=retained double-reap=0`.
- No normal exit marker for task `0x00523100`.

This proves that the task did not reach its normal exit path and was prevented from resuming. The QAC/QEMU host action occurs after this serial evidence and is not counted as cancellation.

## 12. Gate C — fresh task and continued operation

Passed. Fresh task `0x00523200` entered CPL3, returned result `0x2A` via vector `0x80`, and completed normal cleanup. `[S22R31] status=PASS` recorded the reaped task, fresh result 42, restored CR3 and frame baseline. The kernel continued PIT heartbeat and entered the desktop main loop.

## 13. Gate D — faults, desktop and application

Four gated fault stages passed in order: CPL3 #PF, #UD, #GP and repeated #PF. Each recovery reported a reaped faulting task and a subsequent normal CPL3 task. Root, `/Apps`, `/Documents`, `/AppData` and PacMan discovery remained ready before each stage.

Desktop screenshots show the post-termination desktop and later the existing PacMan window. QMP keyboard events were accepted by the guest: Ctrl+Alt+D/U/G/P reached the fault gate, F12 launched the existing PacMan CPL0 path, Escape was processed by the app and `[PACMAN-SMOKE] result=PASS` recorded clean resource cleanup and presented-frame/input evidence. The Start menu was also opened through a keyboard event. These results support kernel and desktop operation after termination.

The HMP mouse interaction did not yield a confirmed click. Settings was not opened. The desktop Settings and mouse portions of Gate D remain pending; no QMP acknowledgment is being treated as proof of desktop input.

## 14. Data, shutdown and cleanup

The accepted user-data source image remained unchanged at SHA-256 `3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148`. The disposable image began with the same hash and ended at `583d1533a98c83a2b3c68475b73c69d78c8d659847efcf5d6883198aa50eb881`. After QEMU exited, a read-only FAT32 inspection verified the boot sector/BPB, FAT chain termination, volume label `GXOSDATA`, `GXOSDAT.ID`, `/APPDATA` and pre-existing file content hashes. The paths and file content hashes match the accepted source image. No known test document was created, so no durable post-termination write is claimed.

The guest did not request shutdown. It remained in the desktop path until the 600-second external deadline. The runner issued QMP `quit`; QMP recorded `SHUTDOWN guest=false reason=host-qmp-quit`. QAC then reported QEMU child exit code 0 and released reservation `0dfa31039ead4e9f81f5b0d0049a1d8e`. This is host cleanup, not normal guest shutdown. Since mouse input could not reliably activate the Start menu's Shutdown control, the shutdown request was not sent through guideXOS.

## 15. Preserved first-run evidence

Run 1, `S22R31-CPL3-TERMINATION-20261129T123232PST`, reached Gate A, cancellation, acknowledgement, reaping and emitted the fresh-task/overall S22R31 pass markers. A PIT heartbeat interrupted the reaper's multi-call serial message, and the first host parser treated the split text as missing frame-baseline evidence. It then issued QMP host cleanup before recording Gate C. The preserved serial log shows no kernel rejection, continuation failure or guest reset. Run 2 corrected the parser and used a new disposable data copy. No guest cancellation failure was repeated.

## 16. Outcome and limits

S22R31 meets **Outcome A — `NONCOOPERATIVE_CPL3_TERMINATION_GUEST_VERIFIED`** for the narrow diagnostic execution class: real CPL3 execution, hardware timer IRQ0, independent kernel decision, no task resumption, safe lifecycle continuation, off-stack reaping, frame baseline, a fresh CPL3 result-42 task and continued desktop/kernel operation.

This does not establish arbitrary `KillTask`, general Native ELF execution, CPL3 PacMan, full x87/SSE/AVX context handling, SMP safety or NMI stress behavior. Guest-requested shutdown, a known durable document write, Settings interaction and successful mouse input were not qualified. No production signing, publication, release promotion or risk acceptance is authorized by this phase.

Recommended S22R32 work is a bounded runnable queue and real task-to-task integer context switching for multiple protected diagnostic tasks, retaining generation-bound identity and off-stack reaping. Treat blocking/wakeup, full extended processor state, per-task FS/GS, kernel-mediated services, application resource handles and arbitrary Native ELF termination as separate milestones.

## 17. Evidence index

Run output: `E:\CodexArtifacts\S22R31\candidate-diagnostic-dfe5a2a9\guest-run\S22R31-CPL3-TERMINATION-20261129T125000PST-R2`

Key files: `manifest-preflight.json`, `execution-summary.json`, `execution-summary-operator-review.json`, `output/serial.log`, `output/qmp-transcript.jsonl`, `output/qmp-query-block.json`, `output/qac-run.stdout.log`, `output/qac-run.stderr.log`, QAC final status/list/queue records, disposable data image, and screenshots under `output/screenshots/`.
