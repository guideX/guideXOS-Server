# NAVGENERAL-RECOVERY2 — NVMe Recovery Report

**Date:** 2026-11-29
**Outcome:** A — pinned dependencies, hosted regressions, AMD64 builds, and fresh NAVHTTPS24 / controlled NAVHTTPS17 guest qualifications passed. Guest B passed from a worktree whose tracked tree content is the final recovery source tree; a post-commit repeat was blocked before launch when another project's QEMU acquired QAC.

## 1. Starting repository and Git state

- Repository: `E:\dev\guideXOSServer_NAVIGATOR_GENERAL`
- Branch: `NAVIGATOR_GENERAL_IMPROVEMENTS`
- Starting HEAD: `14a5c2b07935db0676edba8ba988f47961b1c4da`
- Starting upstream tracking ref: `origin/NAVIGATOR_GENERAL_IMPROVEMENTS`
- At the checkpoint, the local branch and its remote-tracking ref were equal (0 ahead, 0 behind). The starting commit itself is the documentation-only RECOVERY1 commit, and is already on the tracked remote ref. This differs from the prompt's possible “one documentation-only commit ahead” state.
- HTTPS source baseline: `a938771f937ed8fe2ee3562ed99ed6f85b297237`.
- Reported missing commit `eb283a7f49649a92df74bcdd2ff25a139ae8b476` is absent. No claim is made that it was recovered.
- The pre-existing `out/navgeneral-recovery1-20261129/` and `tmp/navhttps21-distrust-after-20261117/` trees were preserved. New recovery artifacts are under `out/navgeneral-recovery2-20261129/`.
- No SQL Database, I219-LM, physical NIC DMA, or Main Integration changes were made.

## 2. Exact dependency pins

The authoritative identities are from `guidexos/mbedtls.lock`, not from a latest-release lookup:

| Dependency | Version | Upstream | Exact commit |
| --- | --- | --- | --- |
| Mbed TLS | 4.1.0 | `https://github.com/Mbed-TLS/mbedtls.git` | `0fe989b6b514192783c469039edd325fd0989806` |
| TF-PSA-Crypto | 1.1.0 | `https://github.com/Mbed-TLS/TF-PSA-Crypto.git` | `29160dd877d29658279fd683b2ae57b320ddcf09` |

The restored layout is `third_party/mbedtls/`, with TF-PSA-Crypto at `third_party/mbedtls/tf-psa-crypto/`. The checkout uses `core.longpaths=true` and `core.autocrlf=false` before submodule checkout. The exact patched-source hash list and generated overlay hashes are in `guidexos/mbedtls_profile.json`. In particular, the patched `library/x509_crt.c` SHA-256 is `101864b5b5dbec8a847108db5c0404390a5009d21b0f219847ccb24a5c3dfac8`.

The required ordered patch series is:

1. `patches/mbedtls/0001-guidexos-phase8f.patch`
2. `patches/mbedtls/0002-guidexos-phase8i-crypto-trace.patch`
3. `patches/mbedtls/0003-guidexos-phase8j-crypto-diagnostics.patch`
4. `patches/mbedtls/0004-navhttps19-name-constraints.patch`

The checked-in profile overlay consists of `guidexos/mbedtls_config.h`, `guidexos/crypto_config.h`, and `guidexos/mbedtls_sources.mk`. The AMD64 build consumes these via `MBEDTLS_CONFIG_FILE="guidexos/mbedtls_config.h"` and `TF_PSA_CRYPTO_CONFIG_FILE="guidexos/crypto_config.h"`, with the freestanding `GXOS_BARE_METAL` build flags. The source checkout was cloned from the two authoritative repositories, detached at the exact lock commits, and verified against the lock and profile before build use. All four patches applied and `scripts/verify-mbedtls-profile.ps1` reported `MBEDTLS_PROFILE_VERIFY=PASS`.

`bootstrap-mbedtls.ps1` now applies long-path and no-autocrlf settings before initializing TF-PSA-Crypto's nested sources. This fixed the prior Windows submodule path failure and made patch application independent of checkout newline conversion. The restored `third_party/mbedtls` source is ignored local dependency material; the lock, profile, patches, and deterministic bootstrap are committed.

## 3. Dependency restoration evidence

Fresh source stages and install evidence remain in `out/navgeneral-recovery2-20261129/bootstrap-mbedtls-source/`, `bootstrap-mbedtls-source2/`, `mbedtls-bootstrap-install-stage/`, and `mbedtls-bootstrap-install.log`. The live dependency tree resolves to the two exact commit IDs above. The profile verifier checked all pinned source and configuration hashes. The Name Constraints source output matches the pinned profile after patch application. No unverified replacement dependency was used.

## 4. Pinned-file byte and line-ending diagnosis

The suite failure had two separate causes:

1. **Checkout conversion:** `core.autocrlf=true` converted several committed byte-pinned LF or mixed-EOL fixtures. For the first five audited examples, baseline checkout hashes differed from expected pins while final working bytes matched:

   | File | Expected/final SHA-256 | Initial autocrlf=true SHA-256 |
   | --- | --- | --- |
   | `scripts/fixtures/navigator-smoke-root-ca-bundle.pem` | `11f1fecaeddaaa2504e72dd6bd4ccc3a33bbf38aa759f55ae0547ac4679ad4ce` | `861547a43966823d08c82f9f749c697ebae87bf482a8a76c68468eff8d434ef9` |
   | `scripts/fixtures/navigator-validated-root-ca-bundle.pem` | `c28c679d134e640c21cb739b617034e996d48a535b97499ffa667e832711e606` | `d1faaa09d14e05cb6c4f924a2e6f6488ffe270f00461c62f69bc889a8e1485a7` |
   | `scripts/fixtures/navigator-critical-name-constraints-root.pem` | `df6916c410664e71b501203773610b436dd45f8a9dfb20e67c0b39332acce7e9` | `a7ebb83d6e60d6a96860fb866498363f99f3ff01da4c341aa707e3f827a977d9` |
   | `tests/fixtures/navhttps18/isrg-root-x1.pem` | `22b557a27055b33606b6559f37703928d3e4ad79f110b407d04986e1843543d1` | `4c99356c265ee06c0ae0502e74d38231263513726d001cfe28ea25e70af2cc7f` |
   | `tests/fixtures/navhttps18/letsencrypt-2026-05-29-chain.pem` | `1011ab03b96fdba27f4d3aa145b9d31af7273903c4ee2416226cab259272cf7c` | same |

   The complete expected, initial, and final raw byte hashes for all 26 audited pinned files are in [`pinned-file-eol-hashes.csv`](../out/navgeneral-recovery2-20261129/pinned-file-eol-hashes.csv). Final expected-hash mismatches: **0/26**. Isolated clean-checkout proofs passed with both `core.autocrlf=true` and `false`, including all 13 checked-in source/fixture pins, all four patches, libsodium's 28 byte pins, and the Ed25519 vectors. The inspected sample files whose initial hash changed were newline-only differences; the audit CSV retains every raw hash.

2. **Stale content lock, not EOL:** the old NAVHTTPS23 source lock expected Mbed TLS `library/x509_crt.c` hash `09691a45bc8a236ec6b921f2a67fb2dd70c37fdcb94fe4910111635ac25f3976`. The restored, patched exact dependency yields `101864b5b5dbec8a847108db5c0404390a5009d21b0f219847ccb24a5c3dfac8`. The qualification report/source lock and dependent candidate metadata were refreshed to the verifier-confirmed content hash; this was not described as newline-only.

The NAVHTTPS20 smoke bundle has an LF-normalized lock hash of `861547a43966823d08c82f9f749c697ebae87bf482a8a76c68468eff8d434ef9`; its expected raw Windows CRLF hash is `11f1fecaeddaaa2504e72dd6bd4ccc3a33bbf38aa759f55ae0547ac4679ad4ce`. These two values describe different byte representations of the same line content. Git attributes now set EOL explicitly only on the affected fixture, manifest, vector, profile, and patch paths; pinned raw binary data uses `-text`. No global renormalization was performed and no integrity check was disabled. The exact mixed-EOL critical certificate remains pinned byte-for-byte.

The Mbed TLS patch 0004 also needed repair: its prior CRLF/context formatting did not apply reliably after patches 0001–0003. It was reconstructed against the exact pinned source and then applied with the three earlier patches; profile verification confirms the expected resulting source. This was a patch-context defect, separate from fixture checkout conversion.

## 5. Minimal corrective changes

- Added scoped `.gitattributes` rules for the byte-pinned files and patch files; explicitly preserved intended CRLF, LF, and mixed/raw bytes.
- Made the Mbed TLS bootstrap set checkout options before submodule materialization.
- Repaired patch 0004 against the exact pinned revision and updated only stale source-derived hashes/manifests tied to the verified restored dependency and candidate metadata.
- The NAVHTTPS24 runner now resolves and validates the selected scenario before building, requires QAC acceptance admission for guest qualification modes, and launches QEMU as QAC's direct child. Managed guest shutdown uses loopback QMP `quit` and waits for QAC to verify child exit; it does not force-kill the managed child. The Windows build invocation sets make's `SHELL=cmd.exe`; an optional explicit bootloader path lets recovery builds stage the freshly built loader without writing into the repository ESP. The script parsed successfully.
- Updated the pack validator and runtime constant to the new integrity-verified NAVHTTPS24 qualification-manifest hash after refreshing its source-lock-derived fields.
- Updated the NAVHTTPS24 guest runner assertion from stale manifest SHA-256 `4dbfe2cad8f72494b846bbb8543579933a7963b534c52f0efdb42d180e4a97c9` to the verified `451d2bf87443954bac785f3fbc4c0c853f8f12a7422cfb500f82944a1758ee23`. A fresh committed-source guest run exercised the corrected assertion and passed.

## 6. NAVHTTPS24 lost-commit reconciliation

The surviving `scripts/smoke-navigator-kernel.ps1` at recovered HEAD `a938771f937ed8fe2ee3562ed99ed6f85b297237` did **not** have the runner-order correction. It invoked `Invoke-KernelBuildForSmoke` at line 432, before resolving the scenario list and before setting `$navhttps24CandidateScenarioSelected` / its compile definition later in the script. A fresh attempted candidate build confirmed the macro was absent from its compiler arguments; that image was not used for qualification.

The smallest safe behavior reconstruction moved the build invocation below scenario resolution and candidate-policy validation, and derives the candidate flag from `$selectedScenarios`. Fresh candidate builds logged `GXOS_NAVIGATOR_NAVHTTPS24_G5_CANDIDATE_QUALIFICATION_ACTIVE` in the compile definitions before compilation. After refreshing the candidate manifest, the scenario's runner assertion still expected the prior manifest hash; that single stale check was updated and committed as `2980b0743d05c6cdfa0497fd384f14eb63a6aa1f`. The committed-source guest run then passed all 10 candidate cases. This restores and tests the behavior; it does not recover the missing Git commit object.

## 7. Candidate root and authorization boundary

The exact DigiCert TLS ECC P384 Root G5 DER fingerprint / SHA-256 is `018e13f0772532cf809bd1b17281867283fc48c6e13be9c69812854a490c1b05`; subject and issuer are both `CN=DigiCert TLS ECC P384 Root G5, O=DigiCert, Inc., C=US`. The manifest's raw candidate bundle hash is `05161ad2ac04a0df956ef803e127aa877cc5131e0a727ed8e5de43f02e8868c4`.

Manifest, sidecar, source lock, selected-root restriction overlay, and fixture hashes validate. Refreshed NAVHTTPS24 qualification-manifest SHA-256: `451d2bf87443954bac785f3fbc4c0c853f8f12a7422cfb500f82944a1758ee23`. The exact self-signed G5 path is the candidate path; the Global Root G3 cross-signed path is not treated as candidate trust. Purpose is restricted to TLS server authentication. Candidate selection remains opt-in and disabled: one technically eligible selected root, one disabled candidate root, zero production-approved public roots. Release-owner authorization, production approval, fixture-time promotion, and public HTTPS are all false. No root-store expansion or public-origin guest connection occurred.

## 8. Fresh hosted regression counts

| Area | Fresh result |
| --- | --- |
| NAVHTTPS20–24 importer, restriction, manifest and candidate Python regressions | **82/82** |
| NAVHTTPS18 certificate verification | **15/15** |
| NAVHTTPS19 Name Constraints | **40/40** |
| NAVHTTPS21 distrust-after | **12/12** |
| NAVHTTPS23 G5 candidate Python qualification | **11/11** |
| NAVHTTPS23 Mbed TLS G5 verifier cases | **11/11** |
| NAVHTTPS24 candidate Python subset | **6/6** |
| NAVHTTPS24 Mbed TLS qualification | **10/10** |
| Roughtime | **96/96** |
| Strict Ed25519 | **238/238 hosted; 238/238 freestanding** |
| Hosted Navigator smoke | **288/288 checks**, including local fixture route HTTP 200 and bounded Phase 8U cycle |

The NAVHTTPS24-specific Python run is the **6/6 subset**; the **82/82** count is the combined NAVHTTPS20–24 regression set. They are not competing totals. NAVHTTPS19's 40 checks include the NAVHTTPS18 15-case verification baseline. The final hosted smoke was rerun in an isolated checkout with its fixture directory present; the final run had no failures. The earlier exploratory run without that external fixture directory was not used as acceptance evidence.

Additional fresh checks: Mbed TLS profile **PASS**; trust profile **PASS**; HTTPS contract **7 cases PASS**; clock assurance **PASS**; secure randomness **PASS**; DNS **13 protocol and 6 controlled fixture cases PASS**; UDP **6 cases PASS**; TCP cleanup and IPv4 attribution **PASS**; libsodium pinned profile **28/28**. Ed25519 stack audit reports verifier reachable call-chain maximum 3,824 bytes, largest individual frame 4,240 bytes in another caller, no dynamic frame reports, no unmeasured callees, and 106,136 object bytes. Existing warning `tcp.cpp:636` remains: a comparison checks a limited-range value against `>65535`; it did not fail the TCP cleanup/attribution suite.

Logs are retained under `out/navgeneral-recovery2-20261129/`, including `hosted-navhttps20-24-python.log`, `navhttps18-offline.log`, `navhttps19-name-constraints.log`, `navhttps21-distrust-after.log`, `nav23-mbedtls-fresh.log`, `nav24-mbedtls.log`, `roughtime-hosted.log`, and the `hosted-smoke-checkout/logs/` run.

## 9. Fresh AMD64 build evidence

Both builds completed after dependency preflight and used separate recovery outputs:

| Profile | PE image | Bytes | SHA-256 | ELF image | Bytes | SHA-256 |
| --- | --- | ---: | --- | --- | ---: | --- |
| Ordinary final | `build/amd64-ordinary-final/bin/kernel.pe` | 3,041,038 | `50CFC599C7F98D9521B4E487F928776925F470A34452FEA84CF24C4CC03AEFB4` | `build/amd64-ordinary-final/bin/kernel.elf` | 2,928,456 | `ED83AB38948A24F0022FBBF49DB809D9EF1A6D73F19EADCDF315D42BEC59163E` |
| NAVHTTPS24 candidate selected (fresh committed-source guest build) | `guest-navhttps24-committed/20261129-134141-a7ce75e3/kernel-build/bin/kernel.pe` | 3,072,020 | `f2269c6f6450b146dd42bebba93b707836d996042fd39e495def71d0f568d4f3` | `guest-navhttps24-committed/20261129-134141-a7ce75e3/kernel-build/bin/kernel.elf` | 2,959,520 | `ebe3d2ec9a19da200ba0aca11efa025e0e7a55e11a4f6ce04b5727ed146013e9` |

The isolated UEFI loader was freshly built from `guideXOSBootLoader/guideXOSBootLoader.vcxproj` into the recovery directory: 60,928 bytes, SHA-256 `f57262b6aa3c0ef077d57470921ec9a26a465c04ccb3411c76ef2c6b4c233412`. It was staged only into the isolated candidate ESP. The complete PE/ELF/loader sizes and hashes are in [`amd64-final-image-hashes.csv`](../out/navgeneral-recovery2-20261129/amd64-final-image-hashes.csv).

Both PE files have zero DLL imports and link Mbed TLS `x509_crt_verify_with_profile` plus Roughtime signature verification. The candidate qualification symbol is only in the qualification image. The ordinary profile keeps public HTTPS disabled. The build uses the pinned Mbed TLS/TF-PSA source and the patched Name Constraints implementation. No new kernel API/header or ABI surface was changed.

The existing static memory profile remains substantial and is recorded rather than hidden: ordinary `.bss` is `0x22525a80` and includes the existing 512 MiB kernel heap; qualification `.bss` is `0x0a525a80` and includes the existing 128 MiB smoke-profile heap. These are existing profile allocations. The ordinary PE contains no NAVHTTPS24 candidate qualification symbol; the qualification PE contains `gxos_tls_navhttps24_candidate_qualification_run` and links `mbedtls_x509_crt_verify_with_profile` and `gxos_roughtime_v1_verify`. Both PE files have zero DLL imports. The verifier stack audit above found bounded frames and no unmeasured callees. Build logs are `build/amd64-ordinary-final-build.log` and the final NAVHTTPS24 runner log under `guest-navhttps24/20261129-131930-a01daa0e/kernel-build.log`. An initial make invocation through Git's POSIX shell hit the Makefile's Windows `if not exist` syntax; the fresh builds were rerun successfully with make's `SHELL=cmd.exe` variable and the corrected logs are preserved.

## 10. Guest acceptance and QAC

QAC granted two exclusive `guideXOSServer` acceptance reservations and verified each direct QEMU child exited with code 0 and released its reservation.

**Guest A — NAVHTTPS24 G5 candidate.** Run ID `20261129-134141-a7ce75e3`, QAC reservation `f9817a6c39d44de6a2e007756de6cb9c`, QEMU PID `30156`; exact source HEAD `2980b0743d05c6cdfa0497fd384f14eb63a6aa1f`. The runner returned exit code 0 and reported `Kernel Navigator smoke scenario 'navhttps24_g5_candidate_qualification' PASS`. Its serial log records identity/integrity and authorization-boundary passes and **10/10** candidate cases: valid exact G5 anchor and hostname; wrong hostname; expired and future-dated leaves; missing intermediate; synthetic invalid leaf/intermediate signatures; incorrect G3 anchor for the exact G5 path; and cross-signed alternate path checks under explicit G5 and G3 anchors. The runtime reported candidate disabled, production approval disabled, and public HTTPS disabled. No public-origin connection was made. Bootloader SHA-256 is `f57262b6aa3c0ef077d57470921ec9a26a465c04ccb3411c76ef2c6b4c233412` (60,928 bytes); kernel ELF SHA-256 is `ebe3d2ec9a19da200ba0aca11efa025e0e7a55e11a4f6ce04b5727ed146013e9` (2,959,520 bytes); candidate PE SHA-256 is `f2269c6f6450b146dd42bebba93b707836d996042fd39e495def71d0f568d4f3` (3,072,020 bytes); ramdisk SHA-256 is `eb938dba582090e7f48b3212606ca324d592ae21735b086dcb317a1af496a660` (67,108,864 bytes). Full output is `out/navgeneral-recovery2-20261129/guest-navhttps24-committed/20261129-134141-a7ce75e3/logs/navigator-kernel-smoke-20261129-134141-navhttps24_g5_candidate_qualification.serial.log`; QAC launch/exit evidence is in the sibling `*-qac.stderr.log`.

**Guest B — controlled NAVHTTPS17 HTTPS.** Scenario `production_validated` with `-Navhttps17Qualification`; only the controlled `prod.guidexos.test` fixture resolved through the guest gateway to `10.0.2.2`. Run ID `20261129-133736-0bd68813`, QAC reservation `6f5421157a9c4f36bfb7d41026811ef4`, QEMU PID `22172`; recorded HEAD at launch was `036d7683801d2390ee5539b348248608f103d859` with the sole tracked worktree change being the NAVHTTPS24 manifest assertion correction later committed as `2980b0743d05c6cdfa0497fd384f14eb63a6aa1f`. The final commit tree is `b41a4bbe6c8fd31d3eded1c30c28d2c531f4ad38`, and the tested tracked file contents match that tree. The runner returned exit code 0 and reported `NAVIGATOR-HTTPS-QUALIFICATION outcome=PASS required_executed=4 passed=4 failed=0 blocked=0 skipped=0`. Serial assertions show fixture-scoped time lease, validated certificate and hostname, controlled `https://prod.guidexos.test:8443/navigator-policy/ok.html` returning HTTP 200, then TLS lease invalidation with `system_clock_changed=0` and `public_https=0`. Bootloader SHA-256 is `f57262b6aa3c0ef077d57470921ec9a26a465c04ccb3411c76ef2c6b4c233412`; kernel ELF SHA-256 `a6f94ee83df1ca503e4558bfa664e5e22de4f582f6340d2d9dc1043085cda902` (2,951,320 bytes); kernel PE SHA-256 `12b1b5cf8fdb5b926d16c9ddc9c96b22e430639f56e9a99e70bd8c0e2a67d13a` (3,066,552 bytes); ramdisk SHA-256 `32307a0e8b6bccce69d3a2fa95cb3226f14770231e5ce7ba1853b0b8ff66263a` (67,108,864 bytes). Qualification attestation records controlled CA SHA-256 `c28c679d134e640c21cb739b617034e996d48a535b97499ffa667e832711e606` and policy SHA-256 `64d3679c1e5f0cc16d52bf530f170e8c438e2c174a9f943f97238499d3f1458a`. Full output is `out/navgeneral-recovery2-20261129/guest-navhttps17-final/20261129-133736-0bd68813/logs/navigator-kernel-smoke-20261129-133736-production_validated.serial.log` and the sibling `navhttps17-roughtime-20261129-133736-production_validated.log`.

A repeat of Guest B after commit was attempted against the exact committed HEAD. The runner built and staged the image but stopped before QAC admission/launch after detecting a new Taskbar Integration QEMU owner, PID `30004` (QAC admission outcome `BLOCKED`, required cases 0 executed, 4 blocked). The process was left untouched. This does not erase the successful Guest B run above; its tracked source content was already identical to the final commit tree. The runner resolves QAC from `GUIDEXOS_QAC_CLI`, `qac.exe` on `PATH`, or the sibling QAC checkout. No public-origin HTTPS was attempted.

## 11. Historical artifact accounting

The prior NAVHTTPS24 10/10 and controlled NAVHTTPS17 4/4 guest logs were lost with the NVMe and are not treated as fresh acceptance. The RECOVERY1 tree and the distrust-after artifact directory were preserved. New source, test, build, line-ending, and hosted-smoke artifacts are under `out/navgeneral-recovery2-20261129/`; the directory includes scratch checkouts and diagnostic patch replays as well as the final logs. These artifacts remain untracked and were not included in the recovery commit.

## 12. Remaining recovery limitations and project boundaries

- NAVHTTPS21 distrust-after guest scenario remains unfinished.
- NAVHTTPS25 revocation qualification is not implemented.
- Production authenticated Roughtime source policy and cross-boot time rollback assurance remain unfinished.
- Public HTTPS release authorization remains disabled.
- A post-commit repeat of the already-passing NAVHTTPS17 guest was blocked before launch by another project's QAC guest; the successful acceptance used the identical tracked source tree before its HEAD commit was written.
- I219-LM remains `last_completed=PHASE26`, `next_expected=PHASE27`; no NIC DMA source or evidence was modified.

## 13. Local and remote commit status

The accepted RECOVERY2 source fixes and report are committed locally on `NAVIGATOR_GENERAL_IMPROVEMENTS`; the RECOVERY2 commits are not pushed. After the documentation update is committed, the branch will be three local commits ahead of `origin/NAVIGATOR_GENERAL_IMPROVEMENTS`, which remains at the starting HEAD `14a5c2b07935db0676edba8ba988f47961b1c4da`. Only tracked source/configuration/fixture changes and documentation are staged. Preserved `out/` and `tmp/` trees, restored ignored dependencies, caches, scratch checkouts, and logs are not staged.

## 14. Recommended NAVHTTPS25 starting baseline

Continue from the final RECOVERY2 local commit with the exact pinned dependency tree and passing hosted, build, and guest evidence recorded here. Keep the G5 certificate as a disabled, one-root qualification candidate and preserve the public HTTPS default-off state. NAVHTTPS25 should then add only its planned revocation qualification scope; it must not treat the missing `eb283a7` object or lost historical logs as recovered evidence.
