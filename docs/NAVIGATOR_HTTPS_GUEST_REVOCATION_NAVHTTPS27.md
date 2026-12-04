# NAVHTTPS27 — Guest Revocation Acceptance and HTTPS Contract Recovery

**Outcome B — acceptance partially complete.** The NAVHTTPS26 scoped CRL implementation and production gate are present in the actual bare-metal TLS runtime and in a fresh AMD64 qualification build. The authentic DigiCert G5 CRLs produce `GOOD` in the host Mbed TLS verifier only at the fixed historical fixture time. The runtime's production verdict remains `UNAVAILABLE` because production authenticated time and cross-boot rollback assurance are not approved. The HTTPS qualification-contract test passes 7/7 under both installed PowerShell hosts. No guest launched: the NAVHTTPS24 guest scenario does not exercise CRLs, and QAC admission later found another project's live QEMU before QAC was invoked.

No public-origin HTTPS request was made, no public HTTPS authorization was enabled, and no system time was changed.

## Repository and dependency state

- Repository: `D:\dev\guideXOSServer_NAVIGATOR_GENERAL`.
- Branch: `NAVIGATOR_GENERAL_IMPROVEMENTS`.
- Starting HEAD: `df8bf5469a823df6c59f912b80997d6555a2d930` (expected NAVHTTPS26 commit).
- At preflight, HEAD was equal to the local `origin/NAVIGATOR_GENERAL_IMPROVEMENTS` tracking ref (`0` ahead, `0` behind). No fetch was done, so this is not a statement about the live remote.
- The existing libsodium edits and recovery/NAVHTTPS25/NAVHTTPS26 artifacts were preserved. Only this report is intended for the NAVHTTPS27 commit.
- Mbed TLS remains pinned at 4.1.0 (`0fe989b6b514192783c469039edd325fd0989806`) with TF-PSA-Crypto 1.1.0 (`29160dd877d29658279fd683b2ae57b320ddcf09`). The lock lists patches 0001–0006; patch 0005 is the CRL append-allocation fix and patch 0006 adds scoped IDP parsing and issuer binding. The source and overlay hash audit matched every locked entry. `MBEDTLS_X509_CRL_PARSE_C` is enabled and `library/x509_crl.c` is linked.

The exact DigiCert TLS ECC P384 Root G5 candidate has SHA-256 `018e13f0772532cf809bd1b17281867283fc48c6e13be9c69812854a490c1b05`. The NAVHTTPS24 candidate bundle SHA-256 is `05161ad2ac04a0df956ef803e127aa877cc5131e0a727ed8e5de43f02e8868c4`. It remains a disabled, unapproved candidate; NAVHTTPS24's candidate manifest and offline test profile are not production authorization.

## Runtime path and enforcement

The implementation is in root `gxos_tls_foundation.cpp`, included by `kernel/core/gxos_tls_foundation.cpp` and linked by the kernel build. The public-pilot/production-validated policy states set `revocationRequired`. The bare-metal path then:

1. Parses the configured CA bundle into the runtime trust chain. G5 is selected only through its candidate bundle/profile; it is not silently added to general public trust.
2. Loads `/certs/navhttps26-crl-bundle.pem` into a temporary CRL chain. The bundle is capped at 64 KiB, must contain exactly two CRLs with distinct issuer Names, and each CRL is capped at 2,048 revoked entries. Parse, allocation, duplicate-issuer, malformed-entry, and bound failures discard the temporary chain and fail closed.
3. Installs the CRL chain in Mbed TLS verification and uses the revocation callback. Trust-anchor certificates are excluded by exact certificate DER. Every non-anchor certificate must have exactly one CRL whose issuer Name DER matches the certificate issuer Name DER. Mbed TLS checks the CRL signature, issuer CRL-signing authorization, supported IDP/CDP scope, `thisUpdate`/`nextUpdate`, serials, and verification flags.
4. Requires complete leaf and intermediate coverage. The final check returns `GOOD` only with zero verification flags, exactly two loaded CRLs, and two covered non-anchor certificates. Missing evidence becomes `UNAVAILABLE`; duplicate or invalid evidence becomes `INVALID`; a listed serial becomes `REVOKED`.
5. Before creating the TLS session or beginning the handshake, calls `tls_public_revocation_time_authority_ready()`. That function currently returns `false` unconditionally. A public candidate therefore returns `UNAVAILABLE` with `production-authenticated-time-not-qualified` and closes the stream even when its CRLs parse. The gate prevents an unauthenticated wall clock or fixture lease from authorizing public revocation.

The configured TLS arena is statically bounded at 1 MiB. The runtime also reserves a 512 KiB CA input buffer, a 64 KiB CRL input buffer, and an 8 KiB PEM scratch buffer. CRL callback depth is bounded below 32. Freestanding live arena counters are disabled; the guest arena/stack high-water values have not been measured in this run.

## Authentic G5 CRL evidence and verdict

The selected chain is DigiCert leaf → DigiCert G5 TLS ECC SHA384 2021 CA1 → DigiCert TLS ECC P384 Root G5. The leaf SHA-256 is `812cad93a5ac78f8f546777a13cb531bf692739f6bffe59734d20002d6a10fd7`, serial `57829bc2980029d3baefd804c13ebf0`. The intermediate SHA-256 is `97a073957c5812725757672f222690655a1407d71011edfc8b2fadc5128911da`, serial `41c5d282eb3710e6b72c2dabd26716f`.

| CRL target | SHA-256 | Issuer | Size / entries | `thisUpdate` → `nextUpdate` |
| --- | --- | --- | --- | --- |
| Leaf, issued by CA1 | `d64f8bc074c8e7c5a24192d2909b503be101107c20b5d2346a008a7a907242c2` | DigiCert G5 TLS ECC SHA384 2021 CA1 | 41,302 bytes / 1,057 | 2026-12-01 11:52:58Z → 2026-12-08 11:52:58Z |
| Intermediate, issued by G5 root | `7b775563e5f8c8f81a87e55377e515f7a9c39686907e3535fdab3dbafa5b6f3c` | DigiCert TLS ECC P384 Root G5 | 299 bytes / 0 | 2026-11-27 17:44:01Z → 2026-12-18 17:44:01Z |

The leaf CRL has one critical Issuing Distribution Point. It contains one `fullName` with the two unique URI names `http://crl3.digicert.com/DigiCertG5TLSECCSHA3842021CA1-1.crl` and `http://crl4.digicert.com/DigiCertG5TLSECCSHA3842021CA1-1.crl`. It has no relative name; `onlyContainsUserCerts`, `onlyContainsCACerts`, `indirectCRL`, `onlyContainsAttributeCerts`, and `onlySomeReasons` are omitted (false/default full-reason scope). The leaf CDP contains those same two URIs with no reason partition and no `cRLIssuer`. This is a direct CRL covering all reasons. The intermediate's root-issued CRL is direct and IDP-free. The root trust anchor is excluded from revocation coverage.

The two CRL issuer Names match the issuing certificates' Subject Name DER exactly; both signatures verify. The leaf and intermediate serials are absent from their respective CRLs. At the explicit test evaluation time `2026-12-01T12:00:00Z` (`1796126400`), both CRLs are inside their validity intervals.

The fresh host verifier returned:

```text
NAVHTTPS25_STATUS=GOOD label=verify crls=2 entries=1057,0 eval=1796126400 peak_heap=165503
```

This is a host Mbed TLS result with an explicitly injected time and authorization input, not a guest or production verdict. Omitting both required CRLs gives ordinary chain verification success with no CRL flags, followed by `NAVHTTPS25_STATUS=UNAVAILABLE` and exit code 1. The combined NAVHTTPS25/26 hosted tests also confirm that fixture-time `GOOD` does not satisfy the production authenticated-time gate. Although the captured `nextUpdate` dates extend past the client date 2026-12-04, the host wall clock does not establish trusted evaluation time. The actual runtime verdict remains **`UNAVAILABLE`**.

## Security advisory mitigation status

| Issue | Current mitigation evidence | Assessment |
| --- | --- | --- |
| CVE-2026-90475, CRL append allocation failure | Patch `0005-navhttps25-crl-append-allocation-failure.patch` is present in the locked dependency tree. Its native fault-injection case reports `prior_crl_preserved=1 verification_after_failure=0`, then successfully parses both CRLs during recovery. The bare-metal loader parses into a temporary chain and discards it on any error. | Mitigated in the pinned Mbed TLS tree and fail-closed at the runtime loader. Mbed TLS 4.1.0 is in the advisory's affected range absent the backport; no unnecessary dependency upgrade was made. |
| CVE-2026-116462, CRL issuer Name comparison | Patch `0006-navhttps26-crl-idp-scope.patch` and runtime checks require exact raw DER Name equality on the accepted direct issuer edges. The real Mbed TLS verifier still enforces CRL-signing authorization. The fresh host suite rejects a similarly named but differently encoded wrong issuer; invalid signature and issuer/scope failures do not produce `GOOD`. | Mitigated for the accepted G5 direct-CRL encoding by rejecting alternate DER encodings. This is not a general Name-normalization implementation; unsupported or differently encoded cases fail closed. |
| Missing applicable CRL | Host evidence demonstrates that a valid certificate chain alone is not enough. The runtime callback requires one exact issuer-matched CRL for every non-anchor path certificate, and final coverage must include leaf and intermediate. | Explicit `UNAVAILABLE`/failure; no silent Mbed TLS skip can authorize the candidate. |

The advisory describes CVE-2026-90475 as affecting Mbed TLS through 4.1.1 and recommends treating append errors as fatal or using a fixed release; the local backport plus allocation-failure test supplies that protection here. The CVE-2026-116462 workaround is same-encoding issuer matching, which this path enforces for the selected direct CRLs. ([CVE-2026-90475 advisory](https://mbed-tls.readthedocs.io/en/latest/security-advisories/mbedtls-security-advisory-2026-11-crl-append-allocation-failure/), [CVE-2026-116462 advisory](https://mbed-tls.readthedocs.io/en/latest/security-advisories/mbedtls-security-advisory-2026-11-crl-name-matching/))

## PowerShell qualification-contract recovery

The previously reported NAVHTTPS26 stall did not include a saved command transcript, process tree, or last-operation marker, so its original blocking stage cannot be reconstructed. The actual script is `scripts/test-navigator-https-qualification-contract.ps1`, which sources `scripts/navigator_https_qualification_contract.ps1`. It is a pure PowerShell classifier test: no compilation, network operation, QAC acquisition, or child-process creation occurs inside it.

The bounded reruns used a Python parent process to own each `powershell.exe` or `pwsh.exe` child, with `subprocess.run(capture_output=True, timeout=25)`. This drains stdout and stderr separately while waiting; the PowerShell test itself creates no children. Each bounded process completed startup, script execution, and teardown inside the measured duration:

| Host and command | Duration | Exit | Result |
| --- | ---: | ---: | --- |
| Windows PowerShell 5.1.26100.10068: `powershell.exe -ExecutionPolicy Bypass -File scripts/test-navigator-https-qualification-contract.ps1` | 0.44 s | 0 | 7/7 |
| PowerShell 7.6.9: `pwsh.exe -ExecutionPolicy Bypass -File scripts/test-navigator-https-qualification-contract.ps1` | 0.69 s | 0 | 7/7 |
| Windows PowerShell 5.1 and PowerShell 7.6.9 with `-NoProfile -NonInteractive` | 0.42 s / 0.62 s | 0 / 0 | 7/7 each |

Each run emitted all seven case lines, the final `PASS: 7 cases` summary, and exited normally; stdout was fully captured, stderr was captured separately, and no child process remained. The cases cover `NOT_RUN`, inactive kernel, disabled trust prerequisite, all four required HTTPS cases passing, a required HTTPS case failing, missing required-count evidence, and blocked QAC admission. The QAC case is simulated classifier input; it does not launch or probe QAC. Thus the historical stall was not reproduced and no contract-script change was justified. This test qualifies outcome classification, not guest revocation or a real public HTTPS request.

A separate host-specific issue did reproduce: `scripts/test-navigator-https-trust-profile.ps1` fails under the current Windows PowerShell 5.1 module path because the `Get-FileHash` cmdlet is unavailable there. It passes under PowerShell 7.6.9 and under Windows PowerShell 5.1 with a child-only sanitized `PSModulePath` containing the system PowerShell modules. This is independent of the pure qualification-contract test and was not “fixed” by changing global environment or repository scripts.

## Guest A–E and QAC

| Guest | Result |
| --- | --- |
| A — authentic positive scoped CRL | Not run. No NAVHTTPS26 guest scenario injects the authentic CRL bundle with an explicit fixture-scoped runtime time authority. The public runtime gate intentionally returns `UNAVAILABLE` before handshake. The host verifier's `GOOD` is not guest evidence. |
| B — bounded CRL negatives | Not run in a guest. The 19 hosted CRL verifier tests exercise revoked, missing CRL, wrong issuer/DER, wrong serial, bad signature, malformed/oversized input, unsupported critical/IDP scope, incomplete coverage, stale/future time, and append-allocation failure. They do not substitute for guest callback evidence. |
| C — NAVHTTPS24 G5 candidate regression | A fresh qualification kernel and package were built using the selected `navhttps24_g5_candidate_qualification` scenario and G5 candidate rotation. The guest was not launched because the final QAC admission check found another project's live QEMU process. The current host C verifier passed 10/10; this is not a new guest 10/10. Historical Recovery2 guest 10/10 remains historical evidence. |
| D — NAVHTTPS17 controlled HTTPS | No new guest run. The prior controlled fixture result remains 4/4 historical evidence. No public-origin request was used. |
| E — NAVHTTPS21 distrust-after | No suitable NAVHTTPS21 guest scenario was added by NAVHTTPS26/27, so no guest run. The fresh native verifier passed 12/12, including fail-closed distrust behavior; guest acceptance remains pending. |

The first bounded NAVHTTPS24 runner attempt selected its scenario before compilation and built the qualification kernel, but stopped before guest startup because the default `ESP/EFI/BOOT/BOOTX64.EFI` loader was absent. The retry used the verified Recovery2 bootloader. It again selected the scenario and compiled with `GXOS_NAVIGATOR_NAVHTTPS24_G5_CANDIDATE_QUALIFICATION_ACTIVE`, packaged the image, then stopped at the runner's pre-QAC admission check. That check identified PID 4892, `qemu-system-x86_64.exe`, owned by `D:\dev\guideXOSServer_TASKBAR_INTEGRATION5R3` with QEMU name `guideXOS-R3R1-production-taskbar-20261204`. The runner exited 1 before invoking QAC. The foreign process was not stopped or modified. An earlier nonblocking QAC mutex probe was free; admission was unavailable at the actual launch point. No guest serial output or NAVHTTPS27 QAC reservation was produced, and no further guest attempt was made.

The prepared NAVHTTPS24 scenario is an offline candidate identity/authorization test, not a NAVHTTPS26 CRL scenario. Its expected serial markers assert the exact root hash, 10 certificate-path cases, `candidate_enabled=no`, `production_approved=no`, and `public_https_enabled=no`. It does not call the CRL bundle loader. This distinction prevents its build or host results from being counted as Guest A/B evidence.

## AMD64 images and resource evidence

The fresh NAVHTTPS24 qualification build contains the locked `x509_crl.o` object (11,317 bytes) and has an empty PE import table. Its artifacts are:

| Artifact | Bytes | SHA-256 |
| --- | ---: | --- |
| Fresh qualification `kernel.elf` | 2,973,016 | `012fca19c97c48d4b16304c592791c1b71104a2564d054092fdbc5b350d28143` |
| Fresh qualification `kernel.pe` | 3,086,841 | `258cd0192a8641aa3454df4a76d29a315fdf7116ca289dfbb8b81fa1a73e97a5` |
| NAVHTTPS26 ordinary `kernel.elf` (existing fresh build, source-equivalent) | 2,941,928 | `d1668f65227968abf867281f30cced374646e97f13bcb18eb12353c155c41522` |
| NAVHTTPS26 ordinary `kernel.pe` (existing fresh build, source-equivalent) | 3,055,859 | `aaa437801f633677cf270079d0bfd302cf215e93fd8ea8c327abb9e21ae29e99` |

`objdump` found zero PE imports in the fresh qualification image and existing ordinary image. The qualification ELF hash is identical to the NAVHTTPS26 G5 qualification ELF; the PE was freshly linked for this attempt. No source or locked dependency changed after NAVHTTPS26. Host verifier peak heap was 165,503 bytes for the authentic two-CRL run, but that is not a guest measurement. The 1 MiB TLS arena and parser/input limits are compile-time bounds; guest arena and stack high-water verification remains pending.

## Fresh regressions

| Check | Fresh result | Exit |
| --- | --- | ---: |
| NAVHTTPS20–26 Python: `python -B -m unittest discover -s tests -p 'test_navhttps*.py' -v` | 101/101 | 0 |
| NAVHTTPS19 Name Constraints native verifier | 40/40 (16 positive, 24 negative; 22 NC rejections) | 0 |
| NAVHTTPS21 distrust-after native verifier | 12/12 | 0 |
| NAVHTTPS23 fresh host C verifier | 11/11 | 0 |
| NAVHTTPS24 fresh host C verifier | 10/10 | 0 |
| NAVHTTPS25/26 CRL hosted suite | 19 unittest methods within the combined Python run; authentic two-CRL host verifier `GOOD` at fixture time; missing CRL `UNAVAILABLE` | 0 for good; 1 expected for missing |
| Roughtime: `python -B -m unittest discover -s tests -p 'test_roughtime*.py' -v` | 96/96 | 0 |
| Strict Ed25519 | 238 hosted + 238 freestanding, 0 failures; reachable static stack upper bound 3,824 bytes | 0 |
| Clock assurance | PASS, including rollback, forward jump, freshness, reboot continuity, certificate dates, and insufficient public-TLS assurance | 0 |
| Secure-random contract | PASS | 0 |
| DNS | 13 protocol scenarios + 6 controlled fixture checks | 0 |
| UDP / socket bounds | UDP 4 + socket 2 | 0 |
| IPv4 attribution / TCP | IPv4 attribution 5 checks; TCP connect/cleanup 3 checks | 0 |
| PowerShell HTTPS qualification contract | 7/7 under each of four bounded host/profile runs | 0 each |
| Hosted Navigator smoke | 288 `CHECK PASS`, 0 `CHECK FAIL`; loopback-only HTTP/HTTPS fixtures | 0 |

The hosted smoke's first run used a custom fixture directory that was not visible under the server's expected path and produced two 404s. A temporary local junction corrected the harness path; the junction was removed afterward, and the corrected smoke run passed. No app source, CSS, JavaScript, or SQL file was changed. The existing TCP compiler warning about an impossible `ephemeral > 65535` comparison remains unrelated to this TLS qualification.

Logs and generated artifacts are under `out/navhttps27-20261204/`; the hosted smoke log is `logs/navigator-hosted-smoke-20261204-054839.log`. The CRL host command returned `NAVHTTPS25_STATUS=GOOD` / exit 0 with the authentic bundle and `NAVHTTPS25_STATUS=UNAVAILABLE` / exit 1 when required CRLs were omitted.

## NAVHTTPS28 authenticated-time gaps

The current Roughtime agreement and time-estimate path is fixture-scoped. The source policy uses test keys and simulated operator identities; agreement results set `production_policy_accepted=0`, and TLS leases report `ready-fixture-only`. Existing within-boot monotonic freshness, source-quorum, interval, uncertainty, lease expiry, rollback suspicion, and discontinuity checks are valuable but do not provide a production trust root or cross-boot continuity proof.

NAVHTTPS28 should define and review these items before any production time authority is wired into the revocation gate:

1. A versioned, signed production server list with pinned public keys and a separately protected update root. RFC 10049 treats server keys as roots of trust and leaves server-list maintenance/distribution outside the protocol.
2. Audited operator ownership and independence. RFC 10049 recommends at least three operational servers not run by the same parties; it also describes repeated sequential query rounds, nonce chaining, causal interval checks, and bounded request/response time. Fixture signers on one development host do not meet that requirement. ([RFC 10049](https://www.rfc-editor.org/rfc/rfc10049.html))
3. Key lifecycle rules: authorization, operator identity review, rotation overlap, revocation, rollback-safe list updates, and a failure policy for stale or unknown keys.
4. Production acceptance bounds for source freshness, response radius/uncertainty, transport delay, agreement quorum, conflict handling, and forward movement.
5. Within-boot monotonic continuity plus authenticated persistent cross-boot floors. Define what happens when persistence is absent, corrupt, rolled back, or on first boot; fail closed without relying on CMOS/system time.
6. Production-scoped TLS time leases, bound to the reviewed server policy and trust profile, with invalidation during validation and explicit age/uncertainty limits.
7. CRL freshness evaluated against the authenticated interval (including policy when that interval overlaps `thisUpdate`/`nextUpdate` boundaries), with complete leaf/intermediate coverage and bounded refresh policy.

No arbitrary clock bypass or time promotion is proposed here. The existing fixture path remains separate from production public HTTPS.

## Remaining pilot blockers and preservation

Public HTTPS remains disabled by default. The G5 root remains a candidate, not approved general trust. Remaining acceptance items are QAC-exclusive Guest A/B runtime evidence with an explicit fixture-time-only test path, a new guest execution for NAVHTTPS24 C, controlled HTTPS guest regression D if its path is in scope, NAVHTTPS21 guest distrust-after E, and guest arena/stack high-water measurements. Production authenticated time and cross-boot rollback assurance remain the decisive public-candidate blockers.

All task outputs remain under `out/navhttps27-20261204/`. Pre-existing libsodium edits, recovery evidence, NAVHTTPS25/26 output directories, fixture data, and other untracked content were preserved and excluded from the commit. The final commit is local only; no push was performed.
