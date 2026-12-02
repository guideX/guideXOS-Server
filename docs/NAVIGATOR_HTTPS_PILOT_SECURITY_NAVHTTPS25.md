# Navigator HTTPS Pilot Security Review — NAVHTTPS25

**Assessment date:** 2026-12-01

**Outcome:** **C — demonstrated security blocker**

**Decision:** **NO-GO** for a single-origin diagnostic that requires positive revocation evidence. Production public HTTPS remains disabled. No public-origin guest request was made.

The accepted G5 certificate chain is valid for the candidate hostname, and fresh DigiCert CRLs were obtained and independently signature-checked. The pinned Mbed TLS 4.1.0 CRL parser rejects the leaf issuer's CRL because it contains a critical Issuing Distribution Point extension that the parser does not support. Missing or rejected CRL evidence therefore cannot produce GOOD status. The fail-closed gate is covered by offline tests, but it does not provide production revocation enforcement.

## Recovered repository baseline

- Active repository: `D:\dev\guideXOSServer_NAVIGATOR_GENERAL` (`D:`); branch `NAVIGATOR_GENERAL_IMPROVEMENTS`.
- Starting HEAD: `f22a3c6665d1841c503bbe800026215eef8bb454`; parent: `2980b0743d05c6cdfa0497fd384f14eb63a6aa1f`.
- Recovery2 pinned Mbed TLS: `0fe989b6b514192783c469039edd325fd0989806`; TF-PSA-Crypto: `29160dd877d29658279fd683b2ae57b320ddcf09`.
- Recovery2 accepted four Mbed TLS patches and 26 dependency pins without mismatches. Its NAVHTTPS20–24 tests were 82/82, NAVHTTPS19 40/40, NAVHTTPS21 hosted distrust-after 12/12, NAVHTTPS23 G5 11/11, NAVHTTPS24 Mbed TLS 10/10, Roughtime 96/96, Ed25519 238/238, hosted Navigator 288/288, G5 guest acceptance 10/10, and controlled HTTPS guest acceptance 4/4. These are Recovery2 results, not fresh NAVHTTPS25 guest executions.
- Recovery1 and Recovery2 reports remain at `docs/NAVIGATOR_GENERAL_NVME_RECOVERY1.md` and `docs/NAVIGATOR_GENERAL_NVME_RECOVERY2.md`. NAVHTTPS24 report remains at `docs/NAVIGATOR_HTTPS_G5_GUEST_PILOT_NAVHTTPS24.md`.
- The three commits previously reported local-only at Recovery2 (`036d7683`, `2980b074`, `f22a3c66`) are present in this branch history. The local `origin/NAVIGATOR_GENERAL_IMPROVEMENTS` tracking ref equals starting HEAD; `git rev-list` reported zero ahead and zero behind relative to that ref. A live `git ls-remote` could not authenticate (`Permission denied (publickey)`), so live remote state is unverified. No push or remote update was attempted.
- `git fsck --full --no-reflogs --unreachable` reported no missing or corrupt objects. It reported an unreachable superseded Recovery1 commit (`190e768cc87fe5e97707a6ead038b5d79e45dd24`) and unreachable trees/blobs; no pruning was done.
- At task start the worktree already contained 23 modified tracked libsodium files and more than 11,000 untracked recovery/evidence artifacts. They were preserved and excluded from this change. The missing original NAVHTTPS24 commit was not reconstructed again; Recovery2's behavior and tests remain the accepted baseline.

Because the live remote could not be checked, retain a separate non-destructive backup: create a `git bundle --all` on a separately mounted backup device, run `git bundle verify`, and copy preserved recovery evidence with a hash manifest. Do not rewrite or force-update the remote as part of that backup.

## Pinned G5 chain and status evidence

The accepted trust anchor is **DigiCert TLS ECC P384 Root G5**, SHA-256 `018e13f0772532cf809bd1b17281867283fc48c6e13be9c69812854a490c1b05`. The candidate path in the surviving NAVHTTPS24 fixtures is leaf → DigiCert G5 TLS ECC SHA384 2021 CA1 → this self-signed G5 root.

| Certificate | SHA-256 | Identity and validity | Status pointers |
| --- | --- | --- | --- |
| Leaf | `812cad93a5ac78f8f546777a13cb531bf692739f6bffe59734d20002d6a10fd7` | Subject CN `digicert-tls-ecc-p384-root-g5.chain-demos.digicert.com`; serial `57829bc2980029d3baefd804c13ebf0`; issuer is DigiCert G5 TLS ECC SHA384 2021 CA1; valid 2026-11-14 00:00:00Z through 2026-12-13 23:59:59Z. SAN contains the exact candidate hostname. | OCSP `http://ocsp.digicert.com`; CA Issuers `http://cacerts.digicert.com/DigiCertG5TLSECCSHA3842021CA1-1.crt`; CRLDP lists CRL3 and CRL4 URLs for this CA1. No TLS Feature / Must-Staple extension. Policies `2.16.840.1.114412.2.1` and `2.23.140.1.1`. |
| Intermediate | `97a073957c5812725757672f222690655a1407d71011edfc8b2fadc5128911da` | Subject DigiCert G5 TLS ECC SHA384 2021 CA1; serial `41c5d282eb3710e6b72c2dabd26716f`; issuer is the G5 root; valid 2021-04-14 00:00:00Z through 2031-04-13 23:59:59Z. | OCSP `http://ocsp.digicert.com`; CA Issuers `http://cacerts.digicert.com/DigiCertTLSECCP384RootG5.crt`; CRLDP `http://crl3.digicert.com/DigiCertTLSECCP384RootG5.crl`. |
| Root | `018e13f0772532cf809bd1b17281867283fc48c6e13be9c69812854a490c1b05` | Self-issued DigiCert TLS ECC P384 Root G5; valid 2021-01-15 00:00:00Z through 2046-01-14 23:59:59Z. | No AIA or CRLDP extension in the captured root. The trust anchor itself is excluded from revocation checking; the intermediate requires a root-issued status list. |

The captured NAVHTTPS24 presentation also contains alternate/cross-signed material, including a certificate with SHA-256 `3142f99d358d9b500e5cdd2dff8f719a8ccecf589652334848522cca807d0807` and the separate Global Root G3 trust path. The candidate path above was evaluated against the exact G5 root; no cross-sign or subject-name substitution is treated as equivalent trust.

Two authentic CRLs were fetched over their advertised HTTP distribution URLs, not from the HTTPS demonstration origin. Their signatures verify against the exact captured issuer certificates using OpenSSL; the raw CRL issuer Name DER matches the issuer certificate Subject Name DER. The leaf CRL has 1,057 entries and does not contain the target leaf serial. The root-issued CRL has zero entries and does not contain the intermediate serial.

| CRL | SHA-256 | Freshness at fixture evaluation time | Parser result |
| --- | --- | --- | --- |
| DigiCert G5 TLS ECC SHA384 2021 CA1 CRL | `d64f8bc074c8e7c5a24192d2909b503be101107c20b5d2346a008a7a907242c2` | ThisUpdate 2026-12-01 11:52:58Z; NextUpdate 2026-12-08 11:52:58Z. | Contains a **critical Issuing Distribution Point** naming the CRL3 and CRL4 distribution points. Pinned Mbed TLS 4.1.0 rejects the unsupported critical extension (ASN.1 unexpected-tag error `-98`). |
| DigiCert TLS ECC P384 Root G5 CRL | `7b775563e5f8c8f81a87e55377e515f7a9c39686907e3535fdab3dbafa5b6f3c` | ThisUpdate 2026-11-27 17:44:01Z; NextUpdate 2026-12-18 17:44:01Z. | Parses on its own, but cannot complete leaf-plus-intermediate status coverage without the rejected leaf CRL. |

The evaluation timestamp `2026-12-01T12:00:00Z` is a fixture input only. The leaf CRL must be refreshed before its NextUpdate. Captured status metadata and hashes are in `tests/fixtures/navhttps25/status-evidence.json`; CRLs are in `tests/fixtures/navhttps25/`.

## Revocation capability and advisory assessment

The compiled production profile currently has **no revocation policy**:

| Capability | In the guideXOS production profile? |
| --- | --- |
| CRL DER parser | No. `MBEDTLS_X509_CRL_PARSE_C` is not enabled and `library/x509_crl.c` is not in `guidexos/mbedtls_sources.mk`. |
| CRL signature, issuer, freshness, or serial checks | No. Upstream routines exist, but the production build does not compile the parser or call them. |
| Required-issuer CRL coverage / missing-evidence reporting | No. Mbed TLS silently skips CRL validation when a matching CRL is absent; issue 10561 describes this documented behavior. Navigator must enforce complete issuer coverage itself. |
| OCSP parsing, responder authorization, or stapled OCSP | No. |
| Local certificate denial records | No. |

The NAVHTTPS25 build enables the pinned CRL parser **only in a separate host qualification target**. That host harness limits each CRL to 64 KiB, allows two CRLs and at most 2,048 entries per list, and caps its test allocator at 2 MiB. It requires exact raw DER equality between CRL issuer and path issuer Subject Names, one CRL per non-anchor issuer, explicit test-time authorization, and complete chain validation. It does not change production profile configuration, kernel source lists, HTTPS policy, or release authority.

- **CVE-2026-90475:** Mbed TLS 4.1.0 is in the affected range. The exact one-line upstream fix is carried as patch 0005 and changes the CRL parser to return allocation failure without freeing/clearing the already loaded list. A synthetic two-CRL allocation-failure test confirms the old list remains intact, verification is not attempted after the failure, and clean reparse recovery succeeds. Any parse/append failure remains fatal to the attempted status result. The feature is not enabled in production.
- **CVE-2026-116462:** All Mbed TLS versions are affected because issuer-name comparison ignores ASN.1 string-tag differences. Upstream provides no fix commit. The qualification harness applies the advisory workaround by requiring exact raw issuer-name DER equality before verification; the captured CRL names match the exact issuer certificate subject encodings. This workaround is not wired into the production profile, so enabling CRLs there would remain unsafe.
- **Missing evidence (issue 10561):** Mbed TLS can return a clean ordinary chain PASS when no CRL is supplied. The external qualification gate independently requires exactly one issuer-matched CRL for each non-anchor path certificate and reports UNAVAILABLE if coverage is incomplete. Production has no corresponding gate.

The CVE-90475 backport is a narrow fix, not a version upgrade. The pinned 4.1.0 baseline remains in place because moving to 4.1.2 would require reconciling the NAVHTTPS19 Name Constraints patch and repeating compatibility qualification.

Upstream references: [CVE-2026-90475 advisory](https://mbed-tls.readthedocs.io/en/latest/security-advisories/mbedtls-security-advisory-2026-11-crl-append-allocation-failure/), [upstream 4.1.x fix](https://github.com/Mbed-TLS/mbedtls/commit/67dd70a6d550f8efad3cf4b9fee5b88a83a903ee.patch), [CVE-2026-116462 advisory](https://mbed-tls.readthedocs.io/en/latest/security-advisories/mbedtls-security-advisory-2026-11-crl-name-matching/), and [Mbed TLS issue 10561](https://github.com/Mbed-TLS/mbedtls/issues/10561).

## NAVHTTPS25 offline verification

Fresh tests for this change:

- `python -B -m unittest discover -s tests -p test_navhttps25_revocation.py -v`: **8/8 PASS**.
- The new tests cover exact captured CRL issuer Names, target serial absence, fixture freshness, authenticated-time and explicit-authorization gates, wrong-issuer rejection, malformed/oversized input rejection, the authentic DigiCert leaf CRL parser failure, and synthetic append-allocation failure with clean reparse recovery.
- The test proves required-but-missing CRLs are rejected even when ordinary Mbed TLS chain validation reports PASS (`verify=0`, flags zero). No GOOD or REVOKED status was produced from the authentic CRLs.
- Synthetic CRLs are generated at test time with an ephemeral synthetic CA and are used only to exercise parser allocation handling. They are not revocation evidence for the G5 chain.

Status outcomes supported by the current qualification harness are limited to:

| Required status | NAVHTTPS25 evidence |
| --- | --- |
| GOOD | **Not achieved.** The authentic leaf CRL is rejected by the parser. |
| REVOKED | Not tested with an authenticated CRL for this chain. |
| UNKNOWN | Not produced as a distinct production status. |
| UNAVAILABLE | Tested for missing evidence, incomplete/wrong-issuer coverage, missing authenticated time input, and missing explicit authorization. |
| INVALID | Tested for malformed and oversized CRLs and observed for the unsupported critical extension in the authentic leaf CRL. |

The full requested matrix (wrong serial, invalid signature, wrong responder authorization, expired/future evidence, insufficient independent authenticated time, malformed response, unsupported algorithm, incorrect chain, and all positive/negative OCSP cases) is **not qualified**. The selected CRL mechanism cannot reach signature/status evaluation for the leaf CRL with the pinned parser. No OCSP stack was added.

## Time assurance

The existing NAVHTTPS15–17 and Recovery2 design has controlled Roughtime evidence, test-operator agreement, monotonic advancement, and fixture-scoped TLS leases. It is not production time authority. NAVHTTPS25's fixed CRL evaluation instant does not change the system clock or CMOS and does not grant a production TLS lease.

Still unresolved for production:

- Identity and independence of real Roughtime sources, production source-key provisioning, rotation, and compromise response.
- Maximum source age, accepted UTC uncertainty, quorum/disagreement handling, and protection against replayed or stale responses.
- Within-boot continuity enforcement and persistent cross-boot rollback protection.
- Bootstrap rules when the RTC is initially untrusted and no prior authenticated time exists.
- Authorization scope binding production TLS use to an approved policy, origin set, time lease, trust metadata version, and release approval.

No fixture identity or key is promoted to production authority.

## NAVHTTPS21 distrust-after guest status

Fresh host-side NAVHTTPS21 qualification passed **12/12**. It includes the missing-SCT fail-closed case and alternate-anchor identity tests. The hosted fixture uses the ISRG chain with a test-injected policy; it does not prove the production Mozilla root mapping with an actual restricted-root chain.

No guest scenario was built or run. The surviving fixture set has no suitable chain rooted in one of the production Mozilla distrust-after roots that exercises the current runtime policy mapping. The QAC runner has exclusive-admission support, and no active QEMU process was observed during the check, but admission was not requested without a valid guest scenario. The existing hosted test remains evidence for helper behavior only. A restricted-root guest fixture and scoped runner scenario remain pending.

## Diagnostic contract for a future single origin

This is a preparation contract only. It does not authorize execution.

- **Origin:** `digicert-tls-ecc-p384-root-g5.chain-demos.digicert.com`, exact DNS name and SNI value. Resolve only for this host; do not follow DNS aliases to a different origin without a new review.
- **Trust and chain:** accept only the exact DigiCert TLS ECC P384 Root G5 DER fingerprint above; validate the entire served chain, certificate validity, hostname/SAN, key usage, and path constraints. A pinned root or leaf must not bypass ordinary chain validation.
- **Request:** one HTTP GET to `/`; no credentials, cookies, or state-changing request. Header budget 16 KiB; response body cap 64 KiB. No redirects, including same-origin redirects. No HTTP downgrade or plaintext fallback.
- **Bounds:** one attempt, 15-second overall deadline, bounded DNS and connect stages, no unbounded retries. Record each resolved address, SNI, TLS version, selected cipher, certificate hashes, HTTP status, and byte counts.
- **Revocation:** require authenticated fresh status for the leaf and intermediate, exact issuer identity, valid signature and serial processing, and an authenticated evaluation time inside every evidence validity interval. Until the CRL parser can safely process the leaf's critical Issuing Distribution Point, the contract fails closed before sending the HTTP request.
- **Ownership and evidence:** require QAC exclusive admission before guest launch. Capture serial output and packet trace with hashes and the approved test identifier. Do not run beside another QAC/QEMU owner.
- **Cleanup:** close the guest and host fixture services through their normal shutdown path; preserve logs, packet captures, input hashes, and cleanup result outside the tracked source tree. Remove only task-owned temporary files after their hashes are recorded.

**Controlled diagnostic profile:** a finite, explicit, single-origin evaluation with documented trust and time assumptions. It still requires accepted revocation handling and an owner decision.

**Production restricted HTTPS:** additionally requires production-ready time and rollback controls, enforced revocation, current trust/policy metadata, complete guest qualification, and release-owner authorization.

## Qualification and remaining decisions

- Fresh combined Python NAVHTTPS20–25 suite: **90/90 PASS** after the new tests were added. This includes NAVHTTPS21 host cases, NAVHTTPS23/24 candidate checks, and the combined manifest assertions.
- Fresh Roughtime suite: **96/96 PASS**.
- Fresh NAVHTTPS19 offline Mbed TLS corpus: **40/40 PASS**, including NAVHTTPS18 original exploit coverage.
- Fresh clock-assurance C++ contract test: compiled with `-Wall -Wextra -Werror` and exited 0.
- Fresh host secure-random, DNS protocol, controlled-DNS fixture (6), UDP, socket datagram, IPv4 diagnostics, and TCP cleanup tests: PASS.
- Fresh Mbed TLS profile verifier: **PASS**, pinned Mbed TLS 4.1.0 / TF-PSA-Crypto 1.1.0, five patches, normalized source profile.
- A separate qualification-only CMake build compiled the pinned CRL parser and verifier; the eight NAVHTTPS25 host tests passed.
- Ordinary and candidate AMD64 kernel builds, PE import scans, kernel hashes, and guest memory/stack measurements were not repeated. The only vendored runtime-source delta is in `library/x509_crl.c`, which is excluded from the production source list and compile configuration; no runtime kernel source, import, or public-HTTPS setting changed. Recovery2's AMD64 build evidence remains historical, not a fresh NAVHTTPS25 build result.
- Public HTTPS remains disabled. No live public-origin guest request, QAC guest run, or pilot authorization occurred. Recovery2 G5 guest 10/10 and controlled HTTPS guest 4/4 remain historical acceptance.

Technical blockers: unsupported critical CRL extension; missing production revocation policy and exact-name guard; incomplete positive/revoked/unknown status coverage; production time and cross-boot continuity; missing restricted-root guest fixture and execution. Owner decisions: select CRL extension semantics/backport versus an OCSP design, approve time-source/key policy, decide acceptable scope for any controlled diagnostic, refresh and re-pin evidence, and authorize any later run.

### Recommended NAVHTTPS26 scope

1. Design and independently review a complete bounded interpretation for the exact critical Issuing Distribution Point and matching certificate CRL Distribution Points, or select a standards-complete OCSP client with responder authorization. Do not skip or ignore critical scope extensions.
2. Integrate the selected verifier into a production-like profile with exact certificate identity, issuer/responder authorization, signature, serial, validity window, authenticated time, and explicit GOOD/REVOKED/UNKNOWN/INVALID/UNAVAILABLE states.
3. Add authentic positive and negative evidence fixtures, including revocation, mismatched names/serials, bad signatures, scope mismatch, stale/future evidence, missing issuer evidence, and allocator failure/recovery.
4. Resolve production Roughtime identities, key provisioning, freshness/quorum/uncertainty, bootstrap, and cross-boot rollback protection.
5. Prepare a restricted-root distrust-after guest fixture and obtain QAC admission for that offline case; run the G5 candidate guest regression only after relevant code changes and full host/build qualification.
6. Keep public HTTPS disabled until the technical gates pass and the release owner explicitly authorizes the separately specified single-origin diagnostic.
