# S22R31 Cancellation and Reaping Implementation

Status: **OFFLINE IMPLEMENTATION, HOSTED REGRESSIONS AND DIAGNOSTIC GUEST TERMINATION PASS**

Implementation candidate source: `dfe5a2a995db701fe5949a6308c1274aac4aa50d`
Base source head: `7df44761eeaf7bbc93662b21a82fb651e63bcf12`
Guest outcome: **NONCOOPERATIVE_CPL3_TERMINATION_GUEST_VERIFIED**, restricted to the opt-in integer-only diagnostic task.

## Code changes

- `kernel/core/include/kernel/amd64_protected_task_contract.h` adds `TerminationRequested` and `Quiesced`, terminal-state predicates, scheduler selection/resumption predicates, and legal state transitions.
- `kernel/core/include/kernel/amd64_task_termination_contract.h` contains production cancellation and reap eligibility predicates with named rejection reasons. Identity and generation must match; duplicate requests and reaps are rejected.
- `kernel/core/protected_task.cpp` adds task generations and a diagnostic-only `TimerTermination` workload. A kernel-owned four-IRQ policy commits cancellation after three successful resume commits. The CPL3 loop only increments an owned private data word and jumps back; it has no syscall, yield, fault or exit path.
- `kernel/arch/amd64/protected_task.asm` adds a diagnostic-only one-way handoff to the saved kernel lifecycle continuation. It restores kernel CR3, selectors and FS/GS bases and does not fabricate an interrupt frame or use `IRETQ`.
- `kernel/Makefile` adds `S22R31_CPL3_TERMINATION_DIAGNOSTIC=1`; it remains off by default and requires the CPL3, fault-recovery and S22R30 timer diagnostic prerequisites.
- `tests/amd64_task_termination_contract_test.cpp` and `scripts/test-amd64-task-termination-contract.ps1` cover lifecycle predicates and inspect the assembly handoff.
- `kernel/core/main.cpp` gates S22R31 startup behind trusted root, `/Apps`, user-data mount, package-discovery and desktop readiness. Three normal result-42 tasks and the finite S22R30 timer task must pass before the non-cooperative loop can start.

The cancellation decision is made in the acknowledged IRQ handler on IST2 after the existing scheduler has demonstrated three successful resume commits. The fourth validated user IRQ0 commits the request and bypasses normal resume. The first three IRQs use the S22R30 independent scheduler stack. The cancellation path clears the active descriptor and switches directly to the saved lifecycle continuation. IST2 and scheduler stacks are kernel storage and remain allocated.

## Lifecycle and interrupt-to-continuation contract

The lifecycle is `Created -> Ready -> Running -> TerminationRequested -> Quiesced -> Reaped`. `Exited` and `Faulted` follow their existing cleanup path. Terminal states cannot be selected or resumed. A cancellation request includes task identity and generation and rejects stale identity, generation reuse, CPL0 origin, invalid interrupt context, mismatched CR3, invalid continuation, unhealthy scheduler state, unowned frames, duplicate requests and invalid IRQ acknowledgment.

The IRQ stub normalizes the frame and preserves the `InterruptContext` (176 bytes). The IDT uses interrupt gates, so maskable interrupts remain disabled while the IRQ handler evaluates cancellation. `irq_dispatch` invokes the task handler only for a user-origin frame and after PIC EOI. The kernel validates the interrupted context, commits `Running -> TerminationRequested`, records progress and generation, sets terminal status, clears the active descriptor and disables the diagnostic scheduler path.

The S22R31-only assembly handoff disables maskable interrupts, loads and verifies the task's recorded kernel CR3, restores kernel data selectors and saved kernel FS/GS base MSRs, loads the saved lifecycle continuation RSP, restores saved kernel RFLAGS, and jumps to the existing continuation RIP. It does not fabricate a return frame and does not return through `IRETQ`. The reaper runs from that lifecycle continuation, outside the interrupt, user and scheduler stacks. A failed kernel-CR3 check halts rather than resuming unknown state.

Before teardown, the continuation verifies kernel CR3, no active task descriptor, terminal generation, lifecycle-stack range, intact IRQ/scheduler canaries, nonzero unchanged private-data progress and unchanged voluntary-exit dispatch count. It commits `Quiesced`, checks ownership for code/data/stack/page-table frames, frees only the task-owned resources, verifies the original frame baseline and preserves shared kernel mappings. It confirms `Reaped` before resetting the descriptor.

The interrupt gate and CLI prevent maskable nesting through the cancellation commit and handoff. Pending maskable IRQs can run only after kernel CR3 and the lifecycle RSP are active. NMI is not masked by CLI; vector 2 uses IST index 0 in this IDT and was not stress-tested. The QAC guest used QEMU `-smp 2`; concurrent scheduling and cross-CPU ownership were not exercised. NMI nesting and SMP ownership need separate qualification.

## Source, dependencies and tools

The candidate source is commit `dfe5a2a995db701fe5949a6308c1274aac4aa50d`, tree `d1e0146701d71caceaf6d223ced81058cf5aa3fe`. S22R30 implementation `1135bbb70510b98478b2e6d88bc0bc652e2c6c22` and accepted documentation head `7df44761eeaf7bbc93662b21a82fb651e63bcf12` remain in its ancestry.

Pinned dependencies: Mbed TLS 4.1.0 at `0fe989b6b514192783c469039edd325fd0989806`; TF-PSA-Crypto 1.1.0 at `29160dd877d29658279fd683b2ae57b320ddcf09`. Toolchain: g++ 15.2.0 MinGW-W64 x86_64-msvcrt-posix-seh, GNU ld 2.46.0.20260210, NASM 2.16.03. Loader is Release-x64 BootInfo v3. ESP uses pyfatfs 1.1.0 / fs 2.4.16; ISO generation uses pycdlib 1.16.0 and an independent raw ISO verifier.

## Freestanding profiles and symbols

Both AMD64 profiles built successfully. Symbol audits pass with no imports or relocations.

| Profile | Enablement | Kernel ELF SHA-256 | Kernel PE SHA-256 | Symbol audit |
| --- | --- | --- | --- | --- |
| Default preview, S22R31 off | `GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE` | `e50a784e76a04f01e676df28bd5cf72bb56096b5dd2921200a063d94abe9d7e6` | `fd04d7c0725102ad442d2cae006b74424a108bf8dfacce1802dd813b47a2ad3c` | 53 UND rows / 22 distinct; no imports or relocations |
| S22R31 diagnostic on | Preview + CPL3 fault recovery + S22R30 preemption + S22R31 termination + RAMDISK/FAT diagnostics | `e346df7825df75debdb303254e6228311c7ea4163d962bb62120b2b46b7fafee` | `27c71896a6d687529290c4c6dd6aaa8586d2124b58406e677cf94e1ebc580736` | 57 UND rows / 22 distinct; no imports or relocations |

The default profile contains no S22R31 enablement. A separate default-off stack-analysis build produced ELF SHA-256 `9629d4304c3a23d769bb816f56dfcebb7ec777b0f10f61ddd83b2a355e312cd5` and PE SHA-256 `4b9c30dcb22984d4e770b58cda32ba98261c0052c18b6b172772947e3cc060b7`, with 52 UND rows / 22 distinct entries and no imports or relocations. It is a stack-analysis artifact, not the ISO kernel.

## Stack and ABI audit

IST2, scheduler, lifecycle-continuation and user-entry stacks retain their 16 KiB contracts. The normalized IRQ frame is 176 bytes. The IRQ stub saves 15 GPRs and reserves Microsoft x64 shadow space. The scheduler bridge saves eight nonvolatile GPRs (64 bytes); its C++ call uses 32 bytes of shadow space and an 8-byte return address. The lifecycle helper also reserves 32 bytes before the C++ call. C++ is built without a red zone and without MMX/SSE/SSE2.

The S22R31 `.su` report contains 163 function records. Focused sizes include `run_one_cycle` 992 bytes, `handle_s22r30_irq0` 176, `irq_dispatch` 128, ownership validation 112, `cleanup_task` 144, `main` 912 and diagnostic readiness 784. Reviewed maskable-path estimates are 751 bytes for the IRQ logging path, 663 bytes for the resource-ownership path and 88 bytes on the scheduler stack. Estimates include the normalized frame, assembly alignment/shadow/return storage and compiler frames, but exclude a nested NMI. The lifecycle stack remains separately bounded. Existing whole-kernel high-stack warnings remain, including 10,272 bytes in display-configuration startup restore, 9,232 bytes in fallback apply, 8,928 bytes in a Navigator path and 8,672 bytes in desktop shortcut loading. Focused S22R31 results are not a whole-kernel stack-safety claim. No new large stack-local buffer was added.

## Hosted regression results

All focused S22R31 hosted checks passed, including the production lifecycle/eligibility contracts, invalid predicates, stale identity and generation, descriptor reuse, duplicate request/reap, CPL0 rejection, state transitions, terminal scheduler exclusion, off-stack preconditions and cleanup failure handling. The assembly audit verifies kernel CR3, segment, FS/GS and saved-continuation restoration and no handoff `IRETQ`.

The AMD64 memory foundation test passed production frame-owner allocation/rollback and cleanup, normal exit, #PF/#UD/#GP recovery, and a subsequent normal protected task. Protected-task, S22R30 timer-preemption, exception-recovery, CPL3 fault-recovery, context-switch ABI and fault-diagnostic gate tests passed. Native ELF security, RAMDISK integrity/mount, FAT diagnostics, VFS, UserDataVolume, FAT persistence, Settings and desktop regression suites passed. Recorded hosted suite counts include FAT persistence 44; Settings runtime 908; presentation core 3,659; native layout 1,037; Settings Center 89; Default Apps 39 plus 9 interaction checks and 100 lifecycle cycles; inventory 21 device and 24 storage checks; S6 42; S7 21 accessibility + 23 developer + 14 navigation/search; Users 11 model + 8 navigation + 13 interaction/layout; Network Settings 45. Hosted fixtures use disposable copies. They do not alone prove guest behavior.

## Diagnostic ISO identity

Path: `E:\CodexArtifacts\S22R31\candidate-diagnostic-dfe5a2a9\artifacts\guideXOS-S22R31-CPL3-TERMINATION-DIAGNOSTIC-NOT-PUBLIC-RELEASE.iso`
Classification: **DIAGNOSTIC — NOT PUBLIC RELEASE**

| Component | Identity |
| --- | --- |
| Source commit/tree | `dfe5a2a995db701fe5949a6308c1274aac4aa50d` / `d1e0146701d71caceaf6d223ced81058cf5aa3fe` |
| BootInfo v3 loader / BootX64 EFI | `ac55ce9ed59f09ab4489b944fab31176b97691f1702c5da4150655fc1455772d` |
| Termination kernel ELF | `e346df7825df75debdb303254e6228311c7ea4163d962bb62120b2b46b7fafee` |
| RAMDISK (67,108,864 bytes) | `ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05` |
| Embedded ESP (90,177,536 bytes) | `2b1ee32395b6edd93c19149fa64f4e7fe1fdf6abffde29ec34c7f90677b85fbc` |
| ISO (90,245,120 bytes) | `09c25c851d4ce88296abf43e236a49564220bf3252de42343f8c49916725d83c` |

The ESP create/verify and ISO create/independent raw verification passed. It is a UEFI El Torito no-emulation image. The accepted S22R30 ISO remains unchanged at `4ac47c8276950ffa36d3cf5d49228e8c100ae9e0aed2c57279371bbd6f2ebf9c`.

## Guest acceptance

Run `S22R31-CPL3-TERMINATION-20261129T125000PST-R2` acquired an exclusive QAC acceptance reservation, booted the exact ISO read-only with network disabled, and attached a fresh disposable `GXOS-DATA-V1` image. The runner verified QEMU was paused and QMP block inventory named the exact ISO and writable disposable data image before resuming. The external deadline was 600 seconds.

Gate A passed: UEFI/BootInfo v3, trusted root and `/Apps`, `GXOS-DATA-V1`, `/Documents`, `/AppData`, PacMan package discovery, three normal result-42 CPL3 tasks and S22R30 timer preemption. The S22R30 workload completed 100,000,000 integer iterations with checksum `0x05F5E100`; PIT and IRQ0 each advanced by six in this run and the result marker reported PASS.

Gate B passed for task `0x00523100`, generation `0x00000005`. The non-cooperative infinite loop had no voluntary exit path. At the fourth validated user IRQ0, after three successful resume commits, the kernel requested termination and forbade resumption. It recorded nonzero counter progress `0x019E147E` unchanged at the lifecycle continuation; IRQ EOI was complete; `IRETQ-to-task=0`; voluntary-exit dispatch count was zero. The continuation used kernel CR3 and reaped task frames off-stack. Reaping reported code/data/stack and page tables freed, frame accounting at baseline, shared kernel mappings retained and no double-reap. No normal-exit marker for `0x00523100` appeared.

Gate C passed when fresh task `0x00523200` entered CPL3, returned `0x2A` through vector `0x80`, and passed CR3/frame checks. The guest emitted `[S22R31] status=PASS`, continued PIT heartbeat and entered the desktop loop. These are guest termination results; they do not rely on host stop.

The guest passed gated #PF, #UD, #GP and repeated #PF recovery, each followed by a normal protected task. PacMan was launched via its ordinary CPL0 application lifecycle, processed Escape, cleaned up its resources and emitted `[PACMAN-SMOKE] result=PASS`. A Settings interaction and successful mouse click were not established.

No known test document was written. After QMP host cleanup, read-only FAT32 inspection confirmed the disposable image was structurally readable and its existing file paths/content hashes matched the accepted source image. The accepted source hash remained `3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148`. Durable post-termination writes are not qualified.

The guest did not request shutdown. At the 600-second external deadline, host QMP `quit` produced `SHUTDOWN guest=false reason=host-qmp-quit`. QAC process exit and reservation release were verified, with zero managed QEMU processes, sessions and queue entries afterward. This was host cleanup, not guest shutdown.

Run 1's marker parser stopped on a PIT heartbeat that split the reaper serial line; the saved log already contains kernel request/acknowledgment/reap and fresh-task markers. Run 2 used a fresh disposable image and a narrow parser correction. The first run was not a guest cancellation failure, and the second run is the acceptance evidence.

Run evidence is retained under `E:\CodexArtifacts\S22R31\candidate-diagnostic-dfe5a2a9\guest-run\S22R31-CPL3-TERMINATION-20261129T125000PST-R2`, including the manifest, execution summary, serial and QMP logs, QAC logs, QMP block inventory, screenshots and disposable data image.

## Remaining limits and S22R32

This result applies only to the opt-in integer-only diagnostic task in the QEMU reference environment (`-smp 2`); concurrent SMP scheduling and ownership were not exercised. It does not authorize arbitrary `KillTask`, arbitrary Native ELF execution or application termination. General x87/MMX/SSE/AVX/XSAVE state, per-task FS/GS policy, SMP-safe ownership, NMI nesting stress, kernel-mediated service calls, and window/application resource contracts remain unimplemented. Settings/mouse input, guest shutdown and durable document write evidence are also pending.

The recommended S22R32 scope is a bounded runnable queue for multiple protected diagnostic-class tasks and actual task-to-task integer context switching with generation-bound ownership and off-stack reaping. Define blocking/wakeup and kernel-mediated service contracts separately. Keep extended processor state, arbitrary Native ELF and general application termination as later milestones.
