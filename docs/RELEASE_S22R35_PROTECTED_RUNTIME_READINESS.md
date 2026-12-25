# S22R35 Protected Runtime Readiness

## Decision

**Protected-task processor-state foundation: qualified for the tested one-vCPU QEMU profiles.**
**General protected Native ELF runtime: not ready for enablement.**
**Public Preview: diagnostics remain default-off.**

S22R35 closes the legacy FXSAVE processor compatibility gap and independently verifies the guest Settings/mouse, known-content persistence, and shutdown gates. It does not complete the ownership, syscall, service, device, and whole-system lifecycle contracts needed to admit arbitrary Native ELF applications into general CPL3 execution.

## Evidence gates

| Gate | Result | Evidence boundary |
| --- | --- | --- |
| A — XSAVE/AVX regression | PASS | Fresh XSAVE-capable WHPX guest plus accepted S22R34 baseline |
| B — FXSAVE-only CPU profile | PASS | Guest CPUID/control registers confirmed FXSAVE, no XSAVE/AVX |
| C — FXSAVE fault/cancel isolation | PASS | Real page fault and IRQ0 cancellation; survivor state and frame baseline |
| D — mouse and Settings | PASS | QEMU guest pointer/button, Settings launch and close |
| E — known-content persistence | PASS | Guest write/readback plus offline FAT32 hash on disposable image |
| F — guest shutdown | PASS | UI confirmation, guest serial intent, QMP guest shutdown event and stopped status |
| General Native ELF CPL3 | NOT QUALIFIED | Security policy tests pass; complete application resource ownership and lifecycle remain unproven |
| Physical input and shutdown hardware | NOT QUALIFIED | QEMU does not qualify physical xHCI, ACPI tables, firmware, or platform wiring |

## Current release and authorization boundary

The public-preview profile continues to use -DGXOS_PUBLIC_PREVIEW_SECURITY_PROFILE only. Its candidate ISO is D:\CodexArtifacts\S22R35\artifacts\guideXOS-S22R35-PUBLIC-PREVIEW-DEFAULT-OFF-CANDIDATE-NOT-PUBLIC-RELEASE.iso, SHA-256 2d3693d96a40c49a4a140f54353512519571f042777f12beaf90e171253b72be, build ID 6235a001-0000-4000-8000-000000000006.

The separately built diagnostic ISO is a candidate for managed QAC qualification, not a public release: D:\CodexArtifacts\S22R35\artifacts\guideXOS-S22R35-FXSAVE-LIFECYCLE-DIAGNOSTIC-QAC-CANDIDATE-NOT-PUBLIC-RELEASE.iso, SHA-256 8ff7ee1a0589d273e32be360beccc13729964821210bde91b976f1067976d33a, build ID 6235a001-0000-4000-8000-000000000009. It contains S22R35 lifecycle and resume traces, PS/2 click tracing, and stack-usage instrumentation. The kernel symbol audit passed. Both manifests and toolchain/build identities are in D:\CodexArtifacts\S22R35\artifacts\.

Hosted Native ELF security policy checks passed with zero failures (27 checks). This establishes the tested policy rules; it does not establish that an arbitrary app can safely own every resource across fault, cancellation, exit, or shutdown. The Public Preview PacMan-only authorization and trusted /Apps package policy remain intact.

## Requirements before general protected applications

A future readiness gate should provide and test a generation-bound ownership ledger that covers, at minimum:

1. Address-space roots, user mappings, executable and data frames, stacks, guard regions, and page-table teardown.
2. FXSAVE/XSAVE state, FS/GS bases, task identity, scheduler membership, and task-owned RSP0 stacks.
3. Handles, VFS streams, file transactions, IPC endpoints, timers, device leases, and service registrations.
4. Syscall argument validation, user/kernel copy boundaries, permissions, capability checks, and bounded blocking behavior.
5. Fault containment, cancellation, forced quiescence, idempotent teardown, and survivor integrity under concurrent resource use.
6. Application launch authorization, verified package/resource association, and denial of cross-app access.
7. Shutdown ordering across admitted applications, storage flush, device quiesce, and power control.

A passing Native ELF security test suite is necessary but not sufficient. The current diagnostics exercise fixed test tasks and a PacMan-only public-preview policy, not a general process manager with the resource classes above. Do not broaden application admission on the strength of rendering, scheduler tests, or synthetic hosted contracts alone.

## Stack, ABI, and lifecycle constraints

Task-owned RSP0 stacks are 16 KiB and retain canaries. The measured guarded usage includes 3,448 bytes for the CPL3 lifecycle path and 3,592 bytes for the CPL3 gate. Settings Display uses 11,528 bytes (4,856 bytes remaining); Legacy Display uses 11,912 bytes (4,472 bytes remaining). These high-stack cases warrant a separate refactor or bounded call-chain audit before adding deeper service call chains.

Additional observed .su usage: shutdown routine 48 bytes; desktop mouse dispatch 1,264; input poll 368; Settings initialization 176; user-data mount 720; VFS stream write 112; flush 64; FAT flush 112; cursor write 176; create 64; cluster write 80. The int 0x81 gate uses a 192-byte privilege-entry frame plus a 160-byte C frame. Scheduler handoff adds 64 bytes of saved nonvolatile registers and a 40-byte scheduler shadow/return area. These measurements do not establish a maximum nested whole-kernel stack bound.

The Settings mouse result applies to QEMU's emulated PS/2 path. The physical desktop finding recorded in PHYSICAL1 (first frame can paint before PIT/IRQ, with frozen clock and no input) remains separate. Physical xHCI enumeration, DMA/IOMMU admission, input routing, ACPI table discovery, chipset power wiring, and real-hardware persistence still need their own evidence.

## Recommended next phase

Keep the S22R35 diagnostic profile opt-in and Public Preview diagnostics disabled. Use the next phase to define and test the application resource ledger and syscall/service contract, including cancellation and fault teardown while handles, mappings, and storage operations are active. Add a complete bounded stack-path review for those services. Separately qualify platform-derived ACPI shutdown and physical input/storage on the intended hardware.

The next phase may expand protected application services only after those ownership and teardown contracts are measurable and independently repeatable. Preserve the accepted S22R34 XSAVE evidence, S22R35 FXSAVE/lifecycle evidence, and the PHYSICAL1 physical-hardware finding as separate records.