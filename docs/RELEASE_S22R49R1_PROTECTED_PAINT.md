# S22R49R1 protected Paint

The diagnostic F10 route launches the authenticated CPL3 Paint ELF. It provides
a 240 × 80 monochrome canvas, a 3 × 3 pen and eraser, interpolated dragging,
and clear. The toolbar and P, E and C select the corresponding actions.
Q or Escape closes the window. F deliberately faults the diagnostic task.
Each instance owns its canvas and window.

Production Paint and its launch route remain unchanged. The diagnostic is
opt-in. Shapes, fill, palette selection and file operations remain outside
this application. Arbitrary ELF admission, dynamic linking, general TLS and
SMP remain outside this phase.

The final ISO is the unchanged S22R49 diagnostic image with SHA-256
`81d767339e7e59fa5ac7d0ad54423f3ae8b2a0c7f52a57a5a5ae6ad322489593`.
The pinned Paint ELF SHA-256 is
`1ae4c607f5176ed83c631c9bedd6131e29cab949021fa47c6715145d658d1bb1`.
See the qualification report for the guest results and evidence locations.
