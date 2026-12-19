# S22R41 protected launch policy

The opt-in Manifest Viewer path authenticates the read-only RAMDISK image
and binds its SHA-256 and size to a kernel-owned application policy.
The canonical manifest is compiled into the kernel. No external manifest
or user-provided capability list can replace it. The policy contract checks
identity, declarations, allowed capabilities and bounded limits before
creating either task. Unknown capabilities fail closed.

Manifest Viewer receives read access to resource 1 and bounded diagnostic
serial output. Each instance receives its own grant and process record.
The existing VFS source checks and task-generation handle ownership remain
in force. Each instance has at most three handles, 512-byte transfers,
128-byte output, and one private page each for code, data and stack.

The desktop launch dispatcher retains its production paths. The protected
selector remains opt-in. The existing loader enforces RX code, RW/NX data
and stack, an unmapped guard and supervisor-only kernel mappings. The
kernel validates syscall pointers through the active task's mappings.

See [the lifecycle contract](PROTECTED_LAUNCH_LIFECYCLE.md) for ownership
and cleanup. General protected Native ELF readiness remains unqualified.
Dynamic linking, general TLS, SMP, arbitrary ELF admission, graphical
capabilities and production application migration remain outside this phase.
