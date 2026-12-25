# NAVHTTPS34 — Production time authority and rollback assessment

**Outcome B — production assurance advanced.** Three technically eligible RFC
10049 v1 sources completed a fresh six-response host measurement and the raw
responses passed the current freestanding C++ verifier. The disabled policy
candidate and custody assessment are ready for owner review. Administrative
custody is not independently established, policy signing is not provisioned,
and the platform has no persistent anti-rollback root. Production time, CRL
authorization, TLS leases, and public HTTPS remain closed.

## Repository and preservation

The checkout was `D:/dev/guideXOSServer_NAVIGATOR_GENERAL`, branch
`NAVIGATOR_GENERAL_IMPROVEMENTS`, starting at
`b004a893670474495a6b6add2950a4f18ca5452c`. The branch tracked
`origin/NAVIGATOR_GENERAL_IMPROVEMENTS`; its local tracking ref matched the
starting commit. No remote query was made, so current remote state is unknown.

The starting worktree had the same 23 modified libsodium files and pre-existing
untracked recovery, evidence, output, and temporary artifacts described by
NAVHTTPS33. They were left untouched. I219-LM tracking was not changed. No
reset, clean, stash, merge, rebase, branch switch, or push was performed. No
output was written to `D:/obj` or `D:/bin`.

During this phase, concurrent NAVHTTPS33 work appeared in
`tests/test_navhttps33_runner.py`, `tools/navhttps33_run.py`, and
`out/n33-a2a03890/` plus `out/n33-655493f8/`. These paths were absent from the
initial status and were left outside this task's commit.

The separate `D:/dev/guideXOSServer_NAVIGATOR_JAVASCRIPT` checkout was inspected
read-only at `1ff0e591be2ab124504e6cb5e5f1d0270477e2ab` on
`NAVIGATOR_JAVASCRIPT_SUPPORT`. Its current `docs`, `assets`, and `evidence`
trees contained no matching NAVHTTPS31 Roughtime report or source-policy
manifest. The three-source six-response record is present in this branch's own
committed NAVHTTPS31 evidence, so the branch's raw bytes could be rechecked
without merging or editing the JavaScript workstream. Its checkout was not
modified.

## Accepted NAVHTTPS33 baseline

NAVHTTPS33 remains accepted as recorded in
[NAVIGATOR_HTTPS_CLOCK_AND_GATE_COMPLETION_NAVHTTPS33.md](NAVIGATOR_HTTPS_CLOCK_AND_GATE_COMPLETION_NAVHTTPS33.md):

- Outstanding guest B, C, and D assertions passed; A, E, and F were retained
  or requalified as the report states.
- Guest RTC, wall, and PIT progression met the existing bounded comparison.
- A historical Windows service clock adjustment was recorded; no project clock
  write was identified. Absolute clock immutability was not established.
- Ordinary and qualification AMD64 builds passed with zero unexpected PE
  imports. The report records 173 hosted regression tests.
- Both QAC reservations were released, QEMU exited 0, and no reservation
  remained. Public HTTPS, production time authorization, and production CRL
  authorization stayed disabled.

NAVHTTPS34 did not repeat the guest qualification. No kernel or dependency
source was changed, so the accepted NAVHTTPS33 AMD64 build identities remain
the applicable build evidence. This phase's C++ verifier check used the
existing freestanding Roughtime verifier in a temporary hosted harness.

## Source evidence reconciliation

The General branch's [NAVHTTPS31 report](NAVIGATOR_HTTPS_TIME_AUTHORIZATION_NAVHTTPS31.md)
records SIDN Labs TimeNL, Tanner Ryan, and Aiden time services, with six live
RFC 10049 v1 responses. Its embedded raw packets were revalidated with this
branch's current Python transcript validator; all six signatures, request
nonces, server keys, Merkle proofs, chained nonces, order, and causal checks
passed. That NAVHTTPS31 result is historical, so NAVHTTPS34 also made one fresh
bounded host measurement.

The fresh capture is
[host-measurement.json](evidence/navhttps34-live/host-measurement.json),
SHA-256 `022ca5a1203033f22b2749f0c02980d15a0f9d5b60c7cdcd52c49a4d02205c1e`.
It contains all six exact request and response packets, packet hashes, nonces,
random inputs, observed numeric IPv4 endpoints, monotonic send/receive values,
and verifier results. The randomized order was
`tanner-ryan → aiden-time-services → sidn-labs → tanner-ryan → aiden-time-services → sidn-labs`.
The run completed in 672 ms. All six delay-inclusive intervals had a common
intersection and passed pairwise causal consistency. The Python offline
transcript check returned `success`. A focused test then sent each of the six
captured responses through Navigator General's freestanding C++ Roughtime v1
verifier; all six passed and reported `production_policy_accepted=0`.

The Python measurement and offline transcript checks are two paths in the
same hosted module, not separately authored implementations. The added
freestanding C++ check supplies a second verifier implementation for the raw
server responses. It does not claim that the C++ kernel coordinator ran this
public measurement or that source custody was independently audited.

The first-party source pages currently publish the two known keys and
endpoints. [TimeNL](https://nts.time.nl/) identifies its Roughtime service as
experimental and names the Tanner Ryan implementation. [Tanner Ryan's service
page](https://time.txryan.com/) publishes its key, RFC v1 endpoint, OVH/AS16276
hosting, and stratum-2 status. Aiden's first-party
[JSON configuration](https://timeservices.aiden.lgbt/config.json) publishes
the key bound to `roughtime.aiden.lgbt:5319`; its human-readable
[service page](https://timeservices.aiden.lgbt/) still says the public key is
not published. That mismatch is recorded as an owner follow-up. RFC 10049 is
an Experimental protocol and leaves the server-list policy and ecosystem to
implementations ([RFC 10049](https://www.rfc-editor.org/rfc/rfc10049.html)).

The current capture re-fetched the source documents over HTTPS on 2026-12-24.
The raw-document SHA-256 values, in the same order as the source table, are
`6507ff23fb8895e8f7ecaf7be1bb1e169e8acc24b1fe2e89`,
`c5f83fd940bd5962ba284a064a52d3d7c4d5d3298dca55b40565b82890580cd4`, and
`4fb01caad745c4af9d6403c1acdd1f064f4571450192f38eda326b969a18a286`.
The report records the exact key bytes, SHA-256 fingerprints, Roughtime key
identities, and observed endpoints.

## Candidate operators and custody

The policy candidate is
[roughtime-source-policy-candidate-navhttps34-v2.json](../assets/time/roughtime-source-policy-candidate-navhttps34-v2.json).
It identifies three protocol/key/interoperability-eligible source groups.
Eligibility is technical only; no operator is production-approved.

| Candidate operator | Long-term key SHA-256 | Operator and infrastructure evidence | Remaining custody and correlation gaps |
| --- | --- | --- | --- |
| SIDN Labs TimeNL (`rough.time.nl:5319`, observed `94.198.159.11`) | `e788678817a0511672406516e5db81be9c8d853de4c9609fa0c1aefda8988a15` | First-party page attributes the service to SIDN Labs. It says the Roughtime service uses Tanner Ryan's implementation v1.28.0. The public NTP pool has GPS/Galileo and UTC(VSL) references. | Roughtime hosting account, administrators, root-key device/access, key rotation/recovery, and exact daemon clock path are unknown. Pool clock references do not prove the Roughtime host's clock input. Shared software with Tanner is a correlated implementation risk. |
| Tanner Ryan (`time.txryan.com:5319`, observed `149.56.214.17`) | `c89ea429c940fa4ed8fa67707985197687ef645d16ffbaa1843c19358a39aef0` | The first-party page attributes the service to Tanner Ryan, discloses OVH/AS16276 in Canada, and calls it stratum 2. | Exact upstream sources, key custody, administrator access, and key rotation/recovery are unknown. Shared Roughtime implementation with TimeNL is verified. OVH hosting alone does not prove dependence on SIDN infrastructure. |
| Aiden time services (`roughtime.aiden.lgbt:5319`, observed `207.6.167.17`) | `021d30401f0525526dc7446fafaa97dfc4266bd0d10651070c0d9eb12b99821a` | The first-party config binds the v1 key and hostname. The service page claims GPS synchronization. | Legal/operator identity, hosting, network, administrator access, key custody, rotation/recovery, and Roughtime clock path are unknown. The service page's “not published yet” key text conflicts with its config. Its server implementation is unknown; a Roughenough client example is not server-implementation evidence. |

There are three distinct public attributions, keys, endpoints, and candidate
group labels. There is no independently verified administrative-control
attestation for any source. A separate organization and an individual operator
are plausible separate administrators for SIDN and Tanner, but public pages
alone do not establish their access boundaries. Aiden's administrator is
unverified. No shared hosting provider has been established; two providers
are unknown. Software diversity is unproved for Aiden and explicitly absent
between TimeNL and Tanner. Potential GPS/common upstream correlation is not
resolved by these signatures.

The exact questions for owner review are:

1. What legal or organizational entity controls each service and its production
   administration? Are the three organizations and administrators independent?
2. Who can use each Roughtime root signing key? Is it held in an HSM or other
   protected device, and what access, backup, recovery, and audit controls apply?
3. What are the documented key rotation, overlap, retirement, emergency
   revocation, and public-notice procedures? Can operators attest that the
   current published key remains valid?
4. Which hosting provider, account, network, and administrators control each
   endpoint? Are there common cloud accounts, operators, or upstream networks?
5. Which precise clock sources feed each Roughtime daemon? Are GNSS receivers,
   NTP/NTS upstreams, and holdover sources shared across operators?
6. Which server software and version does Aiden run, where is its source and
   build provenance, and who controls deployment? Is the JSON config the
   authoritative current key publication despite the service-page text?
7. Who controls each key publication page/config and how are changes announced
   through an independently authenticated channel?

No communication was sent to any operator.

## Disabled source-policy candidate

Candidate version 2 is deterministic and explicitly `disabled-unapproved`.
The policy signature is absent, the policy verification key is not provisioned,
and production trust is false. It records stable operator IDs and groups, exact
Ed25519 keys and key identities, exact candidate UDP endpoints and observed
IPv4 addresses, first-party provenance hashes, and unknown key lifecycle
facts. The old NAVHTTPS29 two-source policy remains untouched as historical
evidence.

The proposed quorum is 3-of-3 operator groups, with each group returning
twice. The measurement rule is six responses in one randomized order,
repeated as `A → B → C → A → B → C`; a fresh 32-byte initial nonce; each later
nonce derived from the complete previous response packet plus a fresh distinct
32-byte random input; at most two seconds per request; at most 20 seconds for
the full measurement; no retries; at most 30 seconds uncertainty; and a
300-second evidence lifetime. All six signatures, delegations, nonces, Merkle
proofs, endpoints, and intervals must validate. Pairwise causal consistency
and a common intersection of all six delay-inclusive intervals are required.
The fresh run met these limits. A valid signature or completed measurement
never approves an operator or authorizes a lease.

## Cross-boot threat model

| Threat | Existing coverage | Gap or limitation |
| --- | --- | --- |
| A. Replay of captured signed responses | The request nonce is included in the signed response and Merkle inclusion proof. Follow-up nonces bind the entire prior response and fresh random bytes. A stale packet for a new unpredictable nonce fails. | This depends on fresh secure entropy and a trusted key policy. A VM snapshot can restore random state; no durable nonce-reuse history exists. |
| B. Restore an older writable data-volume image | No persistent time estimate or lease is loaded as trusted state. | No authenticated persistent version floor exists. Restored old policy/data can roll back source retirement or state. |
| C. Roll back source-policy configuration | Current runtime accepts only a pinned fixture profile; policy changes invalidate volatile state in the current boot. NAVHTTPS32 has a host-only signed-policy reference. | No production policy signature verifier or cross-boot minimum version is provisioned. A correctly signed older policy is still authentic. |
| D. Roll back the operating-system image | Public HTTPS is disabled in the accepted current image. | Secure Boot and measured boot are not implemented. An older image can ignore newer policy/revocation rules; no current image floor is enforced. |
| E. Restore retired or compromised source keys | A measurement verifies only the configured long-term key and rejects an unknown key. | An older restored policy can reintroduce a retired key. There is no durable authenticated key-revocation floor. |
| F. Reuse a previous-boot TLS time lease | Ordinary reboot starts with the zero-initialized volatile store at `NoEvidence`; the NAVHTTPS33 QMP reset scenario observed a fixture lease before reset and none after boot. | This is fixture evidence for an ordinary reset, not production lease evidence. A VM snapshot that restores guest RAM can restore an old lease and its volatile generation. No protected boot epoch exists. |
| G. Repeat cryptographic random state after snapshot restore | The current chained measurement rejects repeated random input or nonce values within one measurement. Secure entropy fails closed when no source is available. | There is no cross-boot or snapshot anti-repeat state. A restored VM/virtual RNG may repeat state; this environment has no tested guarantee that the next output is independent of a snapshot. |

The source policy, full Roughtime interval, time estimate, and lease are not
saved as durable trusted state. Current monotonic rollback checks protect the
live volatile estimate while that process state exists; they cannot distinguish
a new boot from a restored VM snapshot.

## Fresh online bootstrap and available platform facilities

The defensible minimum protocol design is to begin every accepted cold boot
with no production TLS authority and require a new approved six-response
measurement before any production-scoped lease. It must initialize secure
entropy first and fail closed if unavailable; generate fresh unpredictable
nonces; verify every request/response binding and pinned delegation; enforce
the 2-second request and 20-second total limits; derive the whole signed time
uncertainty interval; and keep elapsed age on a monotonic counter. It must
discard evidence on reboot, reject old responses and old policy versions, and
issue no lease until policy and revocation authorization both pass.

Navigator's existing `secure_random::fill()` prefers RDSEED, then RDRAND,
then the supported transitional virtio-rng device; it fails closed when no
provider works ([secure entropy design](NAVIGATOR_SECURE_ENTROPY.md)). That
supports fresh per-request randomness when the selected provider is sound. It
does not prove physical entropy in QEMU, establish snapshot-safe RNG state, or
provide an anti-rollback counter. A fresh online measurement protects against
replaying recorded packets only while its nonce is fresh and the policy key is
trusted. It does not by itself prevent VM snapshot rollback.

The platform inventory reports no UEFI runtime variable service, Secure Boot,
or TPM support ([hardware support report](../kernel/docs/HARDWARE_SUPPORT_REPORT.md)).
No TPM counter, authenticated UEFI variable, or protected policy-version
service is available in the current implementation. Immutable media is an
operational deployment property, not a mechanism enforced by this kernel.

An initial restricted HTTPS pilot could be considered only under a narrow,
owner-approved threat model: an externally verified, immutable boot image;
operator-controlled policy-version checking at each image installation; no
untrusted snapshot restore or writable policy rollback; secure entropy proven
on the target platform; fresh online bootstrap on every ordinary boot; and
current scoped CRL checks before TLS. Under that model, signatures provide
authenticity and the operator-run image floor supplies freshness. Neither is
implemented or qualified here, so this branch cannot currently issue the
pilot's production lease.

If adversarial OS-image, policy, data-volume, or VM-snapshot rollback is in
scope, the smallest defensible target is a hardware-backed boot trust chain
with Secure/Measured Boot and a TPM 2.0 non-rollback NV version/boot counter
outside the VM snapshot boundary. The counter must bind the accepted image and
time-policy versions, and TPM-backed entropy or an independently fresh external
challenge must prevent restored random state from repeating. A trusted
external authenticated version service with a nonce-bound, replay-resistant
device protocol is an alternative, but no such service or device identity is
implemented here. A signature by itself, or a checksum/signed file stored on
the same rollbackable volume, does not satisfy this requirement.

## Owner policy-signing contract

The guideXOS Server release-signing material in the separate `guideXOSServer`
checkout proposes OpenSSH SSHSIG over exact canonical manifest bytes, a
purpose namespace, and offline verification. Its tests use synthetic keys;
the proposal has no production signing key or approved trust route. NAVHTTPS32
also has a host-only canonical Ed25519 policy reference with 12 passing tests.
Neither automatically authorizes a time policy.

For a time policy, the owner must decide the signer and trusted-key route.
Reusing SSHSIG is technically reasonable for a detached signature over exact
canonical UTF-8 policy bytes, with a dedicated namespace such as
`guidexos-navigator-time-policy-v1` and principal `guideXOS-time-policy`.
The release-manifest namespace must not be reused implicitly. A policy signer
should be separately authorized or explicitly delegated; its public key must
be provisioned through an independently verified boot/release root. The
current kernel has no SSHSIG parser or production policy verifier, so
verification would need a reviewed bootloader/kernel implementation or a
trusted installation process rooted in a verified image.

The signature must cover the exact canonical policy bytes: product/channel and
policy format; monotonic policy version and identity; validity bounds; minimum
accepted image/build version; all source identities, groups, keys, endpoints,
provenance references, and lifecycle/revocation state; quorum and all timing,
uncertainty, retry, and evidence-age limits; and explicit production approval.
Reject duplicate fields, unknown formats, noncanonical encodings, wrong
product/scope, unknown keys, malformed signatures, and source/endpoint/key
mismatches before use. A trusted minimum-version floor must be checked before
the policy is accepted; policy validity time can be checked against fresh
authenticated time after bootstrap to avoid circular reliance on the RTC.

Key replacement requires a new policy version signed by an authorized current
root and an independently provisioned successor path; a compromised-key
recovery must not rely solely on the compromised key. Source removal writes a
new signed version with the old key marked retired/revoked. Emergency disable
must use an owner-controlled emergency authority or protected revocation
channel that can deny a source before replacement; failure to authenticate,
verify, meet the version floor, or read revocation state means no production
time and no TLS lease. A correctly signed old manifest is not necessarily the
latest authorized one. Without protected rollback state, SSHSIG does not
prevent rollback.

No key was generated, no manifest was signed, and no source was owner-approved.

## TLS, CRL, and production gate boundaries

Current code is deliberately narrower than the candidate. The diagnostic
chained coordinator always leaves production approval, production time, and
production TLS lease flags false. `TimeEstimateStore` only accepts the pinned
NAVHTTPS15 fixture configuration and returns `FixtureOnly`; its TLS lease
methods check that fixture policy and scope. The `ProductionApproved` enum is
not a reachable authorization path. A host-signed policy reference is not
loaded by the kernel.

The certificate time helper requires the **complete** uncertainty interval to
fit inside the certificate's `notBefore`/`notAfter` range. NAVHTTPS33's direct
production revocation verdict check observed the gate closed. Existing CRL
qualification uses historical synthetic GOOD, REVOKED, bad-signature, wrong
issuer, stale/future, missing, duplicate, scope, and coverage inputs. The
current CRL evidence is not a live production authorization. Therefore:

- An unapproved source policy, diagnostic measurement, fixture source, stale
  evidence, excessive uncertainty, or previous ordinary-boot lease cannot
  create production authenticated time through the current API.
- The policy candidate and host transcript do not grant a production lease.
- Valid time cannot substitute for missing, invalid, stale, out-of-scope, or
  revoked CRL evidence. The public production path stays closed, so no live
  CRL-based production verdict was issued.
- A same-boot fixture-policy identity change invalidates volatile time; no
  cross-boot policy rollback detector exists.
- Snapshot restoration can restore volatile lease state and is unsupported.
- No system-clock write was introduced. The earlier host event prevents an
  absolute host clock immutability claim; the reviewed Roughtime/time-estimate
  paths read the clock and use monotonic elapsed time.

## Focused qualification

| Qualification | Result |
| --- | --- |
| Roughtime hosted and freestanding suite, including all six NAVHTTPS34 live responses through the C++ verifier | PASS, 126/126 |
| NAVHTTPS34 candidate schema, source fingerprints, evidence hashes, and transcript revalidation | PASS, 5/5 |
| NAVHTTPS32 signed-policy reference negatives and fixture contract | PASS, 12/12; reference remains host-only and production-disabled |
| NAVHTTPS32 qualification-runner result checks | PASS, 3/3 |
| NAVHTTPS25 synthetic CRL/revocation regression | PASS, 20/20 |
| Current production policy signature, protected version floor, VM snapshot detection, or policy rollback resistance | NOT_IMPLEMENTED; not reported as passing |
| New ordinary/qualification full AMD64 builds | NOT_RUN; no kernel/dependency source changed. NAVHTTPS33's accepted builds remain the unchanged-source evidence. |
| New guest/QAC qualification | NOT_RUN; no guest behavior changed. NAVHTTPS33 recorded QEMU exit 0 and zero reservations after release. |
| Public-origin HTTPS request | NOT_RUN and not authorized |

The tests cover distinct identity/key/endpoint candidate values, malformed and
unknown keys, replay and nonce-chain rejection, repeated randomness within a
measurement, stale/freshness and uncertainty limits, fixture isolation,
unapproved production policy, policy signature/tampering/rollback behavior in
the host-only reference, and synthetic CRL failure cases. The candidate test
checks distinct declared operator groups; it cannot prove that the people or
administrative systems behind those group labels are independent. VM snapshot
rollback, secure boot, and a hardware version floor remain unsupported
scenarios, not passing tests. The NAVHTTPS33 clock-write review also does not
prove absolute host-clock immutability.

## Owner decision dossier

| Decision | Evidence and current recommendation |
| --- | --- |
| Proposed operators | SIDN Labs TimeNL, Tanner Ryan, and Aiden time services are technically eligible. Exact keys, key IDs, candidate endpoints, and provenance hashes are in policy v2. |
| Exact signing-key fingerprints | TimeNL `SHA256:e788678817a0511672406516e5db81be9c8d853de4c9609fa0c1aefda8988a15`; Tanner `SHA256:c89ea429c940fa4ed8fa67707985197687ef645d16ffbaa1843c19358a39aef0`; Aiden `SHA256:021d30401f0525526dc7446fafaa97dfc4266bd0d10651070c0d9eb12b99821a`. Current first-party page hashes are in the candidate. |
| Custody evidence | Three public attributions and three distinct keys/endpoints. Independent administrative/key custody is not verified; hosting and exact Roughtime upstreams remain unknown for some sources. SIDN and Tanner share implementation. Aiden key publication has a first-party page/config mismatch. |
| Quorum and measurement | Six responses in repeated randomized order, no retry, 2-second per-request bound, 20-second total bound, 30-second maximum uncertainty, 300-second evidence life, pairwise causal consistency, and one common interval across all six. Policy remains disabled. |
| Fresh bootstrap | Start without production time on ordinary boot; require fresh secure entropy and a full new chain before production lease. This design is proposed; no production policy-to-lease path exists. |
| Rollback model | Ordinary reset clears volatile fixture time. Persistent image/policy floors and snapshot detection are absent. A pilot must exclude hostile snapshots and enforce immutable, owner-checked image deployment externally, or add Secure/Measured Boot plus a protected TPM/external floor. |
| Policy signer | Owner must choose the policy authority, trusted key provisioning, SSHSIG versus a reviewed native Ed25519 envelope, separate namespace/principal, rotation, emergency authority, and protected version floor. |
| Remaining HTTPS prerequisites | Confirm custody and Aiden key authority; approve and sign exact source policy; provision/verify policy key; implement rollback floor and production lease gate; integrate and qualify current scoped CRL evidence against the complete time interval; then perform restricted live diagnostic qualification. |

No owner decision was inferred from successful signatures or from NAVHTTPS32's
host-only test key.

## Recommended NAVHTTPS35 scope

Keep the production gate closed. Obtain owner decisions on operator-contact
authorization, policy signer and key distribution, and whether VM snapshots
are in scope. If the owner accepts a no-snapshot restricted pilot, specify the
immutable-image and manual policy-version floor as an external operational
control and qualify that exact boot/update process. If snapshots or hostile
image rollback remain in scope, establish a Secure/Measured Boot and protected
TPM or external anti-rollback service before integrating production time.
After those decisions, implement the signed-policy verifier and version-floor
check, bind the approved three-source candidate to a production-scoped lease,
and qualify failure of missing/stale/revoked CRL evidence without enabling
general public browsing. Keep I219-LM phase tracking unchanged.

## Commit

Task-owned changes are limited to this report, the disabled NAVHTTPS34 policy
candidate, the live host transcript, and the focused hosted tests. All
pre-existing libsodium changes and unrelated artifacts remain outside the
commit. No push or merge was performed.

## NAVHTTPS34 closeout revalidation — 2026-12-25

**Outcome B — NAVHTTPS34_TRUST_STATE_PARTIAL.** NAVHTTPS34 was already present
in repository history and its disabled candidate, live transcript, tests, and
custody/rollback assessment were preserved. The actual starting HEAD was
`30531af1bc8d416eb8c02a91a8ab909a187cbbde` on
`NAVIGATOR_GENERAL_IMPROVEMENTS`. NAVHTTPS34 commit
`89cbafd7aa4e1ac1a9f3f9bec7057c7ff0d70f35` is its direct parent; that commit
is a child of `b004a893670474495a6b6add2950a4f18ca5452c`. The requested
NAVHTTPS33 checkpoint is the current child of the NAVHTTPS34 work, not a
replacement for it.

No production policy signer, signature, or trust approval was provisioned.
The policy candidate remains version 2 and `disabled-unapproved`. The
NAVHTTPS32 policy verifier is host-only; it uses a version floor and
revocation context supplied by a caller, and its production entry point
always rejects because no owner trust or protected state is provisioned.
The platform has no authenticated cross-boot policy/revocation floor, boot
epoch, Secure/Measured Boot path, or VM snapshot detector. An ordinary file
update, even if atomic and versioned, would not prevent restoration of an
older volume or snapshot. No production persistence path was added without a
protected root capable of enforcing that floor.

The current implementation continues to fail closed at its available gates:

- Roughtime response verification and agreement tokens do not accept a
  production policy. The diagnostic candidate transcript sets neither
  production authorization nor TLS lease issuance.
- The kernel time store accepts only the pinned NAVHTTPS15 fixture
  configuration. Accepted evidence is `FixtureOnly`; the lease classifier
  requires that scope, fixture policy identity, freshness, a valid interval,
  and usable monotonic state. No production lease branch is reachable.
- Expiry, same-boot policy changes, generation changes, and monotonic rollback
  invalidate or reject fixture leases. Ordinary boot starts with no retained
  lease. A snapshot that restores RAM can restore volatile lease state; this
  remains unsupported and unprotected.
- The public CRL time-authority function remains closed, and production
  revocation final checks reject absent coverage, revoked certificates, and
  invalid CRL evidence. Public HTTPS remains disabled.
- NAVHTTPS33's host/guest clock evidence is inherited only for its same QEMU
  configuration and measured intervals. It does not establish that host
  clocks cannot change.

Fresh offline suites passed: Roughtime 126/126 across the portable, v1,
measurement, and production-policy suites; NAVHTTPS34 candidate/transcript
5/5; NAVHTTPS32 signed-policy reference 12/12; NAVHTTPS31 authorization 7/7;
NAVHTTPS32 runner 3/3; NAVHTTPS33 capture and runner 10/10; NAVHTTPS25
revocation 20/20; strict Ed25519 238 hosted and 238 freestanding cases.
Both fresh AMD64 profiles built successfully. The ordinary and qualification
ELF hashes match the accepted NAVHTTPS33 builds. All four PE import,
bound-import, IAT, and delay-import directories are zero. Commands, exits,
log hashes, and binary hashes are in
[`qualification.json`](evidence/navhttps34-review/qualification.json).

No new QAC guest was run because no guest behavior changed. The NAVHTTPS33
guest evidence remains inherited evidence for the unchanged code and tested
configuration. Read-only QAC `status` and `list` both exited 0. They observed
one running managed `guideXOSServer` acceptance reservation and its QEMU child;
it was left untouched, and no admission request was made. No public HTTPS
request was made.

At start, the worktree contained 23 modified libsodium files and the
pre-existing untracked output, recovery, evidence, cache, and temporary roots.
Those 23 files remained outside this task's commit. Git integrity checking
(`git fsck --full --no-reflogs`) exited 0; it reported dangling objects but no
corrupt or missing objects. A separate untracked
`docs/NAVIGATOR_HTTPS_PRODUCTION_AUTHORITY_REVIEW_NAVHTTPS35.md` appeared
during this review and was left untouched and outside the commit. Fresh build
outputs are under `out/navhttps34-review-20261225-01/`.

While this closeout was being prepared, HEAD advanced from the recorded start
to `db873f899e5f94a702430ba9882c15fc60f7f39c`, subject `Document NAVHTTPS35
production authority review`. That concurrent commit adds only
`docs/NAVIGATOR_HTTPS_PRODUCTION_AUTHORITY_REVIEW_NAVHTTPS35.md`; it is a child
of the recorded starting HEAD and was preserved. This NAVHTTPS34 closeout is
based on that updated branch tip.

Two qualification side effects are recorded. The Python test runs wrote
bytecode files into the pre-existing untracked `tests/__pycache__/` directory.
That directory was left intact and its bytecode remains outside the commit.

The second side effect occurred when
`python tools/navhttps30_binary_check.py --help` ran the legacy audit instead
of showing help and rewrote its fixed untracked output
`out/navhttps30-guest-qualification/evidence/binary-check.json` (current
SHA-256 `19436507b5ca6216bd1662d293f5a61da15c7c36ed1141e709848d4e68091d9c`).
That audit read the unchanged NAVHTTPS30 build images and exited successfully.
The pre-run hash was not recorded, so byte-for-byte identity with the prior
untracked file cannot be proven. The file was left in place; no other legacy
fixed-path audit was run.

Operator custody review remains outstanding. Owner approval remains
outstanding, the owner approval field is still `not-requested`, and no policy
signing key is provisioned. Production time, TLS leases, CRL time authority,
and public HTTPS remain closed. Remote synchronization was not queried and no
push was performed.
