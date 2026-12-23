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

The viewer validates the six supported center chains against the authenticated index before displaying positions. The numerical panel shows J2000 coordinates in kilometres relative to the solar-system barycenter. The map uses the Sun as its Overview origin and the moving Earth–Moon barycenter as its Focus origin.

## Explorer controls

Use the target buttons or Left/Right to select a body. Use the day buttons, Up/Down, or the bracket keys to step one TDB day. Use `M` to switch views and `T` to cycle trail duration. Each duration applies on both sides of the displayed epoch.

Use the projection button or `P` to switch between J2000 equatorial and J2000 mean ecliptic X–Y. The map origin is the Sun in Overview and the moving Earth–Moon barycenter in Focus. The numerical panel always shows J2000 equatorial SSB coordinates.

Use Play/Pause or Space to toggle playback. Use Forward (`F`) and Reverse (`B`) to choose the direction. Slower (`-`) and Faster (`=`) select 1 TDB hour, 1 TDB day, 7 TDB days, or 30 TDB days per real second. Direction and rate changes take effect from the displayed epoch. Manual day steps pause playback.

Reset (`R` or the Reset button) restores Earth geocenter at ET/TDB zero, Overview, equatorial projection, Trail Off, and paused forward playback at one TDB day per real second. Escape and the close button terminate the viewer. The viewer opens paused.

Epochs are ET/TDB seconds past J2000 (`JD 2451545.0 TDB`). One day is exactly 86,400 TDB seconds. Positions are displayed to 0.001 km and epochs to 0.000001 seconds. At a coverage stop the viewer holds the last complete frame and allows reversal. A trail that extends beyond coverage is reported as unavailable.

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

The native suite authenticates the same asset, verifies projection and trail sampling, and compares all six targets against independent CSPICE references. Deterministic clock and native event fixtures exercise playback controls, publication, coverage, read failures, and teardown.

## Guest qualification

Use the candidate's `run-acceptance.ps1` handoff for exclusive QAC-managed qualification. See [SN11R5 playback qualification](../../../docs/STELLAR_NAVIGATOR_SN11R5_TIME_PLAYBACK.md) for the candidate and evidence.

See [SN11R6 ecliptic projection qualification](../../../docs/STELLAR_NAVIGATOR_SN11R6_ECLIPTIC_PROJECTION.md) for the projection convention and acceptance evidence.
