# INPUT3D-R17R3 qualification

Outcome **R17R3_OWNERSHIP_ARCHITECTURE_PARTIAL**. Gate E remains blocked.
**PHYSICAL_BOOT_HOLD** remains in force.

## Repository and scope

Started on `MODERN_INPUT` at
`65408219bac59481924c9f1ce91eb7e6a56fdb61`. Tracked staged and unstaged
changes were absent at entry. The requested ESP identity was left untouched.
Ignored artifacts and previous evidence were retained. Git connectivity
check passed. A fresh `git ls-remote origin HEAD refs/heads/MODERN_INPUT`
failed with SSH public-key authentication, so remote synchronization is
unverified. No credentials or history were changed. The phase marker remains

```
project=guideXOS-modern-input
last_completed=INPUT2
next_expected=INPUT3
```

## Execution safety

The original command was the printed
`scripts/test-release-iso.ps1 -IsoPath .\dist\guideXOS-ModernInput-INPUT3D-R17R2-Handoff-QAC.iso`.
The former script resolved QEMU at line 116 and used `Start-Process`
at line 171 after ISO alignment checks. It inherited no QAC grant.
The packaging script printed that invocation as a QEMU test. No
verification-only mode existed. R17R2 excluded the unmanaged run.

The corrected `scripts/test-release-iso.ps1` calls
`tools/input3d_verify_release.py` and has no guest mode. It verifies size,
SHA-256, manifest, source identity, diagnostic flags, ISO9660 and El Torito,
FAT32 boot image, required EFI executable and all recorded embedded files.
It checks embedded kernel and loader hashes and revision against the manifest.
Manifest provenance is self-reported and requires a trusted external
manifest for authenticity. Temporary extracted image files are removed.
The packaging wrapper invokes this static verifier before publishing the
INPUT3D diagnostic/audio-skip artifact. The existing build wrapper has no
direct guest invocation in this path.

`scripts/run-qac-r17r2-guest.ps1` remains the explicit guest entry point
for its pinned scenarios. It uses `scripts/input3d-qac-policy.ps1` to
check status, resource ownership and queue and construct only the QAC
direct-child command. The CLI itself requests the reservation, validates
admission, prepares launch, registers the child and verifies release.
Preflight can race and does not grant admission. The runner verifies
the QMP name and listener PID against QAC registration before issuing
quit, and requires matching release and exit evidence. On uncertainty it
preserves evidence and does not terminate an unverified process. A failed
QMP connection can leave an owned guest requiring QAC recovery.

Hosted tests passed 6 Python tests, 17 PowerShell policy checks and 86
QAC hosted-only checks. The Python audit hook intercepted indirect subprocess
and shell attempts and observed no process launches during real ISO
verification. Tests covered missing ISO, invalid manifest, corrupt ISO,
unavailable/occupied/denied preflight, missing registration, mismatched PID,
failed exit and unverified release. QAC hosted tests exercised simulated
reservation expiry, competing owners and recovery. No real admission,
QMP failure or cleanup failure was induced. The updated packaging and
guest-runner integration were not exercised end to end.

## Static artifact evidence

The preserved R17R2 ISO verified successfully with no QAC or guest launch.

| Item | Value |
|---|---|
| ISO | `dist/guideXOS-ModernInput-INPUT3D-R17R2-Handoff-QAC.iso` |
| Bytes | 91293696 |
| SHA-256 | `494ec9ab2c254f23804bc76fcf4aceca7acc63275a24107e137b45df1ecf807b` |
| Source revision in manifest and identity | `d80a8ec29b3ec00780d8cc75f469f96d8cd09d3d` |
| Kernel | `a69d0fdb78bdb9dcc6b617952b1c55b4ae197f332d6bc50cb3278d057cd8e978` |
| UEFI loader | `192000a42ccbe12f42317c74f3acd549d538d4d439ce76619ee4bff827f4a3c2` |
| Ramdisk | `9063e2ec738915f2eead944da30139a8b5a9a95224e7c1eecb9088731d0671b9` |
| EFI image | `3ea110cd85830c423a26b77d040ab3f2afb5dd30f8ec42ee07d13baeb23639c1` |

UEFI platform 0xEF, FAT32, 12 embedded files and diagnostic/audio-skip
flags verified. No new ISO was produced. The new ownership code is an
unconnected hosted evidence model. No runtime source path changed, so no
guest repeat was performed. The header passed C++14 freestanding syntax
checking. An isolated AMD64 freestanding build also passed with
`GXOS_INPUT3D_DIAGNOSTICS=1` and `GXOS_INPUT3D_SKIP_PCI_AUDIO=1`.
The first build attempt encountered a Make shell mismatch. Retrying with
`SHELL=cmd.exe` succeeded. Logs and output are under
`out/input3d-r17r3/`. No ISO was packaged from this build.

## Ownership findings

See [the architecture contract](INPUT3D_IOMMU_OWNERSHIP_ARCHITECTURE.md)
for the model comparison, source sections, seven-function classification,
handoff sequence, lifecycle and responsibilities. Model B is recommended.
Model A remains conditional on complete ownership and drain in a controlled
profile. Model C is deferred pending a documented and verified preservation
protocol.

R16 rejects any listed BME-enabled or unquiesced requester and any existing
root or enabled facility. R17R2 additionally requires verified firmware
handoff, alias resolution and complete requester accounting. BME is a PCI
permission bit. The blanket BME-clear rule is project policy. VT-d requires
correct translation and invalidation for all affected requests. AHCI
requires device-specific command and FIS engine handling. UEFI
ExitBootServices ends boot services and does not prove device drain.

SATA boot CD reads were observed in the saved RAM runs. Firmware ownership
at handoff, kernel ownership, outstanding commands and engine state remain
unknown. Quiescence and handoff remain unverified. The baseline contained
seven PCI functions. The controlled RAM profile contained six including
EDU. All recorded BME set and resolved to FED90000. Actual DMA activity,
aliases and firmware handoff remain unknown. No PCI Command register,
AHCI register or IOMMU register was written.

## Tests and cleanup

The bounded hosted registry passed 81 checks covering shared and separate units,
duplicate IDs, stale generations, transfer evidence, mapping permissions,
authorization, revocation and failure quarantine. The model has no live
hardware producer or runtime integration. Its snapshot is available for
future diagnostic integration. Existing provider diagnostics and window
controls remain unchanged.

Relevant hosted regressions passed

| Suite | Result |
|---|---|
| R15 mappings | 52 checks |
| R16/R17 qualification | 48 checks |
| R17R1 census | 2 tests |
| R17R2 handoff | 31 checks |
| Intel DMAR | 92 assertions |
| xHCI | 330 assertions |
| USB HID | 27 checks |
| Keyboard | 56 checks |
| Input manager | 25 checks |
| Modern Input diagnostics and IVRS | 163 assertions |
| USB controller foundation | PASS |

No guest was launched in R17R3. Final read-only QAC status, list and queue
reported zero QEMU processes, foreign processes, reservations and queued
reservations. No shared QAC installation was modified.

## Remaining scope

R17R4 should establish a trustworthy firmware release and per-device drain
producer, complete alias and unit inventory, and connect read-only ownership
diagnostics to the existing window. Qualify those observations through QAC
with the same artifact in two independent launches when a new milestone
exists. Design the controlled isolation and revocation experiment after
handoff evidence is sufficient. Preserve R14 refusal, disabled live VT-d
programming and the physical hold. Do not advance the phase marker or begin
R18.
