# S22R36 Protected Syscall Architecture

## S22R36R1 reconciliation

The combined source at `88b09d937385e20101abaf88151870f5bb2da4e8` passed the managed resource service gates. See [guest qualification](RELEASE_S22R36_GUEST_SERVICE_QUALIFICATION.md) for the tested build and remaining desktop checks. The older status below describes the original S22R36 candidate.

The independent checkout `D:\dev\guideXOSServer_S22R36R1` preserves the published `codex/s22r36` history and merges main at `f7e298ef2d0e66f3e83ff88de980f18adea5f9b9`. Merge `d4e90c7e` has parents `b1bac5f9` and `f7e298ef`. The S22R35 commits `59c257ed`, `d5d51322` and `00a39a39` descend from `0ad340eb`. Main adds PHYSICAL1 startup and PIT instrumentation. The merge retained both implementations without conflicts.

The preserved assembly edit adds a bounded wait for the live peer handle. Commit `b1bac5f9` records it in the independent checkout. The original checkout and its edit remain untouched. The syscall return stub releases 32 bytes of Microsoft x64 shadow space, restores the 15 saved GPRs in reverse order and returns through IRETQ. The dispatcher validates task entry and restores user FS/GS bases. The kernel continuation handles terminal tasks. The focused assembly test checks the save/restore sequence and bounded wait.

Commit `b2a479dd` adds an opt-in release build switch for the complete diagnostic profile. Clean object builds are required when switching profiles because the Makefile does not track flag changes. Commit `e51bba22` restores expected user flags before the deliberate fault. Commit `88b09d93` publishes the actual open handle to the peer diagnostic. The Public Preview security policy and default-off profile remain unchanged.

The original assembly file and binary-capable patch are preserved under `D:\CodexArtifacts\S22R36R1\preserved`. Their SHA-256 hashes are `05d55c62229167a65e2725d78b319b6f499080d0cfa175fac8609a568e57e666` and `39d3781c93226caa253913e1bc2313da9290f2c1b325e50825061d494afdd923` respectively.

**Status: diagnostic foundation implemented; managed guest qualification pending.**  
**DIAGNOSTIC — NOT PUBLIC RELEASE.**

## Source provenance

Work is isolated in `D:\dev\guideXOSServer_S22R36`, branch `codex/s22r36`. The verified starting commit is `00a39a396ea83a13c8df6626c54c5ab8f556aa29`, descended from S22R35 commits `59c257ed`, `d5d51322`, and `00a39a39`. The S22R35 recovery bundle SHA-256 is `10ACEE04B26065CB0FD6AF37424EC37821EDF7DFC8927297D34D223F8A176F2F`.

At preflight and final closeout, live GitHub `main` remained `0ad340eb6e003c589d4de3efc93d2a9bb1f0de88`; S22R35 was not integrated there. No push was made. Candidate ISO source commit is `cd9edfb8c30f0e76aee209faa91082d5ba3a30ed`, tree `b5275f7b5432a056e83def3ce3b67c8f5c571e0d`, on `codex/s22r36`. A second commit adds the exact candidate identities and final QAC disposition to these reports. The primary checkout at `D:\dev\guideXOSServer`, including its pre-existing edits to kernel files and untracked `docs/PHYSICAL1.md`, was left untouched.

The accepted S22R35 RAMDISK manifest for `/Apps/PacMan/app.json` is 956 bytes, SHA-256 `3f3592e6c76053e323f16d48073e98c67d7f5702b8e47f0b507d6bfb3d126449`. The isolated fixture `tests/fixtures/s22r36-pacman-resource-app.json` pins those exact bytes. `Apps/PacMan/app.json` is a different 935-byte source copy and is not the resource fixture. The canonical PacMan package builder exports pinned source revision `8fc2aedd603ddc57e492bdc02c99442bb165109b`; its source manifest is the accepted 956-byte file.

## Two distinct execution boundaries

The trusted PacMan Native ELF runtime continues to execute at CPL0 through the existing `guidexos-c-abi-v1` callback table. That table contains kernel function pointers and is not mapped into user space. S22R36 adds a separate, diagnostic-only CPL3 service path on the existing DPL3 `int 0x80` gate. It does not add a general application loader, path service, callback table, or scheduler.

The dispatch grants resource authority from the kernel-established diagnostic task kind and generation. A task cannot request another task identity. The accepted Public Preview manifest and package-source checks remain the trust anchor; the capability is not inferred from user-supplied package metadata.

## ABI version 1

The syscall frame uses these registers:

| Register | Input |
| --- | --- |
| `RAX` | operation number |
| `RDI` | ABI version, exactly `1` |
| `RSI` | resource ID for open; opaque handle for read/close |
| `RDX` | user destination buffer for read; zero otherwise |
| `RCX` | requested read length; zero otherwise |

`EXIT` remains syscall number `1`. S22R36 operations are `RESOURCE_OPEN=0x1001`, `RESOURCE_READ=0x1002`, and `RESOURCE_CLOSE=0x1003`. Resource ID `1` means only the accepted PacMan manifest. Return values use `RAX`: open returns a positive opaque token, read returns a byte count (`0` at EOF), close returns `0`, and failures return negative errno values. Unknown operations return `-ENOSYS`; malformed requests return `-EINVAL`; bad pointers return `-EFAULT`; unknown resource IDs return `-ENOENT`; foreign handles return `-EPERM`; stale or closed handles return `-EBADF`; a full table returns `-EMFILE`.

Reads must be between 1 and 512 bytes. Reads may be partial at EOF; offsets advance only after VFS read and user copy both succeed. There is no write operation. The gate validates CPL3 selectors, saved frame, user RIP/RSP, owning per-task RSP0 stack, task identity/generation, and CR3. Other integer registers are restored from the interrupt frame; the return value in `RAX` is the only syscall result register changed. FS/GS ownership is captured and restored using the accepted S22R34 path. Service calls return with `IRETQ`; voluntary EXIT retains its existing kernel continuation.

The entry runs synchronously on the single-vCPU diagnostic path with the interrupt gate disabling local interrupts. The service rejects nested operations with `-EBUSY`. Cancellation is observed at the established user-mode IRQ0 boundary; a kernel service operation is not preempted halfway through a user copy.

## Resource authorization and lifecycle

The only exposed object is `/Apps/PacMan/app.json`, opened read-only through the existing VFS. Before opening, the kernel checks the Public Preview manifest identity and exact source package, the fixed resource allowlist, the read-only non-alias mount, block device and volume identity, and source generation. File type, size, path, VFS handle mode, and mount/source identity are checked again while the handle is open. No CPL3 path is accepted.

The kernel owns a fixed table of eight handles. User space receives an opaque 64-bit token, never a VFS handle or pointer. Each table record binds the token and slot generation to task identity and generation, read-only resource type, offset, file size, VFS reference, and authenticated mount/source generation. Tokens use a tagged monotonic sequence and fail closed on exhaustion. Cross-task use is rejected before touching the owner offset. A retired token cannot authorize a later slot occupant.

Every terminal cleanup path closes only handles matching the retiring task identity and generation. This includes ordinary task cleanup, fault recovery, and selective cancellation reaping. Cleanup is idempotent for a task with no remaining handles. A failed VFS close leaves the slot owned and reports cleanup failure rather than silently dropping it.

## User-memory and stack contracts

The service validates the whole user range before copying: canonical user address, no overflow, nonzero bounded length, caller generation and address-space ownership, complete page coverage, effective user permissions, and task-owned private frame backing. Read destinations require writable pages. Copies translate and map each validated physical page; kernel C++ does not dereference a supplied user virtual pointer. The complete copy contract and its single-vCPU limit are recorded in [S22R36 user memory and handle ownership](RELEASE_S22R36_USER_MEMORY_AND_HANDLE_OWNERSHIP.md).

The read staging buffer is a fixed 512 bytes in kernel storage. The syscall path and service functions have bounded compiler-reported stack frames. The lifecycle runner uses the existing scheduler and cleanup continuations; it introduces no alternate registry or reaper.

## Diagnostic coverage and limits

The diagnostic CPL3 tasks read and byte-compare the accepted 956-byte manifest in four bounded chunks, check EOF, close their handles, and run timer-preempted workloads. Negative requests include an unknown resource ID, wrong ABI version, unsupported operation, oversized length, guard-page destination, and noncanonical destination. Two-task isolation includes distinct task generations and address spaces, independent handles, a cross-task read rejection, and an intact owner result.

The fault and cancellation scenarios now open and successfully read while holding handles. The victim is retired through the existing selective off-stack lifecycle path. The survivor keeps its own handle, confirms it can read after victim cleanup, checks the victim token returns `-EBADF`, then closes its own handle. Both scenarios require zero remaining handles, baseline frame accounting, and a later ordinary result-42 task. These are implemented and compiled but are **not guest-qualified yet**.

The service remains diagnostic-only behind `S22R36_PROTECTED_SYSCALL_DIAGNOSTIC=1` and the existing Public Preview security profile. The default-off build has no `protected_resource_service` or `s22r36_resource_payload` symbols. This phase does not qualify SMP, general Native ELF applications, arbitrary files, writes, or untrusted package execution.

## Build and evidence

The default-off and diagnostic-on AMD64 freestanding builds passed with GCC 15.2.0 MinGW-W64, GNU ld 2.46.0, and NASM 2.16.03. Compiler stack-usage output was regenerated for the completed lifecycle path. Focused hosted contracts and regressions passed; test output and binary hashes are in `D:\CodexArtifacts\S22R36\hosted-tests-final`.

The release-script-created diagnostic ISO is 90,245,120 bytes with SHA-256 `44f8869bf0361981834cabb4d322c58a1c70a5d0bdc2c34c0e42edda62ae8343`. It was built from source commit `cd9edfb8c30f0e76aee209faa91082d5ba3a30ed`, tree `b5275f7b5432a056e83def3ce3b67c8f5c571e0d`, using Public Preview and the CPL3/S22R30–S22R34/S22R36 diagnostics. The exact kernel, bootloader, RAMDISK, ESP image, accepted resource, command flags, and QAC preflight are recorded in `D:\CodexArtifacts\S22R36\candidate-manifest.json`; the ISO and build inputs are copied to `D:\CodexArtifacts\S22R36\candidate`. The candidate remains diagnostic-only and is not a public release. Final read-only QAC status/list/queue showed another verified managed `guideXOSServer` acceptance owner (reservation `f57e3bc25b8b4f4aad87e9cd37d82428`, child PID `8856`, owner PID `19468`). The exclusive lane was unavailable; no S22R36 guest result is claimed.

## Recommended S22R37 scope

Keep the capability registry kernel-owned and add at most one further fixed read-only resource. Add focused hosted tests for range crossing, read-only destination pages, stale generations, table exhaustion, and source invalidation. After QAC admission is available, qualify the first file read, two-task isolation, fault cleanup, cancellation cleanup, and post-service continuation before considering broader Native ELF service requests.
