# SN11R3R3 guest qualification

Outcome **SN11R3_POSITION_VIEWER_ACCEPTED**. Phase remains SN11.

## Evidence

The successful QAC run is at
`E:\bkup\artifacts\SN11R3_20261218\qac-acceptance\qemu\20261218T212853199`.
The acceptance result, serial log, QMP transcript, screenshots and reservation
records are in that directory. PNG copies of the Overview, Focus, cursor,
Reset and individual target screenshots accompany the original PPM files.

The exclusive reservation completed, QEMU exited with code zero, and the
reservation reached its released terminal state. The source disk was verified
unchanged after the attempt. Earlier occupied-lane attempts left foreign
sessions untouched.

## Candidate and provenance

The starting branch was STELLAR_NAVIGATOR at
`f8bc14009a0a6b689a2fe3cf44dfaab58cda9895`, with a clean worktree.
Candidate-r1 passed all 43 SHA-256 entries. Its native ELF matches the
committed `Apps/StellarNavigator/bin/amd64/stellarnavigator.elf` at that
commit. The same commit includes the viewer source and projection tests.
The candidate identity was taken from SHA256SUMS and candidate verification
records. The embedded build-identity file is stale. No production rebuild
was performed.

| Artifact | SHA-256 |
| --- | --- |
| Native ELF | 622e0f43824562d5db609322867888d2fd2a1ff742a955365c44dce382f120f3 |
| Kernel | 759d03f90ec167f0245bd41acf35ca586ca63de3eac775cac60d1d1557421faf |
| Raw disk | a0a943b7a5efdae9dff819f4ff24c84f0f04b3d5492cb55fbcc5e3fecac2c517 |
| Dataset | d52b91573c29e6a4e5b6dc19c4af4d9747f6da2122f5b3aff4503684a96d2c0a |

## Mouse diagnosis

The previous QMP transcript records relative X=-44 and Y=-111, followed by
left down and up. The native loader logged both transitions. It did not log
their coordinates, so the original click location and precise failure boundary
cannot be established retrospectively. The PS/2 driver clamps each packet
to 50 pixels, which makes a single large relative movement unreliable.
The old runner also omitted the X delta from its input summary.

The corrected run measured a 1280x800 framebuffer and window origin
(320,160). The title bar is 24 pixels, placing the client origin at (320,184).
The rendered Reset rectangle is client (230,91,92,30), or desktop
[550,642) x [275,305). The runner verifies the panel edges and locates the
desktop cursor in QEMU screendumps. Relative moves are limited to 32 pixels
and the cursor is remeasured before the click.

QMP acknowledged the movement and left transitions. The cursor was observed
at (596,290), equivalent to client (276,106). Native window down/up records
were observed. The existing application checks the left-down event against
the same Reset rectangle used for drawing and calls the shared reset helper.
The resulting Earth record establishes invocation and state transition.
The application does not emit a separate hit-test trace, so hit recognition
is established by geometry, source and the resulting state.

Earth NAIF 399 at ET/TDB zero reported
(-27566740.483, 132361381.154, 57418653.286) km. Each component passed the
0.0005 km independent CSPICE tolerance.

## Gates

- A passed root VFS, native ELF, authenticated DE440s, rendering and input readiness.
- B passed Overview visual review and projection tests. Sun-relative J2000 X/Y
  uses equal scale. Overlapping targets remain selectable in the legend.
- C passed keyboard switching to Earth–Moon Focus and back. The Focus
  screenshot shows the separated Moon and Earth region.
- D passed six independent numerical comparisons. Individual target screenshots
  show the corresponding legend highlight and map marker. The six-target
  screenshots were visually reviewed for selection and mapping.
- E passed forward/backward 86,400-second steps in Overview and Focus.
- F passed keyboard and genuine PS/2 Reset from Moon, nonzero epoch and Focus.
  Both restored Earth, zero epoch and Overview.
- G passed normal close, desktop input, supported desktop launch, second
  rendering and close, and desktop stability checks.

## Verification

Native tests passed 47/47, hosted Release passed 323/323, and the runner
self-test passed. Hosted compilation emitted the existing xUnit2002 warning.
Only the acceptance runner and cursor measurement helper changed.
The screenshot helper expects the centered native window and current panel
color, and fails closed if the geometry cannot be verified.
No push or merge was performed.
