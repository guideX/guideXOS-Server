# guideXOS Modern Input — RECOVERY3 Report

**Task:** `MODERN_INPUT_RECOVERY3`  
**Date:** 2026-11-29  
**Outcome:** `MODERN_INPUT_R10_BUILD_READY` (Outcome A)  
**R10 guest acceptance:** NOT ATTEMPTED

## Summary

The recovered R9 build capability is restored. A fresh AMD64 UEFI loader was built with the project’s v143 toolset, the diagnostic kernel was rebuilt at the verified R9 commit, the two unmatched kernel symbol-table entries were classified against the actual fixed-address ELF loading contract, and a new R9 diagnostic ISO was packaged and independently checked. The four hosted regression suites passed. No source or project configuration was changed.

The ISO passes static UEFI/El Torito/FAT32 and embedded-file verification. It has **not** been booted. No QEMU was launched for RECOVERY3 and no physical test was performed. At final read-only QAC inspection, the coordinator was healthy but had one active `guideXOSServer` acceptance reservation; that session was left untouched. Recheck QAC and wait for an available acceptance slot before starting R10 guest work.

## 1. Repository preservation and provenance

**VERIFIED**

- Repository: `E:\dev\guideXOSServer_MODERN_INPUT`
- Branch: `MODERN_INPUT`
- Starting and ending HEAD: `843ab3f8d90e0ebbd49e5086d1a905d507e69867`
- `origin/MODERN_INPUT` equals HEAD; divergence is `0 0`.
- R9 baseline commit is reachable from HEAD.
- No tracked source, project, or configuration files were modified. No commit or push was made.
- Preserved existing untracked `docs\MODERN_INPUT_RECOVERY2.md` and `out\recovery2\`. Added this report and isolated outputs under `out\recovery3\`. The generated `dist` artifacts are local build outputs.
- `.phase-modern-input` was not changed; its complete contents remain:
  ```text
  project=guideXOS-modern-input
  last_completed=INPUT2
  next_expected=INPUT3
  ```
- The original D: checkout’s unpublished work remains unknown; it was not used.

## 2. Visual Studio, MSVC, SDK, and EDK2 inventory

**VERIFIED — toolchain present and usable**

- Visual Studio Community 2026: `C:\Program Files\Microsoft Visual Studio\18\Community`, installer metadata `18.11.4+12402.416`.
- MSBuild: `18.11.1.51303`.
- Project-required PlatformToolset: `v143`.
- MSVC v143 installed at `VC\Tools\MSVC\14.44.35207`; selected explicitly. Compiler version: `19.44.35230` for x64. A newer MSVC toolset is also installed, but was not selected.
- Windows SDK `10.0.26100.0` headers and libraries are present; the project’s target version is `10.0`.
- `vswhere.exe` is installed. MSBuild and the compiler were available by explicit path even though they were not assumed to be on PATH.
- Supporting tools observed: GCC 15.2.0, GNU Make 4.4.1, GNU Binutils 2.46.0.20260210, Python 3.12.10, and repository `Tools\nasm.exe` 2.15.05. NASM was not needed by this loader build.

**PARTIAL — EDK2 version provenance**

An EDK2 include tree exists at `E:\devgitlab\guideXOS\guideXOS.SERVER\edk2-master\MdePkg\Include` and its `X64` subdirectory. It has expected headers, but no `.git` metadata or `MdePkg.dec`; its exact EDK2 version/commit cannot be established. The project still contains historical hard-coded `D:\devgitlab\...` include search paths. During the build, the E: include paths were supplied only in the process-local `INCLUDE` environment. MSBuild dependency tracking (`.tlog`) shows the loader actually consumed the project’s local UEFI shim headers and no EDK2 headers. The build therefore does not depend on an unpinned external EDK2 checkout; its exact provenance remains unknown in case the project later starts consuming those headers.

No VS installation, SDK, system environment, tracked project file, or global setting was changed.

## 3. Fresh UEFI loader build

**VERIFIED**

The `Release|x64` project was rebuilt into a RECOVERY3-only output directory with an explicit v143/MSVC version. The build used a fresh `Rebuild`, not an existing release binary. In an amd64 VS developer environment, the equivalent executed MSBuild invocation was:

```powershell
& 'C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe' `
  'E:\dev\guideXOSServer_MODERN_INPUT\guideXOSBootLoader\guideXOSBootLoader.vcxproj' `
  /p:Configuration=Release /p:Platform=x64 /p:PlatformToolset=v143 `
  /p:VCToolsVersion=14.44.35207 `
  /p:OutDir='E:\dev\guideXOSServer_MODERN_INPUT\out\recovery3\loader\bin\' `
  /p:IntDir='E:\dev\guideXOSServer_MODERN_INPUT\out\recovery3\loader\obj\' `
  /t:Rebuild /m /nologo /verbosity:minimal
```

The amd64 developer environment was selected with `vcvarsall.bat amd64 -vcvars_ver=14.44`; the EDK2 `MdePkg\Include` and `MdePkg\Include\X64` directories were prepended to the process-local `INCLUDE`. The complete diagnostic output is `out\recovery3\loader\msbuild.log`.

- Result: **Build succeeded; 0 errors, 3 warnings.** Warnings are compiler option overrides: `/sdl` by `/GS-`, and `/Oi` by `/Oi-` (reported twice for the project’s compile invocations). No source or warning suppression was added.
- Output: `out\recovery3\loader\bin\guideXOSBootLoader.exe`
- Size: 60,928 bytes
- SHA-256: `FD8D5F77DF8875025302364F5CB14ABCB899DC1C7ED10D412AE284DA51EE702A`
- `dumpbin /headers`: x64 machine (`8664`), EFI Application subsystem, entry point `efi_main`.
- `dumpbin /imports`: no imports listed.

The PE header checks establish the architecture, entry symbol, and EFI subsystem. BootInfo/framebuffer, kernel loading, ACPI, and memory-map behavior were not exercised in a guest during RECOVERY3.

## 4. Mbed TLS and TF-PSA-Crypto

**VERIFIED**

The existing profile verifier passed without dependency changes:

```powershell
scripts/verify-mbedtls-profile.ps1 -DependencyRoot ./third_party/mbedtls -RepoRoot .
```

- Mbed TLS 4.1.0: `0fe989b6b514192783c469039edd325fd0989806`
- TF-PSA-Crypto 1.1.0: `29160dd877d29658279fd683b2ae57b320ddcf09`
- Three profile patches and normalized UTF-8/LF profile hashes verified.

The ignored dependency tree was preserved; no crypto source or functionality changed.

## 5. Fresh kernel build and symbol audit

**VERIFIED**

A fresh AMD64 diagnostic build used GCC 15.2.0 and the existing production Makefile pipeline:

```powershell
& 'C:/mingw64/bin/mingw32-make.exe' -C kernel SHELL=cmd.exe ARCH=amd64 `
  'BUILD_DIR=../out/recovery3/kernel-diagnostic' `
  'EXTRA_CFLAGS=-DGXOS_INPUT3D_DIAGNOSTICS=1 -DGXOS_INPUT3D_SKIP_PCI_AUDIO=1' -j4
```

- Output: `out\recovery3\kernel-diagnostic\bin\kernel.elf`
- Size: 2,854,520 bytes
- SHA-256: `A2862AE201B480C97CD0F8A1CC95A7FB0D99A08ADF37D76A2B79C62B550E8208`
- Architecture: ELF64 x86-64; executable entry `0x100000`.
- The embedded source revision is `843ab3f8d90e`; the full source commit is recorded in the build identity and ISO manifest.
- SHA-256 exactly matches the two fresh RECOVERY2 diagnostic builds. Source and diagnostic flags are unchanged.
- The build has existing non-fatal compiler warnings; no link failure occurred.

### `nm -u -C` review

The fresh final ELF has 22 unique undefined symbol-table names; 20 have matching global definitions in the final image. The two unmatched names remain:

- `__dso_handle`: the object-level weak reference is present in `obj/core/cxx_runtime.o`. The source documents the freestanding runtime’s weak-null fallback and that the kernel has no dynamic linker or destructor execution. The final ELF has no relocation sections (`readelf -r` reports none). The symbol remains in the symbol table, but no unresolved relocation requiring runtime resolution was found.
- `mainCRTStartup`: no kernel object references it. It is residual PE intermediate/default startup metadata; the PE intermediate is not packaged, has no imports, and has a zero `AddressOfEntryPoint`. The production kernel artifact is the ELF whose configured/verified entry is `_start` at `0x100000`.

**CLASSIFIED compatible with the actual loading contract:** the kernel loader consumes the fixed-address ELF load segments and does not perform dynamic symbol resolution. The final ELF has no relocation sections, so neither unmatched name represents a relocation the loader must resolve. A link map was not generated (`-Map` is not in the link command); the object scan, symbol tables, linker output, and final ELF relocation inspection were used instead. No stub, warning suppression, ABI change, or source repair was made. This classification is about the current freestanding ELF contract, not a general claim that every undefined ELF symbol is harmless.

## 6. Hosted regression suites and IVRS scope

**VERIFIED — all four passed**

| Suite | RECOVERY3 result |
|---|---:|
| xHCI | PASS — 307 assertions |
| Modern Input diagnostics | PASS — 140 assertions |
| Intel DMAR / VT-d | PASS — 84 assertions |
| USB controller foundation | PASS |

Logs and executables are under `out\recovery3\tests\`.

AMD IVRS has no standalone suite. The Modern Input diagnostics suite tests synthetic parser/helper cases including checksummed empty IVRS, IVHD types and device entries, select/range routing and aliases, segment/ambiguous routing, IVMD ranges, unsupported bounded entries, malformed/truncated/zero-length/checksum cases, and overflow/bounds handling. This is software parser/helper coverage only; it is not AMD hardware, register, IOMMU, or guest testing.

## 7. Release packaging and R9 diagnostic ISO

**VERIFIED — fresh package built and statically checked**

The isolated release environment from RECOVERY2 was reused at `out\recovery2\release-tools\venv` (Python 3.12.10). Required pinned packages were present: `pyfatfs==1.1.0`, `fs==2.4.16`, `pycdlib==1.16.0`, `appdirs==1.4.4`, `six==1.17.0`, and `setuptools==75.8.0`; `pip check` reported no broken requirements. No global package changes were made.

To preserve the tracked R8-era `ESP` directory, packaging ran in an isolated clone under `out\recovery3\package-repo` at the exact R9 commit. Fresh kernel and loader binaries and a RECOVERY3 build identity were staged there. The ramdisk was regenerated from the tracked R9 ESP wallpaper assets and the already-staged PacMan/DeveloperStudio packages; its SHA-256 (`FD7BC1B738F2ED7E7436407EF1D8892F7642E7CEBFC0EA0AB42E7E77BCB6DE24`) matches the tracked R9 `ESP\ramdisk.img`.

The existing tracked ESP application packages were retained. The root `Apps\DeveloperStudio` package is a different version and does not match the package hash expected by the canonical `build.ps1`; the staged tracked `ESP\Apps\DeveloperStudio` version was therefore preserved. No unrelated application package was rebuilt or modified. The canonical packager initially rejected the copied fresh loader as stale because clone checkout timestamps were newer; after confirming byte hashes and same-HEAD provenance, only the staged EFI/kernel/ramdisk file timestamps in the isolated clone were set to packaging time, then packaging succeeded. Artifact contents and hashes were unchanged.

The canonical command used was:

```powershell
./scripts/create-release-iso.ps1 `
  -Version 0.0.0-r9-recovered-qac -Arch amd64 -SkipBuild `
  -ModernInputDiagnostics -SkipPciAudioForInput3D `
  -PythonPath 'E:/dev/guideXOSServer_MODERN_INPUT/out/recovery2/release-tools/venv/Scripts/python.exe' `
  -OutputBaseName guideXOS-ModernInput-R9-Recovered-QAC
```

Final ISO:

- Path: `E:\dev\guideXOSServer_MODERN_INPUT\dist\guideXOS-ModernInput-R9-Recovered-QAC.iso`
- Size: 91,293,696 bytes
- SHA-256: `69EAC7716607A07F19CBB0AFA958326782FA2B6F6A6AA033373C6693CBE238E5`
- SHA companion: `dist\guideXOS-ModernInput-R9-Recovered-QAC.iso.sha256`
- Manifest: `dist\guideXOS-ModernInput-R9-Recovered-QAC.manifest.json`
- Source: branch `MODERN_INPUT`, commit `843ab3f8d90e0ebbd49e5086d1a905d507e69867`
- Diagnostic flags: `GXOS_INPUT3D_DIAGNOSTICS=1;GXOS_INPUT3D_SKIP_PCI_AUDIO=1`

Manifest and embedded inputs:

| Input | Size | SHA-256 |
|---|---:|---|
| `ESP/EFI/BOOT/BOOTX64.EFI` | 60,928 | `FD8D5F77DF8875025302364F5CB14ABCB899DC1C7ED10D412AE284DA51EE702A` |
| `ESP/kernel.elf` | 2,854,520 | `A2862AE201B480C97CD0F8A1CC95A7FB0D99A08ADF37D76A2B79C62B550E8208` |
| `ESP/ramdisk.img` | 67,108,864 | `FD7BC1B738F2ED7E7436407EF1D8892F7642E7CEBFC0EA0AB42E7E77BCB6DE24` |

Static checks verified the ISO and manifest hash, UEFI El Torito catalog (catalog LBA 31, platform ID `0xEF`, bootable no-emulation entry), boot image at LBA 32, FAT32 EFI image (91,226,112 bytes, SHA-256 `9b3e0f619dcaa3f2d58543fdea0a32f6df5972306903a4247d0a338d935a4e35`), and all 12 packaged ESP files (including app packages and build identity). The extracted EFI image hash matched the manifest; FAT verification matched the loader, kernel, ramdisk, identity, and staged package hashes. Verification records are under `out\recovery3\static-verify\`.

The build identity is `GXOS-INPUT3D-R9-RECOVERY3` with the full R9 source commit and the fresh component hashes. The manifest records `worktreeCleanAtPackagingStart=false` because the isolated packaging clone intentionally staged a changed `ESP/build-identity.txt`; this was not a source worktree modification. Static ISO verification does **not** establish that firmware boots the ISO or that the guest reaches the desktop.

## 8. QAC 2.0 readiness

**VERIFIED — coordinator and supported launch path available**

The QAC 2.0.0 coordinator at `E:\dev\QAC` was online at final read-only inspection. The current process census was one managed QEMU process and zero foreign QEMU processes. There was one running `guideXOSServer` acceptance reservation, with zero queued and zero blocked requests. RECOVERY3 did not create, cancel, release, or alter a reservation or process. QEMU is installed at `C:\Program Files\qemu\qemu-system-x86_64.exe`.

The documented CLI path is `qac run --project guideXOSServer --mode acceptance -- <qemu-system-x86_64.exe> [arguments...]`. QAC launches QEMU itself as the direct child, preserves argument boundaries, keeps the owner process alive until child exit verification, then releases the reservation. It rejects wrapper executables; there is no direct-launch fallback. A graceful shutdown uses the configured loopback QMP endpoint: read greeting, send `qmp_capabilities`, wait for reply, send `quit`, and wait for both QEMU and `qac run` to exit. Do not terminate the child externally. QAC logs are retained under `%LOCALAPPDATA%\guideXOS\QAC\logs` along with R10 serial/stdout/stderr and per-boot evidence.

No checked-in R10-specific runner configuration was found. The recovered ISO can be passed as `-cdrom <ISO path>` in the R10 argument array. Proposed xHCI arguments reviewed statically are `-device qemu-xhci,id=xhci`, separate keyboard and mouse devices attached to `bus=xhci.0`, and a loopback QMP endpoint such as `-qmp tcp:127.0.0.1:<port>,server=on,wait=off`. The full firmware, serial, display, and boot arguments were not established or tested in RECOVERY3. The default guideXOS Server profile and other QAC configuration were not changed.

**BLOCKED — launching R10 at this instant:** the active acceptance reservation must finish and QAC status must be rechecked before requesting the R10 slot. This is a temporary scheduling block, not a build-readiness failure; it does not invalidate the artifacts or supported launch contract.

## 9. Readiness and remaining limits

**Outcome A — `MODERN_INPUT_R10_BUILD_READY`.** All build-readiness gates are satisfied: recovered R9 source identity, fresh diagnostic kernel, fresh EFI loader, symbol concerns classified against the actual loader contract, verified dependencies, passing hosted suites, fresh statically verified ISO, recorded provenance, and an available QAC direct-child acceptance workflow.

**NOT ATTEMPTED:** QEMU guest boot/acceptance, physical-device test, and USB input/HID transport qualification. No xHCI, DMA, USB enumeration, HID, IOMMU, or kernel functionality was implemented during this recovery.

Before R10 guest acceptance, recheck QAC and wait until an acceptance slot is available; then prepare the explicit firmware/serial/QMP arguments and run the ISO only through the documented QAC direct-child path. Preserve the per-boot identity and evidence. Do not interpret this build-ready outcome as guest or physical acceptance.
