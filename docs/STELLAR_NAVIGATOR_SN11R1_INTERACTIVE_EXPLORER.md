# Stellar Navigator SN11R1R1 Reset Correction

**Current milestone:** 2026-12-04 | **Branch:** `STELLAR_NAVIGATOR` | **Application source commit:** `1848560ec66f37a456b3e53e3cd61be4ba7a1500` | **Phase:** `SN11`

## SN11R1R1 recovery correction

The reconstructed SN11R1 Reset handler restored ET/TDB zero but left the selected target unchanged. SN11R1R1 corrects Reset as one state transition: it selects Earth geocenter (NAIF 399), restores ET/TDB zero, clears stale derived values and status, recalculates the selected Earth result, and redraws the view. The mouse Reset button and keyboard `R` route through the same helper and the same recalculation/redraw path.

Native regression tests cover default state, Moon-to-Earth reset, reset after forward and backward day steps, a combined target/epoch change, independently verified Earth coordinates, repeated idempotent Reset, unavailable default-target handling, and target navigation after Reset. The updated QAC runner checks that a guest Reset produces Earth (399), ET/TDB 0, Earth reference coordinates within 0.0005 km, no stale Moon result, and a reset screenshot. Its next guest pass also cycles through all six supported bodies at ET/TDB zero and compares each to its independent CSPICE vector.

Offline gates passed: native application build and ELF relocation/alignment contract; **37/37** native tests; **323/323** hosted Release tests; QAC runner self-test; and candidate-only integrity verification. No QEMU guest was launched, so this milestone does not claim authentic guest acceptance. `.phase` remains `SN11` pending SN11R2.

## SN11R1R1 candidate

Candidate directory: `E:\bkup\artifacts\SN11R1R1_20261204\candidate-final`

| Artifact | SHA-256 | Disposition |
| --- | --- | --- |
| Proof kernel | `759d03f90ec167f0245bd41acf35ca586ca63de3eac775cac60d1d1557421faf` | Reused unchanged from the authenticated SN11R1 candidate |
| Corrected Native ELF | `9aa85028f00ff3860020e3d2341f705679f64d86a42114bc7eae0ad9d5d7bac8` | Rebuilt from corrected source |
| App manifest | `5c0f836f2b82fcde4561b63da6cbbc09b43de7be28364dab5f3910c431610cee` | Reused unchanged |
| Authenticated DE440s resource | `d52b91573c29e6a4e5b6dc19c4af4d9747f6da2122f5b3aff4503684a96d2c0a` | Reused unchanged |
| UEFI bootloader | `07e5350656e93e28f30cda66bbb924aef7d3d7053498547b27cc469b88d21783` | Reused unchanged |
| Bootable MBR/FAT32 disk | `3d2e22c6342b012a3bc58c93a6caad260719dff254d060971c1ad70b8c0ba353` | Rebuilt from the corrected staged ESP |

The candidate contains 15 staged ESP files. `candidate-manifest.json` records the ESP payload hashes and artifact identities. `artifact-manifest.json` lists 67 package files; `SHA256SUMS.txt` verifies all 68 other files, and its own SHA-256 is `851b214a380122932dd65cbb6e0bcea7c9779b57978ccae8469c93d2878c3a97`. All 68 entries were rehashed and passed.

SN11R2 execution instructions and the exact QAC command are in `E:\bkup\artifacts\SN11R1R1_20261204\candidate-final\SN11R2_ACCEPTANCE_HANDOFF.md`. The installed QAC CLI is `D:\dev\QAC\src\GuideXOS.QAC.Cli\bin\Debug\net10.0-windows\GuideXOS.QAC.Cli.exe`; its read-only status check reported Online with zero QEMU processes and zero managed sessions. No reservation was requested.

The source JSON assets protected by `.gitattributes` retain LF line endings: `Astronomy.Time/Data/leap_seconds.sn5json` has 1 LF and 0 CRLF; `Navigation.Core/Data/sun_gm_de440.sn8json` has 9 LF and 0 CRLF. The existing `.gitattributes` protections were not changed.

The current repository does not contain the proof kernel at `kernel\build\amd64\bin\kernel.elf`; the verified proof kernel was reused from the preserved SN11R1 candidate. The previously reported broader filesystem-contract `waveOut`/`winmm` linker issue and missing `mbedtls/private/crypto_adjust_config_enable_builtins.h` were not exercised by this focused recovery milestone.

---

# SN11R1 Historical Baseline (2026-11-21)

**Date:** 2026-11-21 | **Branch:** `STELLAR_NAVIGATOR` | **Starting revision:** `ed2b5847c73c66b5dfa64be52cd7e07eb7aa7970` | **Phase:** `SN11` (guest acceptance remains pending)

## Result

SN11R1 implements a bounded native ephemeris explorer in the existing guideXOS app. The user can change among supported DE440s targets and step the ET/TDB epoch without restarting the app. The interactive native build, focused native suite, hosted Release suite, and final candidate integrity checks passed.

Guest interaction and lifecycle acceptance did not run. The QAC lane census found an active `guideXOSServer` acceptance reservation, so the runner made no reservation request and left the existing session untouched. The deliverable status is **`SN11R1_IMPLEMENTED_GUEST_PENDING`**. `.phase` remains `SN11` until QAC guest acceptance succeeds.

## Explorer behavior

The original SN11R1 candidate started on Earth geocenter (NAIF 399) at ET/TDB 0. Target buttons and Left/Right changed targets; day buttons and Up/Down changed the epoch by exactly 86,400 TDB seconds; Reset and `R` restored ET/TDB 0 but did not restore the selected target. SN11R1R1 above corrects that behavior. Escape and window close retain their existing behavior.

Only targets present in the authenticated asset and fixed allowlist are offered:

| Target | NAIF ID | Immediate center |
| --- | ---: | --- |
| Sun | 10 | Solar-system barycenter (0) |
| Earth geocenter | 399 | Earth-Moon barycenter (3) |
| Moon | 301 | Earth-Moon barycenter (3) |
| Mars system barycenter | 4 | Solar-system barycenter (0) |
| Jupiter system barycenter | 5 | Solar-system barycenter (0) |
| Earth-Moon barycenter | 3 | Solar-system barycenter (0) |

Earth and Moon positions are composed through the Earth-Moon barycenter to the solar-system barycenter. Mars and Jupiter are explicitly labeled as system barycenters; the bundled data does not provide Mercury, Venus, Saturn, Uranus, Neptune, or the individual Mars/Jupiter planet-center IDs as selectable segments.

Results are geometric J2000 positions in kilometres, relative to the solar-system barycenter. The UI identifies the selected target, NAIF ID, immediate center, frame, origin, and ET/TDB epoch. Position display precision is 0.001 km and epoch display precision is 0.000001 seconds. Requests outside segment coverage are reported unavailable and are not extrapolated.

The app continues to use the authenticated DE440s data, fixed caller-owned storage, and existing `guidexos-c-abi-v1` Native ELF interface. The selector and state transitions are bounded to six targets and use no dynamic allocation.

## Verification

- Native package build passed. The output is static AMD64 ELF `ET_EXEC`, entry point `gx_main`, with no interpreter or runtime relocations.
- Focused native tests passed: **29/29**. They cover bounded state transitions, target and center labels, repeated selection/epoch changes, data authentication, coverage and failure handling, teardown, and vector comparisons.
- Independent numerical comparisons passed for all six selectable targets at ET/TDB 0 and Earth at ±1 day against CSPICE `spkezr` vectors from NASA/JPL `de440s.bsp`; comparison tolerance was 0.0005 km. Reference BSP SHA-256: `c1c7feeab882263fc493a9d5a5b2ddd71b54826cdf65d8d17a76126b260a49f2`.
- Hosted Release tests passed: **323 passed, 0 failed, 0 skipped**. The run emitted the existing xUnit2002 warning at `EphemerisTests.cs:51`.
- QAC runner syntax validation and runner self-test passed, including the interactive input/result checks.
- Final candidate-only verification passed for the staged ESP and raw disk. This verifies the candidate bundle; it is not guest runtime evidence.

## Candidate handoff

The refreshed candidate is at `E:\bkup\artifacts\SN11R1_20261121\candidate-final\`.

| Artifact | SHA-256 |
| --- | --- |
| Native ELF, 31,880 bytes | `b767e43e23d34508be9affb77a97aab81fc0dc5156df9304c5460bf801581aed` |
| App manifest, 830 bytes | `5c0f836f2b82fcde4561b63da6cbbc09b43de7be28364dab5f3910c431610cee` |
| Bundled DE440s data, 32,117,373 bytes | `d52b91573c29e6a4e5b6dc19c4af4d9747f6da2122f5b3aff4503684a96d2c0a` |
| Proof kernel, 2,676,264 bytes | `759d03f90ec167f0245bd41acf35ca586ca63de3eac775cac60d1d1557421faf` |
| MBR/FAT32 raw disk, 270,532,608 bytes | `428de19786edf1b41bbacc17422cd8e127790bd2b05be78e448322a1b001b1fc` |

The raw disk uses the verified MBR/FAT32 layout. Its source disk remained unchanged. Candidate manifests, disk verification, and `SHA256SUMS.txt` are included in the handoff directory. The final candidate-only verification record is at `E:\bkup\artifacts\SN11R1_20261121\candidate-final-preflight\qemu\20261121T171952517\candidate-verification.json`.

## Guest acceptance blocker

The QAC census at `E:\bkup\artifacts\SN11R1_20261121\qac-acceptance\qemu\20261121T171457831\` classified the attempt as `BLOCKED / QAC_OCCUPIED`. This census predates the final candidate refresh and launched no guest; it does not qualify the final candidate. The separate final candidate-only integrity check passed as recorded above. QAC was online with one managed session and one QEMU process, zero queued reservations, and no free lane. The active reservation belonged to another `guideXOSServer` acceptance. No reservation was requested and no foreign session was changed. The `acceptance-result.json` and before-census status, list, and queue logs preserve the evidence.

No SN11R1 guest screenshots, interactive guest results, close/reopen results, or post-close desktop responsiveness are claimed. Run the updated QAC acceptance flow with the final candidate after the lane is free, then advance `.phase` only if the required guest acceptance passes.

## Existing repository limitation

The broader filesystem-contract build limitation documented by SN10 remains: the environment lacks `mbedtls/private/crypto_adjust_config_enable_builtins.h`. This task did not change or resolve that unrelated dependency.
