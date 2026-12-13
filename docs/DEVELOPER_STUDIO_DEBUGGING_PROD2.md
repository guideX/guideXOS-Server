# Developer Studio Debugging PROD2 — QAC Integration Recovery

Date: 2026-12-13  
Outcome: **C — DBG_PROD2_BLOCKED**  
Execution policy: hosted-only. No QEMU, guest boot, QAC admission, coordinator action, or deployment was performed.

## Scope and repository ledger

The work used the isolated Server v0.5 candidate. The requested QAC path in the task, D:\dev\guideXOS_QAC, was absent; the available reference checkout was D:\dev\QAC.

| Checkout | Branch | Starting HEAD | Ending validated source/test HEAD | Closeout state |
|---|---|---|---|
| D:\dev\guideXOSServer_DBG_PROD1_V05 | codex/dbg-prod1-v05-integration | 7fb6060e43afc79767c9f0e16fbfc2d75b701176 | 091e9c6079f37ee27b87d60809dfd33d3902a16a | Test fixes committed. This report is the separate final closeout change. |
| D:\dev\DeveloperStudio_DEBUG | DEVELOPER_STUDIO_DEBUGGING | c1acdb975984f4c0d0c7c3bbcb87d710debfc966 | c1acdb975984f4c0d0c7c3bbcb87d710debfc966 | Read-only. Its three untracked recovery reports remain untouched. |
| D:\dev\QAC | main | 1ea193258690f9e7b39390b101a117166ef8bbdd | 1ea193258690f9e7b39390b101a117166ef8bbdd | Read-only. Existing untracked .vs/ remains untouched. |
| D:\dev\guideXOSServer | main | f7e298ef2d0e66f3e83ff88de980f18adea5f9b9 | f7e298ef2d0e66f3e83ff88de980f18adea5f9b9 | Read-only, clean. |
| D:\dev\guideXOSServer_DBG_PROD1 | codex/dbg-prod1-integration | 0ad340eb6e003c589d4de3efc93d2a9bb1f0de88 | 0ad340eb6e003c589d4de3efc93d2a9bb1f0de88 | Read-only, clean. |
| D:\dev\guideXOSServer_DOTNET_SUPPORT | dotnet-recovery2 | e085164ed4270e64509b9d84d246db83de52730a | e085164ed4270e64509d9b84d246db83de52730a | Read-only. The separate RECOVERY3-R3A-G qualification and QEMU scheduling handoff remain pending. |

The IDE's untracked reports preserved in place are DEVELOPER_STUDIO_DEBUGGING_RECOVERY1.md, DEVELOPER_STUDIO_DEBUGGING_RECOVERY1R1.md, and DEVELOPER_STUDIO_DEBUGGING_RECOVERY1R2.md. No active Server, .NET Support, IDE, or QAC source checkout was changed. The report is committed separately after the validated source/test commit. The final documentation closeout commit sequence and resulting branch HEAD are recorded in the task closeout.

## Historical integration source provenance

The requested historical source references were:

- Phase30B owner-runner: c2dada8520c58f7ebb9d80f35477cb81211a4256.
- Phase28Q correction: a7b78a527b85fb30f810c414fa6c21e15fba1895.
- Task Manager retained-runner work: 1ccd715a5644f75f956b2e7402426887e8faa888.
- C176 integration: 79070db55997cd867ee79134ee505b39ea5df35d.

Those objects and their expected source files were absent from the accessible candidate, diagnostic Server, v0.5 Server, IDE, QAC, and .NET Support repositories. The referenced GitHub commit lookup for the retained-session module returned 404, and the SSH remote lookup could not authenticate. QAC reports under docs/QAC_SHARED_QEMU_COORDINATION_PHASE3.md and PHASE4 through PHASE4R2.md describe the protocol and staged results, but the retained Phase4R2 staging directories no longer contain source files. Phase3 explicitly records that the original owner-runner source was not recovered. Its staged reconstruction is not trusted historical source.

The task forbids recreating the implementation from its contract. Therefore no Phase28Q fix, retained-session module, Phase30B runner, or owner-runner test was fabricated or integrated. QAC's own hosted suites and helper tests can be run from current QAC source, but they cannot validate absent Developer Studio entrypoints.

## Phase28Q fail-closed admission

In the v0.5 candidate's scripts/smoke-compiler-bootstrap.ps1, QAC admission is enabled only when -QacDeveloperStudioAcceptance is supplied. The Phase28Q path otherwise reaches the direct Process.Start launch of QEMU. The candidate has no retained-owner token parameter or shared retained-session owner module, and -Phase28QOnly by itself does not enforce authoritative admission.

This leaves the required fail-closed invariants unimplemented in this candidate: QAC unavailable or denial must prevent process creation; forged and stale ownership must fail; retained parent ownership must survive child completion; cancellation and startup failure must clean up owned resources; foreign processes must not be terminated; and there must be no unmanaged fallback. Since the reviewed correction source is unavailable, no corresponding admission regression tests could be run against the actual integrated entrypoint. Historical QAC Phase4R2 results are not fresh validation of this candidate.

## Phase30B retained-session runner

The required scripts/Invoke-DeveloperStudioPhase30BOwner.ps1, scripts/DeveloperStudio.QacRetainedSession.psm1, and tests/test-phase30b-qac-owner.ps1 are absent. There is no real per-attempt runner to invoke or test here. No five-attempt hosted simulation was substituted for production guest boots.

Phase30B remains formally **0/5**. The historical report's 9/9 owner simulations are historical evidence only; they were not rerun against the absent source. Stale token rejection, one retained session across all attempts, competing admission denial, per-attempt evidence, failure-boundary behavior, cleanup-before-release, and foreign-process preservation remain unverified in this candidate.

## External launcher coordination scope

The formal Phase30B contract and QAC coordination reports identify additional launch paths that affect shared QEMU ownership:

- QAC native managed launches.
- The Developer Studio Phase28Q launcher and the missing Phase30B owner-runner.
- C176, whose historical source commit is unavailable and whose integration was isolated; it was not merged into .NET Support.
- Task Manager R2/R3. Phase4R2 reports say the staged generated runners differ from the historical/production ignored runners; the staged files were not installed.
- Other direct Server QEMU paths include scripts/build-uefi.ps1, scripts/smoke-appmodel-launchshadow.ps1, scripts/smoke-desktop-startup-sync.ps1, scripts/smoke-imageviewer-baremetal-runtime.ps1, scripts/smoke-live-directory-desktop-runtime.ps1, and scripts/smoke-navigator-kernel.ps1.
- .NET Support run-c107, run-c108, run-c120, and run-c156 paths also participate in the wider scheduling picture.

This phase changed none of those launchers. Passing hosted tests in the scoped IDE and Server paths would not establish global QEMU coordination. No shared scheduler handoff was observed. The .NET Support report docs/dotnet/DOTNET_RECOVERY3_R3A_FRAME_OWNERSHIP_AND_TASK_ADDRESS_SPACE.md still marks RECOVERY3-R3A-G pending and QEMU scheduling priority unresolved.

## Native debugger test reconciliation

Candidate Server debugger production files match the historical backend at e16a00267413ac676c3adc58244c65412acf9e3a. No production debugger implementation was changed.

The current runtime test read shared code bytes immediately after a command returned, although the command releases the target thread and the target may already execute its single-step and rebind the breakpoint. The observed failure matched this historical test-harness race, not a production regression. The correction in tests/native_debugger_runtime_test.cpp now checks stable command acceptance at that point. Deterministic follow-up assertions still prove the single-step trap, instruction-pointer/counter progress, breakpoint rebinding, Step Out return trap, and teardown byte restoration. It adds no delay and does not remove the execution/restoration proof.

The focused ABI contract in tests/native_breakpoint_manager_contract_test.cpp was also corrected: the policy request boundary ends at offsetof(commandGeneration), while a full step request includes commandGeneration. No production ABI changed.

Fresh results: the corrected native debugger runtime passed **5/5 invocations**. Six focused Server debugger contract tests passed **6/6**. The test changes are limited to those two files.

## Fresh hosted qualification

All results below are fresh runs for this work, except where explicitly marked historical.

| Check | Fresh result |
|---|---:|
| IDE CMake build and CTest from IDE HEAD c1acdb975984f4c0d0c7c3bbcb87d710debfc966 | **34/34 CTest passed** |
| GXSM fixture Server-root regression | **6/6 passed** |
| Native debugger focused contracts | **6/6 passed** |
| Native debugger runtime | **5/5 invocations passed** |
| Hosted Phase15 real UI stepping lifecycle | **Passed** |
| Hosted positive GXSM two-session lifecycle | **Passed** |
| QAC Debug build and hosted suite | **Build: 0 warnings, 0 errors; 86/86 passed** |
| QAC Release build and hosted suite | **Build: 0 warnings, 0 errors; 86/86 passed** |
| Developer Studio QAC acceptance helper suite, Windows PowerShell 5.1 | **25/25 passed** |
| Phase28Q actual-entrypoint admission regressions | **Not run: correction source absent** |
| Phase30B actual owner-runner simulation | **Not run: owner source absent**; 9/9 is historical only |

The IDE CTest first exposed missing generated Phase8/9/10 ELF fixture files in the fresh archive. Those fixtures were generated only in the temporary IDE archive, then the full CTest rerun passed 34/34. No fixture-generation files were written to the IDE checkout.

The hosted Phase15 run proved real UI Step Into, Step Over, and Step Out with mapped stops, live call stack and locals, breakpoint ownership and cleanup, continued target execution, and clean target and Server teardown. The hosted positive GXSM run passed two separate target launches: it accepted GXSM v2 metadata, read live counter values, evaluated the watch, stepped over and out, verified fresh target identity on relaunch, and confirmed exit and cleanup for both sessions. Both runs used an experimental hosted Server executable built from candidate source in a temporary archive; neither launched QEMU.

QAC Debug and Release qualification used a fresh temporary archive of QAC HEAD 1ea193258690f9e7b39390b101a117166ef8bbdd. The QAC output states no coordinator or QEMU child was launched. The acceptance helper suite did not contact the coordinator or request admission.

## Package identities and compatibility

The Developer Studio package was rebuilt and audited in a temporary Server v0.5 package root using IDE source HEAD c1acdb975984f4c0d0c7c3bbcb87d710debfc966 and the v0.5 SDK/source HEAD 7fb6060e43afc79767c9f0e16fbfc2d75b701176. The candidate's existing package outputs were left unchanged. The temporary output identities match the historical DBG-PROD1 package identities:

| Artifact | Bytes | SHA-256 |
|---|---:|---|
| app.json | 2,217 | 47A9C855AE32A372CC7674350A9E7255BB58927FF943798CC929F6EDFCBCF1BE |
| AMD64 developerstudio.elf | 1,158,692 | F38F9A714B2127413F000F8E50C3050E5FF88ED73FCBEE184A4639441E270F06 |
| ARM64 developerstudio.elf | 1,323,380 | 7754F3F83D0423D188968F650F381518F80BA427CB7B5C51E8F4BA57A9ACD822 |

The manifest requires minGuideXOSVersion 0.5.0 and includes AMD64 and ARM64 entry points. Both artifacts validated as little-endian ELF64 ET_EXEC with no debug sections. Tool versions recorded on this host: Clang 22.1.8, LLD 22.1.8, CMake 4.3.1, .NET SDK 11.0.101, MinGW g++ 15.2.0. The hosted experimental Server executable built from v0.5 source has SHA-256 BF7B32D2ECD30E227B33A24C1948509BA65F678FF80C770D90AF67D3E37AFE9D. This validates hosted package and SDK compatibility; it does not establish a matching bootable guest image.

## Guest-image provenance and dependencies

No authenticated Server v0.5 production guest image matching this IDE package was found. The candidate contains only 64 MiB test ext4/FAT32 images and ESP/ramdisk.img; it contains no ISO, QCOW2, VHD, or VHDX guest, no matching UEFI kernel image, and no manifest binding a kernel, Developer Studio package, and firmware.

The inventoried disk hashes are:

- disks/test-ext4.img: FE583642A0E82967E4FADFF706BE2D9D147EBCBACC9CDC56E8E9AA4F748621A1.
- disks/test-fat32.img: 566F8936D0E9F3351043D7A7C56ED2CD27EB4AE7343E491470167D0FE11B0FEA.
- ESP/ramdisk.img: 7E93E34732526DBFFEE097912F776467B0DD03C989CBDA06F4AA24B0945A969B.

The host has QEMU 11.0.0 and OVMF files, but tool presence does not establish guest compatibility or image provenance. No guest image was generated or booted. A verified Server v0.5 image and manifest are still required.

## Decision and next milestone

**NO-GO for production guest verification. Outcome C — DBG_PROD2_BLOCKED.** The debugger harness race is resolved and the fresh hosted package, QAC, Phase15, and GXSM lifecycle checks pass. A trustworthy integration candidate is still blocked by missing reviewed Phase28Q and Phase30B source, unverified actual-entrypoint ownership tests, the missing authenticated matching guest image, and unresolved shared QEMU scheduling priority. Formal Phase30B remains **0/5**.

The next milestone is to recover the exact reviewed source or verifiable patches and their dependencies from the source owner, verify provenance, and port those sources into this v0.5 candidate without weakening their contracts. Then run the actual Phase28Q and Phase30B fake-client/fake-process entrypoint tests and coordinate the broader launcher scope and .NET Support scheduling handoff. Establish and authenticate the matching guest image before proposing a separately authorized production guest run. No further phase is started by this report.
