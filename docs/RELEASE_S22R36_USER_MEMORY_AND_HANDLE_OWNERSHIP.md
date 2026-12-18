# S22R36 User Memory and Handle Ownership

## S22R36R1 guest evidence

The managed one-vCPU FXSAVE run verified independent handles and offsets, denial of a live foreign handle, and selective cleanup after both a page fault and timer cancellation. The survivor read through its original handle after reaping. Stale access returned EBADF and the handle count returned to zero. The subsequent result-42 task and frame accounting passed. The kernel publishes the actual peer token only for the diagnostic test. The user-copy and ownership checks remain unchanged. See the guest qualification report for the run identity and limits.

**Scope: bounded S22R36 diagnostic service on one vCPU.**  
**DIAGNOSTIC — NOT PUBLIC RELEASE.**

## User-copy contract

`protected_resource_service::copy_from_user` and `copy_to_user` use the caller record selected by trusted kernel dispatch. That record contains the kernel-owned task identity, task generation, task address-space descriptor, and an explicit read-only diagnostic capability. User code does not supply any of those values.

Before a copy, `validate_user_range` rejects a missing or stale caller, a CR3 that is not the caller's root, null/non-user/noncanonical ranges, range overflow, zero length, and transfers larger than 512 bytes. It walks every page in the requested extent using the existing task address-space queries. Each page must be present, user-accessible, accessible with the requested read/write mode, and backed by a mapped private code, data, or stack frame owned by the same task identity. Writes into user memory require effective writable permission. Supervisor mappings and non-task physical frames fail closed.

The copy then translates each page through the validated task mapping and accesses the physical backing through the kernel's physical-map helper. It does not read or write the caller's virtual pointer directly, turn off page-table protection, or recover from a deliberate fault as a validation strategy. Page boundaries are processed in bounded pieces. The VFS read first lands in a fixed 512-byte kernel staging buffer; the user handle offset advances only after the entire requested range has been validated, VFS has returned a valid byte count, and the output copy has succeeded.

The service executes on the real CPL0 stack selected by the task's TSS.RSP0. The task remains selected and its address space remains live until the syscall returns. The current design relies on the accepted one-vCPU, no-general-kernel-preemption execution model and the interrupt gate's local-interrupt behavior. It does not claim SMP safety or pin pages for concurrent teardown.

## Resource and capability rules

There is one fixed resource ID, `1`, representing the authenticated read-only release-RAMDISK file `/Apps/PacMan/app.json`. No caller path is accepted. Open authorization checks the already approved Public Preview package and manifest identity, exact expected file length and digest, source mount and volume, read-only/non-alias status, block-device generation, and current VFS source identity. A changed source invalidates authorization. Writes and other resource IDs have no grant.

The service has eight static slots. A slot records:

- open state, read-only resource type, and internal VFS handle;
- opaque tagged monotonic token and slot generation;
- owner task identity and generation;
- current byte offset and authenticated file size;
- mount index, volume, block-device identity, and source generation.

The 64-bit token is the only handle value returned to CPL3. It resolves to a slot only on exact match. Owner identity and generation are checked before any read or close. An unopened or retired token returns `-EBADF`; a live token presented by another task returns `-EPERM`; an exhausted table returns `-EMFILE`. No token contains a kernel pointer or VFS handle.

## Read and close behavior

`RESOURCE_READ` accepts 1–512 bytes. The service clamps the VFS request to bytes remaining in the fixed file, so successful reads are bounded and may be partial. A positive byte count advances the offset. A zero-byte read at the exact file end is EOF and does not advance it. Invalid buffers and failed reads leave the recorded offset unchanged; failed VFS operations restore the underlying VFS cursor to the previous offset when possible. The accepted resource is read-only, and the service does not provide file creation, mutation, directory traversal, or arbitrary package-relative lookup.

`RESOURCE_CLOSE` retires a handle owned by the caller generation. A second close is `-EBADF`. `close_task(identity, generation)` closes only that owner's slots and returns success when no slots remain, making repeated cleanup harmless. It is called by normal cleanup and selective fault/cancellation reaping. It preserves a slot if the underlying VFS close fails so that cleanup failure is visible.

## Lifecycle evidence implemented

The two-task positive diagnostic gives each task its own handle and private address space. The negative case has B submit A's live token and requires `-EPERM`; the service does not touch A's offset. The fault scenario opens and reads before a genuine CPL3 guard-page fault. The cancellation scenario opens and reads before the kernel-owned non-cooperative IRQ0 cancellation. For each lifecycle scenario, A's handle is closed by the off-stack reaper while B's handle remains open; B reads its own resource after A has been reaped, verifies A's stale token returns `-EBADF`, closes its own handle, finishes its original workload, and is followed by a normal result-42 task.

The guest payloads, result predicates, and handle-accounting assertions are compiled into the diagnostic-on build. They have not yet run under managed QAC, so no guest-level claim is made. See [S22R36 guest service qualification](RELEASE_S22R36_GUEST_SERVICE_QUALIFICATION.md).

## Negative cases and limits

Hosted contracts cover ABI versions and registers, preserved legacy EXIT numbering, canonical range bounds, mapping permission predicates, CPL3 origin, and task/generation handle ownership. The guest payload exercises unknown resource IDs, bad ABI version, unsupported syscall, oversized reads, guard-page and noncanonical destinations, cross-task live handles, EOF, and the lifecycle-stale handle.

This phase does not claim guest execution of every possible invalid mapping class, table exhaustion, all page-crossing layouts, or a hostile SMP race. Hosted predicate tests are not a substitute for real page-table walks and managed guest evidence. The exact executed tests and remaining guest gates are listed in the qualification report.
