# Stellar Navigator SN11R6 ecliptic projection

**SN11R6_ECLIPTIC_PROJECTION_ACCEPTED**. Phase remains SN11.

## Baseline and scope

The checkout began on `STELLAR_NAVIGATOR` at
`20ffc5717942295cf95dc614acacea72aa79ad9e`, with a clean worktree and one
local commit ahead of the local tracking reference. No fetch, push, merge or
history rewrite was performed. The accepted SN11R5R1 report and SN11R4 report
were reviewed. The accepted SN11R5 candidate at
`E:\bkup\artifacts\SN11R5_20261219\candidate-r1` was verified against its
pinned checksum list before reuse. Historical candidates and guest evidence
remain intact.

## Coordinate pipeline

`ephemeris_core.cpp` authenticates the DE440s asset and evaluates geometric
Type 2 Chebyshev segments in J2000 barycentric kilometres at ET/TDB seconds
past J2000. The index resolves intermediate centers to SSB, including Earth
and Moon through NAIF 3. The source frame corresponds to SPICE J2000.
The evaluator and its record cache are unchanged.

The viewer retains those SSB vectors. Overview subtracts the Sun (10), while
Earth–Moon Focus subtracts the Earth–Moon barycenter (3) at the same epoch.
The selected display transformation is applied to the resulting double
precision relative vector before the existing equal-scale X–Y screen
projection. Positive Y points up. Marker visibility, overlap selection and
segment clipping retain the existing rules. The numerical panel continues to
show the selected target's J2000 equatorial SSB coordinates in km and its
NAIF ID. The map labels its frame and origin separately.

The fixed mean obliquity is IAU 1976 J2000, 84381.448 arcseconds, or that
value times pi / (180 × 3600) radians. The convention is documented by
[JPL astronomical parameters](https://ssd.jpl.nasa.gov/astro_par.html) and
the [Horizons manual](https://ssd.jpl.nasa.gov/horizons/manual.html).
The equatorial-to-mean-ecliptic rotation is
`(x, cos(e) y + sin(e) z, -sin(e) y + cos(e) z)`. The inverse negates the
sine. Non-finite inputs and non-finite results are rejected. There is no
date-dependent precession or nutation.

## Controls, trails and playback

The projection button and `P` toggle equatorial and J2000 mean ecliptic.
The map label identifies the active frame and the button names the next
frame. Switching redraws immediately and preserves target, displayed epoch,
mode, trail duration, direction, rate and playing state. Reset via `R` or
the button restores Earth 399, ET/TDB zero, Overview, equatorial, trails off,
paused forward playback at one TDB day per real second.

The trail owns 129 double precision relative equatorial samples. Each
sample evaluates its origin at its own epoch, including the moving Focus
origin. The trail key contains context, target, epoch, duration and mode.
Projection is deliberately absent from the key. A switch retains the
samples and transforms endpoints during drawing. There is no persistent
screen-geometry cache to invalidate. A changed key triggers the existing
bounded trail build, and a failed or out-of-coverage build is never published
as a connected trail. Past and future colors remain distinct. Focus retains
its existing duration restrictions.

Playback retains the SN11R5 clock, publication and coverage behavior. A
projection action does not re-anchor the clock or evaluate DE440s. Markers
share the published frame epoch and trails share its anchor. Native tests
instrumented reads and trail generations across switches. Guest logs verify
the displayed epoch and state at switching. Direct guest cache-hit counts
were not measured.

## Independent validation

The fixture generator uses SpiceyPy/CSPICE `pxform("J2000", "ECLIPJ2000", 0)`
for the basis matrix and `spkpos` with `NONE` aberration correction in
J2000 and ECLIPJ2000 for relative positions. The source is the pinned
DE440s SPK with SHA-256
`c1c7feeab882263fc493a9d5a5b2ddd71b54826cdf65d8d17a76126b260a49f2`.
The native fixture covers six targets, two origins and seven epochs
(0, ±17280, ±604800 and ±31536000 seconds), giving 84 position cases.
It also checks inverse rotation, norm, zero, non-finite rejection, clipping,
trail endpoints, state preservation and reset. The basis tolerance is
2e-15 for unit vectors, allowing several double-precision rounding steps.
The round-trip and norm checks use 4e-12 for a vector of magnitude about
1.1e4. Position comparisons retain 0.0005 km per axis.

Native tests passed **227/227**, including the existing coverage. Maximum
native ecliptic axis error was 1.78814e-7 km. Hosted Release tests passed
**323/323**. The static AMD64 ELF build and relocation contract passed.

The guest reference script independently calls CSPICE on the serial
records, using the logged origin, target, frame and epoch. All **100**
projection comparisons passed. Maximum absolute errors in km were

| X | Y | Z |
| --- | --- | --- |
| 5.96046e-7 | 4.76837e-7 | 4.47035e-7 |

The separate existing playback SSB check passed at the same 0.0005 km
tolerance, with maximum error 0.000456482173 km. The SSB panel's three-decimal
display limits that comparison's precision.

## Performance and memory

The optimized hosted rotation microbenchmark measured about 3.04 ns per
vector and 447 ns per 129-vector trail. These include the benchmark sink
and exclude ephemeris evaluation, clipping and rendering. A hosted warm
Jupiter frame/trail update was about 34 microseconds. These measurements are
host dependent and do not predict guest frame rate.

The sampled guest playback records show trail build times of 540–690 ms
and frame evaluation times up to 90 ms. The 200 ms publication lattice
does not establish smooth 5 Hz rendering under emulation. The clock retains
the existing bounded catch-up behavior.

The only new persistent viewer field is the projection enum, four bytes
before any structure padding. No additional sample arrays, heap allocations
or unbounded caches are introduced. The segment transform uses two local
three-double vectors (48 bytes), and point mapping uses three (72 bytes).
Diagnostic logging uses a 384-byte line and 48-byte formatting buffer on the
stack, with other small locals and compiler-generated call frames. Existing
hosted sizes were 26744 bytes for AppData and 67888 bytes for the ephemeris
context. Exact guest stack high-water usage was not measured.

## Candidate and integrity

The accepted candidate is
`E:\bkup\artifacts\SN11R6_20261222\candidate-r3`.
All 46 entries in `SHA256SUMS.txt` were verified against actual file bytes
before and after qualification. The staged ESP and raw disk contents were
verified. The source disk remained unchanged. Earlier incomplete packaging
attempts and the preceding guest runs were preserved.

| Artifact | SHA-256 |
| --- | --- |
| Native ELF | `21a8a30176daccd68e0773d78f36a853008dc537dc95fb2a697c04b1d36e166c` |
| Kernel | `759d03f90ec167f0245bd41acf35ca586ca63de3eac775cac60d1d1557421faf` |
| App manifest | `5c0f836f2b82fcde4561b63da6cbbc09b43de7be28364dab5f3910c431610cee` |
| DE440s resource | `d52b91573c29e6a4e5b6dc19c4af4d9747f6da2122f5b3aff4503684a96d2c0a` |
| UEFI bootloader | `07e5350656e93e28f30cda66bbb924aef7d3d7053498547b27cc469b88d21783` |
| Raw disk | `726d44dbf50ed17a8ea975876320f20acce8315d36348ab592cb9935622d91ae` |
| SHA256SUMS.txt | `7592f750524d697d35fb2e8d72811b0a1d93f795374175353c5f77bc1b110070` |

The executable handoff is `candidate-r3\run-acceptance.ps1`. It supports
`-VerifyCandidateOnly` and uses the established exclusive QAC coordinator.
The source runner is `scripts/run-stellar-navigator-sn11r6.ps1`.

## Authentic guest qualification

The authoritative result is
`E:\bkup\artifacts\SN11R6_20261222\qac-acceptance\qemu\20261222T192522333\acceptance-result.json`.
The same directory contains serial logs, QMP transcripts, input events,
screenshots, candidate verification and `projection-cspice.json`.
Reservation `ae9576645ada4d38bbe13f5399f0f183` was released after its managed
child exited. The coordinator reported zero reservations and zero managed
sessions. The guest used a disposable disk copy.

| Gate | Result |
| --- | --- |
| A | Passed. Native launch, authenticated resource, rendered default equatorial view, paused state and input readiness. |
| B | Passed. Ecliptic label, Sun-relative geometry and markers, readable controls. |
| C | Passed. Independent Earth, Moon and Jupiter comparisons in both frames and local Moon comparisons. |
| D | Passed. Keyboard and geometry-verified mouse switches retained target and epoch. Native read counters confirmed sample reuse. |
| E | Passed. Jupiter Overview and Moon Focus trails, 129 samples, origin 3 in Focus and clipped geometry. |
| F | Passed. Forward and reverse playback, active switching, pause and speed controls. |
| G | Passed. Keyboard and mouse Reset during playback, correct Earth coordinates and defaults, close/reopen/close and responsive desktop. |

Screenshots from the final run

- [Equatorial Overview](E:/bkup/artifacts/SN11R6_20261222/qac-acceptance/qemu/20261222T192522333/stellar-navigator-open.png)
- [Ecliptic Overview](E:/bkup/artifacts/SN11R6_20261222/qac-acceptance/qemu/20261222T192522333/projection-ecliptic-overview.png)
- [Ecliptic Jupiter trail](E:/bkup/artifacts/SN11R6_20261222/qac-acceptance/qemu/20261222T192522333/projection-jupiter-trail.png)
- [Ecliptic Moon Focus](E:/bkup/artifacts/SN11R6_20261222/qac-acceptance/qemu/20261222T192522333/projection-moon-focus.png)

An earlier guest attempt exposed cursor localization during playback redraw.
The harness now positions the cursor while paused and resumes before the
real mouse click. The final run passed without a production binary change.
No smooth 5 Hz rendering or direct guest cache-hit count is claimed.
