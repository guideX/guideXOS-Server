# SN11R4 ephemeris trails

**SN11R4_EPHEMERIS_TRAILS_ACCEPTED**. Phase remains SN11.

## Baseline

The starting worktree was clean on `STELLAR_NAVIGATOR` at
`2d283b38763cd9ee008fda9fc92a5d3086ab8c61`, one commit ahead of the local
`origin/STELLAR_NAVIGATOR` tracking ref. The verified SN11R3 candidate remains
at `E:\bkup\artifacts\SN11R3_20261218\candidate-r1`. All 43 entries passed
verification. The SN11R3R3 acceptance record identifies the successful guest
run at `qac-acceptance\qemu\20261218T212853199` under its artifact root.
The new baseline bundle includes the local-only commit and passed
`git bundle verify`. No push or merge was performed.

## Sampling and frames

The viewer uses the authenticated SNEPH04B DE440s evaluator. The six selectable
IDs remain Sun 10, Earth geocenter 399, Moon 301, Earth–Moon barycenter 3,
Mars system barycenter 4 and Jupiter system barycenter 5. Earth and Moon
resolve through 3 to SSB. The evaluator retains double precision throughout.

Overview samples `TargetSSB(t) - SunSSB(t)`. Focus samples
`TargetSSB(t) - EarthMoonBarycenterSSB(t)`, with the barycenter evaluated at
each sample epoch. Current markers use the same origin at the display epoch.
Both views project J2000 equatorial X/Y, with positive Y upward and equal
kilometres per pixel. Overview radius is 1e9 km and Focus radius is 500,000 km
over half the shorter viewport dimension. Distant targets retain the local
scale and are clipped. The numeric panel continues to show SSB coordinates.
The Sun is stationary in Overview.

The Trail button or T cycles Off, 7, 30, 365 and 1,826 days **on each side**
of the selected epoch. Each trail has 129 samples, including the current epoch
at index 64. Samples are evenly spaced over 64 intervals per side. Cyan
segments precede the current marker and amber segments follow it. The renderer
clips each segment and never connects the last sample to the first. The
selected target alone is drawn. Focus offers 7 and 30 days to resolve lunar
motion. Switching into Focus with a longer duration selects 30 days.
Reset restores Earth, ET/TDB zero, Overview and Trail Off.

## Bounds and ownership

The complete requested interval must fit the intersection of the target and
origin center-chain coverage. For the bundled data the indexed bounds are
−4,734,072,000 through +4,735,368,000 ET/TDB seconds. Invalid requests and
read failures discard the published sample count. The UI reports the failure
and draws no partial trail.

One static application-owned trail and one fixed coefficient-record cache
use 23,128 bytes together on AMD64. There is no dynamic trail allocation or
allocation failure path. The existing evaluator context and its 64 KiB hash
scratch remain separately owned. The record cache has at most one record per
indexed segment, with 16 slots maximum. It is cleared on initialization and
shutdown. The trail key includes the authenticated context, target, epoch,
duration and view/origin. Changes invalidate the published trail. Paint and
unchanged keys reuse the samples. Each event-loop pass evaluates at most four
samples and polls input between batches. The bare-metal file reader retains
its resource handle and seeks as needed. No second ephemeris engine is used.

## Qualification

- Native suite 77/77, including the original 47 checks.
- Hosted Release 323/323, with the existing xUnit2002 warning.
- Static AMD64 ELF alignment and relocation contract passed.
- Runner self-test and complete candidate verification passed.
- Fourteen samples across both origins, all six targets and multiple epochs
  matched independent CSPICE `spkpos` results to 0.0005 km per axis.
  The fixture was generated from the SHA-256-verified [NAIF `de440s.bsp`](https://naif.jpl.nasa.gov/pub/naif/generic_kernels/spk/planets/de440s.bsp)
  using `tests/make_trail_reference.py`.
- One hosted extended Jupiter measurement took 847 µs and 244 record reads
  with a cold coefficient cache. Timing depends on the host and filesystem.
  Repeated projection and same-key reuse performed zero ephemeris reads.
  Guest generation time was not independently measured.

## Candidate and evidence

Candidate `E:\bkup\artifacts\SN11R4_20261219\candidate-r5` has 46 verified
checksum entries. The executable handoff is `run-acceptance.ps1` in that
directory. The repository equivalent is
`scripts/run-stellar-navigator-sn11r4.ps1`. Run it under Windows PowerShell
with `-VerifyCandidateOnly` for offline verification or without the switch
for coordinated QAC qualification.

| Artifact | SHA-256 |
| --- | --- |
| Native ELF | `772885b3ae85eac388ecfc3b9a36fd44afb3e149054b227722a8967aef3534bd` |
| App manifest | `5c0f836f2b82fcde4561b63da6cbbc09b43de7be28364dab5f3910c431610cee` |
| DE440s resource | `d52b91573c29e6a4e5b6dc19c4af4d9747f6da2122f5b3aff4503684a96d2c0a` |
| Kernel | `759d03f90ec167f0245bd41acf35ca586ca63de3eac775cac60d1d1557421faf` |
| UEFI bootloader | `07e5350656e93e28f30cda66bbb924aef7d3d7053498547b27cc469b88d21783` |
| Raw disk | `d6e5ef318a24d79c77e0dee07125b3355a7cdf95079ab1d7d2d258eac83018f3` |
| SHA256SUMS.txt | `ac51b315042087e12e5ee5cc96c37db9dd417389f793091ca551972fed6b251e` |
| ESP full-tree manifest | `0741fad0e1de3bb4ba9f223dbd8bab0f340a77a53ab5fe3b215a07e92cd6c077` |
| Candidate verification | `9a15f7b1283691c69cec184ba3b86689f4b45e04fde76a3be866712965962068` |
| Integrity report | `d7255ad37bc3ccb0d4c8c474cba841647e3cbb4a9f845ad21de11b25dda0b540` |
| Baseline bundle | `53840a38e8518f9c257e2e58ad2c202dc87440d9a8aa8215f513c4fef00d2f4f` |

The successful run is under
`E:\bkup\artifacts\SN11R4_20261219\qac-acceptance\qemu\20261219T082228924`.
It contains serial, QMP, input, reservation and acceptance records. The guest
screenshots `stellar-navigator-jupiter-trail-overview.png` and
`stellar-navigator-moon-trail-focus.png` were reviewed alongside their
original PPM captures.

- A passed native launch, authentication, rendering and input readiness.
- B passed Jupiter Overview with separate past and future segments.
- C passed 7-, 30- and 365-day selection.
- D passed forward and backward TDB steps and regenerated trail readiness.
  Deterministic geometry after returning to the epoch is also checked in the
  native suite.
- E passed Moon Focus with the moving barycenter origin and local scale.
- F passed keyboard and measured PS/2 mouse Reset from nondefault state.
- G passed normal close, desktop input, shell relaunch, a second trail
  activation, second close and desktop stability.

The exclusive QAC reservation reached Released and the post-run census
showed zero reservations and managed sessions. The source disk hash remained
unchanged. Earlier attempts are retained. One exposed a queued shell-input
effect during relaunch and another missed a mouse-up observation. The runner
now restores defaults after relaunch and holds the Reset button longer.
Visual review found a clipped help line in candidate r3, corrected in r4.
Candidate r5 limits Focus durations to avoid undersampling lunar motion.
No kernel changes were made.

The packaging script requires `pyfatfs==1.1.0` and
`setuptools==80.9.0` in its Python environment. It refuses an existing output
directory. The successful candidate contains its ESP payload manifest, raw
disk verification report and executable handoff.
