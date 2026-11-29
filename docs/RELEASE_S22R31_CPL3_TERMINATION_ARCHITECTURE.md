# S22R31 Cancellation and Reaping Implementation

Status: **OFFLINE IMPLEMENTATION AND HOSTED REGRESSIONS PASS; GUEST ACCEPTANCE PENDING**
Implementation source commit: 6ff44ff2ec4c69e491ae8e784f2f59c400cabed0
Base source head: 7df44761eeaf7bbc93662b21a82fb651e63bcf12

## Code changes

- kernel/core/include/kernel/amd64_protected_task_contract.h adds TerminationRequested and Quiesced, terminal-state predicates, scheduler selection/resumption predicates, and legal state transitions.
- kernel/core/include/kernel/amd64_task_termination_contract.h contains production cancellation and reap eligibility predicates with named rejection reasons. Identity and generation must match exactly; duplicate requests and reaps are rejected.
- kernel/core/protected_task.cpp adds task generations and a diagnostic-only TimerTermination workload. It arms a kernel-owned four-IRQ policy, logs the eligible context, commits terminal state, and moves to off-stack cleanup. The CPL3 loop only increments an owned private data word and jumps back; it cannot voluntarily exit. The result path proves nonzero progress stayed unchanged across the kernel continuation and that the user-exit dispatcher was not called.
- kernel/arch/amd64/protected_task.asm adds the diagnostic-only one-way handoff to the saved kernel lifecycle continuation. It restores kernel CR3, selectors and FS/GS bases and does not fabricate an interrupt frame or use IRETQ.
- kernel/Makefile adds S22R31_CPL3_TERMINATION_DIAGNOSTIC=1; it is off by default and cannot be enabled without the CPL3, fault-recovery and S22R30 timer diagnostic prerequisites.
- tests/amd64_task_termination_contract_test.cpp and scripts/test-amd64-task-termination-contract.ps1 exercise the production contracts and inspect the assembly handoff shape.

The cancellation decision is currently made in the acknowledged IRQ handler on IST2 after the existing scheduler has demonstrated three successful resume commits. On the fourth validated user IRQ0, the kernel commits the request and bypasses the normal resume path. The first three IRQs continue to use the S22R30 independent scheduler stack. Cancellation then switches directly from the IRQ handler to the saved lifecycle continuation; both the IRQ and scheduler stacks remain allocated kernel storage and are checked for intact canaries before reaping.

The teardown additionally checks there is no active task and the current CR3 is not the address space being destroyed. The freestanding-only stack-range assertion recognizes the 16 KiB lifecycle stack; hosted memory-foundation tests execute the same cleanup implementation on a host stack, so that physical stack-range predicate is not applied to hosted builds. All identity, active-task, CR3 and frame-owner checks remain in the production cleanup path.

## Source and dependency provenance

The source commit is 6ff44ff2ec4c69e491ae8e784f2f59c400cabed0 on main, tree a5d31e53cb14d850d973c61ff92e6b75bd4e333a. S22R30 source 1135bbb70510b98478b2e6d88bc0bc652e2c6c22 and docs head 7df44761eeaf7bbc93662b21a82fb651e63bcf12 remain in its ancestry. The pinned Mbed TLS profile is 4.1.0 at 0fe989b6b514192783c469039edd325fd0989806; TF-PSA-Crypto is 1.1.0 at 29160dd877d29658279fd683b2ae57b320ddcf09. Profile verification passed.

Toolchain: MinGW-W64 g++ 15.2.0 (x86_64-msvcrt-posix-seh), GNU ld 2.46.0.20260210, NASM 2.16.03; loader remains Release-x64 BootInfo v3. ESP generation uses pinned pyfatfs 1.1.0 / fs 2.4.16; ISO generation uses pycdlib 1.16.0 and the independent raw ISO verifier.

## Freestanding profiles and symbols

Both AMD64 profiles built successfully from the committed source:

| Profile | Enablement | ELF SHA-256 | PE SHA-256 | Symbol audit |
| --- | --- | --- | --- | --- |
| Default preview, S22R31 off | GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE | e50a784e76a04f01e676df28bd5cf72bb56096b5dd2921200a063d94abe9d7e6 | 1c649d5fa8ec4cb868e98b1524485c2f263643ee8e66cdf9d215ed5f19c34f3e | 53 UND rows / 22 distinct; no imports or relocations |
| S22R31 diagnostic on | Preview profile + CPL3 fault recovery + S22R30 preemption + S22R31 termination + RAMDISK/FAT diagnostics | 78a38ee890e754719b0b18221afa2343a9f3d586871bb63b37233f73fbedd3ff | 98258633663ec6f5fbeceb5041442944e7594111208049b248306a86d246cb54 | 57 UND rows / 22 distinct; no imports or relocations |

Both images pass the AMD64 ELF64 executable and PE dependency checks. The default profile contains no S22R31 enablement. Audit reports and build logs are stored under E:\CodexArtifacts\S22R31.

## Stack and ABI audit

All four assembly stacks remain 16 KiB: IST2 IRQ stack, independent S22R30 scheduler stack, lifecycle continuation stack and user-entry stack. The IRQ context is 176 bytes. The IRQ stub saves 15 GPRs and reserves Microsoft x64 shadow space; the scheduler-stack helper saves eight nonvolatile GPRs (64 bytes) and reserves 32 bytes of shadow space before its C++ call. The lifecycle helper also reserves 32 bytes before calling the diagnostic lifecycle. C++ code is built without a red zone and without MMX/SSE/SSE2.

The S22R31 diagnostic .su report records run_one_cycle at 992 bytes, handle_s22r30_irq0 at 176 bytes, irq_dispatch at 128 bytes, s22r31_task_resources_owned at 112 bytes, cleanup_task at 144 bytes, and the scheduler callback at 48 bytes. The cancellation IRQ stays on IST2 until the handoff. The reviewed logging path estimate is 751 bytes: 176-byte normalized frame + up to 55 bytes of IRQ-stub alignment/shadow/return + 128-byte irq_dispatch frame + 8-byte C++ call return + 176-byte handler frame + 8-byte formatter call return + 128-byte hex formatter frame + 8-byte character call return + 64-byte putc frame. The ownership-check path is 663 bytes by the same accounting. These maskable-path estimates exclude a nested NMI. The three pre-cancellation scheduler entries use the separate scheduler stack: the bridge saves eight nonvolatile GPRs (64 bytes) on IST2, while the scheduler stack uses 32 bytes of shadow space + 8-byte call return + 48-byte callback frame = 88 bytes. The saved lifecycle continuation runs on its separate 16 KiB stack; the compiler reports the main lifecycle frame below 1 KiB. IRQ gates suppress maskable nesting until the transition restores kernel RFLAGS; NMI uses IST index 0 and was not stress-tested. The diagnostic state is single-CPU only.

The separate default-off stack-analysis build used the same source profile with compiler stack/callgraph flags and produced ELF SHA-256 9629d4304c3a23d769bb816f56dfcebb7ec777b0f10f61ddd83b2a355e312cd5 and PE SHA-256 4b9c30dcb22984d4e770b58cda32ba98261c0052c18b6b172772947e3cc060b7; its audit passed with 52 UND rows / 22 distinct entries and no imports or relocations. It is a separate analysis artifact, not the diagnostic ISO kernel. The .su reports contain 163 function records in each profile. Whole-kernel high-stack warnings remain, including 10,272 bytes in display-configuration startup restore, 9,232 bytes in fallback apply, 8,928 bytes in a Navigator path, and 8,672 bytes in desktop shortcut loading, all outside the S22R31 cancellation call graph. Passing these focused paths is not a whole-kernel stack-safety claim. No new large stack-local buffer was added.

## Hosted results

Focused termination contract: PASS. The test covers valid cancellation, invalid eligibility predicates, identity/generation mismatch, descriptor reuse, duplicate request, CPL0 rejection, invalid context/CR3/continuation/scheduler/reaper ownership/acknowledgement, state transitions, terminal scheduler exclusion, off-stack reap preconditions and duplicate reap. The assembly source audit confirms kernel CR3/segment/FS/GS restoration, saved continuation use and no handoff IRETQ.

Other hosted regressions passed:

- AMD64 memory foundation and real production cleanup paths, including frame ownership/rollback and CPL3 #PF/#UD/#GP recovery followed by normal tasks.
- Protected-task, S22R30 timer-preemption, exception-recovery, CPL3 fault-recovery and context-switch ABI contracts.
- Native ELF security policy, RAMDISK integrity/mount, FAT mount diagnostics, VFS mount-table and hosted-read tests, UserDataVolume policy and FAT persistence.
- FAT persistence: 44 checks; Settings native runtime: 908; presentation core: 3,659; native layout: 1,037; Settings Center: 89; Default Apps model: 39 plus 9 interaction checks and 100 lifecycle cycles; inventory: 21 device and 24 storage checks; S6: 42; S7: 21 accessibility + 23 developer + 14 navigation/search; Users: 11 model + 8 navigation + 13 interaction/layout; Network Settings: 45.

Hosted fixtures use copies outside the accepted source image. The accepted source image remains E:\CodexArtifacts\S22R22\persistent-data\guidexos-user-data.img, SHA-256 3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148. Hosted checks do not establish QEMU guest behavior.

## Diagnostic artifact

The separately identified candidate is:

E:\CodexArtifacts\S22R31\candidate-diagnostic-6ff44ff2\artifacts\guideXOS-S22R31-CPL3-TERMINATION-DIAGNOSTIC-NOT-PUBLIC-RELEASE.iso

Identity:

- Kernel ELF: 78a38ee890e754719b0b18221afa2343a9f3d586871bb63b37233f73fbedd3ff
- Loader: ac55ce9ed59f09ab4489b944fab31176b97691f1702c5da4150655fc1455772d
- RAMDISK: ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05
- Embedded ESP, 90,177,536 bytes: acf7d587a33c45410b6516ce516f16a3572e81dbda34460b2220d32de8a518bc
- ISO, 90,245,120 bytes: 321660b3c96fd1e476d7676af8b2669fba068cc78448481baa85b0c1ab9a5ec3

The ESP was built from a new copy of the S22R30 candidate ESP; the S22R30 ISO and its embedded ESP were not modified. Both ESP create/verify and ISO create/independent raw verification passed. The candidate and README are labeled DIAGNOSTIC — NOT PUBLIC RELEASE.

## Guest and QAC gate

At the latest read-only QAC preflight, coordinator guideXOS QAC 2.0.0 was online with one managed QEMU, one running acceptance reservation (a0923d437e114c5b9faa13f142aa4b3c) held by another owner, one queued acceptance request (01e57a4b03264d35ab86570b454fd6e1), zero blocked requests, and zero foreign QEMU processes. An earlier snapshot showed the previous active reservation 8123c8b07e474b859352460b8c022d0a with an empty queue. S22R31 did not request a reservation or queue entry, launch QEMU, stop another owner's session, or use host stop as task evidence. The non-cooperative guest workload has not been run. A final read-only census still showed one other managed acceptance reservation (e33a66c5932d4beb855f5f2ff8021c75, child QEMU PID 16252), zero queued/blocked requests, and zero foreign QEMU processes.

Guest Gates A–D remain pending: baseline, controlled termination, post-termination fresh CPL3 task, and fault/desktop/application/shutdown/data checks. No S22R31 serial cancellation evidence, frame-baseline evidence, desktop responsiveness, guest-requested shutdown, or durable post-termination write is claimed. The accepted data image was not attached writable. QAC state must be checked again before any future guest attempt.
## Repository synchronization

A live GitHub comparison of main against expected baseline 7df44761eeaf7bbc93662b21a82fb651e63bcf12 reported identical ancestry before push. Local main contains the S22R31 implementation and documentation commits above that baseline and is a strict fast-forward candidate.

The ordinary SSH push was attempted without force and failed with "Permission denied (publickey)". The ordinary HTTPS push was also attempted without force and failed because Git could not obtain a password from an interactive user. Remote main was not changed. Local commits are preserved; no force push, rebase, reset, or cleanup was performed. The worktree is clean. The remote must be rechecked and the same local commit chain pushed through an authorized Git transport when credentials are available.
