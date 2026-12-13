# NAVHTTPS28 — Production Roughtime Trust and TLS Time Authorization

**Outcome B — Time assurance advanced.** Two first-party published RFC 10049 v1 keys were verified in one bounded host-side UDP exchange each, a versioned and explicitly incomplete source-policy candidate was added, and the generic agreement evaluator can diagnose that candidate without approving production time or issuing a TLS lease. Both AMD64 kernel builds and the hosted time, Roughtime, certificate, CRL, and Ed25519 regressions passed. Production time authorization and all current guest acceptance remain blocked by a third independent v1 source, RFC 10049 multi-server measurement support, and QAC ownership by another project.

Assessment date: **2026-12-13**. No public HTTPS authorization, G5 general-trust approval, system-time change, live public-origin HTTPS request, or push occurred.

## 1. Repository preflight and preservation

- Repository: `D:\dev\guideXOSServer_NAVIGATOR_GENERAL`
- Branch: `NAVIGATOR_GENERAL_IMPROVEMENTS`
- Starting HEAD: `a424d430067d99414282d7b1299deb625f43bd74`, matching the requested starting HEAD.
- The local `origin/NAVIGATOR_GENERAL_IMPROVEMENTS` tracking ref was equal at preflight. A live `git ls-remote` check could not authenticate (`Permission denied (publickey)`), so the current remote tip is unverified. No fetch or push was performed.
- At preflight, 23 tracked libsodium files were already modified, with the Recovery1/Recovery2, NAVHTTPS25/26/27, and NAVHTTPS21 untracked artifacts listed in `git status`. Those files and directories were preserved and excluded from this change. The I219-LM tracker and unrelated Server/SQL projects were not touched.
- Reviewed NAVHTTPS15–17, NAVHTTPS19/21, NAVHTTPS23/24, NAVHTTPS25–27, and both NVMe recovery reports. No repository `AGENTS.md` applied.

NAVHTTPS15–17 already supply the RFC v1 parser/verifier, bounded UDP acquisition, secure-random nonce callback, opaque verified-evidence tokens, operator quorum evaluator, within-boot interval store, and fixture-scoped TLS lease. NAVHTTPS17’s controlled HTTPS path and its historical guest evidence remain fixture-only; no fixture key or trust scope is promoted here.

## 2. Existing implementation and concrete gaps

The existing verifier checks v1 signatures, the server’s long-term key, delegated-key signature and validity, response nonce, Merkle proof, packet bounds, timestamp/radius arithmetic, and monotonic send/receive timing. The agreement evaluator rejects duplicate signing keys and duplicate operator identities, requires a quorum, intersects the accepted uncertainty intervals, and rejects ambiguous or conflicting outcomes. Evidence has monotonic age and transport-delay bounds. The TLS lease store is within-boot and fixture-policy-bound; invalidation, expiry, rollback, policy changes, and certificate interval boundary crossings fail closed.

Three production-specific gaps remain in the acquisition coordinator (`kernel/core/gxos_roughtime_round.cpp`): it uses a fixed source order, makes one sequential pass, and creates an independent fresh nonce for each request. RFC 10049 §8.2 instead requires choosing at least three servers, querying them in a randomized order, repeating that same order twice, chaining each subsequent nonce from the preceding complete response and fresh random bytes, and checking causal interval consistency across responses. The candidate describes this required sequence, but runtime acquisition does not implement it. [RFC 10049 §§8.1–8.2](https://www.rfc-editor.org/rfc/rfc10049.html)

The current Roughtime coordinator also is not configured from the NAVHTTPS28 manifest. The manifest is an auditable candidate artifact, not a live trust-store update. It cannot be fetched or imported automatically. The kernel’s current acquisition and fixture paths remain distinct.

## 3. Provider and key assessment

RFC 10049 is an **Experimental** RFC. Its client guidance calls for at least three operational servers not run by the same parties and the two-pass sequence above. The following two providers individually meet the provisional candidate’s documented v1/key/interoperability criteria; together they do not constitute the required three-source trust set.

| Provider / operator | Published RFC v1 endpoint and key | Key digests | Host-side result and limits |
| --- | --- | --- | --- |
| TimeNL Roughtime / **SIDN Labs** | `rough.time.nl:5319/udp`; `v2CievhgKsxzlWPwIkYFUXeA51Akhkv5uhJCj1/kbiY=` | Public-key SHA-256 `e788678817a0511672406516e5db81be9c8d853de4c9609fa0c1aefda8988a15`; Roughtime identity `first32(SHA-512(0xff || key))` = `0d5d3eb09ef67e397239d4be4e82d9cf9cc3fcdd0f02129b30c31bba45edf7b5` | One valid signed v1 response, resolved IPv4 `94.198.159.11`, 188 ms measured transport delay, interval `[1797175152, 1797175158]` (`2026-12-13T15:19:12Z`–`15:19:18Z`). SIDN labels the service experimental and at-own-risk, recommends two other servers, and does not publish a key expiry or formal rotation/retirement procedure. |
| `time.txryan.com` / **Tanner Ryan** | `time.txryan.com:5319/udp`; `iBVjxg/1j7y1+kQUTBYdTabxCppesU/07D4PMDJk2WA=` | Public-key SHA-256 `c89ea429c940fa4ed8fa67707985197687ef645d16ffbaa1843c19358a39aef0`; Roughtime identity `a8f7e4051782a37194a6cb51d94ac8f13d2c3c9e32d0c049ec3de42b40bc6c66` | One valid signed v1 response, IPv4 `149.56.214.17`, 78 ms measured transport delay, interval `[1797175153, 1797175159]` (`2026-12-13T15:19:13Z`–`15:19:19Z`). The operator states there is no uptime or accuracy guarantee and asks high-volume infrastructure users to make contact first. No formal key expiry or rotation/retirement scheme was found. |

Both keys are published by their respective first-party service pages, and each key verified a live v1 response at its documented endpoint. That is useful key-to-service evidence, but it is not a detached operator signature or independent third-party attestation. Their distinct operator identities are supported by their separate organizations and first-party service descriptions; infrastructure and legal independence have not been audited. Both services identify the same Tanner Ryan Roughtime implementation, so implementation diversity is not established. TimeNL’s official page publishes its endpoint/key and identifies the service as experimental; TXRyan publishes its v1 port, key, restrictions, and availability disclaimer. [SIDN Labs TimeNL](https://nts.time.nl/), [TXRyan Roughtime](https://time.txryan.com/)

Research-only candidates, not in the active candidate server list:

- **Cloudflare:** first-party documentation publishes `roughtime.cloudflare.com:2003/udp` and a beta key that may change. The current Cloudflare repository describes draft-11/draft-08 support, not RFC 10049 v1. It is therefore not eligible for this v1 roster. [Cloudflare usage documentation](https://developers.cloudflare.com/time-services/roughtime/usage/), [Cloudflare implementation status](https://github.com/cloudflare/roughtime)
- **roughtime.se:** its first-party service page identifies draft-19, port 2002, and a key; it does not claim final RFC v1. [roughtime.se](https://roughtime.se/)
- **int08h:** its historical service page binds a published key to the port-2002 service. The current Roughenough project supports RFC 10049 v1 and documents a v1 client example on port 5319, but the historical key-to-current-endpoint binding is not documented. A bounded query to the current v1 endpoint timed out. The key is therefore excluded. [int08h server page](https://int08h.com/post/public-roughtime-server/), [current Roughenough implementation](https://github.com/int08h/roughenough)

One query per eligible provider verifies current protocol/key operation only. It is not an RFC §8.2 measurement, a service-level guarantee, a production approval, or controlled guest interoperability.

## 4. Versioned policy candidate

Added [the NAVHTTPS28 v1 source-policy candidate](../assets/time/roughtime-source-policy-candidate-navhttps28-v1.json), policy identity `0x2801` / decimal `10241`. Its SHA-256 is `8e0b89880a73420c720f8764789d6ac4ed7a15837d9ac0756051a7d0b4900dc6`.

The manifest defines `discovered`, `verified`, `eligible`, and `approved` separately. The two first-party v1 sources are marked `verified` and individually `eligible` for this provisional roster; all source entries remain `production_approved: false`. The whole policy is `incomplete`, `not-approved`, and `production_trust_enabled: false`. Research-only entries record why Cloudflare, roughtime.se, and int08h are not in the active list. The active server list contains only the two verified UDP/IPv4 port-5319 endpoints. No TCP, IPv6, draft, or fallback transport is authorized by this candidate.

Candidate policy limits are:

| Setting | Candidate value |
| --- | --- |
| Protocol / signature | RFC 10049 v1 / Ed25519 only |
| Independent operators | At least 3 operational operators |
| Agreement | 2-of-3, with all accepted signed intervals intersecting |
| Maximum uncertainty | 30 seconds |
| Per-request / whole measurement bounds | 2 seconds / 20 seconds |
| Evidence age | 300 seconds maximum |
| Retries | 0 |
| Measurement | RFC §8.2 randomized order, two passes in the same order, chained nonces, causal-interval checks |

The key hashes, official provenance URLs, operator groups, transport, lifecycle limitations, source state, activation rules, and disabled/replacement expectations are versioned in the JSON. A third source must have an independently published long-term key, an authenticated current v1 endpoint binding, a distinct operator, and successful bounded host interoperability before the candidate can become complete. A signed policy-update root and explicit release approval are also absent; successful parsing or signature verification cannot approve the policy.

## 5. Minimal evaluator change and policy boundary

Added `GXOS_ROUGHTIME_AGREEMENT_PROFILE_UNAPPROVED_PRODUCTION_CANDIDATE` as a diagnostic-only evaluator profile. It permits the existing evaluator to analyze candidate-labeled measurements, while the evaluator result remains `production_policy_accepted = 0`. It does not configure acquisition, install a production key, issue a TLS lease, or switch public HTTPS on.

The new regression evaluates three agreeing synthetic signer fixtures under the candidate profile, confirms the diagnostic agreement result, then submits a candidate policy identity to the fixture-only time-estimate store. The store returns `NotFixturePolicy`; the estimate is unavailable, production acceptance remains false, and `public_https_enabled` remains false. The existing fixture policy identity and controlled HTTPS path are unchanged.

## 6. Fresh-boot entropy and replay model

The existing request builder receives randomness through the secure-random interface; the kernel secure-random implementation tries RDSEED/RDRAND and the virtio RNG path with bounded retries and fails closed when entropy is unavailable. It does not fall back to a timestamp or predictable counter. Hosted tests exercise missing/short randomness and confirm no request is emitted on random-source failure. The secure-random contract smoke passes. This supports fresh nonce creation when the platform returns entropy, but no cold-boot guest test established that the real device supplies entropy early enough on every target.

Under a trusted boot image and policy, a fresh unpredictable nonce plus the 2-second request bound prevents replay of a previously captured response for an earlier nonce. That does not prove server time is truthful; it depends on the approved independent quorum and key policy. Current guest boot-to-boot nonce uniqueness and time-lease rejection were not rerun because QAC was occupied. No previous-boot lease is persisted by the existing estimate store.

Mode A, fresh online bootstrap per boot, is the least complex defensible model: start with no transferable TLS lease, then require an approved source quorum to create new time evidence before public TLS can be considered. This mode is not yet connected to production TLS. It would resist stale response replay under the trusted-image/policy model, but it cannot stop an attacker from replacing the image or restoring an older trusted source policy. A writable last-known-time file is not rollback protection. If binary or policy rollback is in scope, the smallest missing mechanism is an authenticated release/update root plus an immutable or hardware-backed monotonic version floor; no persistent time file is required for Mode A.

No hardware anti-rollback mechanism was proven. The local TPM query returned blank capability fields, and the Secure Boot query was denied by Windows privilege checks. These results do not justify claiming either TPM absence or Secure Boot state. No speculative hardware support was added.

## 7. Time uncertainty and CRL gate

The accepted code represents authenticated time as a lower/upper interval, advances it using monotonic elapsed time, bounds age, transport delay, uncertainty, and arithmetic, and fails closed on conflict, overflow, rollback, or invalidation. The existing TLS certificate rule requires the entire interval to lie within each certificate’s inclusive `notBefore`/`notAfter` bounds. It does not collapse the interval to a midpoint.

The public revocation-time gate in the runtime (`tls_public_revocation_time_authority_ready()` in `gxos_tls_foundation.cpp`) still returns false. No approved production time lease exists, so the G5 public candidate continues to return `UNAVAILABLE` before the TLS handshake when the required time authority is absent. The candidate-only evaluator profile does not change this gate.

NAVHTTPS27’s authentic G5 CRLs were `GOOD` only at the explicit fixture time `2026-12-01T12:00:00Z`. The leaf CRL’s `nextUpdate` was `2026-12-08T11:52:58Z`; at the assessment date it is expired. The intermediate CRL’s `nextUpdate` is `2026-12-18T17:44:01Z`, but the leaf CRL is required too, so the pair is not current. A production time interval has not been integrated into the CRL `thisUpdate`/`nextUpdate` check; uncertainty crossing a CRL freshness boundary remains unavailable. Root identity, certificate path, hostname, CRL signature/scope/issuer binding, coverage, and time authorization remain separate requirements.

## 8. Requested negative corpus assessment

The 99-case Roughtime suite and 101-case HTTPS/CRL suite exercise valid quorum; outliers and conflicting intervals; duplicate operators/keys; unknown or unpinned keys; invalid delegation/signature/nonce; stale evidence; uncertainty and delay bounds; entropy failure; timeout; unsupported version; fixture/candidate separation; reboot with no persistent evidence; certificate boundary containment; missing, invalid, stale, and revoked CRL outcomes; time-lease invalidation; and no time-authority shortcut. These remain deterministic fixture tests, not public-source trust approval.

Persistent attacker cases—restoring a last-known-time file or rolling back the source policy/binary—are not simulated as if protected. There is no authenticated persistent time floor or policy-update root to test. Current two-pass request chaining, repeated-nonce-across-real-boots, mid-round production-source removal, and uncertainty-interval CRL boundary handling are likewise not claimed as implemented. The production gate remains closed for these missing behaviors.

## 9. Hosted verification

| Verification | Result |
| --- | --- |
| `python -B -m unittest discover -s tests -p 'test_roughtime*.py' -v` | **99/99 PASS** (96-case prior baseline plus candidate diagnostic and policy checks) |
| `python -B -m unittest discover -s tests -p 'test_navhttps*.py' -v` | **101/101 PASS** |
| NAVHTTPS19 offline verifier | **40/40 PASS** |
| NAVHTTPS21 native distrust-after verifier | **12/12 PASS** |
| NAVHTTPS23 DigiCert G5 offline verifier | **11/11 PASS** |
| Strict Ed25519 hosted + freestanding | **238/238 each**, zero failures; pinned libsodium profile verified |
| Clock assurance | PASS |
| Secure-random contract | PASS |
| PowerShell HTTPS qualification contract | **7/7 PASS** |
| DNS wire protocol | **13 scenarios PASS** |
| Controlled loopback DNS fixture | **6/6 PASS** on the final isolated rerun |
| UDP and socket datagram bounds | **6 cases PASS** |
| IPv4 attribution / TCP connection cleanup | PASS |

An initial parallel DNS-fixture run encountered Windows file/port contention with another invocation. The fixture process from that run was stopped with its documented stop-file mechanism, then the six-case loopback fixture harness passed on a fresh isolated rerun. No fixture process remains.

The 288-check hosted Navigator UI/TLS smoke was not rerun because its built-in hosted Schannel path performs a live `https://example.com/` request. The previously recorded NAVHTTPS17 288/288 result remains historical baseline evidence only. No public-origin guest request was made.

## 10. AMD64 builds and resource evidence

Ordinary and qualification AMD64 kernels built successfully under `out/navhttps28-20261213/amd64-ordinary/` and `out/navhttps28-20261213/amd64-qualification/`. The build verified the pinned Mbed TLS 4.1.0 / TF-PSA Crypto 1.1.0 profile, six dependency patches, and pinned libsodium 1.0.22 source profile. Both link the existing Roughtime acquisition/evaluator and Mbed TLS CRL verifier. The ordinary image contains no guest qualification hooks; the qualification build enables the existing NAVHTTPS13/15/16/17 and Navigator HTTP test hooks.

| Image | Size | SHA-256 |
| --- | ---: | --- |
| Ordinary PE | 3,055,859 bytes | `69f37dd5cb4e8d7c1f4f3ad9dd99f693ae896dfb8709762ea738a3465d91c62d` |
| Ordinary ELF | 2,941,928 bytes | `da1f27cef4b16e21659f54a07da4e1a5d240925f125cc0476409800cb05b62fd` |
| Qualification PE | 3,081,373 bytes | `60cbdcb560f03629491bdc4198e48ad98b4d47f67bfc0780800b9d56073b7c87` |
| Qualification ELF | 2,968,872 bytes | `20b9ef043f02fc6fbf4d2887d796acd597e973ffa95970754df1c71588c2ac18` |

`objdump -p` reports zero Import Directory, Import Address Table, Bound Import, and Delay Import sizes in both PE images. The Ed25519 strict-verifier run reports a 3,824-byte reachable call-chain upper bound, below the configured 16 KiB boot stack, with no unmeasured callees. The kernel make did not emit whole-image `.su`/`.ci` stack reports, and no guest stack or TLS arena high-water measurement was available; those runtime limits are not inferred from image size. No new runtime buffer or persistent state was added by NAVHTTPS28; the policy remains a separate JSON artifact.

## 11. Guest qualification and QAC

No NAVHTTPS28 guest ran. At the QAC check, PID `28744` was running `qemu-system-x86_64.exe` from another project’s `DEVSTUDIO_RECOVERY6_GUEST_COMPILATION_QUALIFICATION` artifact path. It was left running and unmodified. The QAC CLI exists, but no QAC reservation or guest attempt was made while that external QEMU owned the lane. No NAVHTTPS28 QAC fixture or reservation remains.

Guest A (fresh bootstrap, lease issue/invalidation/cold boot), B (CRL GOOD/REVOKED/INVALID/UNAVAILABLE runtime), C (candidate cannot enable public HTTPS), D (NAVHTTPS24 and controlled HTTPS historical regression), and E (NAVHTTPS21 distrust-after) remain pending current-source guest execution. Existing NAVHTTPS17/NAVHTTPS24 historical guest evidence is preserved but does not qualify this build. No public-origin HTTPS request was made.

## 12. GO / NO-GO matrix

| Gate | Decision | Evidence / remaining requirement |
| --- | --- | --- |
| Real independent time sources | **NO-GO** | Two distinct provisional operators; a third independently operated v1 source is missing. |
| Signing-key provenance | **Conditional** | First-party key publication plus one valid host response each; no detached key attestation, expiry, or formal rotation/retirement process. |
| Fresh nonce generation | **Hosted PASS / cold boot pending** | Existing secure-random path fails closed and host negative tests pass; actual early-boot hardware entropy and cross-boot uniqueness need guest evidence. |
| Cold-boot authenticated time | **NO-GO** | The fresh-online-bootstrap model is specified conditionally; no approved 3-source policy or production acquisition path is wired. |
| Cross-boot rollback coverage | **Partial** | No previous lease persists; fresh nonce prevents stale response replay under trusted-image/policy assumptions. Binary/source-policy rollback has no authenticated monotonic floor. |
| Time-interval validity | **Fixture PASS / production pending** | Full-interval certificate containment exists; production interval issuance is not authorized. |
| CRL time authorization | **NO-GO** | Runtime gate remains false; leaf G5 CRL is expired as of this assessment date. |
| Guest acceptance | **PENDING** | QAC lane was occupied by another project; no guest was launched. |
| Public HTTPS release authorization | **NO-GO** | Public HTTPS remains disabled; G5 remains an unapproved scoped candidate. |

## 13. Recommended NAVHTTPS29 scope

1. Identify and document a third independent final-RFC-v1 operator with a first-party long-term key, current endpoint binding, lifecycle/retirement process, rate/availability expectations, and successful bounded host verification.
2. Implement and test the RFC §8.2 randomized two-pass same-order sequence, nonce chaining, causal interval checks, and no-retry behavior in a candidate-only acquisition path; keep the production-approval bit false.
3. Define the trusted boot/policy rollback threat boundary and the smallest authenticated release-version floor needed if rollback of firmware or policy is in scope. Do not persist last-known time as a substitute.
4. When QAC becomes available, run current-source Guest A/B/C/D/E through exclusive admission, with fixture time for CRL runtime tests and explicit proof that candidate evidence leaves public HTTPS disabled.
5. Only after source approval and guest evidence, connect an approved bounded interval to certificate and CRL freshness checks, requiring the full time interval to fit inside both certificate and CRL validity windows.

## 14. Preservation and final state

The new run outputs are retained under `out/navhttps28-20261213/`; earlier Recovery1/2 and NAVHTTPS25/26/27 outputs remain untouched. `test-navhttps23-digicert-offline.ps1` rewrote its tracked qualification JSON with PowerShell formatting/BOM during execution. That generated version is retained at `out/navhttps28-20261213/regressions/navhttps23/mbedtls-qualification.generated.json`, and because the file was clean at preflight, the tracked manifest was restored byte-for-byte from the starting HEAD. It is not part of the NAVHTTPS28 change.

The accepted change consists only of the diagnostic agreement-profile enum/evaluator allowance, its fail-closed regression, the candidate policy manifest and structural/hash checks, and this report. Public HTTPS and the G5 production gate remain disabled. The changes are committed locally only; no push was made.
