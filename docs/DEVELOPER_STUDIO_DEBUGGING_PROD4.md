# Developer Studio Debugging PROD4 — Guest Image Provenance and Offline Staging

Date: 2026-12-25
Outcome: **C — DBG_PROD4_IMAGE_OR_PROTOCOL_BLOCKED**
Execution policy: offline and hosted-only. No QEMU process was started, no guest was booted, no live QAC request was sent, and no service or production image was changed.

## 1. Repository and preservation ledger

| Checkout | Branch | HEAD at preflight | Worktree at preflight | PROD4 action |
|---|---|---|---|---|
| D:\dev\guideXOSServer_DBG_PROD1_V05 | codex/dbg-prod1-v05-integration | 1afb8f67d2cb6ad3ba05abc514269c8a0e67638f | Clean; matched cached origin | Added this report and the package-only staging script. |
| D:\dev\DeveloperStudio_DEBUG | DEVELOPER_STUDIO_DEBUGGING | c1acdb975984f4c0d0c7c3bbcb87d710debfc966 | Three untracked recovery reports | Read-only. All three reports remain untouched. |
| Requested D:\dev\guideXOS_QAC | — | — | Path absent | Read-only reference is D:\dev\QAC. |
| D:\dev\QAC | main | e645cc557b0fbb556b6e18ec1ab6499395063094 | Existing untracked .vs directory | Read-only. The directory remains untouched. |
| D:\dev\guideXOSServer_DEVELOPER_STUDIO | v0.5_DEVELOPER_STUDIO | 801b4763aa09ddd6cab06bf726610063ca0389de | Clean | Read-only v0.5 source reference. |
| D:\dev\guideXOSServer | codex/s22r43r2 | 76609b19cb5e89dc07e6ad0dc6c23196e787051e | Clean | Read-only. Not used as the IDE SDK. |
| D:\dev\DeveloperStudio_MAIN | main | 058c83fe1ae270a103eadc7caca961328e8abe2a | Clean | Read-only. |
| D:\dev\DeveloperStudio_TOOLS | DEVELOPER_STUDIO_TOOLS | a1e3fed206f833100f2cad881fea58773bb3b90e | Clean | Read-only. |
| D:\dev\guideXOSServer_DOTNET_SUPPORT | dotnet-recovery2 | 7840dc7d54d2f9fe4925dc7977761350fcda87e8 | Clean | Read-only. |

The Developer Studio IDE still has untracked DEVELOPER_STUDIO_DEBUGGING_RECOVERY1.md, DEVELOPER_STUDIO_DEBUGGING_RECOVERY1R1.md, and DEVELOPER_STUDIO_DEBUGGING_RECOVERY1R2.md. They were preserved. No Compilation or Task Manager checkout was modified. No reset, rebase, stash, clean, branch switch, history rewrite, or push was performed.

The source and test HEAD for PROD4 began at 1afb8f67d2cb6ad3ba05abc514269c8a0e67638f and remained there through qualification. The only checkout changes are this report and the reusable package-only staging script; no product source or package artifact changed.

## 2. PROD3 integration baseline

The candidate includes the PROD3 implementation commits:

- 61bcdb11f7ae735c4f33a3a2613ed2217b667dbd integrates retained QAC admission and the Phase30B owner-runner.
- dd486166ddc9d66c97c50b228d6855920e48f977 tests the actual Phase28Q entrypoint with fake QAC and process interfaces.
- 1afb8f67d2cb6ad3ba05abc514269c8a0e67638f records the PROD3 actual-entrypoint evidence.

Phase28Q requires retained QAC ownership before guest process creation. Denial, unavailable QAC, stale identity, and ambiguous admission fail closed. The child process is registered and finished through QAC. The owner releases only after verified cleanup.

Phase30B holds one retained owner session across five Phase28Q child attempts. Each attempt has a separate evidence directory and requires the serial acceptance marker. Cleanup uncertainty prevents release. The formal guest result remains **0/5**.

## 3. Server v0.5 guest requirements and available source

The IDE manifest is app schema 1, app ID com.guidexos.developerstudio, kind NativeElf, minimum Server version 0.5.0, ABI guidexos-c-abi-v1, and entry point gx_main. It declares amd64 and arm64 package paths.

The candidate SDK include tree has no diff from the v0.5 release checkout at 801b4763aa09ddd6cab06bf726610063ca0389de. The SDK development_debug.h Git blob is d466a4326c50a53430cebbd5600888c4efc82211 in both checkouts. The newer Server checkout was not substituted for this SDK.

The v0.5 source contains the NativeElf runtime and the Developer Studio debug service code, including development_run_service.cpp, native_app_debugger.cpp, the SDK debug ABI, and kernel NativeElf components. The service source dispatches call-stack, variable, expression, stepping, breakpoint, and memory requests through the NativeElf runtime. The IDE hosted evidence covers DWARF and GXSM support. This establishes source-level support; it does not establish a booted guest runtime.

| Requirement | Source evidence | Offline result |
|---|---|---|
| UEFI architecture | The bootloader project is x64 and the build script installs EFI/BOOT/BOOTX64.EFI. | AMD64 path exists in source. The documented path does not provide an ARM64 UEFI bootloader build. |
| Kernel and boot files | The bootloader opens kernel.elf and ramdisk.img from its EFI filesystem. | No built BOOTX64.EFI or current kernel image is present in the v0.5 candidate checkout. |
| App package and discovery | The Developer Studio package lives under Apps/DeveloperStudio in the source checkout. | build-uefi.ps1 does not copy Apps into ESP or identify a production /Apps mount or discovery path. |
| NativeElf and debugger | NativeElf and debug services are present in source; the bootloader reserves the fixed NativeElf execution region. | Source-level support is present. Guest loading and debugger service operation are unqualified. |
| DWARF and GXSM | IDE tests and PROD2 evidence validate the host-side parser and GXSM artifact path. | The IDE package itself is sectionless. No guest image binds a target fixture, its debug metadata, and the runtime. |
| Writable storage | The repository contains test ext4 and FAT32 files, and the QEMU script can expose the ESP directory read-write. | No production writable data volume or immutable-assets/data-volume split is defined. |
| Firmware and emulator | QEMU 11.0.0 is installed. The candidate contains OVMF.fd and OVMF_VARS.fd. | The two OVMF files have the same SHA-256 and no retained firmware build identity. Their presence is not a firmware qualification. |

The v0.5 build-uefi.ps1 rebuilds the bootloader and kernel and writes into the checkout’s ESP directory. Its Clean option removes that directory, and RunQemu is an explicit launch option. The regular build.ps1 has similar in-checkout output behavior. These scripts do not generate a release ISO or disk image, do not stage Developer Studio, and do not emit a source-to-image provenance manifest. QEMU is given a writable FAT view of the ESP directory; that is not a retained production disk image.

The bootloader loads kernel.elf and ramdisk.img into memory. The documented ramdisk generator builds the wallpaper runtime image mounted at /system/wall. That is not a Developer Studio application filesystem. The candidate kernel feature report also lists RAM disk and FAT32 as not present. No verified route from the boot media to /Apps/DeveloperStudio was found. Building an image around an assumed route would invent an unverified production assembly procedure, so no image was created.

Host dependency identities were recorded without launching QEMU:

| Dependency | Identity |
|---|---|
| QEMU | 11.0.0, v11.0.0-12122-ga4bb4b10c9; executable SHA-256 A930E028F93D0FA47E4D58BDAD2432F7466DC2B6AF0AE376F77EF7A298FFDD02. |
| OVMF.fd | 3,653,632 bytes; SHA-256 2DF617A6FD1BAE41EC7C0E3BCECA96C928A5A88D8DC198468D34733393AB2792. |
| OVMF_VARS.fd | 3,653,632 bytes; the same SHA-256 as OVMF.fd. Neither file has a retained firmware build record. |

## 4. Guest-image discovery and provenance

The candidate and the v0.5 release checkout contain no ISO, QCOW, VHD, VHDX, or raw production guest. The candidate’s image-like files are test or runtime data:

| Path | Type and size | SHA-256 | Identity and assessment |
|---|---|---|---|
| D:\dev\guideXOSServer_DBG_PROD1_V05\disks\test-ext4.img | 64 MiB test filesystem | FE583642A0E82967E4FADFF706BE2D9D147EBCBACC9CDC56E8E9AA4F748621A1 | Test data image. No guest build receipt. |
| D:\dev\guideXOSServer_DBG_PROD1_V05\disks\test-fat32.img | 64 MiB test filesystem | 566F8936D0E9F3351043D7A7C56ED2CD27EB4AE7343E491470167D0FE11B0FEA | Test data image. No guest build receipt. |
| D:\dev\guideXOSServer_DBG_PROD1_V05\assets\Disks\test-ext4.img | 64 MiB test filesystem | B607880F7083CC42729F590AB30E25AF531582AE2724B237E00D66EDB0B732EA | Test asset. No guest build receipt. |
| D:\dev\guideXOSServer_DBG_PROD1_V05\assets\Disks\test-fat32.img | 64 MiB test filesystem | 0D6F82E808F7F83ED8B7F5F04A8CDDECC8F65A81ACF724F59D14D1E148DE9A32 | Test asset. No guest build receipt. |
| D:\dev\guideXOSServer_DBG_PROD1_V05\ESP\ramdisk.img | 64 MiB opaque ramdisk | 7E93E34732526DBFFEE097912F776467B0DD03C989CBDA06F4AA24B0945A969B | Wallpaper/runtime data, not a boot or app image. |

The v0.5 release checkout contains the corresponding test files at D:\dev\guideXOSServer_DEVELOPER_STUDIO\disks\test-ext4.img, D:\dev\guideXOSServer_DEVELOPER_STUDIO\disks\test-fat32.img, D:\dev\guideXOSServer_DEVELOPER_STUDIO\assets\Disks\test-ext4.img, D:\dev\guideXOSServer_DEVELOPER_STUDIO\assets\Disks\test-fat32.img, and D:\dev\guideXOSServer_DEVELOPER_STUDIO\ESP\ramdisk.img. Their SHA-256 values match the candidate values in the table. Their provenance confidence is low for guest qualification because no guest build receipt binds them to a bootable system.

The recent S22R52 artifact set contains a source-identified AMD64 image, but it is from a different Server V03 public-preview profile:

| Path | Type and size | SHA-256 | Provenance and contents | PROD4 decision |
|---|---|---|---|---|
| D:\CodexArtifacts\S22R52\package-v2\diagnostic-UEFI.img | 128 MiB raw FAT32 ESP image; AMD64 UEFI boot files | 1F4F56B4BEB8E20FE623FA87680EC649E8FF2E1B4CBF2A9360BE72A7D3EA1ADB | Build receipt names source commit 6aa66f1dcf8154b587cc3303a8b7650628ddd8f6 and profile ServerV03PublicPreviewPacManOnly. It records BOOTX64.EFI, kernel.elf, ramdisk.img, and PacMan. The receipt explicitly says Developer Studio was not selected. FAT32 media is writable. Receipt confidence is high for this different release profile. | Source-identified for another Server line; incompatible with this v0.5 qualification. |
| D:\CodexArtifacts\S22R52\package-v2\S22R51R3-NOTEPAD-NOT-PUBLIC.iso | ISO 9660 / El Torito UEFI image, 134,285,312 bytes | 5D22C98603062AEE902658AA160371C3B73E14BF879E7EE4A66B43BFFA55CE0E | Verification receipt reports UEFI platform ID 0xEF and embeds the FAT32 image above. Guest ledger records source commit 6aa66f1dcf8154b587cc3303a8b7650628ddd8f6. The ISO is read-only media; guest writes used a separate test data image. | It does not include Developer Studio and is not Server v0.5. |

The S22R52 receipt is useful provenance for that separate release profile. It does not supply the missing v0.5 image. Its app selection and SDK identity do not match the required Developer Studio package. The ISO receipt has high confidence for its embedded boot image and El Torito metadata, but it records the same incompatible release profile and no Developer Studio package.

No candidate image was built, copied, mounted, or booted. No guest-image SHA-256 is available for PROD4.

## 5. Developer Studio package provenance

The manifest hash in the v0.5 candidate matches its historical recorded identity. The pre-existing candidate ELFs did not match the recorded release hashes and had no build receipt binding them to IDE source, SDK, compiler, linker, or build arguments.

| Artifact | Existing candidate file | Existing SHA-256 | PROD4 staged size | PROD4 staged SHA-256 |
|---|---:|---|---:|---|
| Apps/DeveloperStudio/app.json | 2,217 bytes | 47A9C855AE32A372CC7674350A9E7255BB58927FF943798CC929F6EDFCBCF1BE | 2,217 bytes | 47A9C855AE32A372CC7674350A9E7255BB58927FF943798CC929F6EDFCBCF1BE |
| AMD64 developerstudio.elf | 1,128,572 bytes | 1387CB09F2026252E4A277E96256C2BB59D06AE70ACFAA56A84EFEFF2F9CF845 | 1,158,692 bytes | F38F9A714B2127413F000F8E50C3050E5FF88ED73FCBEE184A4639441E270F06 |
| ARM64 developerstudio.elf | 1,286,380 bytes | AB0F3BDF55F8660F6542392DE4D9740FC1ADF91327892FFAC5B00847967A804F | 1,323,380 bytes | 7754F3F83D0423D188968F650F381518F80BA427CB7B5C51E8F4BA57A9ACD822 |

Two independent builds from IDE HEAD c1acdb975984f4c0d0c7c3bbcb87d710debfc966 and the selected v0.5 SDK produced identical manifest and ELF hashes. Both ELF hashes match the historical v0.5 release identities. This resolves the earlier mismatch for the newly staged package: the recorded input set deterministically produces the historical hashes. The old candidate ELFs remain unverified because no producer receipt or matching build inputs were found for those bytes. Their filesystem timestamps differ, but timestamps alone do not establish source identity.

The tracked last-change commits are c237db2e8c484c1adcafa786ee8e8773bd386346 for app.json and the ARM64 ELF, and ec7a48a33e3a073a0037bcf146dd61a2415bbd47 for the AMD64 ELF. The current file modification times are 2026-12-05 17:44:02 UTC for app.json, 2026-12-07 23:59:37 UTC for ARM64, and 2026-12-13 15:50:31 UTC for AMD64. These repository and filesystem dates do not bind the binaries to an IDE source commit, SDK, compiler version, or build arguments.

The package procedure used IDE build.ps1 with Configuration DebugSymbols and TargetArchitecture amd64 or arm64. The IDE source was exported at its pinned commit into separate source-a and source-b archives. The DebugSymbols build uses Clang 22.1.8 and LLD 22.1.8, freestanding compilation, -g and -O0, a source-root prefix map, no exception or RTTI runtime, and static NativeElf linking at 0x50000000. AMD64 also uses -mno-red-zone. llvm-objcopy strips section tables after linking. The build uses SDK headers directly and links the app object files with LLD; it does not link a separate SDK library.

The hosted build tools were Clang 22.1.8, LLD 22.1.8, LLVM objcopy 22.1.8, MinGW-W64 g++ 15.2.0, and Windows PowerShell 5.1.26100.10248. The manifest entries remain relative package paths. Debug compilation paths are remapped from the source root.

Each isolated source archive generated the phase8, phase9, and phase10 DWARF fixture ELFs before invoking build.ps1. The first attempt against the active IDE checkout stopped in the DWARF locals test because those generated fixtures were absent. No IDE checkout files were written. The isolated retries passed and produced the deterministic package. Both package audits reported exactly the three expected files, valid JSON, ELF64 little-endian ET_EXEC files for AMD64 and AArch64, and no section table.

The initial package outputs and build logs are retained at:

D:\CodexArtifacts\DBG-PROD4-package-stage-20261224-173410

The machine-readable package provenance file is PROD4-package-provenance.json in that directory, SHA-256 219A170DCFFD953B0ED7C0BC132CF040EBA4D4E838D9751E46A7C593906B144C. The output contains package runs repro-a and repro-b. It is package evidence only; it contains no guest image.

## 6. Offline staging procedure and limit

The tracked repeatable package staging procedure is scripts/Stage-DeveloperStudioProd4Package.ps1. It requires Windows PowerShell 5.1, verifies the pinned IDE HEAD and the SDK include tree from the expected Server commit, exports one pinned IDE archive into two isolated source copies, generates the phase8/9/10 DWARF fixtures in each copy, builds both architectures, audits the exact package, compares the two result sets, and writes a JSON provenance manifest. OutputRoot must be a new path outside both source checkouts. The script does not create or modify a guest image.

It was run end to end on 2026-12-25 with:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\Stage-DeveloperStudioProd4Package.ps1 `
  -IdeRoot D:\dev\DeveloperStudio_DEBUG `
  -OutputRoot D:\CodexArtifacts\DBG-PROD4-script-validation-20261225-r2
```

The run passed four architecture builds and both package audits, with the IDE build script's model and project checks enabled. Its package hashes match the independent manual reproduction above. The provenance manifest records Clang, LLD, LLVM objcopy 22.1.8, and MinGW g++ versions. It is at D:\CodexArtifacts\DBG-PROD4-script-validation-20261225-r2\PROD4-package-provenance.json, SHA-256 218F58BBD2ACBDBF754EBD5DC7D223F881304A8594EB492D180F560F4965B81E. Both external evidence directories are retained through handoff.

The verified package staging sequence is:

1. Pin the IDE at c1acdb975984f4c0d0c7c3bbcb87d710debfc966 and Server v0.5 SDK at the selected candidate HEAD.
2. Export the IDE source into a new isolated directory. Do not use the active IDE worktree as a build output root.
3. Build the phase8, phase9, and phase10 DWARF fixtures inside that isolated source copy.
4. Run the IDE build.ps1 separately for amd64 and arm64 with DebugSymbols, a new ServerRoot under the isolated output directory, and SdkInclude pointing at the pinned v0.5 SDK.
5. Run tests/validate-developer-studio-package.ps1 against the staged Apps/DeveloperStudio package.
6. Record manifest and ELF hashes, source commits, tool versions, arguments, and audit results in a machine-readable package provenance file.
7. Repeat into a second new output root and compare normalized package paths and SHA-256 values.

Two independent package runs passed with identical file hashes. A complete production staging procedure cannot be defined from the available v0.5 source because the documented boot build does not define how the app package reaches a guest-visible /Apps filesystem, how the runtime finds it, or how writable project data is separated from immutable assets. There is no authenticated v0.5 guest receipt to reuse. PROD4 therefore stops before image assembly rather than introduce a new image format or undocumented installation rule.

## 7. QAC protocol and operational compatibility

The read-only QAC source checkout is main at e645cc557b0fbb556b6e18ec1ab6499395063094. Current retained artifact identities are:

| Artifact | Product version | Bytes | SHA-256 |
|---|---|---:|---|
| D:\CodexArtifacts\QAC_RECOVERY4\candidate-coordinator\GuideXOS.QAC.Coordinator.exe | 1.0.0+e645cc557b0fbb556b6e18ec1ab6499395063094 | 162,816 | B9D77A227A4AA51AF467D41B0E0A9C65C538700CAF9795CAFAA62ADF9A677855 |
| D:\CodexArtifacts\QAC_RECOVERY4\candidate-cli\GuideXOS.QAC.Cli.exe | 1.0.0+e645cc557b0fbb556b6e18ec1ab6499395063094 | 162,304 | 582E58E278289500EF30BE0CF7E4B434C4A48CF666605F3C5207739997928AB5 |

Both PROD3 launchers use QAC protocol v1 over the guidexos-qac-v1 named pipe. The Phase28Q and Phase30B code uses the direct named-pipe client; it does not require the CLI wrapper. The inspected coordinator and CLI are matching v1 artifacts from the QAC source commit above. No live pipe request was made, so live client-to-coordinator IPC remains unqualified.

Protocol v1 has no stable admission request ID. If a request response is lost, the client makes a read-only list query and accepts reconciliation only when exactly one reservation matches the current owner PID and start time, verified owner liveness, project, mode, and retained-session flag. Zero or multiple matches remain ambiguous and prevent launch. An ambiguous admission never authorizes QEMU. The reservation ID is not treated as a bearer token. Child launch requires prepareLaunch and registerChild; child exit requires finishChild. The owner releases only after verified cleanup and a childless granted session.

These source checks and fake-interface tests establish fail-closed v1 behavior. They do not prove live IPC behavior or cross-launcher scheduling. QAC v2 work with request IDs is not established as deployed. If a later rollout requires v2 reconciliation guarantees, compatible client and coordinator artifacts must be deployed together and qualified before a real run.

The Phase30B owner entrypoint is scripts/Invoke-DeveloperStudioPhase30BOwner.ps1. It accepts QacAdmissionTimeoutSeconds, GuestTimeoutSeconds, and EvidenceRoot. Each child uses scripts/smoke-compiler-bootstrap.ps1 with Phase28QOnly, BootCount 1, the retained session ID, and its own EvidenceOutputDirectory. The expected success marker is DEVELOPER_STUDIO_PHASE28Q_PASS. Each attempt records qualification-output.log and boot evidence; the owner summary records the five attempt outcomes and final release.

Cross-launcher ownership remains open. PROD3 did not establish global serialization for all Server, Developer Studio Tools, Task Manager, C176, and .NET Support launch paths. The current v0.5 branch changes only the Developer Studio Phase28Q and Phase30B paths. QAC capacity and project-owner scheduling approval are unknown in PROD4: no current coordinator status was requested and no scheduling approval was found in the inspected records. An idle or historical coordinator census is not a launch authorization.

## 8. Hosted qualification

| Check | PROD4 result | Evidence boundary |
|---|---:|---|
| Phase28Q actual-entrypoint admission | 15/15 passed | Fresh fake QAC and fake process interfaces; no QEMU or live pipe. |
| Phase30B owner-runner | 16/16 passed | Fresh fake interfaces; verifies one owner, five isolated attempt paths, and cleanup rules. |
| QAC acceptance helpers | 35/35 passed | Fresh hosted tests; fake interfaces only. |
| Windows PowerShell 5.1 parsing | 5/5 passed | Retained-session module, owner-runner, bootstrap, and both new admission/owner tests. |
| Developer Studio package build and audit | 8 architecture builds and 4/4 audits passed across manual reproduction and script validation | Both source runs produce matching normalized package hashes. The tracked script independently passed four builds and two audits with all inline model and project checks enabled; the earlier manual run explicitly skipped those two checks. |
| Guest-image structural validation | Not run | No Server v0.5 guest image exists in the candidate set. |
| QAC live IPC or capacity | Not run | No coordinator contact or reservation was made. |
| QAC hosted suite | 86/86 passed in PROD3 | Historical fresh result at QAC source HEAD e645cc557b0fbb556b6e18ec1ab6499395063094; QAC source did not change. |
| Native debugger runtime and focused contracts | 5/5 runtime and 6/6 focused contracts passed in PROD3 | Historical fresh result at unchanged Server/IDE debugger source. |
| IDE CTest, GXSM, Phase15 | IDE CTest 34/34, GXSM regression 6/6, and Phase15 passed in PROD2 | Historical evidence. IDE source, SDK, and runtime dependencies did not change in PROD4, so these are not presented as fresh PROD4 results. |

Formal Phase30B remains **0/5**. No QEMU launch is implied by any hosted result.

## 9. Production guest readiness

| Readiness gate | Status | Evidence |
|---|---|---|
| Trustworthy Server v0.5 image provenance | **Fail** | No v0.5 production image or complete image build receipt was found. |
| Developer Studio package compatibility | **Pass for the staged package** | IDE c1ac and v0.5 SDK inputs reproduce both historical package hashes twice. |
| Exact package included in guest image | **Fail** | No image was assembled; S22R52 explicitly did not select Developer Studio. |
| Mandatory Phase28Q admission present | **Pass in source and hosted tests** | Fresh 15/15 fake-interface result. |
| Phase30B retained owner-runner present | **Pass in source and hosted tests** | Fresh 16/16 fake-interface result. |
| QAC protocol compatible | **Source-level v1 match; operational gate open** | Current artifact hashes and v1 source match the client. Live IPC and deployment were not tested. |
| No remaining ownership bypass | **Not established globally** | Other launcher tracks and cross-launcher coordination remain unverified. |
| Real guest launch entrypoints identified | **Pass** | Owner-runner and Phase28Q bootstrap paths and arguments are recorded above. |
| Cleanup and evidence rules defined | **Pass in hosted source** | Per-attempt marker, logs, child finish, and safe owner release are tested with fakes. |
| Required hosted checks pass | **Pass for applicable fresh checks** | Launcher tests, package audits, and deterministic package builds pass. Guest-image checks cannot run without an image. |

**Decision: NO-GO for a production guest qualification attempt.** Offline package staging is reproducible, but there is no trustworthy v0.5 guest image and no validated application installation path into one. Live QAC compatibility, global launcher scheduling, QAC capacity, and project-owner approval are also unestablished. Formal Phase30B remains **0/5**.

## 10. Outcome and recommended next phase

Outcome is **C — DBG_PROD4_IMAGE_OR_PROTOCOL_BLOCKED**. The package was staged reproducibly, but a concrete guest-image build and provenance dependency prevents a trustworthy offline guest candidate. No image hash is reported.

Recommended next phase: **DBG-PROD5 — Authenticated Server v0.5 Guest Image Assembly and QAC Handoff**.

The next phase should obtain an authenticated Server v0.5 guest image or an owner-approved, source-identified image assembly procedure. That procedure must define the AMD64 UEFI boot files, v0.5 kernel/runtime, guest-visible /Apps/DeveloperStudio package, NativeElf discovery and launch path, debugger target symbols, firmware identity, and a separate writable project-data volume. It should then produce two isolated builds with machine-readable receipts and offline structural checks. Before any guest launch, the project owner must approve the schedule, QAC capacity must be checked, all shared launchers must honor the same ownership policy, and the deployed coordinator/client protocol must be verified under separate authorization. Only then should a separately authorized QAC-owned Phase30B attempt collect five real guest results.

No deployment, coordinator change, reservation, guest boot, QEMU launch, or follow-on phase was started in PROD4.
