# S22R39 protected application services

## Scope and status

General protected Native ELF readiness remains unqualified. The existing
S22R38 authenticated diagnostic remains the only ELF admission path. The
Public Preview profile keeps diagnostics off by default. Production PacMan
and the application callback contracts are unchanged.

## Service ownership

The int 0x80 dispatcher validates the CPL3 frame, task generation, CR3 and
task-owned kernel entry stack before dispatch. The kernel assigns capability
from the scheduled task kind. No user-supplied identity or path grants access.

The read-only resource service exposes resource 1, the pinned PacMan manifest,
through the existing VFS authorization and source-generation checks. Each
handle binds a monotonic opaque token to its task identity and generation.
There are eight slots globally and at most four open handles per task.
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
