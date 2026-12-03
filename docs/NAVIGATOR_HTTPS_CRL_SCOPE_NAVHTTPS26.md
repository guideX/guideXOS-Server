# NAVHTTPS26 — CRL Scope and Runtime Gate

**Outcome B — revocation support advanced.** The authentic G5 CRLs pass the pinned Mbed TLS host verifier under the explicitly supplied 2026-12-01 fixture time. Strict CRL scope, issuer binding, bounded parsing, and a bare-metal candidate gate are implemented. The ordinary and G5-qualification AMD64 images both build with no PE imports. The public candidate path still returns `UNAVAILABLE`: production authenticated time with cross-boot rollback protection is not qualified. QAC guest admission remained occupied by another project's QEMU process, so no NAVHTTPS26 guest run or public-origin connection was performed.

## Starting repository state

- Repository: `D:\dev\guideXOSServer_NAVIGATOR_GENERAL`.
- Branch: `NAVIGATOR_GENERAL_IMPROVEMENTS`.
- Starting HEAD: `32208aaeda1f50e0d6699b7314a14c63763d52dc` (NAVHTTPS25).
- NAVHTTPS25 had 90/90 combined Python regressions, NAVHTTPS19 40/40, NAVHTTPS21 hosted distrust-after 12/12, Roughtime 96/96, strict Ed25519 238/238, and Mbed TLS profile validation PASS. NAVHTTPS25 had no new kernel or guest run.
- The worktree already had 23 modified tracked libsodium files and recovered/untracked evidence. The task backup was completed at `E:\NAVHTTPS26_preflight_32208aa_20261202_204209`; its Git bundle verified and its manifest records the preserved files. The libsodium edits, recovery directories, earlier NAVHTTPS25 artifacts, and ignored dependency files were kept out of the NAVHTTPS26 commit.
- Live remote status remains unverified because SSH authentication previously failed. No push was attempted.

The historical NAVHTTPS24 G5 10/10 guest run and NAVHTTPS17 controlled HTTPS 4/4 guest run remain Recovery2 evidence only. They were not repeated for NAVHTTPS26. NAVHTTPS21's guest distrust-after run remains pending.

## Authentic G5 evidence and IDP decoding

| Item | Leaf CRL | Intermediate CRL |
| --- | --- | --- |
| SHA-256 | `d64f8bc074c8e7c5a24192d2909b503be101107c20b5d2346a008a7a907242c2` | `7b775563e5f8c8f81a87e55377e515f7a9c39686907e3535fdab3dbafa5b6f3c` |
| Size / entries | 41,302 bytes / 1,057 entries | 299 bytes / 0 entries |
| Issuer | DigiCert G5 TLS ECC SHA384 2021 CA1 | DigiCert TLS ECC P384 Root G5 |
| ThisUpdate → NextUpdate | 2026-12-01 11:52:58Z → 2026-12-08 11:52:58Z | 2026-11-27 17:44:01Z → 2026-12-18 17:44:01Z |
| Issuer certificate SHA-256 | `97a073957c5812725757672f222690655a1407d71011edfc8b2fadc5128911da` | `018e13f0772532cf809bd1b17281867283fc48c6e13be9c69812854a490c1b05` |

The leaf CRL's Issuing Distribution Point extension is critical. Its extension TLV occupies DER offsets `[41040, 41185)`, OID bytes `[41043, 41048)`, and `extnValue` bytes `[41054, 41185)`. The decoded inner value is:

```text
30 81 80 A0 7E A0 7C
86 3C 687474703a2f2f63726c332e64696769636572742e636f6d2f44696769636572744735544c53454343534841333834323032314341312d312e63726c
86 3C 687474703a2f2f63726c342e64696769636572742e636f6d2f44696769636572744735544c53454343534841333834323032314341312d312e63726c
```

It is a `distributionPoint` `fullName` containing two URI GeneralNames:

- `http://crl3.digicert.com/DigiCertG5TLSECCSHA3842021CA1-1.crl`
- `http://crl4.digicert.com/DigiCertG5TLSECCSHA3842021CA1-1.crl`

There is no relative name. `onlyContainsUserCerts`, `onlyContainsCACerts`, `indirectCRL`, and `onlyContainsAttributeCerts` are omitted and therefore false. `onlySomeReasons` is omitted and therefore all reasons are covered. The leaf certificate's CRL Distribution Points extension occupies offsets `[951, 1101)`; its two URI TLVs are `[971, 1033)` and `[1039, 1101)`, exactly matching the IDP URIs. Both certificate points have no reason partition and no `cRLIssuer`.

The intermediate certificate advertises the root-issued CRL at `http://crl3.digicert.com/DigiCertTLSECCP384RootG5.crl`. That CRL has no IDP, is direct, and has no entries. The selected path is leaf → CA1 → G5 root; the root trust anchor is excluded from revocation coverage. Both the leaf and intermediate serials are absent from their respective authentic CRLs. Raw issuer Name DER matches the relevant certificate Subject Name DER. The signatures verify against those exact issuer certificates. At the NAVHTTPS25 fixture evaluation time, `2026-12-01T12:00:00Z` (`1796126400`), both CRLs are within their validity intervals. This fixed time is test input only.

The leaf CRL contains 275 noncritical `reasonCode` entry extensions: 126 cessation-of-operation, 144 superseded, and 5 key-compromise entries. It has no `certificateIssuer` extensions and is direct. The root CRL has no entries.

## Narrow Mbed TLS support

Patch [`0006-navhttps26-crl-idp-scope.patch`](../patches/mbedtls/0006-navhttps26-crl-idp-scope.patch) adds IDP storage and strict CRL parsing/scope enforcement to the pinned Mbed TLS 4.1.0 sources. It follows NAVHTTPS25 allocation-safety patch 0005; the dependency version and TF-PSA-Crypto pin did not change.

Accepted IDP form is intentionally narrow: one critical IDP extension, complete DER consumption, one `fullName` with 1–4 unique URI GeneralNames, printable ASCII URI bytes, and URI lengths up to 256 bytes. Duplicate extensions, duplicate fields, malformed tags/bounds, unknown critical CRL extensions, unsupported GeneralName types, and unsupported scope fields fail parsing. The parser does not interpret relative names, `onlyContainsUserCerts`, `onlyContainsCACerts`, `onlySomeReasons`, `indirectCRL`, or `onlyContainsAttributeCerts`; these are rejected rather than ignored. The selected CRL-entry parser rejects critical entry extensions and `certificateIssuer`, validates reason-code values, and supports only direct CRLs.

For an IDP-scoped CRL, the certificate must carry supported direct `fullName` URI distribution points, and a URI must match exactly. The certificate-side parser rejects relative names, reason partitions, `cRLIssuer`, non-URI GeneralNames, duplicate fields, malformed DER, and incomplete parsing. An IDP-free direct CRL has no additional name restriction, but its certificate CDP still must use the supported direct URI form with no partial reasons or `cRLIssuer`. This preserves full-reason coverage for the selected G5 path.

`guidexos/mbedtls_config.h` now enables `MBEDTLS_X509_CRL_PARSE_C`, and `guidexos/mbedtls_sources.mk` adds `library/x509_crl.c`. The updated pinned-profile manifest contains six ordered patches, 24 source hashes, and three overlay hashes. The normalized hash audit passed with zero mismatches. The normal PowerShell profile command did not return in this environment; the equivalent normalized UTF-8/LF hash audit covered every manifest entry. Patch 0006 passed `git apply --check` against the backed-up pre-patch source; applying it to that copy produced the same normalized contents as the working dependency.

Current source/patch hashes:

- Patch 0006: `80749f235d2d9d71fe225a7931242568ff29b5e8f011f7812fb781ee93aafc9d`
- `include/mbedtls/x509_crl.h`: `e230ec3afd7c5ba02134350a94f4abde127a0a682fa9ce4bb2826819947ed736`
- `library/x509_crl.c`: `833089b65d93b52b6f571e4fb8d99aa873bf1c9ab56e108168b2a975be3afe97`
- `library/x509_crt.c`: `11924ddc50dacbaf822f75d3a903b6823047b9c5d5b6e4d3060949fdac2bbe0e`
- normalized `guidexos/mbedtls_config.h`: `2e7c169e4c5bfcaaf983572376f3a144d5db352d4a7caa32d1736bd56e259f1e`
- normalized `guidexos/mbedtls_sources.mk`: `17bc13dec7998a7db0879896ff580a120efb446e12dde8fdc538f786696eb33e`

The original DER CRL fixtures under `tests/fixtures/navhttps25/` remain unchanged.

### NAVHTTPS23/24 source-pin refresh

After the Mbed TLS source hash changed, the NAVHTTPS23 offline path qualification was rebuilt against the current Mbed TLS source and `x509_crl.c`. Its native verifier passed all 11 cases. The report, source lock, restriction overlay, trust manifest, metadata sidecar, and dependent NAVHTTPS24 manifest pins were regenerated together. New SHA-256 pins are: NAVHTTPS23 restriction overlay `5191a4819b19748d9ae324cd0c69ecd736402cd3973bfb2c45d3d3a81b998ece`; NAVHTTPS23 source lock `7397f1cf6320ac21d223666b93d38d4e90f2f4708a5364e9a6c0259072c1a9e9`; NAVHTTPS23 trust manifest `480a2f2561182b5309f9a648c8227d43d5ad3a4582d091c61d00fd06d8dc58b5`; NAVHTTPS23 metadata sidecar `1acaa23f31c4bb3958cf8ac4a00305352cd59a716af9fec78be43647f1165898`; and NAVHTTPS24 qualification manifest `9b13087e2e8d49f18f6e6f97ed7727feb5d863d37ffc52e269d5f2e60f685c27`.

## Issuer binding and production runtime path

Mbed TLS verification now requires exact raw DER equality between the path certificate issuer and the verified CA subject, and between the CRL issuer and that CA subject. A subject string, key identifier, or similar-looking alternate DER encoding is not enough. Existing Mbed TLS path verification still performs CRL signature verification, checks the issuer's CRL-signing authorization, applies the parsed IDP/CDP scope, checks certificate serials, and evaluates `thisUpdate`/`nextUpdate` against the Mbed TLS time callback. Missing matching CRLs are silently skipped by upstream Mbed TLS, so Navigator also enforces coverage itself.

The bare-metal runtime now loads `/certs/navhttps26-crl-bundle.pem` with a 64 KiB input cap, exactly two distinct issuer CRLs, and at most 2,048 entries per CRL. Parsing occurs into a temporary CRL chain; any parse/allocation error discards that temporary chain. The SSL configuration receives the CRL chain for a public-pilot or production candidate. The verification callback excludes exact trust-anchor certificates, requires an exact issuer-matched CRL for every other verified certificate, preserves `GOOD`, `REVOKED`, `UNKNOWN`, `INVALID`, and `UNAVAILABLE`, and only allows `GOOD` after zero verification flags and complete leaf/intermediate coverage.

The runtime has no qualified production authenticated-time and cross-boot rollback authority. The candidate gate therefore returns `UNAVAILABLE` even if two CRLs parse; it closes the byte stream before sending a TLS ClientHello. The current candidate trust metadata is still review-only. No CRL file is packaged as current production evidence, and this code does not enable public HTTPS. The runtime path has not yet been executed in an AMD64 guest.

## Mbed TLS advisory assessment

| Advisory | Applicability and mitigation |
| --- | --- |
| [CVE-2026-90475](https://mbed-tls.readthedocs.io/en/latest/security-advisories/mbedtls-security-advisory-2026-11-crl-append-allocation-failure/) | Mbed TLS 4.1.0 is affected. Existing patch 0005 carries the narrow allocation-failure fix. The host allocation test confirms the old chain remains intact after append failure, no verification follows the failure, and a fresh complete parse recovers. The new runtime parses into a temporary list and discards it on failure. |
| [CVE-2026-116462](https://mbed-tls.readthedocs.io/en/latest/security-advisories/mbedtls-security-advisory-2026-11-crl-name-matching/) | Issuer-name comparison can accept alternate ASN.1 string-tag encodings. The runtime and host verifier require exact issuer Name DER equality at certificate-to-CA and CRL-to-CA boundaries. This is a narrow local workaround; the library remains pinned. |
| [CVE-2026-73064](https://mbed-tls.readthedocs.io/en/latest/security-advisories/mbedtls-security-advisory-2026-07-random-generator-fault-tls-integrity/) | The advisory concerns TLS 1.3 server ticket/early-data paths. Navigator is a TLS 1.2 client and does not configure those server features; the described path is not enabled. |
| [CVE-2026-54441](https://mbed-tls.readthedocs.io/en/latest/security-advisories/mbedtls-security-advisory-2026-07-signature-algorithm-restrictions-certificate-chain/) | Navigator does not call `mbedtls_ssl_conf_sig_algs()` and retains the default certificate profile. The custom CRL changes do not alter certificate signature-algorithm configuration. |

No Mbed TLS or TF-PSA-Crypto upgrade was made. The exact pins and NAVHTTPS19 Name Constraints patch remain in the profile.

## Hosted qualification

Fresh command:

```text
set NAVHTTPS25_OUTPUT_ROOT=out\navhttps26-20261203\idp-hosted&& python -B -m unittest discover -s tests -p test_navhttps25_revocation.py -v
```

Result: **19/19 unittest methods passed**, including the authentic G5 `GOOD` result under the fixture-time harness, and synthetic positive/negative cases for matching/mismatching IDP URIs, unsupported user/CA/indirect/reason/relative IDP fields, duplicate/malformed IDP, unknown critical CRL extension, certificate reason partitions, `cRLIssuer`, invalid signatures, exact/similar issuer names, wrong and revoked serials, stale/future evidence, missing intermediate coverage, malformed/oversized CRLs, allocation failure, and recovery. The tests use the real Mbed TLS X.509 chain verifier. Synthetic certificates and CRLs are test-only and use fixed identities, times, and serials.

The fresh host Mbed TLS CMake verifier build completed. The two authentic CRLs returned `NAVHTTPS25_STATUS=GOOD` at the fixed fixture time; CRL counts were 2 and entry counts were 1,057 and 0. That result does not promote fixture time into production authority.

The refreshed combined NAVHTTPS20–25 Python suite passed **101/101** tests. NAVHTTPS23 and NAVHTTPS24 candidate suites passed **11/11** and **6/6**. The fresh NAVHTTPS23 C verifier build compiled 121/121 objects and passed 11/11 paths. NAVHTTPS19's generated 40-case Name Constraints corpus passed **40/40** in the fresh C verifier. NAVHTTPS21 passed **30/30** trust-restriction Python tests and **12/12** native C distrust-after cases. Its PowerShell launcher stalled, so the fixtures and CMake verifier were generated and run directly in the NAVHTTPS26 output directory.

The independent clock-assurance executable passed its rollback, forward-jump, source freshness, reboot-continuity, certificate-date, and public-TLS assurance assertions. Secure-random and PSA failure-mapping checks passed, including source assertions for fail-closed entropy and hardware-error propagation. DNS protocol tests passed 13 scenarios and the controlled DNS fixture passed 6 checks. UDP checksum, datagram-bound, IPv4 attribution, and TCP connect-cleanup native tests all passed (4, 2, 5, and 3 cases respectively). The Roughtime portable and v1 suites passed **73/73** and **23/23**. The strict Ed25519 harness passed **238 hosted** and **238 freestanding** cases; reported static stack analysis was 68 frames, largest frame 4,240 bytes, reachable upper bound 3,824 bytes.

The standard PowerShell command wrappers did not return in this session. Their deterministic C/C++ and Python components were run directly into fresh `out/navhttps26-20261203/` directories. The pure PowerShell HTTPS qualification-contract test remains unrun because the PowerShell runtime stalled. The hosted GUI smoke was built and run directly: the 88-source desktop app executable is 7,894,030 bytes (SHA-256 `e00e2d9bd24c9d8a921195757a72bdd67c886cc9cba7cf4bd8e41490e1151d7b`) and `navigator.smoke` returned `NAVIGATOR_SMOKE_RESULT: PASS`. Its HTTP and HTTPS servers bound only to `127.0.0.1`; generated fixtures and logs stayed under the fresh NAVHTTPS26 output root.

## AMD64 builds, guest evidence, and remaining work

The ordinary AMD64 image built at `out/navhttps26-20261203/amd64-ordinary-retry-1`: ELF 2,941,928 bytes (SHA-256 `d1668f65227968abf867281f30cced374646e97f13bcb18eb12353c155c41522`) and PE 3,055,859 bytes (SHA-256 `aaa437801f633677cf270079d0bfd302cf215e93fd8ea8c327abb9e21ae29e99`). The G5 qualification image built with all four smoke/guard/qualification compile definitions at `out/navhttps26-20261203/amd64-qualification-valid`: ELF 2,973,016 bytes (SHA-256 `012fca19c97c48d4b16304c592791c1b71104a2564d054092fdbc5b350d28143`) and PE 3,086,841 bytes (SHA-256 `3a47e2d7c7e27cf52ec880579fa105fb088381d2c708744c9c5cbf8f21dbc396`). `objdump` found no PE imports in either image.

`objdump -h` reports `.text/.rdata/.data/.bss` sizes of 1,679,024 / 739,296 / 67,632 / 575,888,000 bytes in the ordinary image and 1,697,312 / 748,224 / 67,632 / 173,234,816 bytes in the qualification image. These are linked image section sizes, not guest measurements. The runtime CRL bundle cap remains 65,536 bytes and the per-CRL entry cap remains 2,048. The Ed25519 stack report above is a host static-analysis result, not a Navigator guest stack measurement. Heap/arena high-water use and stack acceptance still require guest execution.

The guest cases A–F are not qualified. QAC admission was still occupied by another project's `qemu-system-x86_64.exe` (PID 13992) on the latest check, so this task did not start a guest. No system clock was changed, and no public-origin connection was made.

Public HTTPS remains disabled. The restricted diagnostic is **NO-GO** because production authenticated time and cross-boot rollback assurance remain unqualified, guest/runtime acceptance is pending, and the trust candidate is not release-authorized.

### Recommended NAVHTTPS27 scope

1. Qualify production authenticated time, freshness bounds, quorum/disagreement rules, bootstrap, and cross-boot rollback protection.
2. Run the new CRL runtime path in a QAC-exclusive AMD64 guest with the real G5 fixture and explicit test-time authority, without a public-origin connection.
3. Add guest negatives for missing/wrong-issuer/malformed/revoked/stale/scope-mismatch CRLs and recovery after allocation failure; keep each result separate.
4. Refresh and independently verify the CRLs before any later evaluation, and qualify memory/stack use with the actual kernel arena.
5. Complete NAVHTTPS21 distrust-after guest acceptance using a restricted-root fixture that fails closed when SCT evidence cannot be verified.
6. Keep the public candidate inert until every technical gate and separate release-owner authorization are complete.
