# S22R39 protected application services

## Scope and status

General protected Native ELF readiness remains unqualified. The existing
S22R38 authenticated diagnostic mechanism remains the only ELF admission path. The
Public Preview profile keeps diagnostics off by default. Production PacMan
and the application callback contracts are unchanged.

## Service ownership

The int 0x80 dispatcher validates the CPL3 frame, task generation, CR3 and
task-owned kernel entry stack before dispatch. The kernel assigns capability
from the scheduled task kind. No user-supplied identity or path grants access.

The read-only resource service exposes resource 1, the pinned PacMan manifest,
through the existing VFS authorization and source-generation checks. Each
handle binds a monotonic opaque token to its task identity and generation.
There are six slots globally and at most three open handles per task.
The limit leaves FAT file slots available for authorization checks.
Reads are limited to 512 bytes and advance the offset only after a successful
copy. Foreign handles are rejected and retired tokens fail closed. Exit,
fault and cancellation retire only the matching task generation off its
user stack. Failed VFS close retains ownership and reports failure.

The diagnostic-only authenticated ELF capability also permits operation
0x1004. RDI is ABI version 1, RSI must be zero, RDX points to the source and
RCX is a length from 1 through 128. The kernel validates the entire source
range and accepts printable ASCII and newline before writing to the serial
diagnostic port. The return is the byte count or a negative error. This
operation has no user-selected destination. Existing resource operations
0x1001–0x1003 and the fixed diagnostic EXIT contract remain in place.

## Boundaries

CPL3 can request the fixed read-only resource, close its own handle and,
with the authenticated ELF capability, write bounded diagnostic bytes.
The current EXIT path validates the fixed fixture instruction and result.
General process exit and cancellation APIs, arbitrary ELF admission,
application-specific resource grants, SMP synchronization and production
application migration remain unimplemented. Kernel callbacks and arbitrary
filesystem paths are unavailable to CPL3.

The user-copy contract assumes one CPU, interrupts disabled during the
service and no concurrent mapping teardown. Qualification must cover actual
CPL3 execution, quota enforcement, cross-task rejection and lifecycle
cleanup on the exact built ISO.

## Service fixture

The independent S22R39 NASM/ELF fixture is built by
`scripts/test-s22r39-protected-services.ps1 -OutputDirectory <directory>`.
It pins SHA-256
`b76dbe0b0cc7033f2988053619c3fb4cb49d2f9ac132d150e11bc3fca1e9d977`.
The image tests bounded output, invalid pointers and lengths, unknown
resources, the three-handle quota, stale handles and live cross-task token
rejection. The existing read/compare/close workload checks the authorized
resource. Two separately mapped instances run under the existing scheduler.
The diagnostic hook exchanges tokens through private BSS and acknowledges a
verified rejection before either task closes its handle.

Select the fixture with the Public Preview profile, the S22R36 and S22R38
diagnostic build flags, and `-DGXOS_S22R39_SERVICE_FIXTURE` in
`EXTRA_CFLAGS`. Supply the built ELF through
`GXOS_S22R37_DIAGNOSTIC_ELF` and set
`S22R37_PROTECTED_ELF_DIAGNOSTIC=1`. The S22R39 image identity and instruction
offsets are selected only with the S22R38 execution gate enabled. The default
S22R38 image remains supported. The S22R38 lifecycle harness supplies the
fault and cancellation triggers and checks frame and handle accounting.

Guest results and exact ISO hashes are recorded in the external qualification
inventory. The diagnostic fixture does not enable general application launch.
