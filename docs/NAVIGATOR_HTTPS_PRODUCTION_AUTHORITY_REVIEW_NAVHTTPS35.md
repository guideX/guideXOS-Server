# NAVHTTPS35 — Production authority and owner decisions

## Disposition

Production time authorization, TLS leases, CRL authorization, and public HTTPS remain disabled. NAVHTTPS34 established that the three candidate Roughtime operators can answer and verify under the proposed six-response diagnostic measurement. That establishes technical eligibility only. No source has independently verified administrative or key custody, and no source or policy has owner approval.

No code change is justified in this phase. Existing hosted and retained guest coverage exercises the closed policy, diagnostic-only evidence, stale leases, and missing or stale CRLs. The current implementation contains no production policy-to-lease route to enable.

The first owner decision is the rollback threat model. If hostile VM snapshots or image rollback are in scope, the current platform has no implemented protection that makes a production lease defensible. If the owner accepts a restricted pilot that relies on externally enforced no-snapshot and image-update procedures, those procedures must be specified, assigned, and qualified before implementation or approval.

## Repository state and preservation

| Item | Observed state |
| --- | --- |
| Branch | NAVIGATOR_GENERAL_IMPROVEMENTS |
| Requested starting HEAD | 89cbafd7aa4e1ac1a9f3f9bec7057c7ff0d70f35 |
| Actual starting HEAD | 30531af1bc8d416eb8c02a91a8ab909a187cbbde |
| Relationship | Actual starting HEAD is a direct child of the requested HEAD. Its subject is “Verify NAVHTTPS33 guest clock boundary.” |
| Existing worktree | 23 tracked libsodium modifications and 32 untracked output, evidence, cache, and temporary roots were present. NAVHTTPS33 output roots included out/n33-655493f8 and out/n33-a2a03890. |
| I219-LM tracking | Unchanged |

The NAVHTTPS33 commit and every pre-existing modified or untracked path were preserved. A later status also showed docs/evidence/navhttps34-review and out/navhttps34-review-20261225-01; both were left untouched and excluded from the commit. No clean, reset, stash, branch switch, merge, rebase, or push was performed. No output was written to D:/obj or D:/bin. The only task-owned file is this review.

## NAVHTTPS34 evidence revalidation

The disabled candidate is assets/time/roughtime-source-policy-candidate-navhttps34-v2.json. Its SHA-256 is f4270dc7b19220988ae0e69cf6367f0c139190d3dc51054689db5b5765748643. The raw six-response capture is docs/evidence/navhttps34-live/host-measurement.json. Its SHA-256 is 022ca5a1203033f22b2749f0c02980d15a0f9d5b60c7cdcd52c49a4d02205c1e, matching the hash recorded in the candidate.

The capture records six responses in this order: Tanner Ryan, Aiden time services, SIDN Labs, Tanner Ryan, Aiden time services, SIDN Labs. The recorded run completed in 672 ms; all response signatures, request nonces, delegation and Merkle proofs, source keys and endpoints, causal checks, and common interval checks passed the NAVHTTPS34 validators. The NAVHTTPS34 Python candidate test rechecked packet hashes and the full transcript. The freestanding C++ test reverified each of the six raw server responses. The capture states production_authorized=false and production_tls_lease_issued=false.

| Candidate | Key SHA-256 | Technical result | Approval and custody |
| --- | --- | --- | --- |
| SIDN Labs TimeNL, rough.time.nl:5319 | e788678817a0511672406516e5db81be9c8d853de4c9609fa0c1aefda8988a15 | Verified and technically eligible in the candidate | No independent administrative-control or key-custody attestation; not production-approved |
| Tanner Ryan, time.txryan.com:5319 | c89ea429c940fa4ed8fa67707985197687ef645d16ffbaa1843c19358a39aef0 | Verified and technically eligible in the candidate | No independent administrative-control or key-custody attestation; not production-approved |
| Aiden time services, roughtime.aiden.lgbt:5319 | 021d30401f0525526dc7446fafaa97dfc4266bd0d10651070c0d9eb12b99821a | Verified and technically eligible in the candidate | Operator identity and key custody unverified; the first-party config/page key statement conflicts; not production-approved |

The candidate records three different public attributions, keys, and endpoints. It records zero verified independent administrative-control relationships. TimeNL identifies Tanner Ryan’s Roughtime implementation, so their software risk is correlated. Tanner discloses OVH/AS16276; TimeNL and Aiden hosting control are unknown. Exact daemon clock inputs and upstream dependencies are not established. Distinct operator labels and signatures do not establish independent custody.

## Current production lease path and blocking gates

1. The Roughtime v1 verifier authenticates a response against the configured key and request nonce. It sets production_policy_accepted to zero. Agreement validation in kernel/core/gxos_roughtime_agreement.cpp rejects any evidence that claims production_policy_accepted is nonzero. The NAVHTTPS34 host measurement is an offline diagnostic record; it is not passed into a production time store.

2. The chained measurement coordinator validates six diagnostic responses and marks its agreement profile as an unapproved production candidate. It still requires diagnostic evidence, and its result cannot claim production policy acceptance or production lease issuance. A candidate profile label is not authorization.

3. The time estimate store in kernel/core/gxos_time_estimate.cpp accepts only the pinned NAVHTTPS15 fixture identity 0x1501, its exact fixture source keys and operator identities, three configured sources, a two-source quorum, and fixture limits. A NAVHTTPS34 candidate policy identity of 11521 does not pass this configuration gate. Accepted fixture evidence is marked FixtureOnly, productionPolicyAccepted=0, and publicHttpsEnabled=0.

4. The TLS lease classifier can return Ready only for that FixtureOnly scope, the pinned fixture policy identity, a valid bounded interval, fresh evidence, and a usable monotonic state. A ready lease has the controlled fixture trust-scope identity 0x1701. There is no production lease issuance branch. Lease refresh additionally requires the original generation, policy identity, scope, and measurement anchor to remain current. Expiration, invalidation, generation change, policy change, or a monotonic rollback clears availability or returns an error. Ordinary boot initializes the store with NoEvidence and no retained lease. A VM snapshot that restores RAM can restore volatile lease state; no snapshot detector or protected boot epoch exists.

5. The normal bare-metal HTTPS policy is staged as disabled at /config/navigator/https-policy.txt. Missing or invalid configuration also falls back to disabled. Even an explicit ProductionValidated selection remains inert unless the trust profile, authenticated clock, and authenticated release approval are available. The trust-profile approval metadata is unsigned and no release-owner trust anchor is configured. The resulting broadPublicHttpsEnabled and productionReady values remain false.

6. The public CRL time-authority gate in gxos_tls_foundation.cpp currently returns false unconditionally. The public TLS setup rejects a candidate after CRL loading with UNAVAILABLE and production-authenticated-time-not-qualified. The final CRL check independently rejects revoked certificates, CRL verification failures, unknown certificate verification flags, missing coverage, and incomplete leaf/intermediate CRL coverage. A GOOD synthetic CRL result does not open the production time gate.

7. The production CA bundle and its manifest do not authorize public HTTPS. The configuration, release-approved trust profile, production time, policy authorization, rollback protection, and complete current CRL evidence are separate gates. NAVHTTPS33’s accepted guest evidence checked that public HTTPS and production CRL authorization stayed closed. NAVHTTPS35 did not repeat guest or QAC runs.

## Rollback and authorization options

| Option | Attack it can prevent | What it cannot prevent | Required support | Present in guideXOS |
| --- | --- | --- | --- | --- |
| Separate SSHSIG policy namespace | Reuse of a release-manifest or unrelated-purpose signature as time-policy approval, if both namespace and a separate authorized principal are checked | Replay of an older correctly signed policy, signer compromise, rollback of an older OS image, or a policy that was never current | SSHSIG parsing and verification in the trusted boot path; separately provisioned policy principal/key; canonical signed bytes; protected policy version and revocation floor | No production SSHSIG verifier or production key. tools/navhttps32_signed_policy.py is a host-only Ed25519 reference using a custom context string, not SSHSIG. Its trusted caller supplies the version floor and revocation context; verify_production is intentionally closed. |
| Immutable signed image with fresh online policy check | Local edits to the image or policy and replay of a stale policy response, when the image is verified before execution and the current-policy response is bound to a fresh nonce | An older image that can boot without the check, compromised signing or service keys, or service outage; it does not itself prove independent operator custody | Enforced image signature and minimum image version; pinned current-policy service key; fresh entropy; nonce-bound current version, policy digest, revocation, and disable response; fail-closed behavior | No signed-image enforcement, Secure Boot, minimum image floor, or online policy service is implemented. Immutable media alone is a deployment property. |
| UEFI authenticated variables | Unauthorized modification or replay of protected policy-version state, if firmware authentication and update rules are correctly provisioned | An authorized signer deliberately lowering the version, an old OS ignoring the variable, or snapshot rollback that also restores the firmware state | UEFI runtime variable services, authenticated variable support, owner keys, monotonic update rules, and boot code that refuses versions below the stored floor | UEFI Runtime Services are listed as missing. Secure Boot is also missing. There is no variable-backed version floor in this code. |
| TPM-backed version floor | Disk or VM snapshot rollback of the policy/image floor, if the TPM state remains outside the snapshot boundary and each boot advances/checks the floor | An old or unmeasured boot path that ignores the TPM, compromised provisioning, replacement/cloned TPM state, or rollback of a vTPM snapshot that includes TPM state | TPM 2.0 support and provisioning; non-resettable NV counter or equivalent; Secure/Measured Boot binding the running image; a VM policy that excludes or protects vTPM state from snapshots | No TPM support or TPM policy code is present. Secure/Measured Boot is not implemented. |
| External authenticated policy service | Replay of recorded policy state and delayed recognition of source removal or emergency disable, using a fresh challenge and signed current-version response | An old image that skips the check, compromised service/signing authority, or outage; a signed stale policy remains authentic if no freshness check is made | Online service with a separately pinned key, nonce-bound response, current version/hash and disable/revocation state, secure entropy, and fail-closed lease issuance | No policy service, service key, protocol, device identity, or integration is implemented. Network transport support alone is insufficient. |
| Explicit no-snapshot operational restriction | Accidental snapshot restore by an operator who follows and audits a no-snapshot deployment procedure | Malicious or compromised hypervisor/admin, disk or image downgrade, or any restore that the operator does not detect | Owner-approved scope, enforced hypervisor controls, named operators, audit evidence, immutable image/update procedure, and a documented exception/incident process | No guest snapshot detection or enforcement exists. This is an external operational control, not a guideXOS capability or cryptographic rollback defense. |

A signature authenticates the bytes and signer. It does not establish that the signed policy is the newest one. The candidate’s own activation rule correctly requires a protected minimum-version check; that check is not available in this branch.

## Proposed policy-signing contract for owner review

This is a contract proposal, not an authorized policy. The current NAVHTTPS34 candidate remains unsigned and disabled. No production key was generated or provisioned, and no policy was signed.

1. Namespace and signer. Use an OpenSSH SSHSIG detached signature with namespace string guidexos-navigator-time-policy-prod-v1 and allowed principal guideXOS-time-policy-prod. The production policy key is separate from release-manifest, application, and Roughtime source keys. The production verifier accepts only that namespace and an owner-provisioned key/principal. Fixture signatures use a separate fixture namespace and cannot be promoted. The owner must approve the exact names and the trust path that provisions the key.

2. Signed bytes. Sign one deterministic ASCII JSON payload, encoded as UTF-8 with no byte-order mark and no trailing newline. Use lexicographically sorted object keys, compact separators, no duplicate keys, no floats, and no non-finite values. Arrays with policy meaning have defined order: sources by stable operator ID; key IDs and revocations in ascending byte order. The verifier rejects alternate encodings instead of parsing and silently reserializing them. The detached SSHSIG is not part of the payload.

3. Required payload fields. Include an exact schema, product and production channel, monotonically increasing positive policy_version, enabled or disabled state, minimum accepted image identity/version, source identities and operator groups, exact public keys and key IDs, numeric endpoints and ports, provenance references, retired and revoked source key IDs, quorum, response count, nonce and chaining rules, request and total timeouts, uncertainty, evidence lifetime, retry limit, and policy-service freshness limit. The first owner-approved policy must state explicit source approval; the NAVHTTPS34 candidate state alone is not that approval. Do not rely on wall-clock not-before fields before a fresh authenticated time exists.

4. Version and freshness. Accept only a version above the protected local floor and a current signed policy-head response bound to a fresh 32-byte nonce. The head response binds the current version, payload digest, enabled/disabled state, and revocation state. The protected floor advances before the policy can issue time. A signed payload without that currentness check is authentic but may be old. The current secure_random provider fails closed when no provider works, but no snapshot-safe entropy guarantee was established. If VM snapshots are in scope, the challenge must also be tied to a protected boot counter or an entropy source outside the restored snapshot boundary. If the owner chooses an offline no-snapshot pilot instead, the owner must explicitly accept that version freshness is provided by an external installation/runbook process and is not enforced by this code.

5. Operator keys and source changes. A production policy lists only sources the owner has separately approved after custody review. Every endpoint, operator attribution, key, key ID, group, quorum, and limit change produces a new version and renewed review. Removal writes a higher version that removes the source and permanently records its retired key ID. Lower versions cannot restore a removed source. Operators remain only technically eligible until this evidence and decision exist.

6. Signer rollover and recovery. The owner names a primary signer, a successor/recovery authority, and their provisioning process. Normal rollover creates a higher version and records the successor key before retiring the old key; use an overlap period with both signatures where practical. Recovery after suspected signer compromise must be authorized through a separately protected recovery path, not solely by the suspected key. A retired signer cannot sign a policy that restores its own authority.

7. Emergency disable. Provision a separate disable-only signer and namespace, guidexos-navigator-time-policy-disable-v1. It may advance the version, disable production time, and add revocations; it may not enable HTTPS or add sources. A disable response invalidates current time state and lease generations. The owner must specify how that statement reaches a running device and the maximum remaining lifetime of an already issued lease. If the disable state or its version cannot be authenticated, no new production lease is issued.

8. Failure behavior. Wrong namespace or principal, unknown/revoked signer, invalid signature, malformed or noncanonical bytes, stale/rolled-back version, missing currentness response, unavailable protected floor, invalid source state, expired evidence, failed entropy, or missing/stale/invalid CRL evidence all mean no production time and no new TLS lease. Service outage fails closed. Any lease lifetime must be bounded by the remaining Roughtime evidence, current policy-head freshness, and applicable CRL validity. Policy or revocation change invalidates affected leases.

The host-only NAVHTTPS32 reference is useful for parser-negative tests, canonicalization, Ed25519 verification, and caller-supplied version floors. It does not implement SSHSIG, a persistent version floor, the production policy route, or a production lease.

## Independent-custody evidence checklist

### Verified facts in the local NAVHTTPS34 record

| Operator | Recorded facts |
| --- | --- |
| SIDN Labs TimeNL | First-party TimeNL page publishes the Roughtime v1 key and endpoint and labels the service experimental. It identifies Tanner Ryan’s implementation v1.28.0. The Roughtime hosting account, administrators, key device, and daemon clock path are not documented. |
| Tanner Ryan | First-party service page publishes the key and endpoint and discloses OVH/AS16276 hosting and stratum-2 synchronization. Exact upstreams, key access, account administration, and key lifecycle are not documented. |
| Aiden time services | First-party config publishes a key bound to roughtime.aiden.lgbt and the service page claims GPS synchronization. The human-readable page also says the public key is not published. Legal identity, hosting, implementation, administration, and daemon clock path are not established. |

These are facts about what the NAVHTTPS34 first-party pages/config published at retrieval time on 2026-12-24. They are not current operator attestations or proof of custody. No operator was contacted.

### Inferences that remain unverified

- SIDN Labs and Tanner Ryan appear to be distinct public attributions, but their people, credentials, infrastructure, and change-control boundaries have not been independently audited.
- Aiden appears to be a separate service identity, but its legal operator and administrative relationship to the other services are unknown.
- TimeNL and Tanner share an implementation, so their software failures may be correlated. Their distinct keys do not remove that risk.
- No shared hosting provider has been established for the three services. Unknown hosting is not evidence of independent hosting.
- Published GPS, NTP pool, and stratum descriptions do not establish the actual clock input used by each Roughtime process.

### Evidence to obtain after the owner authorizes outreach

For each operator, request a current signed attestation from an identity verified through a separate channel. The attestation should identify the legal or organizational controller, named privileged administrators, hosting account/provider and network administrators, root signing-key generation and use, hardware protection, exportability, backup/recovery, audit logging, rotation and compromise response, exact server implementation/build provenance, exact clock source and holdover path, authoritative key-publication channel, and an incident/retirement notice channel.

| Operator | Follow-up evidence needed |
| --- | --- |
| SIDN Labs TimeNL | Confirm which SIDN entity and staff control hosting and the signing key; whether key operations are isolated from Tanner; provider/account/network ownership; Roughtime daemon inputs rather than NTP pool references; key rotation, recovery, and emergency notice evidence. |
| Tanner Ryan | Confirm exact upstream clocks, hosting account and administrators, key device/access and recovery controls, deployment/build provenance, and rotation/retirement process. Establish whether any administrative or clock dependency is shared with TimeNL. |
| Aiden time services | Independently verify the legal/operator identity and administrative relationship; obtain confirmation that config.json is authoritative despite the page text; verify key custody, provider/account/network, exact server implementation and build, clock path, and key rotation/recovery. |

For the three-source claim, compare these attestations for shared people, cloud accounts, DNS control, network operators, key backup locations, implementation maintenance, and clock upstreams. Record unresolved dependencies. A source remains unapproved if its controller or key authority cannot be independently authenticated.

## Exact owner decisions still required

1. Threat model: Are hostile VM snapshot restoration, old disk images, and OS-image downgrade in scope? If yes, select a hardware-backed floor or an external authenticated policy service plus enforced image trust before production work proceeds. If no, explicitly accept the narrower no-snapshot operational restriction and name its enforcing operator.
2. Evidence outreach: Authorize or decline contact with SIDN Labs, Tanner Ryan, and Aiden for the checklist above. No contact has occurred.
3. Source approval: After custody evidence, approve or reject each source and the claimed independence model. Confirm Aiden’s key publication and whether three groups remain acceptable.
4. Policy authority: Name the policy owner, the production signer, independent recovery authority, emergency disable authority, allowed principal/key provisioning route, and the exact SSHSIG namespace. Decide whether a separately pinned policy-head service is required.
5. Rollback control: Choose and fund the actual floor: UEFI authenticated state, TPM-backed state, external authenticated service, or a specifically accepted external operational procedure. The first three are not implemented in this branch.
6. Policy contents: Approve the initial source set, three-of-three quorum, six responses, timing and uncertainty limits, policy freshness maximum, minimum image identity, and the lease lifetime rule. These candidate values are not approvals.
7. Lifecycle: Approve normal signer rollover, compromise recovery, permanent source-key retirement, emergency disable delivery, and active-lease invalidation rules.
8. CRL authority: Choose the authenticated CRL source/update process and its failure behavior. Require current leaf and intermediate coverage, signature/scope validation, and the entire time uncertainty interval to fit each CRL validity interval. Decide how long CRL evidence may be used.
9. Release scope: Decide whether a future restricted controlled-origin pilot is even in scope. Public HTTPS must remain disabled until the separate policy, rollback, time, trust-profile, CRL, and release qualification gates pass.

## Focused checks and change decision

| Check | Result |
| --- | --- |
| NAVHTTPS34 candidate and six-packet transcript, including candidate state, exact raw hash, packet hashes, keys, endpoints, and Python transcript validation | PASS, 5/5 |
| Roughtime hosted/freestanding suite, including the six NAVHTTPS34 raw responses through the C++ verifier, diagnostic production flags, stale evidence and lease cases, and reboot-without-persistence case | PASS, 126/126 |
| NAVHTTPS25 CRL suite, including missing CRLs, missing intermediate coverage, stale/future CRLs, invalid scope/signature, and revocation | PASS, 20/20 |
| NAVHTTPS32 signed-policy host reference negative and fixture tests | PASS, 12/12; reference remains host-only and production-disabled |
| NAVHTTPS33 runner evidence-gating tests | PASS, 9/9; no guest run repeated |
| Retained NAVHTTPS33 guest and runner evidence | Accepted in the parent commit; not repeated |
| New guest, QAC, full build, or public HTTPS request | NOT RUN; no code or guest behavior changed; public HTTPS is not authorized |

The hosted suites used temporary test build directories outside D:/obj and D:/bin. No production key or policy signature was created. Existing coverage proves the disabled production result and the required failure cases, so no implementation or test addition is warranted here. The task-owned change is documentation only.

## Recommendation

Keep the gate closed. Ask the owner to decide the rollback threat model and authorize or decline operator evidence outreach first. If snapshots or hostile image rollback are in scope, do not integrate the policy into a lease path until a protected version floor and trusted boot/service path are selected and implemented. If the owner accepts a restricted no-snapshot pilot, write the external enforcement and audit procedure, then qualify that exact deployment. In either case, revisit source approval, the signing contract, and CRL freshness before any production policy is provisioned.
