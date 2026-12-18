# NAVHTTPS29 — Chained Roughtime Measurement

Assessment date: 2026-12-13. Starting branch: `NAVIGATOR_GENERAL_IMPROVEMENTS`. Starting HEAD: `4932945eb8510b2c058630dc27c630bd779aa5e4`.

## Outcome

**Outcome B — implementation qualified; public source roster incomplete.** The implementation requires exactly three distinct pinned operator identities and completes all six responses or fails closed. NAVHTTPS28 established two real independently administered RFC 10049 v1 operators. No third operator with a published, bound key and a bounded successful v1 response was established, so no live three-operator measurement or production source approval is claimed. Three local signing fixtures qualify code paths only; they do not count as public operators.

Production time authorization remains disabled. This change does not enable public HTTPS, authorize a production TLS lease, alter the CRL time gate, or make a public-origin HTTPS request.

## Repository state and preserved work

The NAVHTTPS28 preflight recorded the same starting HEAD and branch. This work preserves the existing NAVHTTPS28 source policy, historical qualification results, recovery/evidence outputs, and the 23 pre-existing tracked libsodium modifications. Only the NAVHTTPS29 source, tests, documentation, and source-policy candidate are included in the local commit. The untracked recovery and NAVHTTPS25–28 directories and `tmp/navhttps21-distrust-after-20261117/` remain outside the commit. No reset, clean, stash, branch switch, or push was performed.

The local tracking ref showed `ahead 1` at preflight. A live remote check could not authenticate, so remote state remains unverified; the tracking ref is not treated as current remote evidence.

NAVHTTPS28's accepted baseline remains historical evidence, including Roughtime 99/99, combined NAVHTTPS Python 101/101, NAVHTTPS19 40/40, NAVHTTPS21 native 12/12, NAVHTTPS23 11/11, and zero PE imports. NAVHTTPS29 reruns and build evidence appear below.

## RFC 10049 requirements implemented

[RFC 10049](https://www.rfc-editor.org/rfc/rfc10049.html) is the protocol reference. Section 8.1 requires at least three servers operated by distinct parties for the measurement threat model. Section 8.2 queries servers sequentially in a randomized order and repeats that same order. For a three-source roster the six requests are `A → B → C → A → B → C`. The first nonce is fresh random 32-byte data. Each following nonce is `first32(SHA-512(previous complete response packet || fresh random 32-byte input))`; “complete response” includes the 12-byte `ROUGHTIM` packet wrapper. No counter, timestamp, reduced response body, or second-pass reshuffle substitutes for those inputs.

Each response must pass the existing RFC v1 parser and verifier before the next query is sent. The verifier checks the expected pinned key identity, protocol version, delegation and delegated signature, response signature, nonce, Merkle inclusion proof, packet structure, response/request size bound, and server-reported interval. UDP request delay is bounded to two seconds; a measurement is bounded to 20 seconds. A missing, malformed, replayed, unverifiable, over-wide, over-delayed, or out-of-order response fails the complete measurement; the coordinator never reduces the source count or retries.

For every earlier/later response pair `i < j`, causal consistency requires `MIDP_i − RADI_i <= MIDP_j + RADI_j`. The kernel compares validated earliest/latest interval endpoints with unsigned overflow-safe comparisons. Causal consistency is separate from operator agreement: a response sequence may be causal while the full set of intervals has no common intersection. Both the measurement and diagnostic agreement statuses are retained separately.

Section 8.4 malfeasance reports are appropriate only after valid signed responses reveal a causal contradiction. The hosted result can emit the RFC JSON response array with base64 `publicKey`, complete `request`, complete `response`, and each subsequent `rand`; it omits `rand` for the initial request. Signature, framing, nonce, transport, and source-policy failures are not mislabeled as malfeasance. The kernel retains the bounded raw transcript for offline review and does not automatically revoke or replace a key.

## Public source discovery and independence

The current candidate is [NAVHTTPS29 policy v1](../assets/time/roughtime-source-policy-candidate-navhttps29-v1.json). It preserves only two technically eligible public sources:

| Operator | Endpoint | Provenance/key state | Independence finding |
| --- | --- | --- | --- |
| SIDN Labs TimeNL | `rough.time.nl:5319/UDP` | First-party [TimeNL page](https://nts.time.nl/) publishes the v1 key. NAVHTTPS28 verified one bounded RFC v1 response. | Administratively separate operator from Tanner Ryan. TimeNL identifies the same Tanner Ryan Roughtime software implementation. |
| Tanner Ryan | `time.txryan.com:5319/UDP` | First-party [service page](https://time.txryan.com/) publishes the v1 key. NAVHTTPS28 verified one bounded RFC v1 response. | Separate individual operator and signing key. No independent hosting, key-management, or upstream-clock audit was completed. |

Thus the evidence supports two distinct operator identities, not full independence across software, hosting, key lifecycle, or upstream time. The shared implementation is a correlated software risk, not evidence of common administrative control. Both services are experimental or lack a production availability/accuracy guarantee, and neither publishes a formal long-term key rotation/retirement process. Their source key hashes and Roughtime key identities are recorded in the candidate manifest.

The bounded search found no third qualifying public operator. [Cloudflare's first-party Roughtime documentation](https://developers.cloudflare.com/time-services/roughtime/) lists a key and UDP endpoint on port 2003, but it does not establish that the current endpoint speaks final RFC 10049 v1. Two bounded v1 probes to its currently resolved IPv4 addresses timed out. The [Aiden time services page](https://timeservices.aiden.lgbt/) claims RFC v1 but says its public key is not published, preventing pinned-key verification. The other reviewed candidates advertise earlier drafts or have an unverified endpoint/key binding. None count toward a quorum. No self-operated endpoint or unauthenticated NTP source is substituted.

## Implementation and transcript

`kernel/core/gxos_roughtime_measurement.cpp` adds a diagnostic-only coordinator and `gxos_roughtime_measurement.h` defines its status, result, and fixed-size six-entry transcript. It uses secure kernel randomness, rejection-sampled randomized Fisher–Yates ordering, three distinct operator/key/endpoint identities, sequential acquisition through the existing IPv4 UDP client, and SHA-512 nonce derivation over the previous raw response packet plus fresh randomness. The acquisition path shares the existing strict response verifier; no second verifier was added. The UDP client now has a nonce-supplied internal API for the chained flow and returns the exact request and response bytes to the coordinator.

The coordinator verifies every acquisition evidence contract and the exact canonical request, correct pinned server identity (`first32(SHA-512(0xff || public_key))`), request identity, nonce, signatures and Merkle result, complete response size, per-request delay, sequential monotonic timestamps, and the 20-second total measurement window. Any source failure stops the measurement. The transcript stores all six requests and responses plus source identity, nonce/random inputs, status, and monotonic send/receive values. The static retained transcript is bounded at six entries and can be copied for offline review.

Fresh per-response signatures and nonce chaining prevent a prior response from being substituted into a later request. Sequential monotonic timestamps reject a measurement that crosses a monotonic reset or mixes evidence from different boots. The transcript alone is diagnostic evidence, not persistent anti-rollback state; it does not provide TPM-backed rollback resistance. A reboot starts without a production trusted-time floor, consistent with the existing NAVHTTPS16–17 model.

The hosted transcript validator independently rebuilds each canonical request, checks pass order and source identity, rederives every chain nonce, revalidates signatures and Merkle proofs, checks monotonic sequencing, and repeats the causal interval comparisons. Transcript tampering and reordering fail offline validation.

## Time policy and CRL boundary

The new result always reports `production_source_policy_approved=0`, `production_time_authorized=0`, and `production_tls_lease_issued=0`. The diagnostic agreement uses the existing unapproved candidate profile. Its two-of-three diagnostic quorum does not become a production approval. A six-response measurement therefore remains distinct from: source approval, response freshness acceptance, authenticated time authorization, production release approval, a TLS lease, and CRL freshness authorization.

The candidate manifest is incomplete and not approved, contains only the two public source keys, requires six validated responses, a 2-of-3 operator interval agreement, 30-second maximum uncertainty, two-second request delay, 20-second total measurement duration, 300-second evidence age, and zero retries. A third source and separate authorized policy review are required before any future release work.

NAVHTTPS27 controlled tests evaluated authentic G5 CRLs at the explicitly scoped fixture time. As NAVHTTPS28 documented, the leaf CRL's `nextUpdate` is 2026-12-08, so the pair is not current as of this assessment. NAVHTTPS29 does not connect its diagnostic result to the CRL `thisUpdate`/`nextUpdate` checks and does not relax missing/invalid CRL, revocation, scope, Name Constraints, hostname, trust-anchor, or time rejection behavior. Public HTTPS stays disabled.

## Hosted protocol and regression results

Fresh verification completed on 2026-12-13:

| Command or qualification | Result |
| --- | --- |
| `python -B -m unittest discover -s tests -p 'test_roughtime*.py' -v` | 120 passed |
| `python -B -m unittest discover -s tests -p 'test_navhttps*.py' -v` | 101 passed |
| `python -B tests/test_ed25519_strict.py` | 238 hosted + 238 freestanding passed; zero failures; strict call-chain upper bound 3,824 bytes |
| `scripts/test-navigator-https-qualification-contract.ps1` | 7/7 passed |
| `scripts/test-navhttps19-name-constraints.ps1` | 40/40 passed; NAVHTTPS18's 12 cases also generated |
| `scripts/test-navhttps21-distrust-after.ps1` | 12/12 passed |
| `scripts/test-navhttps23-digicert-offline.ps1` | 11/11 passed; its tracked fixture report was restored byte-for-byte |

The NAVHTTPS29 corpus includes successful complete six-response measurement, nonce chaining and exact order, simulated distinct-operator enforcement, repeated operator/key/endpoint rejection, one-source failure, nonce replay, bad signature, malformed response, wrong pinned key, excessive uncertainty, early and late time reports, second-pass-only causal conflict, separation of causality from agreement, malfeasance evidence encoding, transcript reorder/tamper, mixed-boot monotonic reset, and the 20-second bound. The portable native bridge verifies signed fixture responses with the kernel verifier and confirms that production authorization flags remain false. The separate `python -B -m py_compile tests/roughtime_v1_multisource_guest_fixture.py` syntax check passed.

## AMD64 builds and runtime resources

Ordinary and NAVHTTPS29 qualification AMD64 images both linked the coordinator. PE import, import-address-table, bound-import, and delay-import directories were all zero in both images. The qualification build used `-DGXOS_NAVHTTPS29_GUEST_QUALIFICATION_ACTIVE` with the NAVHTTPS17 baseline flags. Artifact sizes and SHA-256 hashes:

| Image | Size | SHA-256 |
| --- | ---: | --- |
| Ordinary `kernel.pe` | 3,064,132 bytes | `97930421E3DE64ABD47FC2D0DB50917BE2AB7C200E95566D879F9E8D47D4DFDA` |
| Ordinary `kernel.elf` | 2,951,824 bytes | `3D5CA55C4B809902C02767F2BB05FD51A9DDD1C397DEED39D844B3A91A774170` |
| Qualification `kernel.pe` | 3,091,921 bytes | `306FDE1CA07BE402AF487A6677769F9DCF94FD0A94D9804CEED6527E93933F43` |
| Qualification `kernel.elf` | 2,979,080 bytes | `3BC0CA5BEEBC61F8B1F169331C179A23060643C1A3D1412823BFAE9128952E89` |

The bounded transcript has six entries (13,216 bytes of static storage); active-measurement scratch uses a fixed 2,688-byte workspace plus a 1,036-byte request buffer. GCC `-fstack-usage` reported a 2,224-byte `run_measurement` frame, 3,648 bytes for the IPv4 acquisition implementation, 944 bytes for the Roughtime verifier, 112 bytes for acquisition dispatch and a 112-byte production-provider frame. Including the 64-byte public nonce wrapper, 64-byte acquisition wrapper, 208-byte `kernel_main` frame and the strict Ed25519 3,824-byte call-chain upper bound gives an approximately 11,200-byte nested path. Interrupt and cooperative-yield paths are not included in that estimate. Compiler records are preserved under `out/navhttps29-20261213/resource/`.

The hosted Roughtime test log SHA-256 is `B7A8ABD7FFE23828B7558CEBCEBAC84DBD9E3E2E1AD8A66AB70738C766CEC5D8`; the incomplete candidate policy SHA-256 is `795E9E199C1F905A4BA7C3527276BE59A760EFBD2A435FBBB909FDA93D9AC505`. Build logs and images are preserved under `out/navhttps29-20261213/`.

## Host and guest qualification

No live six-response public measurement was attempted: only two public operators are verified, and the acceptance bar requires three. The synthetic fixture uses three independently keyed test signers on loopback/QEMU's host-side test endpoint and cannot count as independent public operators.

The QAC CLI was available and no competing QEMU process was active. The qualification image compiled, but the smoke runner stopped before QAC admission or guest startup because the configured boot path `ESP\EFI\BOOT\BOOTX64.EFI` is absent. No suitable NAVHTTPS29 loader was available in the workspace; unrelated EFI images were not substituted. Therefore Guest A/B/C have not passed in QAC. The fixture behavior is covered only by the hosted/native corpus and the linked qualification image. Existing NAVHTTPS17, NAVHTTPS24, NAVHTTPS26/27, and NAVHTTPS21 evidence is not presented as a current NAVHTTPS29 guest result.

No public-origin HTTPS request is part of NAVHTTPS29 qualification.

## Remaining release requirements and NAVHTTPS30 scope

Before source-policy approval, identify a third operator under distinct administrative control; establish its authoritative current key and exact RFC v1 endpoint; complete bounded interoperability; audit key lifecycle, hosting, and relevant upstream dependencies; and review the exact three-key manifest. Then run the public six-response measurement without reducing source count, preserve its complete transcript and hashes, and separately authorize any policy version. A later production-time/CRL integration must prove freshness at current CRL boundaries and preserve fail-closed time-to-CRL behavior. Requalify controlled guest negatives and current G5/revocation regressions through QAC-exclusive admission. None of these steps is authorized implicitly by NAVHTTPS29.

Recommended NAVHTTPS30 scope: source discovery and lifecycle review for a third public operator, with no trust activation; if a suitable operator becomes available, capture a bounded real chained transcript before proposing any production policy review.

## Commit

One malformed incremental build command, caused by a PowerShell path-escaping error, invoked `mingw32-make` with an empty build directory and wrote into the pre-existing external `D:\obj` tree. It replaced 180 `.o`/`.d` files there with files timestamped during this assessment; the command then failed while trying to link into `D:\bin`. A matching original backup was not found. Those external files were left in place and were not cleaned or restored. The two correctly isolated builds listed above completed in their designated `out/navhttps29-20261213/` directories.

The final HEAD is the local commit containing this report; its object ID is included in the task completion record. No push was performed. Pre-existing libsodium modifications and untracked recovery/qualification artifacts remain outside the commit.

## 2026-12-18 requalification

The repository had advanced from `4932945e` to `8deeb3e2` with the NAVHTTPS29 implementation above. The branch remained `NAVIGATOR_GENERAL_IMPROVEMENTS`. The local tracking ref matched HEAD. Live `git ls-remote` failed with SSH public-key authentication, so the remote tip remains unknown. All 23 pre-existing libsodium modifications and untracked recovery artifacts were preserved. No push occurred.

The coordinator now rejects each response whose delay-inclusive estimated uncertainty exceeds the configured limit before continuing the chain. The hosted implementation and offline transcript validator enforce the same limit. Signed wide-radius fixtures exercise both paths. The scoped CRL regression now verifies that authentic CRLs return GOOD with controlled authenticated time and UNAVAILABLE when the time authorization is absent. This uses the existing historical fixture time and does not establish present CRL freshness.

Two fresh bounded single-source UDP probes verified v1 signatures, nonce binding and Merkle proofs for SIDN Labs and Tanner Ryan. The complete packets and their hashes are retained in `out/navhttps29-recheck-20261218/host-single-source-packets.json` (SHA-256 `287E586889101124A1583CAB3541073A98577530B02BCA6BCE76A6A90DA323B4`). The source pages were retrieved again and their SHA-256 hashes added to the candidate manifest. The page captures and provenance record remain in the same output directory. The candidate remains incomplete and unapproved. Shared software and unverified upstream-clock and key-management independence remain limitations. No third qualifying operator was established in the bounded research above, so no public three-operator chain was attempted.

Fresh hosted results are 124/124 Roughtime and 102/102 NAVHTTPS Python tests, 238/238 strict Ed25519 cases in each of hosted and freestanding modes, 7/7 HTTPS contract cases, 40/40 NAVHTTPS19, 12/12 NAVHTTPS21, and 11/11 NAVHTTPS23. Clock assurance, secure randomness, DNS (13 protocol scenarios and 6 controlled fixture checks), UDP/socket bounds (6), and IPv4/TCP cleanup passed. The full hosted Navigator smoke was omitted because it includes a live public HTTPS request. The controlled suites above cover the relevant boundaries without that request.

Both isolated AMD64 builds passed and link the coordinator. PE import, bound import, import address table and delay import directories are zero. The kernel ELF undefined-symbol sets match the prior builds, with 19 ordinary and 20 qualification entries and no new entries. Images and logs are under `out/navhttps29-recheck-20261218/`.

| Image | SHA-256 |
| --- | --- |
| Ordinary PE | `452DA02AD7BDF1BFE3CE3B382C55860BB2E94DC45011248C71829214392D4A54` |
| Ordinary ELF | `163859B666D69FC1BA14FBBF166F80E31F0C9159BCB48EC90E71DD48426C7FA6` |
| Qualification PE | `FE10E5E1727D9059331315CFBAAC2CD0F1430EBDD019785577D21714468F7FE4` |
| Qualification ELF | `074B4F0EC02FA81C8AFA47A375498B8A2ADE11C632F1244773A483AED678E6DD` |

Final Roughtime and NAVHTTPS logs have SHA-256 `8A357386609B7AE01B1444B07E67F5C71A6D0B1424849982FB8155700C2E19B2` and `59F9CA77E1B44D2B4A8F57C679F81B186D4AE37F672E92B8DDBB4908C056EA4B`. The current candidate manifest SHA-256 is `118F1D20078316FFEAAC29D32FF55FD059F2199BE3AE3D85F3778BE1AA6F6C9A` for the recorded working-tree bytes.

QAC was occupied by another project’s QEMU session. It was left untouched. Guest A–F remain pending current-build acceptance. Production time, TLS leases, the public CRL time gate and public HTTPS remain disabled. Outcome B remains appropriate. The earlier external `D:\obj` overwrite described above remains an unresolved recovery limitation.
