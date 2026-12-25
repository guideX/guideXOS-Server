# SECURITY3H3R1 Non-Yielding Input and Cooperative Recovery

**Outcome: `SECURITY3H3R1_ARCHITECTURAL_BLOCKED`**

The bounded diagnostic guest proved timer-driven switching, desktop mouse dispatch, and cooperative recovery after the workload returned to `recovery_poll`. The combined gate is blocked because the real QMP keyboard input was not dispatched by the desktop during the non-yielding interval. The guest logged desktop key dispatch only after the workload returned.

## Scope

This qualification uses only the canonical `com.guidexos.schedulerpreemptionpilot` identity and the existing explicit timer-preemption diagnostic profile. It does not extend timer eligibility to other applications. The normal kernel and proof kernel were both built for freestanding AMD64. No IRQ0/IST, interrupt-frame, PIC, saved-register, scheduler ownership, or stack ownership code was changed.

The isolated fixture fixes the workload at 64 passes of 8,000,000 iterations and two 200,000,000-iteration RFLAGS probes. The measured region makes no host calls and performs no voluntary yield. The fixture then reaches `recovery_poll`, accepts a matching request, waits through bounded cooperative polling, presents a later frame, and returns normally.

## Combined guest result

Fresh QAC run: `out/validation/security3h3r1/runs/20261225T002024Z-combined-304e0c52/`.

| Observation | Evidence |
|---|---|
| Timer switching and resumption | 2,709 PIT ticks; 622 timer-driven switches and 622 application resumptions; zero voluntary yields during the measured workload. The IRQ0/PIT chain was consistent and RFLAGS.IF remained enabled. |
| Trusted and desktop service progress | 622 trusted dispatches and 1,244 desktop pumps during the workload. |
| Mouse input | 47 guest desktop mouse dispatches were correlated to QMP input commands during the measured interval. The Recovery UI opened and its Request Recovery control was activated during that interval. |
| Keyboard input | QMP acknowledged the Tab input while the Recovery UI was visible, but no guest desktop key dispatch occurred before the measured end. The serial log records key dispatch after `fixture returned PASS`. |
| Request identity and timing | The desktop created a successful request during the measured interval for runtime ID 1, execution generation 1. After the interval, the application received it at `recovery_poll` with scheduler generation 6 and token generation 1. |
| Acknowledgement and progress | The application accepted the request. A later successful frame logged `recovery confirmed`; the UI screenshots capture the acknowledged waiting state and the recovered state separately. |
| Completion and cleanup | The fixture returned PASS; the managed execution exited normally, its scheduler stack was reaped, and resources were released. |
| QAC release | Reservation `0d11e846b7894d4584471c79e7516ec3` was released. The final snapshot had zero QEMU processes, reservations, queued requests, or managed sessions; the reservation record reports `degraded=false`. |

The QAC run log contains a transient process-census warning. The reservation inspection and final QAC snapshot both show a clean release and no remaining session. The warning is retained in the run evidence and recorded in `result.json`.

## Architectural boundary

The diagnostic timer-root `pump_desktop` path polls input and calls `desktop::handle_mouse`, so mouse movement and clicks can reach the Recovery UI during timer-driven switches. It does not call the keyboard dispatcher. `desktop::cooperative_yield` handles PS/2 keys, but the kernel’s main desktop loop cannot reach that path while the synchronous Native ELF entry is running its non-yielding workload. The guest evidence matches this path: mouse dispatch and Recovery activation occurred before the end marker, while key dispatch followed the fixture return.

The request itself was delivered only after the supported cooperative boundary. Acknowledgement was not treated as recovery: the application waited before presenting the next frame, and the recovery confirmation followed that frame. No forced termination, automatic restart, general Native ELF isolation, or kernel-memory-corruption protection is claimed.

## Regression coverage

Fresh hosted regression logs are under `out/validation/security3h3r1/regressions-final/`:

| Regression | Result |
|---|---:|
| Recovery policy | 75 checks, 0 failures |
| Native app health | 55 checks, 0 failures |
| Native app recovery | 83 checks, 0 failures |
| Managed execution lifecycle | 48/48 passed |
| Authentication and sessions | 60/60 passed |
| Identity foundation | 43/43 passed |
| Native ABI layout | PASS |
| Native ELF security policy | PASS, including unsupported CPU rejection before entry |
| Native ELF layout | 9 alignment checks passed |
| Window UI | PASS |
| Scheduler pilot PIC contract | PASS |
| SECURITY3H3R1 fixture contract | PASS |

These existing checks cover stale request and runtime generations, late acknowledgements, acknowledgement without progress, decline and timeout handling, fixed fixture bounds, and lifecycle cleanup. No negative CPU guest was started because the combined input gate remained outstanding.

## Build and artifact identities

Candidate v3 manifest: `out/validation/security3h3r1/candidate-v3-manifest.json` (SHA-256 `3cea63e04ecdc02476fa05c8136290f0f4650a16da2d386cbf6d24aafa4ac551`). It records the dirty source snapshot based on commit `2ae3d68b2411d97bde2fa403c8adcbbc62afc9ad`, the exact diagnostic flags, source hashes, and the 52-file ESP tree.

| Artifact | SHA-256 |
|---|---|
| Diagnostic proof kernel | `89cb119b382e96cea7dd1d9382b6fe621e1d414c68688329ae5d235637685fb7` |
| Normal kernel | `c58ab3aa27064a58f702a5f785329687e2bfc683a64deb446a876ed7308c382c` |
| R1 pilot ELF | `740a6a83f52113466e74497c22da9eedaa9c8da0a0d930a82efc86648fa24dc6` |
| ESP tree | `0b8296a245cad1b8950cf81be869160e8309667309e62a21b9b85dad71dd3daa` |
| Serial log | `7187cf55bfc7fa510dff45919d2200d6798ae2e7fc97702b7715346fa1842539` |
| QMP transcript | `87ffda7a2bd86990676e38b17fa1b21369226c19c0e267a863241a92c2e77ae8` |
| Input dispatch evidence | `5c01c77fb4e670023989515b9060ade0b243dcf0c3296424561c0edc1cc2a839` |

The run directory also retains fresh VARS, launch arguments, QAC ownership and release records, QEMU diagnostics, serial marker offsets, input records, screenshots, and the machine-readable result. Earlier incomplete v1/v2 runs and the inherited SECURITY3H-3 evidence remain preserved under their original directories.

## Inherited SECURITY3H-3 evidence

SECURITY3H-3 previously qualified the cooperative Recovery UI, authorization and identity revalidation, request policy, decline behavior, acknowledgement, later progress, and cleanup with its cooperative fixture. That run delivered 49 QMP commands. It did not qualify the combined non-yielding scenario. The final v3 guest evidence above is fresh; the incomplete v1/v2 R1 attempts remain preserved alongside it.

## Limits

This result is specific to the fixed diagnostic fixture and AMD64 QEMU candidate. Native ELF remains kernel-privileged. Cooperative recovery still requires the application to reach a supported boundary. The keyboard path remains an outstanding architectural gate for desktop keyboard dispatch during synchronous non-yielding application execution.
