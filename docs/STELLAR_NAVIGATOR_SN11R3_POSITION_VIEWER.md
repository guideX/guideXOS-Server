# SN11R3 Stellar Navigator position viewer

The native application draws geometric positions using the existing authenticated DE440s evaluator and guideXOS rectangle and text calls. No additional graphics runtime is required. The native interface supplies filled rectangles and text, so markers are small squares and the axes are one pixel wide. Labels and controls use a clickable legend. Overlapping markers require the legend or target buttons.

## Coordinates and controls

The map projects J2000 equatorial X and Y, with positive Y upward. Each target is evaluated in SSB coordinates at the same ET/TDB epoch. The Sun's SSB vector is subtracted in double precision before projection. The numerical panel continues to show SSB coordinates in kilometres. The focus viewport is centered on NAIF 3 in the Sun-relative plane. Both axes use the same scale. The listed radius spans half the shorter viewport dimension. Overview uses 1e9 km and focus uses 500,000 km. The overview can place Earth, Moon and their barycenter on the same pixel. Symbols have no physical diameter.

The targets are Sun 10, Earth geocenter 399, Moon 301, Mars system barycenter 4, Jupiter system barycenter 5 and Earth-Moon barycenter 3. The latter three are barycenters. Focus omits targets outside its viewport and keeps them in the legend.

Use the legend, Prev/Next, Left/Right or a unique marker to select a target. Up/Down and the day buttons step by 86,400 TDB seconds. M or the view button switches presets. R and Reset restore Earth geocenter, ET/TDB zero and overview. Selection and view changes reuse the current frame. A failed evaluation suppresses the complete map and numerical position until a successful evaluation.

## Qualification

The native core and projection suite passed 47 checks. Hosted Release passed 323 tests. Independent CSPICE references cover all six targets at zero and Earth at plus/minus one day with a 0.0005 km per-axis tolerance. Projection tests also use independent Sun and target vectors. Native ELF identity and relocation checks passed.

The current candidate is at `E:\bkup\artifacts\SN11R3_20261218\candidate-r1`. Its SHA256SUMS.txt covers all files except itself. The prior candidate remains intact. Run `scripts/run-stellar-navigator-sn11r3.ps1 -VerifyCandidateOnly` for candidate verification or run without the switch for exclusive QAC qualification. The runner saves evidence under `E:\bkup\artifacts\SN11R3_20261218\qac-acceptance` and refuses an occupied lane.

The baseline bundle is at `E:\bkup\artifacts\SN11R3_20261218\baseline.bundle`. Git SSH verification did not complete. Local tracking was aligned at the starting commit. No push or merge was performed. Phase remains SN11.

## Existing limitations

The broad filesystem-contract waveOut/winmm linkage and missing mbedtls/private/crypto_adjust_config_enable_builtins.h remain unresolved. Hosted Release emits the existing xUnit2002 warning in EphemerisTests.cs. These dependencies were outside this milestone.

## Candidate identities

| Artifact | SHA-256 |
| --- | --- |
| Native ELF | 622e0f43824562d5db609322867888d2fd2a1ff742a955365c44dce382f120f3 |
| Kernel | 759d03f90ec167f0245bd41acf35ca586ca63de3eac775cac60d1d1557421faf |
| App manifest | 5c0f836f2b82fcde4561b63da6cbbc09b43de7be28364dab5f3910c431610cee |
| DE440s resource | d52b91573c29e6a4e5b6dc19c4af4d9747f6da2122f5b3aff4503684a96d2c0a |
| Raw disk | a0a943b7a5efdae9dff819f4ff24c84f0f04b3d5492cb55fbcc5e3fecac2c517 |
| SHA256SUMS.txt | 5899ce826d5f4063d46c6550ce5565c63ac1fafb173e0d8c6f4045a178380bfb |

## Outcome

SN11R3_VIEWER_IMPLEMENTED_GUEST_PENDING. An initial candidate launched in QAC and passed input readiness. Its overview screenshot exposed clipped status text and low button captions. The initial runner also stopped on an invalid wait pattern. Both issues were corrected before building candidate-r1. The corrected candidate passed offline integrity verification. Its guest qualification remains pending because a separate guideXOSServer acceptance occupied the QAC lane during the subsequent census and wait. That reservation was left untouched.

The initial guest evidence is under `qac-acceptance\qemu\20261218T062452722` and the occupied-lane census under `qac-acceptance\qemu\20261218T062633995`. These records do not establish the corrected candidate's visual, selection, navigation, reset or lifecycle gates. Run the handoff when QAC is free and review both screenshots and the input and lifecycle evidence before acceptance.
