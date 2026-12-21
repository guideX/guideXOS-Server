# NAVHTTPS31 â€” Production time authorization assessment

**B â€” NAVHTTPS31_AUTHORIZATION_QUALIFIED_PARTIAL.** Three publicly documented
sources passed one six-response host measurement. Production time, TLS leases,
CRL authorization and public HTTPS remain disabled.

## Repository state

The assessment began on `NAVIGATOR_GENERAL_IMPROVEMENTS` at
`4b50411e9957c19a1ab07cb1936090426390ee59`, with the requested
`0a6ee9cecc50022b84d6ed8d2ece4cdd490c49ce` as an ancestor.
A concurrent local commit advanced HEAD to
`8e833f1e92e9b09a22c44f91624c590d737e41c7` during the assessment.
It records a separate controlled guest qualification and was preserved.
The scoped commit includes this report, host assessment tools and tests,
and selected evidence. The pre-existing libsodium changes remain uncommitted.

## Trust contract

The existing coordinator requires three distinct operator identities, keys and
endpoints, and six sequential responses in the same randomized order twice.
Each response is checked against its pinned Ed25519 key, nonce, Merkle proof,
protocol version and request. Each subsequent nonce binds the complete previous
response and fresh random bytes. Pairwise causal ordering is mandatory.
The agreement evaluator requires a 2-of-3 intersection, rejects ambiguous
quorums and bounds uncertainty to 30 seconds. Request delay is at most two
seconds, the chain at most 20 seconds, and evidence age at most 300 seconds.
Monotonic discontinuity, conflicting time and rollback invalidate retained
time or prevent its acceptance. Fixture leases are scoped to controlled trust
and their generation is checked on refresh.

Operator identities are policy assertions requiring independent review.
Distinct keys and endpoints establish cryptographic separation, and distinct
operators require evidence of separate administrative control. Hosting,
implementation, upstream clocks and key custody are additional correlation
risks. No runtime DNS discovery or valid signature can approve a policy.

## Public inventory

Sources checked on 2026-12-21. The [live transcript](evidence/navhttps31-time-authorization/live-report.json)
contains raw request and response packets, timings, key hashes, DNS results,
source page hashes and verified evidence.

| Operator | UDP endpoint | Provenance and dependencies |
| --- | --- | --- |
| SIDN Labs | rough.time.nl:5319 | [TimeNL](https://nts.time.nl/) publishes the key and RFC version. Uses Tanner Ryan's implementation. The page describes GPS/Galileo and UTC(VSL) clocks for its NTP pool; the Roughtime upstream binding is unverified. |
| Tanner Ryan | time.txryan.com:5319 | [Operator page](https://time.txryan.com/) publishes the key and endpoint. OVH hosting and stratum 2 are disclosed. The [ecosystem description](https://github.com/cloudflare/roughtime/blob/master/ecosystem.md) describes GNSS and national metrology upstreams. Exact custody and rotation remain unknown. |
| Aiden time services | roughtime.aiden.lgbt:5319 | [Service page](https://timeservices.aiden.lgbt/) loads its key from [first-party configuration](https://timeservices.aiden.lgbt/config.json). It describes GPS-synchronized time. Hosting, implementation, key custody and rotation remain unverified. |

Each source returned valid signed v1 responses in the live host chain.
The first-party published keys were bound to the resolved IPv4 endpoints
for this measurement. Separate administration is plausible from the operator
publications. Three fully reviewed independent operators are still unapproved.
SIDN and Tanner share software. No independent custody audit, key retirement
process or complete upstream dependency assessment was obtained.

[Cloudflare](https://developers.cloudflare.com/time-services/roughtime/usage/)
publishes a key and port 2003, without established final-v1 interoperability
in the prior bounded probes. [roughtime.se](https://roughtime.se/) advertises
draft 19. Neither counts. The [RFC](https://www.rfc-editor.org/rfc/rfc10049.html)
defines the protocol and reporting rules.

## Authorization boundaries

The host reference revalidates raw transcripts, rejects duplicate identities,
unknown keys, replay, invalid signatures, stale evidence and conflicting
intervals, and computes a bounded candidate interval. It always denies
production authorization, TLS leases and CRL authorization. Its successful
signed fixtures establish candidate evaluation only. The existing kernel
fixture store and controlled TLS leases remain isolated. No production source,
certificate or hostname verification was changed.

| Gate | State |
| --- | --- |
| Live operators and responses | Three provisional operators, six verified responses, causal and agreement checks passed |
| Administrative and custody review | Incomplete |
| Signed policy approval and rollback-safe updates | Unavailable |
| Production time and TLS lease | Closed |
| CRL time authority and freshness | Closed. Current approved CRL coverage remains required |
| Public HTTPS release | Closed |

Fresh online bootstrap prevents replay of old responses under a trusted image
and policy. No authenticated persistent version floor has been established
for binary or policy rollback. A release authority and rollback protection
remain necessary before production integration.

## Qualification

Fresh Roughtime 125/125, NAVHTTPS 106/106, Ed25519 238/238 hosted and
238/238 freestanding passed. Seven additional authorization-reference tests
passed. HTTPS contract 7/7, NAVHTTPS19 40/40, NAVHTTPS21 12/12 and NAVHTTPS23
11/11 passed. Clock, random, DNS, UDP and TCP checks passed.
[Regression results](evidence/navhttps31-time-authorization/regressions.json)
record all exit codes. A new fixture lease test verifies expiration and
revocation on refresh.

Both AMD64 profiles built with zero PE import, bound-import, IAT and delay-import
directories. [Build identities](evidence/navhttps31-time-authorization/binary-check.json)
contain exact hashes. Kernel dependency hashes match the NAVHTTPS30 live
package inputs. The rebuilt artifacts differ from that package, so its guest
results are historical. No kernel behavior changed in this assessment.
No guest was launched. The read-only QAC check found another managed
reservation, which was left untouched. No task-owned reservation required
cleanup. The separate controlled guest evidence remains in the
[prior guest report](NAVIGATOR_HTTPS_GUEST_CHAINED_TIME_NAVHTTPS31.md).

All 23 pre-existing libsodium modifications matched the independent recovery
ZIP. [Preservation evidence](evidence/navhttps31-time-authorization/preservation.json)
records the prior path inventory. One temporary compiler file from another
run disappeared during the assessment. All other inventoried paths remained.
Remote authentication failed with SSH public-key denial. No push was made.
