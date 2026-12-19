# SECURITY3H-1 Application Health Monitor Foundation

## Status

`SECURITY3H1_HEALTH_MONITOR_ACCEPTED`. The isolated AMD64 guest observed
responsive progress, suspected and persistent stalls, recovery, and normal
completion. A second guest run also passed the scheduler self-test and the
existing SECURITY3G timer-preemption pilot. Both reservations were released
cleanly. Acceptance covers diagnostic observation only.

Initial attempts exposed a launch-dispatch rejection and an ESP package
inventory mismatch. The diagnostic launch now uses the Native ELF launcher,
and the isolated ESP contains the fixture in place of the cooperative pilot.
An occupied QAC preflight was deferred without requesting admission. A later
preflight found QAC available and admitted the successful runs.

The source started at `00d66951141b7c450640a15ae0724d58c5073f57` on
`SECURITY_SETTINGS`. The implementation commit is
`3ebf576153e1633a0d92f426d1a8e8cdb70bf422`.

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
build logs, guest serial logs, QAC preflights, transcripts and desktop screenshots
are retained under `out/validation/security3h1/`. The successful proof run is
in its `proof/` subdirectory. Raw artifacts are local validation outputs.

The proof guest observed the following states for managed runtime 2:
Initializing, Responsive, SuspectedStall (one missed window), PersistentStall
(three missed windows), Recovered, Responsive, Completed. Its scheduler
handle had runtime ID 0x27, slot 2 and generation 6. The application returned
zero, the scheduler reported stackReleased=yes and the managed registry
reported resourcesReleased=yes and schedulerStackReaped=yes. Trusted service
dispatches and desktop updates continued during the fixture.

The same guest passed the scheduler self-test and the SECURITY3G pilot.
Both RFLAGS patterns passed. The pilot reported 0xE3 timer-driven switches,
0xE3 resumptions, 0xE3 trusted dispatches, 0x1C6 desktop pumps and zero
voluntary yields during the bounded workload. The pilot returned and released
its resources before the health fixture ran.

The proof kernel SHA-256 is
`67311E7B694CC0CD40708C94FFD33C09E2FAB908D567CB4D6E0C374DCFB6191E`.
The proof serial SHA-256 is
`284CE33D8A02EC923F6D79E666C56D285DC75EEDD38124567DCC3589D617BC14`.
QAC verified the exclusive reservation and child ownership, reported exit
code zero and released the reservation. Final status was Online with zero
managed, foreign, queued or blocked sessions.

The kernel's fixed monitor storage is four records plus initialization state.
The diagnostic fixture has a 256,000-byte pixel buffer. The diagnostic
transition log emits numeric enum values only on state changes. The snapshot
and policy declarations define the corresponding values.

## Next steps

SECURITY3H-2 can introduce cooperative recovery requests and acknowledgements
when the observation gate is accepted. SECURITY3H-3 can address recovery
policy, UI reporting and lifecycle hardening. Forced recovery requires
independently demonstrated isolation and resource ownership.
