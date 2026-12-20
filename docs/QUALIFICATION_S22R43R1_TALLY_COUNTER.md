# S22R43R1 Tally Counter qualification

Outcome `S22R43R1_PROTECTED_GRAPHICAL_APP_PARTIAL`.

The final diagnostic ISO is `S22R43-TALLY-NOT-PUBLIC.iso`, SHA-256
`4f1a74b6c573e2b2172ce6dde633e2fb11ccdd2bfe446d3d9bfea85969b2cab1`.
Its clean build source is `b79516b2d274e10a7905a811485daf158d666c87`.
The build used the S22R36 and S22R38 diagnostics, S22R40 viewer,
S22R42 windows and S22R43 tally flags with the public preview security
profile. The pinned application SHA-256 is
`64bfd68fc37c5db19b13be68adc05a5bc7b1beec0d6bf3504d1d477654f47484`.
The binary is unchanged throughout these runs.

## Guest gates

| Gate | FXSAVE | XSAVE | Evidence |
| --- | --- | --- | --- |
| A. Movement and exposure | Pass | Pass | Moved upper window, exposed lower window and refocused it |
| B. Cancellation | Pass | Pass | Titlebar close, task cleanup, surviving counter advances |
| C. Grant denial | Partial | Partial | Cross-owner lookup denied; no guest operation without a window grant was exercised |
| D. Legacy interaction | Pass | Pass | Separate File Explorer focus, mouse selection and keyboard navigation runs |
| E. Resource accounting | Partial | Partial | Cleanup completes; full before/after surface, queue, mapping and task counts were not exposed |
| F. Counter | Pass | Pass | Bitmap digits verify increment, decrement, reset, mouse increment, independent state and relaunch |

The screenshot verifier decodes the pinned 5 by 7 glyphs from the
framebuffer. The first instance advances through 001, 002 and 003 while
the second begins at 000 and advances independently to 001. Fault and
normal close each have serial cleanup evidence. PIT heartbeats and
desktop rendering continue during interaction.

The kernel logged cross-owner denial from its own lookup check during
second-window creation. The pinned tally does not issue an ungranted
window syscall. Hosted tests cover grant denial and invalid buffers.
Task cleanup retires owned windows and checks owned handles. The guest
does not emit a complete numeric baseline for every requested resource
class, so the full accounting gate remains open.

## Evidence

The delivery contains per-profile summaries, serial and QMP logs,
screenshots and the counter verification output. Each run uses a fresh
QAC reservation, verifies the recorded executable and start time against
the live process, and quits only its identified guest. The original
data image is copied for each run.
