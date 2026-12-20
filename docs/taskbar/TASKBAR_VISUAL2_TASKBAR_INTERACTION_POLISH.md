# TASKBAR-VISUAL2 — Taskbar Interaction Polish

**Outcome:** PASS for the native kernel desktop. In real guest pixels under QAC, the following were all verified: button hover, focus, and minimize/restore transitions, and the Start menu open/close transition. The hosted Win32 tooltip change builds but was **not** verified on screen (see "Not verified").
**Branch:** `TASKBAR_IMPROVEMENTS` (local commit only; not pushed, not merged)
**Baseline:** `70fa7403` (TASKBAR-VISUAL1)

## What changed

| Area | Behaviour |
| --- | --- |
| App button hover | Hover eases in over 90 ms and out over 160 ms, for the fill and the 1 px top highlight. Pressed feedback stays immediate. |
| Focus indicator | When focus moves, the focused button's fill and bottom bar ease to the accent over 150 ms. The button losing focus eases back to the neutral running look. |
| Minimize / restore | The bottom bar shrinks and dims over 200 ms when every window of an app is minimized, and grows back on restore. Both changes also show a soft highlight that fades over 320 ms. |
| Pinned vs running | The bottom lane now has one meaning for pinned and unpinned entries alike: no bar means not running, a short dim bar means minimized, a neutral bar means running, and an accent bar means focused. The window-count badge and the pin marker share one right-hand slot, and the label is shortened so it no longer runs under them. The attention dot sits beside the count badge instead of covering it. A progress bar sits just above the indicator lane, so running and focus state stay readable during long operations. |
| Start menu | The menu fades in over 150 ms while rising 10 px from the taskbar side. Closing fades it out over 100 ms while sliding back. The slide follows the dock edge (bottom, top, left, or right). Input routing and hit testing still switch immediately; only drawing is shaped. |
| Tooltips (hosted only; the native desktop has none) | Tooltips appear after a 500 ms rest on one entry. Moving to another entry restarts the delay. A pressed button, an open taskbar menu, an open Start menu, or an open context menu hides the tooltip. A running entry whose hover preview is shown gets no tooltip, because the preview already lists its windows; before this change both were drawn on top of each other. Tooltips open away from the dock edge (they used to clamp to the top-left on top or side docks), and use the same surface and border as the hover preview in every theme. |
| Reduced motion | `GXOS_REDUCED_MOTION` (native) makes every transition immediate. The tooltip delay is unaffected. |

## Design: no animation framework

All new logic lives in the existing freestanding header `taskbar_visual_core.h`. It is C++14, integer-only, and allocation-free, so the kernel and hosted builds share it.

- `VisualTween` eases a 0..256 level with cubic ease-out. A reversal starts from the current value and takes only the remaining distance's share of the duration. Quickly moving the pointer in and out therefore turns around smoothly instead of jumping.
- `TaskbarButtonTransitions` is a fixed table of 40 slots holding hover, focus, minimized, and pulse levels.
  - Native taskbar buttons are rebuilt from window state every frame, so slots are keyed by a stable identity: an FNV-1a hash of the canonical app id, or the window id when there is none.
  - A button seen for the first time starts at its current state, so nothing animates at boot or app launch.
  - Slots for buttons that disappear are released.
  - If the table is ever full, buttons simply draw without animation.
- `StartMenuTransition`, `StartMenuSlideOffset`, and `ApplyMenuTransition` handle the menu. The desktop saves the pixels behind the menu rectangle, draws the menu, and then blends and shifts it in place over the saved copy.
  - Pixels are copied in an order that reads each one before it is overwritten.
  - The scratch buffer comes from `new[]`, grows only when needed, and is used only during a transition.
  - Without a back buffer or memory, the menu appears and disappears as before.
- `TaskbarTooltipTimer` holds the hover delay, which can be tested without a display.

Frame pacing reuses VISUAL1's tick hook in `kernel/core/desktop.cpp`, renamed `advance_taskbar_animations()`:
- It runs at 16 ms frame spacing while the spin, a button transition, or the menu transition is active.
- It draws one settled frame when they finish.
- When nothing is changing it requests nothing, so an idle desktop does no extra work.

The hosted tooltip uses a one-shot `WM_TIMER` that fires when the delay elapses; it does not poll.

## Files

- `taskbar_visual_core.h`: new transition helpers (end of file).
- `kernel/core/kernel_compositor.cpp`, `kernel/core/include/kernel/kernel_compositor.h`:
  - Button drawing uses the transition levels and the unified indicator lane and badge slot.
  - New `setVisualTime`, `visualsAnimating`, and `setReducedMotion`.
- `kernel/core/desktop.cpp`:
  - `advance_taskbar_animations()`.
  - `draw_start_menu_animated()` with the backdrop buffer.
  - Clock hookup before `drawButtons()`.
  - Reduced-motion wiring.
- `compositor.cpp`, `compositor.h`: hosted tooltip delay, placement, and theme.
- `tests/taskbar_visual_core_test.cpp`: new VISUAL2 tests.

## Verification

### Automated

| Check | Result |
| --- | --- |
| `scripts/run-taskbar-visual-core-test.ps1` | PASS, 232 assertions (95 new). Covers easing and blending, tween reversal and wrap, button table (first-sight snap, pulse on minimize/restore only, slot release, reduced motion, table exhaustion), menu transition and slide directions, in-place menu compositing (alpha 0/128/256, all four shift directions, pixels outside the rect untouched), and tooltip delay/suppression/restart. |
| `run-taskbar-application-model-test`, `run-compositor-pointer-buttons-test`, `run-app-model-identity-test`, `run-appmodel-application-actions-test` | All PASS |
| Full AMD64 kernel (`mingw32-make -C kernel ARCH=amd64 SHELL=cmd.exe all`) | Success. `kernel.elf` SHA-256 `169AF1EBD0C1F1942CDB15A5C66E51436ECDBEFAA4ACA0A7839CA799D8604793`. Only the 18 `desktop.cpp` warnings that were already there; none from the changed code. |
| Full hosted `build.bat` | Success (`guideXOSServer.exe` SHA-256 `55FCF1BCF81C4FCBF465F728B248EA94784113F22B211895789AE0C9EF34A002`). `compositor.cpp` warnings are identical to the VISUAL1 build log: 6 unused-function/variable warnings that were already there, none in the changed code. |
| `git diff --check` | Clean |

### Guest (QAC v2.0.0, development mode)

The guest ran under reservation `b1426f087b6041dbb68707a3ce967d43` (QEMU PID 1844, QEMU 11.0.0). It used the same machine arguments as VISUAL1, with an isolated `fat:rw` ESP copy carrying the new kernel and the VISUAL1 bootloader `04F52D6E…DDE5`, at a 1280×800 desktop. The reservation was briefly queued behind another session's acceptance lane before launch. QEMU exited with code 0, and QAC logged `QAC reservation released`.

| Phase | What was checked | Result |
| --- | --- | --- |
| A | Start menu open: 4 captures within ~35 ms of the click, then settled. Close: 3 captures, then settled. | Opening frames show the menu partly transparent and a few pixels low, rising into place. Closing frames show it fading and sliding down. The settled frames match the original menu, and the closed frame is the clean desktop. |
| B | Calculator button hover in/out, minimize, restore | Sampled fill on hover in: (70,100,150) → (76,107,158) → (78,110,162). Hover out eases through (73,104,155) back to resting. Minimize: pressed tone, then a highlight (69,79,100) → (66,72,89) settling at (64,69,84), with the bar shrinking to the short dim bar. Restore: highlight (81,112,162) settling at (78,110,162), with the full accent bar back. |
| C | Retry of a second launch | The Start menu switches to its Recent Programs view after a launch, so the earlier click hit an empty row. This is existing behaviour, not a regression. |
| D | Notepad launched via All Programs | Two buttons: Calculator with the neutral running bar, Notepad with the accent bar and focused fill. |
| E | Focus switching between the two buttons | Newly focused bar (110,154,214) → (102,159,234) → (100,160,240). The button losing focus goes (123,146,179) → (130,141,159) → (132,140,154). Both settle exactly on the VISUAL1 tones. |

Evidence is in `out/taskbar/VISUAL2/guest/` (gitignored): `phaseA-sheet.png`, `phaseB-taskbar-sheet.png`, `phaseC-sheet.png`, `phaseE-taskbar-sheet.png`, per-frame PNGs under `phase*/`, `steps-log.txt` timestamps, `qmp_cli.py`, `candidate-manifest.json`, and `qac-run.log`.

## Not verified

- **Hosted tooltip on screen.** Hosted hover follows the real Windows cursor, so checking it would mean moving the user's pointer. It builds and the timer logic is unit-tested.
- **Hosted button transitions.** These were not added. The hosted taskbar repaints the whole client area through GDI, and hosted visuals can't be checked without the user's pointer, so this milestone kept hosted changes to tooltips.
- **Other layouts.** The vertical dock, top dock, compact mode, and sci-fi theme were not exercised in the guest. The menu slide direction for those docks is unit-tested.
- **Reduced-motion build.** No `GXOS_REDUCED_MOTION` kernel was built.
- **Window animation.** The window itself still disappears and reappears instantly on minimize/restore; only the taskbar feedback was added. A window zoom animation would need compositor work beyond this milestone.
- **Native preview timing.** The native hover preview, the native counterpart of a tooltip, still opens immediately. Its timing is covered by existing preview tests and was left unchanged.
