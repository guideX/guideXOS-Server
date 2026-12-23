# SECURITY3H-3 Application Recovery Policy and UI

**Outcome - `SECURITY3H3_RECOVERY_POLICY_UI_ACCEPTED`**

Acceptance covers cooperative recovery and the tested desktop UI contract.
The combined non-yielding scenario remains unqualified.

## Scope and checkpoints

Starting checkpoint `c47c3ff05d2696e7bcd27055d1f8152f17d591a8` on
`SECURITY_SETTINGS`. GitHub was verified through its API at that checkpoint.
Existing worktrees and historical candidates were preserved. The proof source
checkpoint was `079fa10dfa664d25162968ed0bac99cc5c8c3f7a`.

The trusted desktop dialog is under Control Panel > Recovery. It covers
cooperative, frame-based Native ELF recovery. The single active managed
execution restriction, scheduler eligibility, IRQ0 and IST handling, and normal
resource ownership remain unchanged. No forced termination or automatic
restart is provided.

## Policy

The policy sits above the existing recovery runtime. Lifecycle, health,
request state, eligibility and presentation remain separate. Only a persistent
stall on a live, monitored, opted-in execution can be offered recovery.
Acknowledgement leaves the request awaiting progress. The existing recovery
runtime confirms recovery after a later successful frame with an increasing
sequence.

The initial diagnostic limits are two requests per stall episode, a
500-tick cooldown after an unsuccessful terminal request, and a 1,000-tick
exclusive deadline. Startup configures the PIT at 100 Hz, giving five and
ten seconds respectively. The existing 6,000-tick maximum is retained.
These conservative defaults are configurable at policy initialization. No
automatic retry is scheduled.

An episode is keyed by both managed and scheduler runtime IDs, slots and
generations. Repeated observations retain the attempt count. A later
progress observation followed by another stall starts a new episode.
Clock reversal, unavailable timing, exhausted capacity and stale identities
fail closed. The request API rechecks authorization and prevents overlap.

## Desktop and authorization

The dialog displays authorized managed records, with Previous and Next,
Refresh, Request Recovery and Close controls. It shows lifecycle, health,
monitoring and cooperative support, current request status, last outcome and
the reason an action is unavailable. Unmonitored records remain unmonitored.
The selection is keyed by generation-safe identity. Activation revalidates
the live session, identity and policy through the authoritative request API.
The dialog uses bounded value snapshots and runs on the desktop path.
The existing guarded scheduler-root desktop pump dispatches mouse input.
No UI work runs in IRQ0 and no UI call waits for application acknowledgement.

ProcessQuery controls record visibility. The existing managed-execution
recovery authorization controls actions. Administrators and standard users
retain the existing ownership rules. Session invalidation affects subsequent
queries and requests. Historical ownership is unchanged.

## Lifecycle and retention

Existing completion and fault paths end live requests and remove bindings.
Normal scheduler and launcher cleanup retains ownership of stack and image
reclamation. Repeated finish calls are harmless. The policy retains one
authorized terminal snapshot per active episode so a new request can reuse
the underlying recovery record. The recovery runtime retains up to four
records and replaces terminal records in slot order. Policy entries are
released at execution finish. History is volatile and bounded.

## Offline qualification

The policy and presentation test passed 75 checks with zero failures. It uses
fake ticks and real authentication and managed-execution runtimes. Results and
build logs are under `out/validation/security3h3/`. Recovery, health and
managed lifecycle regressions passed 83/83, 55/55 and 48/48. Authentication
passed 60/60, identity passed 43/43, and Native ELF security, ABI, ELF layout,
scheduler pilot PIC and window UI checks passed.

Normal and isolated AMD64 proof kernels linked with the pinned Mbed TLS 4.1.0
and TF-PSA 1.1.0 profile. The new and changed proof objects were checked for
SIMD register instructions. The proof flag is excluded from public preview.
The isolated fixture uses the existing cooperative ABI and the normal
authentication service. Its test administrator is bootstrapped only in the
isolated diagnostic build and fresh candidate store.

The measured policy, health and recovery objects occupy 848, 456 and 688
bytes respectively. A presentation row occupies 152 bytes and the bounded
row array occupies 2,432 bytes on AMD64. These figures describe object
storage and exclude code and stack usage.

## Guest qualification

The accepted candidate is recorded in
`out/validation/security3h3/candidate-v3-manifest.json`. Each run has its
own writable VARS, ESP, QAC snapshots, serial log, QMP transcript and result.
The runner verifies QAC ownership and the child listener before each QMP
operation. It injects PS/2 pointer events and correlates desktop dispatch,
request creation, application acknowledgement and progress. An exclusive
reservation is never requested when preflight is occupied.

The passing run is
`out/validation/security3h3/runs/20261223T001520Z-eae8025e/`.
Its `result.json` records all required observations as true. QMP injected
49 input commands, including 10 button events. Desktop pointer dispatch
opened Recovery and activated the request control twice for execution ID 1,
generation 1. The application declined the first request, accepted the
second, and a subsequent frame confirmed recovery. The application then
returned normally with stack release and managed resource cleanup recorded.
The serial log, QMP transcript, six screenshots and QAC records are in the
run directory. `evidence-verification.json` records the ordered serial
markers and screenshot hashes. The requested and waiting screenshots show
the same acknowledged state and have identical hashes.

QAC verified the owner and QEMU child, then released reservation
`f8e5c34877c44228b4178d9b57b94bcd` without degradation. The final snapshot
showed zero QEMU processes, reservations and queued requests. QMP quit ended
the guest after application cleanup. It provides no evidence of graceful
guest shutdown.

### Candidate provenance

The manifest records a dirty worktree because documentation and the runner's
QEMU entropy arguments were pending. The entropy change supplied the standard
virtio RNG required by authentication bootstrap. It did not change the kernel
or fixture. The proof build used `GXOS_SECURITY3H3_UI_DIAGNOSTIC` and
`GXOS_NATIVE_SCHEDULER_SELFTEST_ACTIVE`.

| Artifact | SHA-256 |
|---|---|
| Proof kernel | `d392b1e667b20141654ab54aac69a39dc49d98ef3ab7fa2dd6ae9fe67af41302` |
| Normal kernel | `c58ab3aa27064a58f702a5f785329687e2bfc683a64deb446a876ed7308c382c` |
| Fixture | `84065b720670d8a8e26de2480f50808fda9078744b350154692b7d93a38b6812` |
| 52-file ESP tree | `6b37bff37b96e35a0a0b5cafa326c239c0a0ad563e421d071bee13f6d4f68e3c` |
| Accepted serial | `d64ada5efccf7029c3df3f16940fc47d3b490d6dc0a994a5eab4e166b8916fa4` |
| Accepted QMP transcript | `8e0476360640fcdbf4e812b9b97469d08038d4d00e953d05a3abfabaecff7a39` |

Firmware, VARS, bootloader, QEMU and build-log hashes are in the manifest.
Earlier candidates and incomplete runs remain under the validation directory.
The first proof run exposed an unhandled persistent authentication result.
A subsequent run lacked entropy. Both were corrected before the passing run.
The default Mbed TLS verification path was absent, so the builds and profile
verification used the pinned dependency tree from the earlier qualification.

### Regression scope

Fresh evidence includes the hosted tests, Native ELF security and ABI checks,
the pilot PIC contract, window UI tests, the scheduler self-test in the guest,
and SIMD checks of the changed proof objects. The accepted SECURITY3G timer
and RFLAGS guest qualification is inherited from
`docs/SECURITY3G_R10R1_RFLAGS_GUEST_ACCEPTANCE.md`. Its non-yielding guest
was not rerun as a combined recovery test.

## Limits and next gate

Native ELF code remains kernel-privileged. Monitoring and cooperative
recovery do not establish memory isolation. Applications must reach a
supported cooperative boundary. A permanently interrupt-disabled or
corrupting application is outside the contract. The combined non-yielding
input and recovery scenario remains a separate qualification gate.

The current recovery fixture yields cooperatively. The existing timer pilot
is restricted to its canonical diagnostic identity and performs no host
calls during its measured non-yielding interval. The inherited pilot proves
timer switching and service progress, with zero desktop input callbacks
during that interval. No combined input, health classification and recovery
delivery claim is made. A future isolated fixture needs an explicit monitoring
contract and measured input dispatch before the next cooperative boundary.

The next recommended work is to qualify input and recovery during the
permitted bounded non-yielding pilot, with its own evidence.

## Engineering decisions

The diagnostic defaults follow the proposed two attempts, five-second
cooldown and ten-second deadline. They are configurable within fixed bounds.
The trusted dialog uses the existing desktop pump and bounded snapshots.
Policy history is kept in memory and released at execution finish. No
production preemption eligibility or public-preview policy was expanded.
The final source checkpoint is the commit containing this report and the
guest runner entropy configuration. The delivery results record Git
synchronization and the exact final commit.
