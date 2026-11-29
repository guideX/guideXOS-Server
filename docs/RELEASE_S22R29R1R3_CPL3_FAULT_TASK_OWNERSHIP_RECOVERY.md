# S22R29R1R3 — CPL3 fault ownership and recovery

## Source and preservation

Work began on clean `main` at `e71e66e7a1254ba4e3bc5889d895287ef3d9b24b`. The index and worktree were clean, and the local tracking ref, the GitHub commit read, and a live HTTPS ref read all agreed. The six commits after `ab212fd4` were already on GitHub. The starting commit has an independently verified full-history Git bundle at `E:\CodexArtifacts\S22R29R1R2\backups\guideXOSServer-main-e71e66e7.bundle`, SHA-256 `ac3affeab4db0a618d1bde716485425e9d6d9d64c945b29db0b771e1a437cd0e`. The other registered worktrees were left in place.

The previous S22R29R1 ISO was preserved with SHA-256 `16f99627e0d816d4703498e33fda78c6a45f07087f789b3a783f118bda7184e0`. The accepted `guidexos-user-data.img` has SHA-256 `3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148`. Guest writes use disposable copies. The R1R2 serial, managed QEMU command, QMP and QAC records remain in `E:\CodexArtifacts\S22R29R1R2\guest-run\S22R29R1R2-data-discovery-20261129T0023Z-f26f0a7123834db8be05d04f1d861991\output`. Its disposable image changed four `/NvVars` directory timestamp bytes. That observation does not identify the writer.

## Original failure and task ownership

R1R2 booted the qualified `ide-hd` storage profile and selected `ata1s`, stable serial `GXOS-DATA-V1`. The root RAMDISK, `/Apps`, `/Documents`, and `/AppData` were ready. Tasks `0x522800` through `0x522802` completed the normal vector `0x80` result-42 cycle. The next task entered as `0x522900`, with CR3 `0x000000007CCFE000`. The processor then delivered vector 14, error `0x4`, RIP `0x00007F800000000A`, CS `0x23`, RSP `0x00007F8000003FF0`, SS `0x1B`, and CR2 `0x00007F8000002000`. The fault-time CR3 matched the entry record. The dispatcher printed `task=0` with `unsafe-recovery-rejected`, then the PIT stopped. The QMP shutdown event belonged to host recovery.

The synchronous diagnostic uses one static kernel-owned descriptor and one active pointer. The supervisor assigns a nonzero per-cycle identity before constructing a private address space, whose root, intermediate tables and user code/data/stack frames are allocated with that owner. It transitions the task through `Created → Ready → Running`, sets TSS RSP0, publishes the descriptor pointer, selects the task CR3, and enters via `iretq`. Both the normal exit dispatcher and exception recorder obtain the task from that pointer. The owner can reuse the same physical root after teardown and records the new identity when it allocates that root. Cleanup requires a terminal state and the inactive task address space. The descriptor remains available through teardown, and the next cycle initializes it anew. This lifecycle is single-core and non-preemptive.

The zero in the historical log came from the recorder API's generic rejection return. The old recorder returned zero for any failed eligibility check, even after successfully finding the published task. Its earlier RFLAGS predicate compared the saved processor frame against the exact sanitization value used to enter user mode, `0x2`. AMD64 can set the Resume Flag, bit 16, in the RFLAGS image saved for a fault. The historical hosted fixture supplied `0x2`, so it missed this path. A replay of the original contract with only the sampled flags changed to `0x10002` rejected at the first expected-acceptance assertion. The original guest serial omitted RFLAGS. [AMD64 Architecture Programmer’s Manual, Volume 2, Resume Flag](https://www.amd.com/content/dam/amd/en/documents/processor-tech-docs/programmer-references/24593.pdf)

## Exception entry and correction

Vector 14 is a DPL0 interrupt gate with IST zero. User-to-kernel delivery selects TSS RSP0 and pushes the five 64-bit privilege-transition words and the hardware error code. The #PF stub adds only the vector. The #UD stub adds a zero error word and its vector. The common layout saves all 15 GPRs, so the vector/error/RIP/CS/RFLAGS/RSP/SS offsets are 120/128/136/144/152/160/168. The stub saves the frame pointer in R12, checks the nesting guard, switches to the independent exception-dispatch stack, and supplies RCX, 16-byte call-site alignment, and 32 bytes of Win64 shadow space. Dispatch classifies origin from saved CS and samples CR2 for #PF before task lookup or serial output. The interrupt gate blocks maskable IRQs, and a nested exception takes the fatal path with a dedicated minimal capture. CPL0 exceptions while a protected task is active still halt.

The recovery contract allows only the Resume Flag to differ from the fixed entry RFLAGS and preserves the full processor frame. It reports the first failed check. The recorder validates the active descriptor, state, nonzero identity, address-space identity, CR3, and existing frame owner's page-table root record. Saved CS/SS, RIP/RSP, expected vector and error code, CR2, and the independent kernel continuation are checked before recovery. Invalid contexts still fail closed. An accepted record transitions the task to `Faulted`, clears the active pointer, restores and verifies kernel CR3, and returns the continuation result to assembly. Assembly abandons the exception frame, restores kernel selectors, FS/GS bases and RFLAGS, and resumes on the independent lifecycle stack. The supervisor then validates the terminal record, destroys the inactive address space, compares all frame-accounting fields with the pre-task baseline, and logs the subsequent normal task result. An invalid continuation stops before teardown.

The diagnostic now requires a distinct action for each bounded fault. `Ctrl+Alt+D` requests the first #PF, `Ctrl+Alt+U` requests #UD, `Ctrl+Alt+G` requests #GP, and `Ctrl+Alt+P` requests the repeat #PF. Each stage checks storage and app readiness, runs one fault and one normal task, and returns to the desktop before the next key is eligible. A failed stage blocks later triggers. The QAC launcher permits those keys through its owned QMP connection and exposes read-only `query-block` evidence through `blocks`. The production PacMan execution policy and release markers were preserved.

## Offline verification

- The exception contract passed with `0x10002` and `0x2` and rejects every other single-bit change, zero and mismatched IDs, stale ownership, CR3/state mismatch, CPL0, an unexpected #PF error or CR2, and invalid continuation state.
- The hosted lifecycle fixture links the production task and frame-owner sources with simulated CPU entry. It verified publication before entry, new ownership of a reused CR3, active lookup, rejection of the wrong CR3 and CR2, stale lookup rejection after dispatch, the `Faulted` lifecycle and kernel CR3 restoration, reaping through the lifecycle supervisor, exact frame accounting, three baseline tasks and a result-42 task after every fault. It simulates stack transitions. Guest frames and continuation are qualified separately below.
- The context-switch ABI, CPL3 task and staged diagnostic gate tests, AMD64 memory foundation, Native ELF authorization, RAMDISK mount and integrity checks, FAT mount diagnostics on and off, user-data selection, hosted FAT/VFS persistence, Settings runtime and layout, Navigator document tests and stack contract, and the QAC launcher and persistent-profile tests passed.
- Both freestanding AMD64 builds passed their PE/ELF symbol audits with no imports, relocations, or unexplained required dependencies. GCC stack audit on the diagnostic build modeled 176 B on the TSS entry stack, 1,608 B on the exception dispatch stack, and at most 2,744 B on the lifecycle stack. All guarded paths met the required 4,096 B headroom.

## Diagnostic artifact

**DIAGNOSTIC — NOT PUBLIC RELEASE**

The verified ISO is under `E:\CodexArtifacts\S22R29R1R3\candidate-diagnostic-0b3b63ed0c15\artifacts`. The artifact manifest records source commit `0b3b63ed0c154474f9eb4f5c2af61658facb5bd5` and tree `75a2998c08f2176736538c3b8d4024bd2ee73f83`. Both builds verified Mbed TLS 4.1.0 at `0fe989b6b514192783c469039edd325fd0989806`, TF-PSA-Crypto 1.1.0 at `29160dd877d29658279fd683b2ae57b320ddcf09`, and the three guideXOS patch inputs. The diagnostic adds `CPL3_DIAGNOSTIC=1`, `CPL3_FAULT_RECOVERY_DIAGNOSTIC=1`, `FAT_MOUNT_DIAGNOSTICS=1`, `RAMDISK_STAGE_FINGERPRINTS=1`, and `RAMDISK_INTEGRITY_DIAGNOSTICS=1` to the public-preview security profile. The verified R1 BootInfo v3 loader, RAMDISK and PacMan files were carried forward byte-for-byte. The FAT32 ESP and the UEFI El Torito ISO were independently verified against their expected inventories.

| Component | SHA-256 |
| --- | --- |
| Diagnostic ISO | `73b9967b040695a9db9b0e5408741de8d36a66928eafd44a31b2416832f8ebac` |
| Embedded ESP | `ce26494654fd627ba78c4d38b2d76a20be7a0b3170363cf313f14a5d9eca94b2` |
| Diagnostic kernel ELF | `ac28fb94371b4b455edce4b69875328926bf21d71c9491d76d13d94e38af44cb` |
| Diagnostic kernel PE | `bddf496acfe9437452c71677a843bcc3dd4e6e77e5e21e5f70e484011de58c5e` |
| Default-off kernel ELF | `7209ff36cec353acc45a7c877d8365fae86aaf578f4487bd953df1335a72bc8e` |
| BootInfo v3 loader | `ac55ce9ed59f09ab4489b944fab31176b97691f1702c5da4150655fc1455772d` |
| RAMDISK | `ead5105aa131dee575e0021fac1650a28330df422bd211ca6baccdd267179f05` |
| OVMF firmware | `33090cc07675baa5190d9f1e84bf5176b33bcbfa9bacac522961150cdb6dbb2a` |

## Real guest acceptance

The managed QAC acceptance run was `S22R29R1R3-followup-20261129T1407Z-bbaa0dbe3b0440a78ae6b3d78b7b064c`, using diagnostic source commit `0b3b63ed0c154474f9eb4f5c2af61658facb5bd5`. QAC granted reservation `5def18192ea84063a56170c82cfb6411` to QEMU child PID 21248. No foreign guest was involved. QEMU used the diagnostic ISO read-only and a fresh 128 MiB disposable raw data image with `-device ide-hd,drive=userdata,serial=GXOS-DATA-V1`; QMP `query-block` confirmed the ISO was read-only and the data disk was attached read-write. The guest selected ATA device `ata1s` with that stable serial.

Gate A passed: UEFI/BootInfo v3 booted, the release RAMDISK provided `/` and `/Apps`, and the data volume mounted `/Documents` with `/AppData` mapped. The marker and user-data mount checks passed. VFS lookups for `/`, `/Apps`, `/Documents`, and `/AppData` returned `VFS_OK`. Three baseline CPL3 tasks (IDs `0x522800`–`0x522802`) exited through vector `0x80` with result `0x2A`, cleanup verified, and the task state reaped.

Gate B passed on a processor-generated CPL3 #PF: vector 14, error `0x4`, CR2 `0x00007F8000002000`, task `0x522900`, saved CS `0x23`, SS `0x1B`, RFLAGS `0x10002`, and task CR3 `0x7CCFE000`. The dispatcher reported `ownership=verified` and `continuation=kernel`. Recovery logged the task as faulted, restored kernel CR3 `0x7DD20000`, continued on the kernel lifecycle path, reaped the inactive task, and restored free-frame accounting to baseline. A subsequent CPL3 task `0x522901` returned `0x2A` through vector `0x80` and was safely reaped.

Only after that pass, the individually gated additional classes ran:

- #UD: vector 6, error `0`, task `0x522902`; verified kernel continuation and cleanup, followed by result-42 task `0x522903`.
- #GP: vector 13, error `0x40A`, task `0x522904`; verified kernel continuation and cleanup, followed by result-42 task `0x522905`.
- Repeated #PF: vector 14, error `0x4`, CR2 `0x00007F8000002000`, task `0x522906`; verified kernel continuation and cleanup, followed by result-42 task `0x522907`.

All four stage markers reported `PASS`. Each fault record included a nonzero task identity, the expected exception context, matching task CR3, verified kernel continuation, reaped state, and baseline frame accounting. The task following each fault exited normally with result `0x2A`. The desktop remained responsive to QMP keyboard and pointer input, the Start Menu and Notepad were opened, and PIT heartbeats continued after the fault stages. The serial log shows the guest desktop requested system shutdown (`caller=desktop`, `expected=1`); QMP separately recorded `SHUTDOWN guest=true reason=guest-shutdown`. The runner then used QMP quit after that event. QEMU child PID 21248 exited with code 0, QAC verified release of the reservation, and the final coordinator census showed zero QEMU processes, zero managed sessions, and no queued or blocked reservations.

The QAC workflow's generic `guestResult` is `INCOMPLETE` because it did not observe its separate PacMan gameplay marker. That assessment does not represent a failed CPL3 stage: the serial evidence above contains all dedicated stage and continuation PASS records. No PacMan gameplay test was part of this fault-recovery sequence. `/Documents` and `/AppData` remained mounted and their VFS paths resolved at each readiness check, but this run did not verify a saved file or durable write through either mount.

The accepted source data image was not attached writable. The disposable test copy began with the same SHA-256 as the accepted image (`3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148`) and ended with SHA-256 `0fdd47d6e02b0dc6f1857b78a7d35e19efd6756055bc6486e171ced69437cd23`. The hash change alone does not establish corruption or identify a writer. The prior accepted ISO hash remains `16f99627e0d816d4703498e33fda78c6a45f07087f789b3a783f118bda7184e`; the diagnostic ISO and source artifacts were unchanged by the run.

## Result and remaining scope

**Outcome A — `CPL3_FAULT_RECOVERY_GUEST_ACCEPTED` for the tested classes.** A real #PF, #UD, #GP, and repeated #PF recovered in CPL3 guest execution. Each task was identified and ownership-checked, continued safely on the kernel lifecycle stack, reaped off its active context, and returned frame accounting to baseline. A following normal protected task returned result 42 after every fault. The PIT and desktop remained active through guest-requested shutdown.

The original R1R2 dispatcher printed only the generic `task=0` rejection value and did not log the saved RFLAGS or failed predicate. Therefore the exact raw flags in that historical frame cannot be recovered from its serial evidence. The source audit and controlled replay isolate the exact-RFLAGS check as the defect, and the corrected real guest run observed the processor-saved `RF` bit (`RFLAGS=0x10002`) while passing all other ownership checks. This is the demonstrated cause consistent with the original rejection; the missing historical RFLAGS prevents claiming direct capture of that bit in the original failed frame.

The fault classes exercised above are qualified for this diagnostic build. Other exception vectors, SMP/preemption behavior, and durable post-fault data writes were not qualified by this run. Keep this artifact marked **DIAGNOSTIC — NOT PUBLIC RELEASE** and continue normal release qualification before any promotion. Do not infer filesystem corruption or a specific writer from the disposable image hash change.

The full serial log, QMP transcript and block inventory, QAC execution manifest, process/reservation records, QEMU log, and screenshots are preserved under `E:\CodexArtifacts\S22R29R1R3\guest-run\S22R29R1R3-followup-20261129T1407Z-bbaa0dbe3b0440a78ae6b3d78b7b064c\output`.
