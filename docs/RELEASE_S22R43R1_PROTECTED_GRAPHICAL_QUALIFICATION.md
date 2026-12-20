# S22R43R1 protected graphical qualification

**Outcome** `S22R43R1_PROTECTED_GRAPHICAL_APP_PARTIAL`

**S22R42** `S22R42R1_PROTECTED_WINDOW_RUNTIME_PARTIAL`

## Provenance

The clean starting branch `codex/s22r43` was at
`12e6f57fedde45aeaefc46d598daf48df6af328d`. The isolated branch is
`codex/s22r43r1`. Main remains at
`798ba6aa64aa510e293937c2088c6495864942e4`.
The S22R43 recovery bundle verified with complete history and all 80
inventory entries matched their sizes and SHA-256 hashes. The separate
S22R42R1 candidate bundle and all 79 inventory entries also verified.

The tally ISO SHA-256 is
`4f1a74b6c573e2b2172ce6dde633e2fb11ccdd2bfe446d3d9bfea85969b2cab1`.
Its build source is `b79516b2d274e10a7905a811485daf158d666c87`.
The clean build receipts identify the diagnostic flags and toolchain.
The default kernel and loader match their successful build receipts.
The default kernel flags contain only the public preview security
profile. The embedded UEFI image and all 16 reported FAT files were
verified again.

The S22R42R1 candidate SHA-256 is
`6dfa1937f16568069977b6829d2457411ae340e8ab6f12afb3a8f2b155938e2f`.
Its build source is `f86a0c53fda027461477f78baeb17bf8d120daeb`.
Neither binary was changed during qualification.

## Results

Both processor profiles demonstrated movement, exposure, focus,
independent instances, titlebar cancellation, fault cleanup, close and
relaunch. Counter screenshots decode to the expected values. Separate
legacy runs exercise File Explorer alongside the protected application.
PIT heartbeats and desktop redraws continued during the runs.

Cross-owner denial was observed in the kernel lookup check during
second-window creation. The pinned applications do not issue a window
operation without a grant. Hosted denial tests passed, but guest
grant-denial coverage remains open. Cleanup completed for the tested
tasks, and the cleanup path checks owned handles. Complete numeric
before/after counts for surfaces, queues, mappings and task resources
were unavailable. The accounting gate remains open.

See [Tally Counter qualification](QUALIFICATION_S22R43R1_TALLY_COUNTER.md)
and [S22R42 status](QUALIFICATION_S22R42R1_S22R43R1_UPDATE.md) for gate
details. Acceptance remains partial for each binary.

## Regression and managed execution

All 18 hosted checks passed on the unchanged runtime source, including
the protected ELF, execution, services, launch policy, window,
processor-state, scheduler, exception and security contracts and the
counter instruction test. The successful default and diagnostic build
receipts were verified against their kernel and loader hashes.

QAC 2.0 reported healthy admission. Every retained run used a fresh
reservation, verified the live executable and start time, and released
its reservation after the owned guest exited. No historical quarantine
record was modified. Failed input-driver attempts remain in the
external evidence directory. They were resolved by reading the actual
guest cursor position and correcting taskbar focus selection.

The final census at 2026-12-20 20:27:06 UTC showed zero QEMU processes,
zero foreign processes, zero managed sessions, zero queued reservations
and zero blocked reservations. The coordinator remained online.

## Delivery

The external delivery contains the unchanged ISOs, build receipts,
hosted logs, per-profile serial and QMP logs, screenshots, summaries,
SHA-256 inventory and verified complete recovery bundle. Writable guest
data copies are excluded. The branch contains the qualification
drivers, reports and selected screenshots and serial excerpts under
`docs/evidence/s22r43r1`. The screenshot manifests identify the source
PPM and derived PNG hashes. No S22R44 work was started.
