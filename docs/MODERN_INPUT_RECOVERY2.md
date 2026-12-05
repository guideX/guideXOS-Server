# guideXOS Modern Input — RECOVERY2 Report

**Task:** `MODERN_INPUT_RECOVERY2`

**Date:** 2026-11-29

**Outcome:** `MODERN_INPUT_BUILD_PARTIAL`

## Summary

The R9 source baseline is intact. Pinned Mbed TLS and TF-PSA-Crypto dependencies were restored and verified. All four hosted suites pass at the historical counts. Two clean AMD64 diagnostic builds from the verified R9 commit produced byte-identical ELF files.

A fresh UEFI loader and R9 ISO could not be produced: Visual Studio/MSBuild and the v143 C++ toolset are absent, and the project still hard-codes an unavailable D: EDK2 path. The current E: EDK2 headers are available but unversioned and not wired through a documented project property. The strict symbol-table check also retains two unmatched `nm -u` entries; there are no ELF relocation sections or PE imports. These limits keep Outcome A and R10 guest execution unqualified.

No QEMU was launched by RECOVERY2. QAC is online and, at closeout, reports zero QEMU processes, reservations, queued requests, and blocked requests. No reservation was created.

## 1. Repository safety and Git

- Repository: `E:/dev/guideXOSServer_MODERN_INPUT`
- Branch: `MODERN_INPUT`
- Starting and ending HEAD: `843ab3f8d90e0ebbd49e5086d1a905d507e69867`
- R9 baseline is an ancestor of HEAD; Git integrity check returned no errors.
- Starting worktree was clean. The local `origin/MODERN_INPUT` tracking ref equals HEAD; divergence is `0 0`.
- A live `git ls-remote` recheck did not return within 30 seconds and was stopped. RECOVERY1 had verified the live GitHub branch at this baseline. No credentials, remotes, or Git configuration were changed.
- No source files were changed. At report creation, `docs/MODERN_INPUT_RECOVERY2.md` and `out/recovery2/` are untracked; the restored `third_party/mbedtls` tree is ignored. No commit or push was made.
- RECOVERY2 had not already been completed: no RECOVERY2 report was present before this run.

### Bounded recovery search

Inspected the current E: development directory names and bounded candidate locations under `E:/bkup/dev`, `E:/bkup/artifacts`, `E:/bkup/backup`, `E:/dev/bkup/sourcebkup`, `E:/dev/bkup/archives`, `E:/CodexRecovery`, `E:/dev_old`, and `E:/devgitlab/guideXOS`. No Modern Input checkout, `843ab3f8` bundle, or R9/R10 Modern Input evidence was found.

`E:/bkup/artifacts/SN10R10_20261021` contains an October 2026 QEMU runner self-test and QAC preflight logs, but no `MODERN_INPUT`, `INPUT3D`, xHCI, or baseline markers; it predates R9 and is unrelated. `E:/devgitlab/guideXOS/guideXOS.SERVER` is a clean `main` repository at `8796d663debfeccef94ccc292ac74d21d6e9f37c` from 2026-04-19, not the Modern Input checkout. Its EDK2 directory is useful as a header source only.

**Historical original-checkout local work: UNRECOVERABLE_OR_UNKNOWN**

No files were copied or merged from these candidates. No D: path was treated as current.

## 2. Pinned Mbed TLS dependencies

Repository metadata pins:

| Dependency | Version | Verified revision |
|---|---:|---|
| Mbed TLS | 4.1.0 | `0fe989b6b514192783c469039edd325fd0989806` |
| TF-PSA-Crypto | 1.1.0 | `29160dd877d29658279fd683b2ae57b320ddcf09` |

The repository bootstrap cloned the locked tags and revisions, initialized required submodules, applied the three tracked profile patches, and installed the dependency tree at `third_party/mbedtls`. `scripts/verify-mbedtls-profile.ps1` passed with normalized UTF-8/LF profile hashes.

Commands used:

```powershell
./scripts/bootstrap-mbedtls.ps1 -Install -PythonPath 'C:/Users/guideX/AppData/Local/Programs/Python/Python312/python.exe'
./scripts/verify-mbedtls-profile.ps1 -DependencyRoot ./third_party/mbedtls -RepoRoot .
```

## 3. Toolchain inventory and UEFI loader

| Tool | Status |
|---|---|
| MinGW GCC/G++ | Available: 15.2.0, x86_64-w64-mingw32 |
| GNU Make | Available: 4.4.1 (`mingw32-make.exe`) |
| NASM | Available: 2.16.03 |
| GNU ld / objcopy | Available: Binutils 2.46.0.20260210 |
| Python | Available: 3.12.10 |
| .NET | SDK 10.0.404 and .NET 10 runtimes available |
| Visual Studio / MSBuild / `cl.exe` / `vswhere.exe` | Missing |
| Windows SDK | Available: 10.0.26100.0 |
| QEMU | Installed at `C:/Program Files/qemu/qemu-system-x86_64.exe`; not on PATH |

The loader project selects `PlatformToolset` v143 and `WindowsTargetPlatformVersion` 10.0. `build-uefi.ps1` looks for Visual Studio 2019 or later, but v143 requires the Visual Studio 2022 C++ build tools. The smallest missing installation is Visual Studio 2022 Build Tools with MSBuild, MSVC v143, and the Windows 10/11 SDK workload; the SDK 10.0.26100.0 is already present.

EDK2 headers exist at `E:/devgitlab/guideXOS/guideXOS.SERVER/edk2-master/MdePkg/Include` and `.../Include/X64`. The tree has no `.git` metadata, so its exact EDK2 revision is unknown. The project still embeds `D:/devgitlab/guideXOS/guideXOS.SERVER/edk2-master/...`; those D: headers are absent. No documented `EDK2_ROOT` or equivalent project property was found. Passing the E: include directories through the MSVC `INCLUDE` environment variable is a plausible no-project-edit route, but could not be verified without MSBuild.

The loader was not built. `guideXOSBootLoader/x64/Release/guideXOSBootLoader.exe` is absent. A loader under `out/mc7-proof` belongs to another workstream and was not trusted or used. No loader SHA-256 is available. `build-uefi.ps1` was not run because MSBuild is missing and the script can remove `kernel/build/<Arch>` before building.

## 4. Isolated release-packaging environment

An isolated venv was created at `out/recovery2/release-tools/venv` using Python 3.12.10. The exact `requirements-release.txt` pins installed successfully:

```text
pyfatfs==1.1.0
fs==2.4.16
pycdlib==1.16.0
appdirs==1.4.4
six==1.17.0
setuptools==75.8.0
```

Pip in the venv is 25.0.1. No global Python packages were changed. Both `tools/release_esp.py` and `tools/release_iso.py` start and show their CLI help. A synthetic, explicitly nonbootable ESP fixture passed `release_esp.py create` and `verify`. The ISO verifier correctly rejected that FAT image as a non-ISO input. These smoke checks validate the helper and input rejection only; they are not an R9 package.

The canonical R9 ISO packager was not run because no trustworthy R9 UEFI loader/ESP exists. No ISO was created; there is no R9 ISO path or SHA-256. The existing `ESP/build-identity.txt` advertises an R8 build from commit `53db1f3f...` and old D: paths. That ESP and other stale kernel/loader artifacts were not used.

## 5. Hosted regressions

| Suite | RECOVERY2 result | Historical comparison |
|---|---|---:|
| xHCI | PASS, 307 assertions | 307 |
| USB controller foundation | PASS | PASS |
| Modern Input diagnostics | PASS, 140 assertions | 140 |
| Intel DMAR/VT-d | PASS, 84 assertions | 84 |

Each suite wrote its executable under `out/recovery2/tests`. AMD IVRS has no dedicated standalone test script. The Modern Input diagnostics suite covers it indirectly with synthetic IVRS tables: checksummed empty tables; IVHD device entries, select/range and alias requester routing, segments and ambiguous routes; IVMD definitions; unsupported bounded entries; malformed checksum/truncation/zero-length cases; MMIO-resource validation; synthetic translation classification; and IVRS diagnostic snapshot formatting. This is parser/helper coverage, not AMD hardware register or guest coverage.

## 6. Freestanding AMD64 kernel build

The production `kernel/Makefile` pipeline built the R9 source at the verified baseline with its AMD64 MinGW freestanding flags. In this environment the Makefile's Windows `if not exist` directory recipe was initially sent through `/usr/bin/sh`; passing `SHELL=cmd.exe` corrected the shell mismatch without source changes.

Successful command (run twice with fresh output directories):

```powershell
& 'C:/mingw64/bin/mingw32-make.exe' -C kernel SHELL=cmd.exe ARCH=amd64 'BUILD_DIR=../out/recovery2/kernel-diagnostic' 'EXTRA_CFLAGS=-DGXOS_INPUT3D_DIAGNOSTICS=1 -DGXOS_INPUT3D_SKIP_PCI_AUDIO=1' -j4
```

The repeat used `BUILD_DIR=../out/recovery2/kernel-diagnostic-repeat`. Both linked and converted `kernel.pe` to ELF; both output files were byte-identical.

- Kernel: `out/recovery2/kernel-diagnostic/bin/kernel.elf`
- SHA-256: `A2862AE201B480C97CD0F8A1CC95A7FB0D99A08ADF37D76A2B79C62B550E8208`
- `objdump -f`: `elf64-x86-64`, architecture `i386:x86-64`, ELF start `0x100000`
- Build log confirms `GXOS_INPUT3D_DIAGNOSTICS=1`, `GXOS_INPUT3D_SKIP_PCI_AUDIO=1`, and source revision `843ab3f8d90e`
- Linked symbols/code include xHCI enumeration and event polling, Intel DMAR, AMD IVRS, and Modern Input diagnostics

**Symbol audit caveat:** `nm -u -C` reports 22 unique undefined symbol-table names. Twenty have matching final definitions. The two unmatched names are `__dso_handle` (the freestanding runtime object carries a weak fallback section) and `mainCRTStartup` (the PE intermediate's default entry metadata). The ELF has no relocation sections, and the PE import table is empty; objcopy sets the ELF entry to `0x100000`. Thus no unresolved relocation/import was observed, but a literal zero-output `nm -u` gate is not clean and remains an explicit qualification caveat.

The binary contains build identity `GXOS-INPUT3D-R8-AUDIO-BYPASS` and probe `INPUT3D-R8-AUDIO-BYPASS-20261115-01`, while the embedded source revision is the exact R9 baseline above. R10 evidence should record the full commit as the source identity because the displayed diagnostic label remains R8-era. Existing compiler warnings were nonfatal; no security-library source was changed.

Non-evidence outputs from the first shell-mismatch attempt and Make's included-dependency regeneration are preserved under `out/recovery2/kernel` and `out/recovery2/kernel-dryrun`. They were built without the accepted diagnostic configuration and were not used for the result. The valid outputs are only the two `kernel-diagnostic*` trees.

## 7. R10 source readiness

Static review plus the successful kernel build confirms the existing source includes PCI/xHCI discovery, firmware ownership handoff, halt/reset/run, DMA qualification, command submission and event consumption, root-port discovery/reset, Enable Slot, Address Device, EP0 control transfers, GET_DESCRIPTOR(Device), and diagnostic reporting. No HID transport or guest acceptance was added. The existing R10 plan remains the separate guest-evidence phase; no new xHCI transport fix was introduced here.

## 8. QAC 2.0 launch contract

At final read-only closeout, the installed QAC 2.0.0 coordinator was online. `status`, `list`, and `queue` returned success: zero QEMU processes, zero foreign processes, zero reservations, zero queued, and zero blocked. An earlier managed acceptance guest completed during this recovery; it was not stopped or otherwise changed. The current apphost CLI is `E:/dev/QAC/src/GuideXOS.QAC.Cli/bin/Debug/net10.0-windows/GuideXOS.QAC.Cli.exe`.

The supported one-guest acceptance path is QAC CLI `run`. It requests acceptance, waits for admission, starts the `qemu-system-*.exe` executable itself as a direct child with preserved argument boundaries, registers the child identity, waits for verified exit, and releases the reservation. It rejects scripts/wrappers and has no direct-launch fallback. No Modern Input-specific launcher or second coordinator is needed for this one-run contract.

Before a future R10 run:

```powershell
$Qac = 'E:/dev/QAC/src/GuideXOS.QAC.Cli/bin/Debug/net10.0-windows/GuideXOS.QAC.Cli.exe'
$Qemu = 'C:/Program Files/qemu/qemu-system-x86_64.exe'
& $Qac status
& $Qac list
& $Qac queue

# Populate R10Args from the approved guest configuration after a fresh R9 ISO exists.
# The launch call is: & $Qac run --project guideXOSServer --mode acceptance -- $Qemu @R10Args
```

The xHCI guest configuration should add `-device qemu-xhci,id=xhci`, a USB keyboard and mouse on that controller, and a loopback QMP endpoint such as `-qmp tcp:127.0.0.1:<port>,server=on,wait=off`. The exact firmware/ISO/serial arguments are not established because no R9 ISO was produced; the command above is a launch contract, not an executed command.

For graceful termination, the R10 supervisor connects only to the configured loopback QMP endpoint, reads the greeting, sends `qmp_capabilities`, waits for its reply, then sends `quit`. It keeps the QAC CLI owner alive and waits for the QEMU child and `qac run` to exit. QAC verifies the child exit and releases the reservation automatically. Do not use `taskkill`, cancel a running child, or launch QEMU outside QAC. Final cleanup is read-only `status`, `list`, and `queue`: require no active reservation/child and no unexpected QEMU process. QAC logs are retained under `%LOCALAPPDATA%/guideXOS/QAC/logs`; retain the R10 runner's serial/stdout/stderr and per-boot evidence with the build identity.

For a future multi-boot launcher that must itself own one retained acceptance lane, QAC 2.0 documents the version-1 pipe protocol: request with `retainReservationOnChildExit=true` from the same process that starts QEMU, then `prepareLaunch`, start/register the direct child, collect evidence, reap it, `finishChild`, and finally `release`. That protocol was reviewed but no new runner was necessary or added in RECOVERY2.

## 9. Final qualification

- **Outcome:** `MODERN_INPUT_BUILD_PARTIAL`.
- **R9 source and hosted regressions:** preserved and passing.
- **Pinned dependencies:** restored and verified.
- **Freestanding R9 kernel:** built twice, byte-identical.
- **UEFI loader / R9 diagnostic ISO:** not produced; Visual Studio/MSBuild/v143 and a verified EDK2 include configuration remain unavailable.
- **QAC:** direct-child acceptance contract documented; coordinator is currently online and idle.
- **INPUT3D-R10 ready to execute:** **No.** There is no trustworthy bootable R9 ISO/loader, and the literal undefined-symbol audit still needs resolution or an accepted explanation. The QAC acceptance lane is currently clear.
- **Smallest next action:** install Visual Studio 2022 Build Tools with MSBuild and MSVC v143; expose the existing E: EDK2 include directories through a verified local `INCLUDE` configuration (or a narrowly scoped portable project property); build and hash a fresh loader; package/hash the R9 ISO; then resolve the two unmatched `nm -u` records before guest evidence. After those gates, run the documented QAC acceptance command.

`.phase-modern-input` was not modified. Its contents remain:

```text
project=guideXOS-modern-input
last_completed=INPUT2
next_expected=INPUT3
```

No QEMU launch, physical hardware test, xHCI feature implementation, PacMan change, Git commit, or push occurred.
