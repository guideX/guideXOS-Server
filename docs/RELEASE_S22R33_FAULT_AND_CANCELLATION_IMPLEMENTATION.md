# S22R33 Fault and Cancellation Implementation

**Classification: DIAGNOSTIC — NOT A PUBLIC RELEASE**

## Build gate

`kernel/Makefile` adds `S22R33_ISOLATION_DIAGNOSTIC`, default `0`. Setting it to `1` requires `S22R32_MULTITASK_DIAGNOSTIC=1` and defines the S22R33 C++ and assembly gates. The public-preview profile remains enabled for the opt-in diagnostic build. The default-off image was separately built and audited.

## Stable lifecycle continuation

The previous lifecycle used one kernel continuation to return from protected-task execution. S22R33 keeps that model and makes the continuation reusable: assembly saves the caller return address, `RSP`, `RFLAGS`, and Microsoft x64 nonvolatile registers in stable BSS fields. Re-entry restores the saved registers and stack base before returning to the C++ caller. This prevents off-stack cleanup code from reusing the saved caller frame and avoids returning through an abandoned user interrupt frame.

The diagnostic cleanup helper switches to a dedicated, 16 KiB aligned kernel stack with interrupts disabled. Cleanup executes with kernel CR3 active. It validates that the stack is active and within bounds, the terminal task is no longer active or queued, the task's saved context is retired, the task generation and owned frames match, and the surviving task has a valid context and owned resources. The page tables and private frames are released only after those predicates pass. S22R32's empty-queue cleanup behavior remains available for ordinary completion; S22R33 adds a narrower terminal-task selective path.

## Fault isolation

The fault scenario creates independent tasks A and B with generation-bound handles and different CR3 roots. B is selected first and makes measurable progress. A then causes a real CPL3 page fault. The diagnostic accepts only the expected page-fault vector, user-mode error code, guarded address, task identity/generation, task state, and private address-space ownership. The exception frame is validated using the established narrow Resume Flag allowance. A alone becomes faulted and quiesced and is removed from the runnable queue.

On the cleanup stack and kernel CR3, A's private code, data, stack, and page-table frames are reclaimed. B's slot, saved registers/RIP/RSP, generation, CR3, and owned frames are checked before the scheduler resumes it. The proof compares B's progress at A retirement with B's later progress and checks the final checksum; it does not synthesize progress or restart B. B then completes and is reaped. Frame accounting returns to its starting baseline, and a normal result-42 task runs after the scenario.

Only #PF was injected in a guest. #UD and #GP remain unqualified for this multi-task selective-retirement path.

## Kernel-owned cancellation isolation

The cancellation scenario is independent of fault injection. A runs a non-cooperative CPL3 workload and cannot voluntarily return. B owns a separate bounded sum and task context. After the configured two eligible IRQ0 deliveries, kernel policy marks A for cancellation, completes EOI handling, prohibits IRETQ to A, removes A from selection, and hands control to the kernel lifecycle continuation.

The same selective cleanup predicates run on the isolated kernel stack after switching to kernel CR3. A is reaped once; B's saved context and frames remain owned and are revalidated before resumption. The scenario checks that A did not dispatch its exit path, B's saved and final progress differ, and B's checksum matches the expected result. It then reaps B, checks frame accounting against baseline, and runs another normal result-42 task.

This is a fixed diagnostic cancellation policy. User code cannot request cancellation of arbitrary tasks, and this result does not establish general-purpose process termination.

## Queue, task, and memory checks

The scheduler contract models selective removal and retirement rejection reasons for nonterminal state, queue membership, stale generation, duplicate reaping, inactive lifecycle stack, active-task references, wrong CR3, invalid survivor state/context, and missing frame ownership. Saved-context ownership and queue membership remain tied to the same identity and generation. The implementation validates CR3 and task ownership on task-specific state rather than relying on the unrelated single-task descriptor.

Hosted tests cover the contract decisions and source-level assembly invariants; they are not hardware exception evidence. The guest serial evidence is the hardware-level qualification for the fixed diagnostic scenarios.

## Hosted and freestanding checks

The targeted hosted regressions passed on 2026-12-02:

| Check | Result |
| --- | --- |
| `amd64_exception_recovery_contract_test` | PASS |
| `amd64_multitask_scheduler_contract_test` | PASS |
| `amd64_task_termination_contract_test` | PASS |
| `amd64_protected_task_contract_test` | PASS |
| `amd64_timer_preemption_contract_test` | PASS |
| `amd64_s22r33_continuation_assembly_test.py` | PASS |
| `scripts/test-amd64-task-termination-contract.ps1` source and handoff audit | PASS |
| `scripts/run-s22r33-qac-guest.py` Python syntax check | PASS |
| `git diff --check` | PASS |

Both default-off and S22R33 opt-in AMD64 builds completed. The diagnostic ELF was 2,981,456 bytes with SHA-256 `7867caffd85df75d2858af72f3a17bf6a91661d54793e05a233621cb639effe7`; the default-off ELF was 2,850,152 bytes with SHA-256 `696081c993a3c9c26004a2e4b5c0c8c20059644ae3ce09ac914fbe8e59adeec5`. The diagnostic build defines `GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE` and enables the S22R27–S22R33 diagnostic prerequisites plus FAT mount and RAMDISK integrity diagnostics.

The symbol audit inspected 167 input objects. The final ELF is AMD64 ELF64 EXEC with no relocation entries, dynamic symbol table, dynamic segment, or PE imports. The default-off S22R33 symbol gate passed. The 57 undefined ELF `.symtab` rows (22 distinct names) were classified as link-resolved, weak ABI bookkeeping, or non-loadable linker-table entries in the audit report. These findings apply to this image and toolchain only.

Toolchain recorded in `D:\CodexArtifacts\S22R33\candidate-diagnostic-s22r33-20261201\ESP\build-identity.txt`: MinGW-W64 x86_64 `g++` 15.2.0, GNU ld 2.46.0.20260210, NASM 2.16.03. The UEFI loader SHA-256 is `ac55ce9ed59f09ab4489b944fab31176b97691f1702c5da4150655fc1455772d`; RAMDISK SHA-256 is `ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05`.

## Stack usage audit

The affected C++ translation units were compiled separately with the diagnostic defines, release freestanding flags, and GCC `-fstack-usage`. Reports are under `D:\CodexArtifacts\S22R33\candidate-diagnostic-s22r33-20261201\build-evidence\stack-audit`. Selected frame sizes are:

| Function or frame | Bytes |
| --- | ---: |
| `run_one_cycle` | 992 |
| `run_diagnostic_cycles` | 384 |
| `run_s22r33_isolation_diagnostic` | 544 |
| `s22r33_reap_faulted_task_and_resume_survivor` | 416 |
| `reap_s22r32_task` | 816 |
| `s22r33_resume_survivor` | 144 |
| `gxos_amd64_record_user_fault` | 384 |
| `handle_s22r30_irq0` | 192 |
| `destroy_task_address_space` | 8 |
| `release_private_tables` | 112 |
| `walk_private_tree` | 208 per recursive frame |

The CPL3 exception-entry frame uses 15 saved general registers (120 bytes), normalized vector/error words (16 bytes), and the CPL3 processor frame (40 bytes): 176 bytes total before C++ dispatch. The task entry path saves eight nonvolatile registers and a return address (72 bytes). The cleanup helper changes to a dedicated 16 KiB stack and reserves the Microsoft x64 32-byte shadow area plus the 8-byte call return address (40 bytes); its stack top is aligned before the call. These assembly costs are separate from the compiler `.su` frame sizes.

The records identify the affected frames and known cleanup descent, including the private page-table walk. They are not a complete worst-case call-chain proof: platform callbacks, every recursive branch, and asynchronous nesting have not been exhaustively bounded. The established whole-kernel high-stack findings remain open, including the previously recorded 10,272-byte display-configuration startup-restore frame, 9,232-byte fallback apply frame, 8,928-byte Navigator path, and 8,672-byte desktop-shortcut path. S22R33 does not claim whole-kernel stack safety.

The S22R33-enabled targeted task translation-unit stack compile emitted no compiler warnings. The default-off build records the expected unused-function warning for diagnostic-only `run_diagnostic_cycles`. Additional hosted subsystem builds emitted warnings in unchanged `fs_fat.cpp`, `fs_ext4.cpp`, and `desktop_config.h`; these checks passed and the S22R33 patch does not modify those files.

## Limitations

The hosted contract tests do not replace guest execution. The task class remains fixed-capacity and integer-only. There is no arbitrary ELF loader qualification, full floating-point/vector-state save, SMP scheduler, global kernel preemption, whole-program stack bound, #UD/#GP guest injection, or race stress for simultaneous fault and cancellation. The diagnostic gate must remain off for public-preview production behavior.
