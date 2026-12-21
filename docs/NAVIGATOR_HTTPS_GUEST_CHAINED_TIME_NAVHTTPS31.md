# NAVHTTPS31 — Guest qualification

**Outcome B — original candidate passed controlled chained-time checks.
Full A–F qualification remains incomplete.** Production time, TLS leases,
CRL authorization and public HTTPS remain disabled.

## Candidate and repository

The starting checkout was `NAVIGATOR_GENERAL_IMPROVEMENTS` at
`d340690074f45d58af86f446b65a7cd94ee052d1`, with 23 modified libsodium files
and 28,932 untracked files. Existing changes and recovery evidence were retained.
I219-LM phase tracking was unchanged. No external build tree was cleaned,
repaired or used for output. The NAVHTTPS29 incident remains documented in the
[NAVHTTPS30 report](NAVIGATOR_HTTPS_GUEST_CHAINED_TIME_NAVHTTPS30.md).

The original package was verified without rebuilding. The source record was
checked against current files and the exact recorded bytes of two changed
files from `ac70d7ec5508eda42356c1856a56a21a0ba327f1`. A separate intervening
NAVHTTPS30 live report used a different kernel and is not counted here.

| Artifact | SHA-256 |
| --- | --- |
| Package manifest | `4e620431181f34d4b0c0db8a91f1922e611ee5844ac3d34afd1166398bf7f8e9` |
| Qualification kernel ELF | `63bfbca3a4957f652d8e61efb77362f319e58935a489edcb08516ee7beaf6168` |
| x64 UEFI loader | `82802425dcf56e4c3a1322247e75023302b800549544c1d9bdbf9f94d8f70afd` |
| RAM disk | `86e8236abcc3f14f085411ff054d13f7c65de27d91569d06d2b51e8f0e0f98dd` |
| Source input record | `e78acd8aa7d94b3447ebe15f329272d5723048f409035791289ab60d0c2d73a1` |

The loader is an AMD64 PE32+ EFI application matching the separate loader
build. Package verification checked the ELF, build hashes, controlled FAT32
contents and unapproved source policy.

## Guest results

| Scenario | Result | Observed coverage |
| --- | --- | --- |
| A | PASS | Six signed responses from three simulated operators, repeated randomized order, nonce chaining and independent transcript verification. |
| B | PASS for exercised cases | Wrong nonce, bad signature, unknown key, missing response, wrong order, replay, causal inconsistency, excessive uncertainty, expired and invalid delegation, duplicate operator and stale evidence rejected. A separate insufficient-agreement case was not observed in the guest. |
| C | BLOCKED for full coverage | Production policy and time remained unapproved and production TLS lease was denied. The guest reported no clock change. Independent guest clock comparison, reboot invalidation and direct CRL gate observation were not performed. |
| D | NOT_RUN | Scoped CRL issuer, signature, scope and coverage matrix, including GOOD, REVOKED and unavailable or invalid evidence, requires a bounded guest scenario. Historical hosted checks remain available. |
| E | BLOCKED | The separate NAVHTTPS24 G5 build compiled but failed at linking with Windows error 87 because its command exceeded the command-line limit. A shorter-path retry stopped at QAC preflight. The controlled NAVHTTPS17 HTTPS scenario was not run. |
| F | NOT_RUN | Restricted-root callback rejection with unavailable SCT enforcement requires a guest scenario. NAVHTTPS21 hosted checks remain available. |

The controlled chain used operators 402, 401, 403, 402, 401, 403. The reference
verifier checked packet hashes, signatures, nonce derivation and repeated order.
The capture comparison matched all 55 fixture datagrams. No setup failure is
counted as a pass.

## Evidence and QAC cleanup

The [raw evidence archive](evidence/navhttps31-guest/raw-evidence.zip) includes
serial, fixture, packet, command, verification and QAC logs with per-file
hashes. Archive SHA-256
`2502e2b236e07f5d45668e03246294f15a8430f68fb48df48dbceca7f5f9ae5e`.

| Evidence | SHA-256 |
| --- | --- |
| Serial | `396b1e46c58304e62aa5bce6b8297a197effe7cbaa33ff93df93cd1eeaa25563` |
| Fixture | `be09da1b58e5fafd5379a86e17d5a9348c946dd395da1501b524365323c14c7` |
| Network capture | `b8f589536873ad7769446d90638c00d5036ac94b37b035ecb114c8b1f42b7a91` |

QAC granted reservation `90c3388d8f654be4a45539c65f3226be` to this run.
QEMU PID 18164 exited 0, the reservation released, and cleanup reported zero
reservations and zero QEMU processes. The fixture exited 0. Earlier attempts
were blocked by other verified reservations and were left untouched.

The successful run is also retained under
`out/navhttps31-guest-qualification/920b83fdbfe14756bc0cec5aeda32179/`.
The G5 build failure is retained under
`out/navhttps31-guest-qualification/smoke-c03b53652d714ac792782360bbd34219/`.
The subsequent preflight recorded reservation
`87dfbd0adce345a49b694fd5ab8088c8`, verified owner PID 21548 and QEMU PID 9892
in `out/navhttps31-guest-qualification/smoke-c65275a891a04b90bd50095fc685b1b1/`.
That session was left untouched.

## Build, hosted and security state

The original NAVHTTPS30 ordinary and qualification builds passed. Its recorded
hosted results include Roughtime 124/124, NAVHTTPS 106/106, strict Ed25519
238/238 in both modes, HTTPS contract 7/7, NAVHTTPS19 40/40, NAVHTTPS21 12/12,
NAVHTTPS23 11/11 and 286 loopback-only Navigator checks. No production source
was changed for this attempt. No fresh hosted regression run was performed.
The G5 build attempt used an isolated task-local directory and failed before
guest launch. A prior setup attempt failed loading the Windows PowerShell
hash module. Both logs are retained.

The source policy remains unapproved and requires three independent operators.
Simulated operators confer no production authenticated time. The existing
production CRL time gate remains closed and certificate verification and public
HTTPS policy are unchanged. No production TLS lease or CRL authorization was
issued in the controlled run. Guest clock behavior was reported by diagnostics
and was not independently measured.

## Remaining work

Obtain exclusive QAC admission for the separate controlled E scenarios and
complete the missing C, D and F guest observations. Add bounded qualification
coverage where no existing guest scenario covers the required check. Preserve
production gates and record exact hashes for any new build.
