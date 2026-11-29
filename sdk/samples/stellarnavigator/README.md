# Stellar Navigator Native ELF sample

This native guideXOS application uses the existing bare-metal Native ELF package loader and `guidexos-c-abi-v1` host-call table. It reads the bundled SNEPH04B DE440s Chebyshev asset, authenticates its complete SHA-256, validates the bounded segment and center index, and evaluates geometric Type-2 positions in J2000 barycentric kilometres. It does not use the Windows Forms host or managed astronomy assemblies.

## Supported targets

The authenticated asset contains these selectable NAIF targets:

- Sun (10), centered on the solar-system barycenter (0).
- Earth geocenter (399), composed through the Earth-Moon barycenter (3) to the solar-system barycenter (0).
- Moon (301), composed through the Earth-Moon barycenter (3) to the solar-system barycenter (0).
- Earth-Moon barycenter (3), an explicitly labelled helper target.
- Mars system barycenter (4), not Mars center (499).
- Jupiter system barycenter (5), not Jupiter center (599).

The bundled asset has no individually supported Mercury, Venus, Saturn, Uranus, or Neptune segment. The selector is built from a fixed allowlist of the six real targets and filters it against the authenticated index before presenting options. Coordinates are always returned in the J2000 frame with SSB origin; the UI also shows the immediate center for the selected target.

## Explorer controls

The fixed-size window provides previous/next target buttons and previous day, next day, and ET/TDB zero reset buttons. Keyboard arrows also work: Left/Right changes the target, Up/Down steps one TDB day, and `R` resets to ET/TDB 0. Window close and Escape keep their existing close behavior.

Epochs are ET/TDB seconds past J2000 (`JD 2451545.0 TDB`), not UTC. One day is exactly 86,400 TDB seconds. Position coordinates are shown to 0.001 km; epochs are shown to 0.000001 seconds. Out-of-coverage requests produce an unavailable result and do not extrapolate. The UI keeps the selected target and epoch visible so the user can step back into coverage or reset.

## Build the guest package

From the repository root, run:

```powershell
powershell -ExecutionPolicy Bypass -File sdk/samples/stellarnavigator/build.ps1
```

The build uses the installed LLVM `clang++` and `ld.lld`, targets `x86_64-unknown-elf`, and writes:

- `Apps/StellarNavigator/app.json`
- `Apps/StellarNavigator/bin/amd64/stellarnavigator.elf`

Preserve the asset path relative to the package root:
`Astronomy.Ephemeris/Data/ephemeris_de440s_chebyshev.sn4bin`.

The result is a static AMD64 ELF `ET_EXEC` with entry point `gx_main`, no runtime relocations, and no STL, exceptions, RTTI, or dynamic allocation. The ephemeris core uses fixed caller-owned storage; explorer state is bounded to six targets.

## Run focused native tests

```powershell
powershell -ExecutionPolicy Bypass -File sdk/samples/stellarnavigator/tests/run-tests.ps1
```

The native suite authenticates the same asset, verifies supported target and center labels, checks bounded explorer transitions, compares all six targets and Earth at ET/TDB ±1 day with independent CSPICE `spkezr` references from NASA/JPL `de440s.bsp`, and exercises coverage, unsupported targets, read failures, repeatability, and teardown.

## Guest qualification

Use the task's QAC-managed runner and exclusive reservation for guest qualification. Do not start unmanaged QEMU. The guest evidence should show target changes, ET/TDB day changes, returned coordinates and status, normal close/reopen, and post-close desktop responsiveness.
