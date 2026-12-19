# S22R38 protected Native ELF execution

## Scope

The opt-in AMD64 Public Preview diagnostic admits only the S22R37 fixed,
SHA-256-pinned ELF from the read-only release RAMDISK. Production builds
leave the diagnostic disabled. The PacMan production loader and VFS resource
authorization remain unchanged. General Native ELF execution remains disabled.

## Execution and ownership

The loader authenticates a bounded kernel snapshot and maps each task into a
separate address space. Code is RX, data and stack are RW/NX, the guard is
unmapped, and kernel mappings remain supervisor-only. The entry point uses
user selectors 0x23 and 0x1B with an aligned private stack. Each scheduler slot
owns a generation-bound kernel entry stack, TSS RSP0 identity, saved context,
FS/GS bases and processor state. IRQ0 performs round-robin switching using the
existing scheduler and CR3 ownership checks.

The pinned fixture reads and verifies the authorized PacMan manifest through
the protected syscall interface. EXIT validates the fixed instruction and
private result, then repeats the EXIT interrupt until the scheduler retires
the task off its user stack. This bounded diagnostic technique keeps the
existing IRQ scheduling path in control of retirement.

## Lifecycle qualification

Two independently mapped copies execute in each scenario. The normal scenario
checks result, switching, kernel entry, processor-state saves and restoration,
and frame and handle accounting. For fault qualification the kernel arranges
for the authenticated fixture's REPE CMPSB instruction to read its unmapped
guard. The exception is validated and recorded before the offender is reaped.
For cancellation the scheduler commits a termination request at an eligible
IRQ. Both scenarios retain a generation-owned service handle for the offender,
verify its selective cleanup, and resume the saved survivor. The survivor
finishes its protected workload before final cleanup.

The diagnostic uses a single boot CPU and the existing fixed four-page user
window. It does not qualify arbitrary ELF layouts, dynamic linking, TLS,
general application admission, production application migration, SMP, or
a general-purpose process API. The fault injection and cancellation trigger
are kernel-controlled qualification hooks.

## Verification

Run scripts/test-s22r38-protected-execution.ps1 with an output directory and
the pinned S22R37 ELF path. The S22R37 parser and memory tests and the existing
AMD64 scheduler, exception, extended-state, termination, syscall and security
tests remain applicable.

The diagnostic build requires the Public Preview profile,
GXOS_S22R36_DIAGNOSTIC_BUILD and GXOS_S22R38_DIAGNOSTIC_BUILD in EXTRA_CFLAGS,
S22R37_PROTECTED_ELF_DIAGNOSTIC=1, and GXOS_S22R37_DIAGNOSTIC_ELF pointing to
the pinned fixture. The Makefile enables the S22R37 gate with S22R38.
Build the default-off profile from a clean checkout without these variables.

The external ISO inventory and per-run QAC manifests record the exact source
commit, build identity, hashes, processor profile, serial and QMP evidence,
and cleanup. Acceptance requires all gates on that exact source and ISO.
Preserve unsuccessful runs with their evidence. Keep main unchanged until
reviewed integration.
