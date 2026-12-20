# SN11R5 interactive TDB playback

**SN11R5_PLAYBACK_IMPLEMENTED_GUEST_PENDING**. Phase remains SN11.

## Baseline

The starting checkout was clean at `17ec81959f0ec293037344aa162ee5f558c19301`
on `STELLAR_NAVIGATOR` in `D:\dev\guideXOSServer_STELLAR_NAVIGATOR`.
The local `origin/STELLAR_NAVIGATOR` tracking ref was at `f8bc1400`,
two commits behind the checkout. A read-only remote check returned SSH
`Permission denied (publickey)`.

The SN11R4 bundle passed `git bundle verify`. The new baseline bundle
under `E:\bkup\artifacts\SN11R5_20261219\baseline.bundle` also passed
and includes both local commits. The accepted SN11R4 candidate at
`E:\bkup\artifacts\SN11R4_20261219\candidate-r5` passed all 46 checksum
entries. Its authentic result in `qac-acceptance\qemu\20261219T082228924`
records gates A–G passed and a released QAC reservation with zero remaining
reservations and managed sessions. Its recorded native, Hosted Release, and
independent trail reference totals were 77/77, 323/323, and 14/14.

## Controls and time

The 640 × 480 native viewer has Play/Pause (Space), Reverse (B),
Forward (F), Slower (-), and Faster (=) controls. Both input routes use the
same dispatcher. The day buttons and Up/Down or bracket keys step exactly
86,400 TDB seconds and first pause playback. The existing target, view, trail,
Reset, and close controls are available. Reset restores Earth geocenter
(399), ET/TDB zero, Overview, Trail Off, and paused forward playback at
the default rate. Launch and relaunch start in that state.

| Setting | TDB seconds per real second |
| --- | ---: |
| 1 h/s | 3,600 |
| 1 d/s, default | 86,400 |
| 7 d/s | 604,800 |
| 30 d/s | 2,592,000 |

The v1 host table exposes monotonic milliseconds through `get_ticks_ms`.
The bare-metal implementation derives these from the PIT in 10 ms steps.
Playback checks the optional ABI entry and uses the existing `poll_event`
loop. A running app waits up to 50 ms between wakes when no trail batch is
pending. The idle poll uses a 500 ms timeout and the native host's halt path.

Each continuous rate and direction interval anchors at the displayed
epoch. The clock accumulates integer real milliseconds, and the next
published epoch advances from the anchor by the signed rate multiplied by
elapsed time. Sample times are on a 200 ms lattice from that anchor. The
sub-interval remainder carries forward. Folded and split elapsed sequences
of up to 500 ms produce the same epoch within 1 µs across the supported
range. A slow sampling or rendering pass can reduce publication frequency.
The clock caps each wake at 500 ms and discards the excess. A wake can
start at most one new proposal. Unsigned subtraction handles timer wrap.
A regressing timestamp stops playback. Pause, resume, direction and rate
changes, and manual steps use the last displayed epoch and discard any
unpublished proposal.

## Frames, coverage, and work bounds

The evaluated center chains for all six targets share inclusive coverage
from −4,734,072,000 to +4,735,368,000 ET/TDB seconds. A proposed epoch
outside that interval stops playback before reading a coefficient record.
The viewer keeps its last valid frame and can restart in the opposite
direction. An evaluation or trail read error also stops playback and keeps
the last complete frame. Reset can recover once the resource is readable.

The viewer publishes all six directly evaluated DE440s positions together.
The values stay double precision through the J2000 equatorial X–Y
projection. Overview uses the Sun as origin and Focus uses the moving
Earth–Moon barycenter. The numerical panel reports SSB coordinates. Past and
future trail colours continue to refer to epochs relative to the displayed
marker. An out-of-coverage trail interval shows its limitation and publishes
zero samples while valid markers continue moving.

There are two fixed trail slots. The visible slot stays aligned with the
displayed epoch while the other is rebuilt in batches of at most four
samples, with a poll between batches. Publication swaps in the complete
129-sample trail with the matching epoch and positions. As new epochs shift
the exact sample grid, the evaluator reuses authenticated coefficient
records to compute fresh positions for the new samples. Paint and
same-key user actions can reuse the completed trail. Selection, duration,
origin and epoch form its key. Cancellation invalidates pending samples.
The coefficient cache holds at most one record per indexed segment across
the two trails and frame evaluations.

The AMD64 test measured 26,744 bytes of fixed application state, including
the 2 trail slots, clock, and record cache, and 67,888 bytes for the
evaluator context and authentication scratch. There are no per-frame
allocations. The native host retains its window surface and resource
handle. A warm six-target evaluation and seven-day Jupiter Overview trail
took 35 µs combined in one local hosted run. The cold 1,826-day Jupiter
trail took 662 µs and 244 coefficient reads in the same run. The warm
six-target frame used zero resource reads. A paused paint caused no
ephemeris work, and the close fixture completed while playing. Guest CPU,
frame cadence, input latency, and visual fit still require QAC measurement.

## Offline qualification

| Check | Result |
| --- | --- |
| Native evaluator, viewer, clock and lifecycle suite | 118/118 |
| Hosted Release | 323/323 |
| Independent CSPICE position references | 26/26 |
| Independent CSPICE trail references | 14/14 |
| Static AMD64 ELF relocation contract and loader alignment tests | Passed |
| Runner offline self-tests and candidate integrity | Passed |

The new position comparisons cover all six targets at ET/TDB 0 and
±17,280 seconds, using `spkpos` in J2000 with no aberration correction and
SSB observer 0. The pinned NAIF SPK has SHA-256
`c1c7feeab882263fc493a9d5a5b2ddd71b54826cdf65d8d17a76126b260a49f2`.
The established tolerance is 0.0005 km per axis. The Hosted Release suite
reported the existing xUnit2002 warning. Boundary conditions, a regressing
timestamp, clock wrap, failed frame and trail reads, Reset, and reopen
passed deterministic checks. The first freestanding link exposed implicit
C runtime byte operations on struct and buffer initialization. The
implementation now uses bounded frame copies and explicit buffer setup.

## Candidate and handoff

The verified candidate is
`E:\bkup\artifacts\SN11R5_20261219\candidate-r1`. The complete list of 46
hashes is in `SHA256SUMS.txt`. The candidate includes the ESP payload
manifest, integrity report, bootable MBR raw image and its media verification.
The kernel, bootloader, app manifest and DE440s bytes were reused from the
verified SN11R4 payload.

| Artifact | SHA-256 |
| --- | --- |
| Native ELF | `fc95ba812469503381da875510755a08927fed190881134daf103b0c4b86ef77` |
| App manifest | `5c0f836f2b82fcde4561b63da6cbbc09b43de7be28364dab5f3910c431610cee` |
| DE440s resource | `d52b91573c29e6a4e5b6dc19c4af4d9747f6da2122f5b3aff4503684a96d2c0a` |
| Kernel | `759d03f90ec167f0245bd41acf35ca586ca63de3eac775cac60d1d1557421faf` |
| UEFI bootloader | `07e5350656e93e28f30cda66bbb924aef7d3d7053498547b27cc469b88d21783` |
| Raw disk | `51cb4ce2c9508d1b2a81c8ae118e2c7d94abd7007255eb90b693d8216be14c6e` |
| SHA256SUMS.txt | `d733c5beaf9dd15950f90763fe35e5620c839c988a7b36b327a42dd0b50261fd` |
| ESP full-tree manifest | `7691bf58b201d72d0b0efc59c9a9baa08711eb20587b1254c4ec0258876cbd97` |
| Candidate verification | `6b0d54f5110ef8ba5b855c62407428bee1523e6427df47a0b58c2dd83ecce311` |
| Integrity report | `177a81ae74e861cf648af0205ef079afcc1bb3a85bba8506d084ec849e291f5b` |
| Baseline Git bundle | `f81dac76ca28967c66a75f3a6a4930d233d9423e90f5e126d0486df20ab51981` |

Run the handoff under Windows PowerShell to recheck the candidate and
request coordinated guest qualification. `-VerifyCandidateOnly` checks the
candidate without requesting QAC. The runner uses its disposable disk copy
after acquiring the exclusive lane. The guest reference comparator requires
Python with `spiceypy` and the pinned NAIF SPK in the SN11R4 artifact root.

```powershell
powershell.exe -NoProfile -File E:/bkup/artifacts/SN11R5_20261219/candidate-r1/run-acceptance.ps1
```

## Authentic guest disposition

QAC preflight `20261219T165307901` returned `QAC_OCCUPIED`. Its online
coordinator reported zero QEMU processes and one existing
`guideXOSServer` acceptance reservation in `Recovery Required`.
No Stellar Navigator reservation or disposable VM was created, so cleanup
had no owned resources to release. The acceptance result and census are
under `E:\bkup\artifacts\SN11R5_20261219\qac-acceptance\qemu\20261219T165307901`.

| Gate | SN11R5 guest status |
| --- | --- |
| A — Launch, authentic DE440s and screenshot | Pending |
| B — Jupiter forward playback with trail | Pending |
| C — Mouse pause, stable epoch and keyboard resume | Pending |
| D — Reverse playback and same-epoch comparison | Pending |
| E — Rate comparison and continuity | Pending |
| F — Moon playback and trail in Earth–Moon Focus | Pending |
| G — Keyboard/mouse Reset, close, relaunch and desktop cleanup | Pending |

There are no authentic SN11R5 screenshots or guest comparison samples from
this preflight. A live boundary at the maximum rate is roughly 30 minutes
from the default epoch even at full cadence. The deterministic native suite
exercises the boundary without a production shortcut.
