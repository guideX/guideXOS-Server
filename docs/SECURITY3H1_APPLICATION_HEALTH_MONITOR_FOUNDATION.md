# SECURITY3H-1 Application Health Monitor Foundation

## Status

`SECURITY3H1_QAC_DEFERRED`. The diagnostic implementation and isolated AMD64
candidate are built. The first guest boot passed normal boot and scheduler
initialization, but fixture launch through the desktop dispatcher was rejected
as unknown. The diagnostic launch now calls the Native ELF launcher directly,
which retains its launch attribution and policy checks. The rebuilt candidate
has not been guest-qualified. The next exclusive preflight found a running
StellarNavigator acceptance reservation, so no second reservation was
requested. The first reservation was released cleanly.

The source started at `00d66951141b7c450640a15ae0724d58c5073f57` on
`SECURITY_SETTINGS`. The implementation commit is recorded in Git history
under the SECURITY3H-1 subject.

## Implementation and boundaries

`native_app_health` owns four fixed records, with no dynamic allocation.
Value-initialize the runtime and call initialize once. The trusted launcher
binds the managed execution handle and scheduler handle as a pair after task
creation. The package ID comes from validated launch metadata, and owner and
session attribution come from managed execution. Each handle retains its own
runtime ID, slot and generation. The managed generation also identifies the
monitoring instance. Reused slots cannot update an earlier pair. Terminal
records may be recycled when capacity is needed.

The diagnostic build flag `GXOS_SECURITY3H_HEALTH_DIAGNOSTIC` opts in only
the named health fixture and is excluded from public preview. The launcher
checks the scheduler handle before evaluation and checks the current context
at the frame boundary. Successful validated frame presentation supplies the
fixture's increasing progress sequence. A frame is a diagnostic signal and
does not establish application trust. Other applications have no monitoring
contract. No scheduler eligibility rules change.

Health snapshots are versioned values. The internal query delegates access to
managed execution's ProcessQuery authorization, including owner and
administrator checks. No public ABI or scheduler-control operation is added.
Mutating monitor calls are trusted kernel calls serialized on the single CPU.
The host frame callback uses the existing preemption guard. Evaluation runs
on the scheduler's root path, outside IRQ0.

## Timing and states

PIT ticks provide the monotonic diagnostic clock. The fixture uses a one-tick
evaluation period, a 100-tick deadline, three missed deadline windows for
persistent suspicion, and two increasing progress observations for recovery.
These are fixture settings. A delayed evaluation counts elapsed deadline
windows and saturates the count at 255. Transition counts saturate at
UINT32_MAX. Repeated evaluations and duplicate progress sequences cannot
advance recovery. Missing or saturated clocks and reversed ticks produce
Indeterminate. A restored clock starts a new baseline.

Unmonitored means no binding exists. A binding begins Initializing, becomes
Responsive on progress, then SuspectedStall and PersistentStall after missed
windows. Progress after suspicion produces Recovered and subsequent progress
confirms Responsive. Completed and Faulted are terminal observations based
on the scheduler lifecycle. Scheduling opportunities and elapsed time alone
never establish useful progress. CPU-bound work without a checkpoint contract
remains unmonitored.

PIT heartbeat availability establishes that the timer has started. A paused
interrupt source cannot independently reveal its own failure. This monitor
cannot detect a permanently interrupt-disabled application when timer delivery
stops. Independent watchdog supervision remains a separate requirement.

## Fixture and safety

The isolated cooperative Native ELF fixture presents three frames, with
bounded yields during a deliberate 3.5-second progress gap, then presents two
more frames and returns. It exercises deadline and recovery behavior without
changing the frozen SECURITY3G workload. It does not qualify non-yielding
preemption. The accepted SECURITY3G evidence remains in its original report.

Only Level 0 observation is implemented. No forced termination, stack release,
continuation modification, restart or authorization change is performed by the
monitor. Existing termination APIs remain unsupported. Normal scheduler
completion owns stack reclamation.

Level 1 requires a cooperative request and acknowledgement contract.
Level 2 requires controlled shutdown and cleanup guarantees. Level 3 requires
independent isolation and ownership boundaries.

## Qualification

The hosted health test passed 55 checks using fake ticks, including capacity,
clock reversal, saturation, stale identities, authorization and terminal
immutability. Run `scripts/run-native-app-health-test.ps1`. Managed execution
lifecycle passed 48/48 checks. Native ELF security policy, ELF layout, ABI
layout and the scheduler pilot PIC contract passed. Existing scheduler
self-tests require guest execution for runtime qualification.

An isolated worktree used the pinned Mbed TLS 4.1.0 / TF-PSA 1.1.0 dependency
and passed profile verification. The diagnostic AMD64 kernel linked and
converted to ELF. The health component, scheduler and loader also compiled
with the SECURITY3F/3G guest-proof flags and SIMD disabled. The health object
contained no SIMD register instructions in the disassembly check.

The diagnostic fixture was built as ELF64 with Clang and LLD. Candidate,
build logs, first guest serial log, QAC preflights and the rebuilt candidate
are retained under `out/validation/security3h1/`. The first guest did not
exercise health transitions because of the launch dispatch rejection.
The second candidate remains unqualified. The final preflight reported
one managed acceptance session, zero foreign QEMU processes and zero queued
reservations. No reservation was requested at that preflight.

The kernel's fixed monitor storage is four records plus initialization state.
The diagnostic fixture has a 256,000-byte pixel buffer. The diagnostic
transition log emits numeric enum values only on state changes. The snapshot
and policy declarations define the corresponding values.

## Next steps

Qualify the rebuilt fixture in an exclusive QAC guest, including transition
history, desktop progress and resource cleanup. Verify the accepted SECURITY3G
pilot independently before claiming full acceptance.

SECURITY3H-2 can introduce cooperative recovery requests and acknowledgements
when the observation gate is accepted. SECURITY3H-3 can address recovery
policy, UI reporting and lifecycle hardening. Forced recovery requires
independently demonstrated isolation and resource ownership.
