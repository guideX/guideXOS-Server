# Stellar Navigator SN11R7 calendar date navigation

**Offline host qualification result: SN11R7_CALENDAR_NAVIGATION_HOST_ACCEPTED.**
Phase remains SN11. The SN11R7R1 guest acceptance handoff is prepared. No
QAC reservation was requested and QEMU was not launched.

## Baseline and preserved work

The repository is D:\dev\guideXOSServer_STELLAR_NAVIGATOR, branch
STELLAR_NAVIGATOR. At the start of SN11R7, HEAD was
278b3515bfa3c027f0bdaf14135a6cb38008cc25, the worktree was clean, and the
branch was two commits ahead of its local origin/STELLAR_NAVIGATOR tracking
reference. No fetch, push, merge, reset, or clean was performed. .phase
remains SN11.

The accepted SN11R6 candidate at
E:\bkup\artifacts\SN11R6_20261222\candidate-r3 passed its executable checksum,
staged ESP, and raw disk verification. Its 46-entry checksum file has SHA-256
7592f750524d697d35fb2e8d72811b0a1d93f795374175353c5f77bc1b110070. It remains
unchanged. A separate complete-history baseline bundle is
E:\bkup\artifacts\SN11R7_20261223\baseline.bundle. Git verified all 31 refs
in it. Bundle SHA-256 is
F8E476138AE496CE8D03EAD4370F2A35EEE3AA6E829F0ACABE679F5F78095E3E.

## UTC conversion

The viewer retains ET/TDB seconds past J2000 as its authoritative epoch.
Calendar input follows this chain.

1. Strict Gregorian UTC text becomes uniform 86,400-second UTC calendar days.
2. The authenticated transition table supplies TAI-UTC for the date. A legal
   23:59:60 uses the pre-transition offset for that date.
3. TT is TAI plus 32.184 seconds.
4. TDB/ET is TT plus the NAIF DELTET periodic term.

The TT and TDB scales stay distinct. With uniform UTC seconds measured from
2000-01-01 12:00 UTC, conversion evaluates
ET = UTC + (TAI-UTC) + 32.184 + TDBminusTT(ET).
The implicit relation is solved in three fixed-point steps. The periodic term
uses NAIF's Moyer model constants K=0.001657 s, EB=0.01671,
M0=6.239996 rad, and M1=1.99096871e-7 rad/s. Its sine is evaluated with a
bounded degree-17 Taylor polynomial. The next omitted term is below
4.4e-14 s on the reduced angle interval.

This follows the [NAIF SPICE Time Subsystem](https://naif.jpl.nasa.gov/pub/naif/toolkit_docs/C/req/time.html)
and its [str2et](https://naif.jpl.nasa.gov/pub/naif/toolkit_docs/C/cspice/str2et_c.html)
and [unitim](https://naif.jpl.nasa.gov/pub/naif/toolkit_docs/C/cspice/unitim_c.html)
time-scale conventions. In particular, ET/TDB zero is 2000-01-01 12:00 TDB,
not UTC noon. CSPICE et2utc(0, "ISOC", 6) returns
2000-01-01 11:58:55.816073 UTC. The UI deterministically floors UTC display
to whole seconds, so ET zero displays 2000-01-01 11:58:55 UTC.

## Leap-second source and supported range

The offline table was generated from NAIF's [generic leap-seconds kernel
naif0012.tls](https://naif.jpl.nasa.gov/pub/naif/generic_kernels/lsk/naif0012.tls).
The exact checked-in kernel is
sdk/samples/stellarnavigator/data/naif0012.tls, 5,257 bytes,
SHA-256 678e32bdb5a744117a467cd9601cd6b373f0e9bc9bbde1371d5eee39600a039b.
It identifies 28 effective-midnight entries as day-number and TAI-UTC pairs.
The table is embedded as immutable native data, so application startup and
redraw perform no leap-data reads.

UTC is supported from 1972-01-01 through 2026-12-31. Dates before 1972 are
rejected because pre-1972 UTC used non-integral adjustments that this bounded
table does not represent. The Apollo 11 example is therefore an explicit
unsupported input. Dates from 2027-01-01 onward are rejected. No future
leap second is extrapolated. The end-of-2026 boundary follows [IERS Bulletin
C 72](https://datacenter.iers.org/data/html/bulletinc-072.html), which stated
that no leap second would be introduced at the end of December 2026.

The table update process is to obtain an authoritative current NAIF LSK,
record its exact source version and SHA-256, regenerate the embedded table
with tools/generate_calendar_reference.py, refresh CSPICE fixtures and
coverage policy, rerun all independent comparisons, then build and package a
new candidate. DE440s epoch coverage and UTC conversion coverage are checked
separately.

## Calendar input and UI

The accepted form is exactly YYYY-MM-DD HH:MM:SS UTC, with integral seconds.
No local timezone, daylight-saving, or implied host clock conversion is used.
Gregorian date and time ranges, bounded input length, incomplete text, and
leap-second legality are checked. A second value of 60 is accepted only at
23:59 on a date with a recorded transition.

The native Date button opens a compact overlay. Keyboard entry replaces the
prefilled value, Enter applies, and Escape cancels. Go and Cancel are
mouse-clickable. Invalid input leaves viewer state alone and displays a
reason. Keyboard R and mouse Reset clear the pending date entry. The existing
coordinate, frame, projection, origin, and trail labels remain. UTC is shown
with an explicit conversion status. ET outside the supported UTC interval
remains usable while UTC is shown as unavailable.

## Viewer state and resource bounds

A submitted date is parsed and checked against both coverage intervals.
Positions are calculated into an unpublished frame first. Only after every
target evaluates successfully is playback paused, the frame and ET/TDB epoch
published, and the trail re-anchored. The current target, projection,
viewport, trail duration, speed, and direction are retained. Failure preserves
the current frame and trail. Playback remains paused after success.

The existing 86,400-second TDB manual step, playback rates, reverse playback,
projection transforms, trail sample count, and trail boundary policy remain.
Reset restores Earth 399, ET zero, Overview, equatorial projection, trails
off, and paused forward playback at the default rate.

The input buffer is 24 bytes. The transition table occupies 224 bytes.
Conversion and parsing allocate no memory and have bounded work. A hosted
100,000-iteration measurement was about 229 ns per parse and conversion.
This does not include ephemeris evaluation or rendering. The native regression
measurement reports 26,856 bytes for application state and 67,888 bytes for
the existing evaluator context.

## Independent numerical validation

Reference values were produced separately using SpiceyPy 8.2.0 and
CSPICE_N0067, str2et, et2utc, and unitim, with the exact LSK above. The native
maximum absolute UTC-to-ET difference across supported reference cases was
2.8421709430404007e-14 seconds. The chosen acceptance tolerance is 1
microsecond, allowing binary64 representation and the documented truncated
NAIF model constants. All tested whole-second UTC round trips were exact at
the ET double representation.

Fixtures cover the 1972 start, a 1972 leap second, J2000 UTC noon, the actual
UTC corresponding to ET zero, the second before, during, and after the 2016
leap second, and 2026-12-31. The 1969 Apollo input is recorded as an explicit
coverage rejection. Six-target J2000 SSB positions at the 2016 leap second
were compared against CSPICE spkpos using the pinned DE440s SPK. The maximum
permitted position error remains 0.0005 km per axis.

Native comparison details are recorded in
sdk/samples/stellarnavigator/data/calendar_validation.json. Time and position
fixture generation and checking are reproducible with the scripts under
sdk/samples/stellarnavigator/tools.

## Qualification and artifacts

| Check | Result |
| --- | --- |
| Native Stellar Navigator suite | 292 passed, 0 failed |
| Hosted Release suite | 323 passed, 0 failed |
| Native AMD64 static ELF and relocation contract | Passed |
| Independent CSPICE UTC/ET comparisons | Passed, 8 supported cases |
| Independent leap-second DE440s positions | 6 targets passed |
| Existing projection, trail, playback, and DE440s native tests | Passed within the 292-test suite |
| Acceptance runner offline self-test | Passed, no QAC reservation |
| .phase | SN11 |
| Authentic guest acceptance | Deferred to SN11R7R1 |

The Hosted Release build emitted the existing xUnit analyzer warning
xUnit2002 at EphemerisTests.cs:51 for Assert.NotNull on a value-type tuple.
It did not affect the 323 passing tests. Host measurements do not establish
guest rendering performance.

Fresh candidate artifacts and their byte-level SHA-256 manifest are under
E:\bkup\artifacts\SN11R7_20261223\candidate-r4. This candidate contains the
native ELF, manifest, DE440s data, bootable raw disk, verification reports,
reference data, and executable handoff run-acceptance.ps1. Its candidate
manifest hash, disk hash, and ELF hash are recorded in integrity-report.json
and SHA256SUMS.txt.

The SN11R7R1 guest runbook is the executable
scripts/run-stellar-navigator-sn11r7.ps1. It includes real keyboard and mouse
calendar actions, cursor checks against rendered button bounds, leap-second
and future-date checks, playback and projection checks, reset checks, and
independent guest-log comparison against CSPICE. Its offline self-test
passed. The live guest run has not been performed.

## Remaining limits

Calendar entry has no fractional seconds. UTC display is whole seconds and
floors the converted instant, with values within one microsecond of an
integer snapped to that integer to remove binary64 boundary noise. UTC before
1972 and on or after 2027-01-01 remains unsupported until a separately
validated source and policy update are supplied. Guest acceptance is
outstanding by design.
