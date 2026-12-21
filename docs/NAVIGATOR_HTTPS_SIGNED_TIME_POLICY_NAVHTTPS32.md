# NAVHTTPS32 — Operator custody and signed time policy

**C — NAVHTTPS32_TRUST_REVIEW_BLOCKED.** The offline policy contract is qualified.
The available evidence does not establish three independently controlled key
custodies and clock dependencies. The policy is not ready for owner signing.
Production time, TLS leases, CRL authorization and public HTTPS remain closed.

## Repository and preservation

The assessment started on `NAVIGATOR_GENERAL_IMPROVEMENTS` at
`bcd35d07bce7e5a3184c54b2b1fe7ffdd3cd41a1`. The local tracking ref was two
commits behind. Live SSH remote lookup failed with public-key authentication
denied. No push or credential changes were made. All 23 modified libsodium
files matched the NAVHTTPS31 recovery ZIP byte for byte. Recovery artifacts,
untracked outputs and unrelated changes were preserved. Other work changed
`gxos_tls_foundation.cpp` and `kernel/core/main.cpp` during this assessment.
Those changes, the pre-existing Makefile change and the NAVHTTPS32 guest files
were excluded from this commit.

## Independent operator review

Sources checked on 2026-12-21. The [NAVHTTPS31 live transcript](evidence/navhttps31-time-authorization/live-report.json)
records six verified responses, causal chaining, agreement, source page hashes
and resolved addresses. This is historical live evidence. It establishes key
possession during that measurement and does not establish custody or current time.

| Operator and published key | Findings and disposition |
| --- | --- |
| SIDN Labs, `v2CievhgKsxzlWPwIkYFUXeA51Akhkv5uhJCj1/kbiY=` | [TimeNL](https://nts.time.nl/) publishes the key and `rough.time.nl:5319`. [SIDN](https://time.nl/) identifies its research team and service. It discloses Tanner Ryan's implementation. Its NTP pool uses GPS/Galileo and UTC(VSL) references, with holdover on some servers. The Roughtime clock binding, hosting control, root-key custody, rotation and recovery remain unverified. Reject pending custody evidence. |
| Tanner Ryan, `iBVjxg/1j7y1+kQUTBYdTabxCppesU/07D4PMDJk2WA=` | [Service page](https://time.txryan.com/) publishes the key and `time.txryan.com:5319`, OVH hosting in Canada and stratum 2. [Personal project page](https://txryan.com/) and [implementation](https://github.com/tannerryan/roughtime) support attribution to the individual. Exact upstream servers, key custody, rotation and recovery are undisclosed. Shared software with SIDN creates correlated implementation risk. Reject pending custody evidence. |
| Aiden time services, `poRkUzXOW9E80le+7C4clWIE3doROUeW9PVNUU1f7aU=` | [Service page](https://timeservices.aiden.lgbt/) and [configuration](https://timeservices.aiden.lgbt/config.json) publish the key and `roughtime.aiden.lgbt:5319`. The service describes GPS synchronization. Separate domain and key are visible. Administrative ownership, hosting, software, root-key custody and rotation remain unverified. The Roughtime-to-GPS binding is unverified. Reject pending independent evidence. |

SIDN and Tanner have distinct public attributions. The Aiden administrative
identity remains a self-description. GPS is a possible common dependency
with the TimeNL pool. The exact shared upstreams are unknown. Tanner's stated
Cloudflare employment does not establish Cloudflare control of this service.
Distinct keys and endpoints alone cannot settle the custody review.

## Policy contract and authority

`tools/navhttps32_signed_policy.py` defines canonical ASCII JSON with sorted
keys, compact separators, unique fields and sorted operator identities. An
Ed25519 signature covers the domain separator `guideXOS time policy v1\0`
followed by the exact canonical bytes. The signed fields cover schema, profile,
version, validity interval, revocation, three operator IDs, keys and endpoints,
2-of-3 quorum, maximum age, uncertainty, delay and chain duration. Limits
cannot exceed the NAVHTTPS31 bounds. Duplicate identities, keys or endpoints,
unknown fields, noncanonical encodings and revoked keys fail verification.

The offline verifier requires independently supplied owner keys, revocation
state, a minimum version and a trusted time interval. It checks the complete
interval against validity and the version against the floor. The fixture
evaluator binds the roster to the trusted test resolver and rechecks the raw
six-response transcript and signed limits. It grants no production authority.
The production entry point always rejects. No owner key, owner signature,
protected version store or production time source was provisioned. Test keys
are generated only inside the test process. No kernel trust gate was changed.

The owner must approve the reviewed roster and validity/version values and
sign outside this implementation. Production integration also needs protected
rollback and revocation state, a noncircular bootstrap time/expiry strategy,
and a reviewed kernel verifier and lease/CRL handoff. The offline context is
not a durable trust store. No signed production policy is available.

## Qualification

Fresh results were Roughtime 125/125, strict Ed25519 238/238 hosted and 238/238
freestanding, HTTPS contract 7/7, NAVHTTPS19 40/40, NAVHTTPS21 12/12 and
NAVHTTPS23 11/11. The final policy suite passed 12/12, including tampering,
duplicate operators, key substitution, rollback, expiry, revocation, stale
responses, endpoint binding and fixture isolation. See the
[regression results](evidence/navhttps32-policy/regressions.json) and
[final policy log](evidence/navhttps32-policy/policy.log).

Both AMD64 profiles built successfully. The first build attempt encountered
the Git shell on PATH and then a missing link response directory. The retry
used the native Windows shell and precreated the output directories. The
[binary audit](evidence/navhttps32-policy/binary-check.json) records SHA-256
hashes and zero import, bound-import, IAT and delay-import directories.
The qualification build used NAVHTTPS30 flags, and both ELF hashes match
NAVHTTPS31. The offline verifier is host-only. These builds do not qualify
other concurrent guest changes.

No new guest was required for this host-only change. The [NAVHTTPS31 guest
report](NAVIGATOR_HTTPS_GUEST_CHAINED_TIME_NAVHTTPS31.md) covers controlled
chain success and exercised negatives, with C–F limitations recorded there.
NAVHTTPS30/31 guest evidence remains historical. The [read-only QAC check](evidence/navhttps32-policy/qac-readonly.json)
observed another running reservation and a waiting reservation. This assessment
requested no admission, started no guest and stopped no session. There is no
task-owned guest reservation to release.

## Remaining decisions

Obtain operator attestations or independent evidence for administrative control,
root-key custody and rotation, hosting and upstream clocks. Replace any source
whose required independence cannot be established. The owner must decide the
final roster, policy validity, version and release authority. Production
authorization stays disabled until the protected state, live evidence and
separate TLS and CRL gates are qualified. Public HTTPS retains its independent
acceptance gates.
