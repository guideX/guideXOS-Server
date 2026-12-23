# SN11R5R1 native playback acceptance

**SN11R5_TIME_PLAYBACK_ACCEPTED**. Phase remains SN11.

## Qualification

The authentic guideXOS desktop run passed gates Aâ€“G. The verified SN11R5
candidate was used unchanged. No production binaries were rebuilt.

The checkout began at `040ac4b064308a4271a0a36a95a0c3168cc00c5c` on
`STELLAR_NAVIGATOR`, with a clean worktree and local tracking divergence
of 0 ahead and 0 behind. The tracking reference is local; no remote fetch
or push was performed. The existing `baseline.bundle` verified as a
complete history through `17ec81959f0ec293037344aa162ee5f558c19301`.
The task changes are confined to qualification scripts and this report.

The candidate is `E:\bkup\artifacts\SN11R5_20261219\candidate-r1`.
All 46 manifest entries passed before qualification and again afterward.
The original disk hash was unchanged after the guest run. Accepted SN11R4
artifacts and all SN11R5 candidates were preserved.

| Artifact | SHA-256 |
| --- | --- |
| Kernel | `759d03f90ec167f0245bd41acf35ca586ca63de3eac775cac60d1d1557421faf` |
| Native ELF | `fc95ba812469503381da875510755a08927fed190881134daf103b0c4b86ef77` |
| DE440s resource | `d52b91573c29e6a4e5b6dc19c4af4d9747f6da2122f5b3aff4503684a96d2c0a` |
| App manifest | `5c0f836f2b82fcde4561b63da6cbbc09b43de7be28364dab5f3910c431610cee` |
| Raw disk | `51cb4ce2c9508d1b2a81c8ae118e2c7d94abd7007255eb90b693d8216be14c6e` |
| UEFI bootloader | `07e5350656e93e28f30cda66bbb924aef7d3d7053498547b27cc469b88d21783` |
| SHA256SUMS.txt | `d733c5beaf9dd15950f90763fe35e5620c839c988a7b36b327a42dd0b50261fd` |

## Guest gates

Evidence is under `E:\bkup\artifacts\SN11R5_20261219\qac-acceptance\qemu\20261222T155738771`.
The authoritative run record is `acceptance-result.json`. The directory also
contains the raw serial log, QMP commands, input events, screenshots,
candidate verification and CSPICE comparisons.

| Gate | Result |
| --- | --- |
| A | FAT32 root mounted, native ELF loaded, DE440s authenticated, viewer drawn with Earth 399 at zero, paused. Controls fit the client. Keyboard and mouse input observed. |
| B | Jupiter 5 advanced at 86,400 TDB s/s with 129 samples over seven days each side. Captured +17,280 and +155,520 s frames. |
| C | Mouse Pause held the epoch without new published frames. Keyboard resume advanced from the paused epoch. |
| D | Reverse returned to +864,000 s. The Jupiter coordinates matched the earlier forward record exactly at the printed precision. |
| E | Rate changes to 604,800 and 2,592,000 TDB s/s preserved the displayed epoch. Pause responded at the fastest rate. |
| F | Moon 301 played in Earthâ€“Moon Focus with origin 3 and a 129-sample trail. The captured frame was +720 s. Overview and Focus transitions passed. |
| G | Keyboard R and a geometry-verified mouse Reset restored paused forward playback, Earth 399, zero epoch, Overview and trail off. Both instances closed normally. Reopen started paused and played. Desktop input and rendering remained responsive. |

The independent CSPICE report `playback-cspice.json` passed 26 position
comparisons at 0.0005 km per axis. Maximum observed axis error was
0.000456483 km. The reverse round trip differed by 0 km at printed
precision. Earth at reset passed on all axes.

## Timing and resources

The guest clock uses PIT monotonic milliseconds, a 200 ms publication
lattice and a 500 ms cap per wake. Rate and direction changes anchor to the
last displayed epoch. The runner checks the guest elapsed time against the
rate and anchor. Host QMP timestamps are not guest processing timestamps.
The largest recorded cumulative discarded time in the sampled frame records
was 790 ms. Publication and trail construction take longer than the nominal
lattice under emulation, so these results do not establish smooth 5 Hz
rendering.

For example, 200 ms of accepted elapsed time advanced 17,280 s at 1 d/s,
120,960 s at 7 d/s and 518,400 s at 30 d/s. The captured Moon frame advanced
720 s at 1 h/s. Overview frame build times had a median of 1,435 ms and
maximum of 2,490 ms across 10 sampled frames. Focus had a median of
1,080 ms and maximum of 1,290 ms across six frames. These are guest
measurements from the serial records.

Trail-ready records show the epoch, target, origin and 129 samples changing
with playback, and trail-off records show invalidation on Reset. The guest
does not expose cache hit or generation counters. The existing deterministic
native tests cover same-key reuse, invalidation and zero reads while paused.
No direct guest cache-hit count is claimed.

The serial log contains existing boot-time optional wallpaper/config
mount and missing-file messages. The root mount, application resource reads
and authentication succeeded. No kernel fault, panic, native ELF fault or
input-error marker was observed in the accepted run.

## Evidence and cleanup

Screenshots include `stellar-navigator-open.ppm`,
`playback-jupiter-forward.ppm`, `playback-jupiter-later.ppm`,
`playback-jupiter-reverse.ppm`, `playback-moon-focus.ppm`,
`stellar-navigator-mouse-reset-earth-et0.ppm` and both desktop screenshots.
PNG copies of the principal screenshots are alongside the originals.

QAC reservation `3214137c6ae24187bfadab0091ad016a` reached Released,
with wrapper exit code 0. Its registered QEMU PID 21724 exited. Other
projects subsequently used the lane normally and were left untouched.
The per-run writable disk was a disposable copy. The candidate passed
post-run verification.

## Qualification corrections

The runner now permits the documented FIFO acceptance queue, retries the
QMP connection while the listener starts, preserves the original failure
when cleanup fails, and removes known interleaved PIT heartbeat records
from the text used for matching. The raw log remains intact. The independent
comparator checks complete playback records and handles heartbeat
interleaving. Gate E now exercises the fastest rate and Pause. The offline
runner self-test passed. Earlier failed attempts remain in the evidence
directory.
