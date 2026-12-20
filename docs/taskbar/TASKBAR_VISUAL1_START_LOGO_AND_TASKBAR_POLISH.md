# TASKBAR-VISUAL1 — Start Logo Hover Animation and Taskbar Polish

**Outcome:** PASS for the native kernel desktop. The Start logo spin, Start button feedback, and menu open/close were verified in real guest pixels under QAC. The hosted Win32 compositor builds and is unit-covered, but its live visuals are **not** guest/screen-verified (see "Not verified").
**Branch:** `TASKBAR_IMPROVEMENTS` (local commit only; not pushed, not merged)
**Baseline:** `63034c507093a9f2d34c503312893245db98839b` (docs(taskbar): record final QAC snapshot)

## Summary

- The Start logo pinwheel makes one smooth turn when the pointer enters the Start button: 720 ms, quadratic ease-in for the first 30%, then cubic ease-out. The dot matrix to its right stays still, and the logo always comes to rest upright, bit-exact with the original artwork.
- Minor pointer movement inside the button never restarts a spin. A new spin needs the pointer to have been outside for at least 200 ms; leaving mid-spin lets the turn finish rather than snapping. Rapid exit and re-entry while spinning is ignored.
- The Start button has distinct idle, hover, pressed, active (menu open), active-hover, and active-pressed tones. Pressed dims the logo and nudges it down 1 px; there is no glow or flashing.
- Taskbar app buttons share the same state model:
  - They have hover, pressed, focused, and focused-hover/pressed tones, with a subtle 1 px top highlight on hover and a dark top line when pressed.
  - Focused windows get a full-width accent indicator.
  - Running-but-unfocused windows get a neutral indicator, shorter and dimmer when all of their windows are minimized.
- The animation is frame-paced (16 ms) and redraws only while a spin is active, plus one final upright frame. Pointer-driven redraws happen only when the visual state key changes, so an idle desktop does no extra work.
- Reduced motion turns the spin off: the native kernel uses the compile define `GXOS_REDUCED_MOTION`, and hosted uses Windows `SPI_GETCLIENTAREAANIMATION` or env `GXOS_REDUCED_MOTION=1`. guideXOS has no runtime reduced-motion setting yet.
- **Bug fix found during qualification:** clicking Start while the menu was open did not close it. The generic taskbar-press path (`desktop.cpp`, "Check for taskbar button clicks") cleared `s_startMenuOpen`, and the Start toggle further down then reopened it. That path now leaves the menu state alone when the press is on the Start button. This was pre-existing behavior on the baseline and was confirmed in guest run 2 before the fix.

## Design

| Piece | Where |
| --- | --- |
| Shared, freestanding C++14 core (integer-only; kernel builds with `-mno-sse`): easing, `StartLogoSpinAnimator`, `TaskbarPressTracker`, `DecideTaskbarButtonVisual`, `ComposeStartLogoFrame` (bilinear, alpha-weighted inverse rotation about the hub; angle 0 = exact copy) | `taskbar_visual_core.h` |
| Rotating-layer mask, hub (13.75, 15.0), and Q14 quarter-sine table, generated from `assets/Images/startmenubutton.png` (363 of 483 visible pixels rotate) | `tools/generate_start_logo_layers.py` → `kernel/core/include/kernel/start_logo_layers.h` |
| Native desktop: Start button drawing, pointer visual tracking, frame pacing in `tick()` | `kernel/core/desktop.cpp` |
| Native taskbar app buttons: visual states and indicators; `updatePointerVisuals` | `kernel/core/kernel_compositor.cpp`, `kernel/core/include/kernel/kernel_compositor.h` |
| Hosted Win32 compositor: a 16 ms `WM_TIMER` invalidates only the Start button rect, and the app buttons use the same state model | `compositor.cpp`, `compositor.h` |

The logo source (`kStartBtnImg`, 43×32) matches `startmenubutton.png` exactly (0 differing pixels out of 1376). The unused `_over` and `_down` PNG variants were left alone; pressed feedback is drawn instead.

The hosted build previously showed **no** Start logo, because `assets/start_button.bmp` does not exist. Hosted now draws the animated pinwheel centered in its square button. If that bmp is ever added, it is drawn statically as before.

## Verification

### Automated

| Check | Result |
| --- | --- |
| `scripts/run-taskbar-visual-core-test.ps1` (new: easing, spin entry/finish, exit, rapid re-entry, reduced motion, cancel, timer wrap, press/visual state, layer mask, frame composition) | PASS, 137 assertions |
| `run-taskbar-application-model-test`, `run-compositor-pointer-buttons-test`, `run-app-model-identity-test`, `run-appmodel-application-actions-test` | All PASS (re-run after the Start-close fix) |
| Full hosted `build.bat` | Success. `compositor.cpp` gives the same 8 warnings as the baseline. |
| Full AMD64 kernel (`mingw32-make -C kernel ARCH=amd64 SHELL=cmd.exe all`) | Success. Final `kernel.elf` SHA-256 `585DB14F31A8D04A1120029AA622FF75515F19F9B4A3D8335859955B5D0DAC2F`. Changed units add no new warnings and no libgcc division helpers. |
| UEFI bootloader (MSBuild Release x64) | Success, `BOOTX64.EFI` SHA-256 `04F52D6E1B269C126C252FF9B0840635D24D5D8A07BB5F9ED4736B746932DDE5` |
| `git diff --check` | Clean |

An offline spin render (`out/taskbar/VISUAL1/offline-spin-contact-sheet.png`) shows the pinwheel turning, the dots static, and the logo upright at both ends.

### Guest (QAC coordinator v2.0.0, development mode)

QEMU 11.0.0 ran with `-machine pc,usb=off -m 1024M -vga std -display none`, OVMF read-only, an isolated `fat:rw` ESP copy, `-net none`, and QMP for input and `screendump`. The desktop was 1280×800.

| Run | Reservation | Kernel | Result |
| --- | --- | --- | --- |
| 1 | `a624c8d6c273407fa858c150b4a1f52a` | `98B49176…986C7` | Input calibration only: bursts of 100 px QMP relative moves are mostly dropped, while 20 px steps every ~12 ms track 1:1. The driver was changed to use that pacing. |
| 2 | same reservation | `98B49176…986C7` | Spin, hover, exit, jitter, rapid re-entry, pressed, and menu-open all correct. Found the Start-click close bug. |
| 3 | `7b9fe846e6ad45dbbd153945a6af85de` | `585DB14F…DAC2F` | All 17 steps correct, including close via Start, reopen, and close by desktop click. |

Both reservations ended with QEMU exit code 0 and `QAC reservation released`.

Run 3 frames:
1. **01** Idle, logo upright.
2. **02–05** Hover tint, pinwheel visibly rotated mid-spin, dots still.
3. **06** At rest upright.
4. **07** Jitter, no restart.
5. **08** Exit returns to the idle tone.
6. **09** Rapid re-entry, mid-spin.
7. **10** Settled upright.
8. **11** Pressed: darker, logo dimmed, menu opened.
9. **12** Active-hover.
10. **13** Active, not hovered.
11. **14** Second Start click: menu closed, hover tone.
12. **15** Idle.
13. **16** Reopened.
14. **17** Desktop click: menu closed, idle.

Evidence is in `out/taskbar/VISUAL1/guest/` (gitignored): `run3/*.png`, `run3-contact-sheet.png`, `run3-start-button-sheet.png`, `run2-taskbar-contact-sheet.png`, `qmp_visual1_driver.py`, `candidate-manifest.json`, `qac-run.log`, and `qac-run1-2.log`.

A set of concentric blue outline rectangles appears mid-screen in every guest frame, including idle frames from before any input. It is unrelated to this change and is not investigated here.

## Not verified

- **Hosted live visuals.** Hosted hover uses the real Windows cursor (`GetCursorPos`), so checking it would mean moving the user's pointer. It was left to build plus unit coverage.
- **Native app-button hover/pressed/focused tones in the guest.** No app was launched during the guest runs. The state logic is unit-tested, and the code is the same model that drives the verified Start button.
- **Other layouts and themes.** Vertical dock, compact mode, and the sci-fi theme were not exercised in the guest.
- **The legacy hosted framebuffer path** (`renderToFramebuffer`, which draws an "S" placeholder Start button) is out of scope and unchanged.
- **The hosted Start-click close path** was not changed and was not checked for the same issue.

## Environment notes

- Mbed TLS was missing from this worktree. A copy from the sibling checkout `D:\dev\guideXOSServer\third_party\mbedtls` was placed at `third_party/mbedtls` (gitignored) and verifies against this branch's lock (4.1.0 / TF-PSA 1.1.0, 3 patches).
- The kernel makefile recipes are CMD-style, so `SHELL=cmd.exe` is needed when invoking `mingw32-make` from a POSIX shell.
- The QAC CLI was used from `D:\dev\QAC\src\GuideXOS.QAC.Cli\bin\Debug\net10.0-windows\`.
