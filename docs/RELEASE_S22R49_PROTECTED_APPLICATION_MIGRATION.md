# S22R49 protected Paint migration

## Selection

Paint is an existing desktop drawing application. Its production implementation is in
paint.cpp and paint.h. The source defines pencil, brush, eraser, shape and fill
tools, a palette and canvas state. The protected diagnostic implements a bounded
brush, eraser and clear operation with a private monochrome canvas. Mouse dragging
interpolates strokes. The toolbar selects the pen, eraser or clear action. P, E
and C provide the same controls from the keyboard. Q or Escape closes the window.
F deliberately faults the diagnostic task to exercise cleanup.

The protected canvas is 240 by 80 pixels within a 240 by 96 client area. Shape
tools, flood fill, palette selection, file operations and the legacy theme are
outside this diagnostic scope. Production Paint remains unchanged.

## Launch and authority

The normal desktop Paint route remains the existing AppManager route. The opt-in
S22R49 diagnostic profile assigns F10 to com.guidexos.paint. F11 remains the
Calculator shortcut in the separate S22R47 profile. The application profiles
are exclusive because the existing admission contract pins one diagnostic ELF
per build. F12 retains the existing PacMan route. The default build contains no
Paint diagnostic shortcut.

The manifest in tests/fixtures/s22r49/manifest.json pins the ELF identity and
requires WindowAccess only. Each task has private code, data and stack pages,
a guard page, and a process-owned window token. Uploads use at most 512 bytes
per call. The kernel validates ownership, geometry and user mappings. Resource
reads and diagnostic writes remain ungranted. The diagnostic uses no filesystem
services. The fixed ELF format retains W^X, supervisor mappings and authenticated
admission. Dynamic linking, arbitrary ELF admission, general TLS and SMP remain
outside the contract.

## Reproduction

Run python tests/fixtures/s22r49/build.py <isolated-output-directory> to
reproduce and verify the pinned ELF. Run test_paint.py with that ELF and
Unicorn installed for the hosted application checks. The diagnostic build requires
the existing protected-window profile and the S22R49 Paint flags. See
QUALIFICATION_S22R49_PROTECTED_APPLICATION.md for the build and guest results.
