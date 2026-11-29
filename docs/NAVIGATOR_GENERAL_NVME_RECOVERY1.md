# NAVGENERAL-RECOVERY1 — NVMe Recovery Report

Date: 2026-11-29
Outcome: **B — Partial recovery**

The Navigator General Improvements checkout is healthy at the recovered NAVHTTPS24 source checkpoint. The reported later NAVHTTPS24 commit and the supplied November 22 guest logs were not found. Source review and selected hosted checks are possible, but fresh Mbed TLS qualification and AMD64 builds are blocked because the pinned Mbed TLS tree is absent and its supported bootstrap currently fails while applying the repository patches.

## 1. Repository identity and initial state

- Repository: E:\dev\guideXOSServer_NAVIGATOR_GENERAL
- Remote: git@github.com:guideX/guideXOS-Server.git
- Branch: NAVIGATOR_GENERAL_IMPROVEMENTS
- Starting HEAD: a938771f937ed8fe2ee3562ed99ed6f85b297237
- Starting tracked/index status: clean.
- Starting untracked status: clean.
- Upstream: origin/NAVIGATOR_GENERAL_IMPROVEMENTS; ahead/behind count was 0/0.
- The live remote branch was checked independently and pointed to a938771f937ed8fe2ee3562ed99ed6f85b297237. No push was made.
- One local branch and 28 remote-tracking branches were present. Navigator-related remote branches included origin/NAVIGATOR_GENERAL_IMPROVEMENTS, origin/NAVIGATOR_JAVASCRIPT_SUPPORT, and origin/STELLAR_NAVIGATOR.
- No project submodules were declared or active.

The project worktree was not reset, cleaned, stashed, rebased, merged, switched, or force-checked out. git fsck --full --no-reflogs --unreachable reported no missing or unreachable objects. The object store had 52,908 packed objects and no loose objects or garbage. No Git object corruption was found.

## 2. NAVHTTPS history and remote synchronization

The recovered branch ancestry is:

| Milestone | Recovered commit | Evidence |
| --- | --- | --- |
| NAVHTTPS17 | 18c4cfa6 | Authenticated-time-to-TLS lease integration in history and its committed report |
| NAVHTTPS19 | 7cb73fbd | Name Constraints enforcement in history and its committed report |
| NAVHTTPS20 | 0d9e92ee | Mozilla trust metadata work |
| NAVHTTPS21 | f47d71b6 | Distrust-after enforcement work |
| NAVHTTPS22 | bf86e240, b2236cd0 | Mozilla trust source/restriction updates |
| NAVHTTPS23 | 96901fe93547998203778f4d607ed9cabd1150fa | Qualified DigiCert G5 root candidate |
| NAVHTTPS24 | a938771f937ed8fe2ee3562ed99ed6f85b297237 | Disabled G5 candidate qualification source and report |

NAVHTTPS24 a938771 has NAVHTTPS23 96901fe as its direct parent. The reported NAVHTTPS24 HEAD eb283a7f49649a92df74bcdd2ff25a139ae8b476 is absent: it is not in the object database, local references, or reflogs, and it was not the live remote branch tip. No local-only commits were found. A targeted search of available E:\dev repositories and recovery locations found no repository copy containing that commit. The reflog contains only the clone/check-out entry at a938771.

The repository identity and branch are correct for Navigator General Improvements. The recovered NAVHTTPS24 commit changes HTTPS candidate source, fixtures, tests, and documentation; it does not introduce SQL Database work. No unrelated workstream was merged.

## 3. Surviving HTTPS source and evidence

The implementation paths are present and committed at a938771. The distinction between source presence, historical qualification, and fresh recovery checks is:

| Area | Recovered source state | Fresh recovery evidence |
| --- | --- | --- |
| IPv4, TCP, UDP, and DNS | Present in kernel/core/ipv4.cpp, tcp.cpp, udp.cpp, and dns.cpp | Hosted DNS, UDP wire-bounds, socket datagram-bounds, IPv4 diagnostics, and TCP cleanup executables all returned exit code 0. Controlled DNS fixture reported 6 cases passing. |
| Bounded HTTP/HTTPS transport and policy | Present in guide_web_http_shared.h, guide_web_http.cpp, gxos_tls_foundation.cpp, and related headers. The implementation keeps broad public HTTPS gated. | No full HTTPS transport requalification or live public-origin request was run. The missing Mbed TLS dependency blocks a fresh kernel build. |
| Mbed TLS and TF-PSA pins | guidexos/mbedtls.lock pins Mbed TLS 4.1.0 at 0fe989b6b514192783c469039edd325fd0989806 and TF-PSA-Crypto 1.1.0 at 29160dd877d29658279fd683b2ae57b320ddcf09. | The target checkout has no third_party/mbedtls; no current Mbed TLS build or verifier qualification is established. |
| Strict Ed25519 | The pinned libsodium provider, source manifest, and strict verifier code are present. | In an isolated scratch checkout with manifest-pinned bytes reconstructed, strict hosted and freestanding runs passed 238/238 each; the Ed25519 source profile verifier passed 28 files. |
| Roughtime RFC 10049 parsing, multi-source acquisition, operator agreement, monotonic assurance, and scoped TLS leases | Source is present in kernel/core/gxos_roughtime_*, gxos_time_estimate.cpp, and gxos_tls_time_policy.cpp; NAVHTTPS17 report is committed. Fixture identities remain fixture-only. | The recovered checkout's Roughtime Python suite passed 96/96. Clock assurance checks also passed in the isolated recovery checkout. |
| Name Constraints | NAVHTTPS19 code, Mbed TLS patch, regression scripts, and report are committed. | The current NAVHTTPS19 script stopped before verifier tests because the checked-out NAVHTTPS18 root fixture bytes did not match its recorded SHA-256. No fresh NAVHTTPS19 regression count is claimed. |
| Mozilla/NSS metadata, CCADB restriction overlay, distrust-after policy | Importer, source locks, metadata/overlay, and NAVHTTPS20–23 qualification code are present. | Trust-profile checks passed. The qualification contract passed all 7 cases. The full NAVHTTPS20–24 Python run did not pass; see Section 8. |
| DigiCert G5 restricted candidate and release gates | Candidate bundle, manifest, policy, captured public-chain DER/PEM fixtures, source-lock files, and qualification tests are present. | The isolated NAVHTTPS24 candidate manifest suite passed 6/6 after using the recovered capture-manifest bytes. The certificate DER fingerprint was independently verified. Public HTTPS, candidate enablement, and production approval remain false. |

Historical qualification reports remain historical evidence. The committed NAVHTTPS24 readiness report records hosted Mbed TLS 10/10, candidate regressions 82/82, a qualification AMD64 build, and no guest acceptance at the time of that report. The supplied historical counts of NAVHTTPS24 guest 10/10 and NAVHTTPS17 guest 4/4 are retained as prior reported results only; they were not rerun in this recovery.

## 4. G5 certificate and trust accounting

The recovered root is **DigiCert TLS ECC P384 Root G5**. OpenSSL parsed the candidate and fixture certificates as self-signed with matching subject and issuer. The certificate DER SHA-256 is:

018e13f0772532cf809bd1b17281867283fc48c6e13be9c69812854a490c1b05

The G5 candidate bundle, candidate manifest, NAVHTTPS23 source manifest, sidecar, source lock, restriction overlay, chain fixtures, and qualification tests are in the recovered commit. The current manifest keeps the scope and release gates as recorded:

- 1 technically eligible/selected G5 candidate root.
- 1 candidate root included for disabled qualification use.
- 0 production-approved roots.
- 117 other public roots ineligible and 0 other roots included.
- Candidate enabled: false.
- Production approved: false.
- Public HTTPS enabled: false.
- Release-owner authorization: false.

No trust accounting or activation metadata was changed during recovery.

## 5. Historical guest evidence

The file docs/NAVIGATOR_HTTPS_G5_GUEST_PILOT_NAVHTTPS24.md survives in Git. It is a readiness report, not the missing serial-log evidence. It says guest acceptance was pending when written and describes a prior QAC exclusion.

The following expected logs were not found in the target repository or targeted E:\dev repository, QAC, and local recovery-artifact searches:

| Expected log | Expected SHA-256 | Recovery result |
| --- | --- | --- |
| logs/navigator-kernel-smoke-20261122-104306-navhttps24_g5_candidate_qualification.serial.log | c5810c641a5c1137ac6ab6b2b788269bb79104b3c4abc8eb707fdcddeaa7ec63 | Not recovered; hash not verified |
| logs/navigator-kernel-smoke-20261122-104713-production_validated.serial.log | 1ebba2b6ffac9877e0a20c4a78cf0937115f14d249f63ee74a33b7a60201bba5 | Not recovered; hash not verified |

There was no logs directory at the start of the audit. D:\dev was absent. Therefore, the reported November 22 guest results cannot be linked to surviving serial logs or image hashes in the inspected recovery locations. Missing guest logs do not establish that the committed source was lost.

## 6. NAVHTTPS25 discovery

No NAVHTTPS25 commit, branch, document, source change, or worktree artifact was found in the recovered repository. The NAVHTTPS24 report proposes the next scope, **NAVHTTPS25 — Single-Origin HTTPS Pilot Security Gates and Revocation Qualification**, but this is planning text rather than NAVHTTPS25 work. Status in the recovered checkout: **not started**.

The correct source starting point is a938771f937ed8fe2ee3562ed99ed6f85b297237, not the absent eb283a7 commit. Do not recreate the missing commit from memory.

## 7. Dependency and toolchain recovery

The lockfile retains the expected Mbed TLS and TF-PSA versions. The project-pinned libsodium source is present. Python 3.12.10, cryptography 50.0.2, PowerShell, mingw32-make, the AMD64 MinGW compiler/linker, CMake, Ninja, NASM, and objdump are available.

The supported bootstrap was attempted only into new per-attempt staging directories under out\navgeneral-recovery1-20261129\mbedtls-bootstrap; it did not install over third_party/mbedtls:

1. Exact upstream commits were cloned, then TF-PSA submodule checkout stopped on a Windows path-length error.
2. With process-only core.longpaths=true, TF-PSA checked out and the first three Mbed TLS patches applied, but 0004-navhttps19-name-constraints.patch did not apply to library/x509.c and library/x509_crt.c.
3. With core.longpaths=true and core.autocrlf=false, TF-PSA checked out but the first downstream patch failed because of line-ending/context differences.

Existing Mbed TLS trees in sibling project checkouts did not pass this repository's exact profile verifier. They were not modified or used. Bootstrap stage directories and partial patch trees remain preserved.

This checkout has core.autocrlf=true, while .gitattributes does not mark every byte-pinned NAVHTTPS fixture/source file as binary or fixed-EOL. A clean Git status therefore does not guarantee exact byte hashes for these paths. For example, the recovered NAVHTTPS24 capture manifest's worktree bytes match its recorded hash, while a clean autocrlf-disabled clone initially materialized the Git blob variant with a different hash. The target worktree was not rewritten. The isolated source-pinned scratch checkout restored only bytes that matched existing recorded hashes; it is evidence for selected hosted checks, not a replacement checkout.

## 8. Fresh hosted tests and AMD64 builds

Fresh hosted checks:

| Check | Result |
| --- | --- |
| Roughtime Python suite in recovered checkout | PASS, 96/96 |
| NAVHTTPS24 candidate manifest/fixture tests in isolated scratch checkout | PASS, 6/6 |
| HTTPS trust-profile checks | PASS |
| HTTPS qualification contract | PASS, 7 cases |
| DNS controlled fixture | PASS, 6 cases |
| DNS protocol, UDP wire bounds, socket datagram bounds, IPv4 diagnostics, TCP cleanup executables | PASS, each exit code 0 |
| Strict Ed25519 in isolated pinned-byte scratch checkout | PASS, 238 hosted and 238 freestanding cases |
| Ed25519 pinned source profile in isolated scratch checkout | PASS, 28 files |
| Combined NAVHTTPS20–24 Python suite in clean autocrlf-disabled source-lf scratch checkout | FAIL, 5 failures and 4 errors |
| Combined NAVHTTPS20–24 Python suite after initial byte reconstruction | FAIL, 2 failures and 6 errors; missing Mbed TLS source also raised errors |
| NAVHTTPS19 script | BLOCKED before tests by NAVHTTPS18 fixture SHA-256 mismatch |
| NAVHTTPS21 script | BLOCKED by NAVHTTPS18 chain/trust-anchor hash mismatch |

The combined NAVHTTPS20–24 suite was not green. Its first preserved log is from a clean autocrlf-disabled source-lf scratch checkout (5 failures, 4 errors); a second run in the byte-reconstructed source-pinned scratch checkout had 2 failures and 6 errors, including missing Mbed TLS source. The direct target run had a log-capture path error, so there is no preserved target-suite result. The isolated NAVHTTPS24-only rerun passed after copying the recovered capture manifest to the scratch checkout; the broader combined suite was not rerun after that targeted correction.

Fresh ordinary and NAVHTTPS24 qualification AMD64 builds were each attempted with unique output directories under out\navgeneral-recovery1-20261129\build. Both stopped during makefile preflight with: “guideXOS Mbed TLS dependency/profile is incomplete or generated files are missing.” No object files or kernel images were produced by these attempts. Historical NAVHTTPS24 build outputs described in its report are not treated as current rebuilds; no fresh kernel hashes, sizes, import-table checks, or ABI checks are available.

## 9. Guest, QAC, and public-origin safety

No QEMU guest was started and QAC was not used; QAC admission availability was not confirmed. No active QEMU process was detected and QEMU was not available on PATH. No guest launch was necessary to resolve the repository/source ambiguity. No live public-origin HTTPS request was attempted. The historical NAVHTTPS24 guest results remain reported evidence only; the supplied serial logs were not recovered or requalified. Fixture Roughtime identities remain non-production.

## 10. Preserved artifacts and worktree state

All recovery scratch artifacts were kept under out\navgeneral-recovery1-20261129, including source clones, hash-based byte reconstruction notes, partial Mbed TLS bootstrap stages, hosted test logs, compiled hosted test binaries, and separate ordinary/qualification build logs. The failed NAVHTTPS21 script left its ownership-marker directory at tmp\navhttps21-distrust-after-20261117; it contains only .navhttps21-owned. These artifacts were not staged or deleted.

At the end of the audit before writing this report, the recovered branch still had no tracked or staged source changes. Only the recovery out directory and the NAVHTTPS21 marker directory were untracked. This report is the only intended tracked change. After committing the report, tracked files are clean and those two untracked artifact directories remain preserved. The recovery report commit is local-only, leaving the branch one commit ahead of origin/NAVIGATOR_GENERAL_IMPROVEMENTS. No push was made.

## 11. Recommended next step

Preserve the recovered NAVHTTPS24 source checkpoint a938771f937ed8fe2ee3562ed99ed6f85b297237. First make byte-pinned fixture/source materialization deterministic for this Windows checkout and restore the exact locked Mbed TLS/TF-PSA dependency through the supported bootstrap without borrowing another project's tree. Rerun the NAVHTTPS24 hosted candidate tests, NAVHTTPS23/19 trust regressions, and both AMD64 builds. Then begin NAVHTTPS25 from this verified source checkpoint, following the proposed single-origin security-gates and revocation-qualification scope. Keep public HTTPS disabled and the G5 candidate unapproved.
