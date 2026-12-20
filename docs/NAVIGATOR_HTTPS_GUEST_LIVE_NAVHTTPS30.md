# NAVHTTPS30 guest qualification

**B — NAVHTTPS30_GUEST_DIAGNOSTICS_PARTIAL.** The managed UEFI guest passed
the six-response controlled chain and its negative cases. A separate live
diagnostic passed four chained responses from two public operators. Production
authorization remains closed because the policy requires three independent
operators and six live responses.

## Candidate and results

The source HEAD was `ac70d7ec5508eda42356c1856a56a21a0ba327f1` on
`NAVIGATOR_GENERAL_IMPROVEMENTS`, with the changes in this qualification.
The requested NAVHTTPS29 commit `fa619614196b186d20105da6e5fd7a0fb370c383`
was an ancestor. The [build manifest](evidence/navhttps30-guest/build-manifest.json)
records the actual dependency hashes and both build commands.

| Gate | Result |
| --- | --- |
| AMD64 ordinary and qualification builds | PASS, zero PE import, bound-import, IAT and delay-import directories |
| UEFI boot, secure random, guest networking and DNS | PASS, VirtIO RNG ready, both public names resolved |
| Production coordinator with three controlled operators | PASS, six sequential responses in repeated randomized order, independently verified |
| Controlled negatives | PASS, expired evidence, wrong nonce, bad signature, unknown key, missing response, wrong order, replay, causal conflict, uncertainty, expired and invalid delegation, duplicate operator |
| Public diagnostic | PASS for four verified responses in repeated two-operator order, nonce chaining and pairwise causal checks; PARTIAL for production coverage |
| Production time and TLS lease | BLOCKED, candidate remains unapproved and no production lease was issued |
| CRL time authority and public HTTPS | BLOCKED, existing production time and rollback checks remain closed; public HTTPS disabled |
| Exclusive QAC lifecycle | PASS, reservation `c0ad76cb8a754d9ca82e873b3b0d96bc`, QEMU PID 15204 exited 0, CLI reported release, subsequent list contained no reservation or managed session |

The guest subsequently exercised a **fixture-only** time estimate and TLS lease
for controlled smoke checks. That scope cannot authorize production time or
public HTTPS. The guest recorded no system-clock change. A separate live CRL
authorization exercise was **NOT RUN** while production time was unapproved.

## Public operators

| Operator | Guest address | Key identity |
| --- | --- | --- |
| [SIDN Labs](https://nts.time.nl/) | `94.198.159.11:5319` | `0d5d3eb09ef67e397239d4be4e82d9cf9cc3fcdd0f02129b30c31bba45edf7b5` |
| [Tanner Ryan](https://time.txryan.com/) | `149.56.214.17:5319` | `a8f7e4051782a37194a6cb51d94ac8f13d2c3c9e32d0c049ec3de42b40bc6c66` |

The successful order was SIDN, Tanner Ryan, SIDN, Tanner Ryan. Guest-measured
delays were 190, 180, 180 and 170 ms. Both the serial packets and NIC capture
were independently verified for signatures, nonce binding and Merkle proofs.
The serial verifier also checked the complete-response nonce chain, fresh
random inputs, ordering, timing bounds and causal intervals. See
[live verification](evidence/navhttps30-guest/live-verification.json) and
[capture verification](evidence/navhttps30-guest/successful-capture-verification.json).

These are two administrative operators with distinct keys. SIDN uses the
Tanner Ryan implementation, so software independence is unestablished.
Hosting, key custody and rotation, and upstream-clock independence still
require review. The [host inventory](NAVIGATOR_HTTPS_HOST_AND_QAC_NAVHTTPS30.md)
records the other investigated candidates. No third compatible independent
operator was established. Multiple addresses do not increase the count.

## Transport finding and attempts

The original acquisition loop had a 50,000-poll cap in addition to its
two-second monotonic deadline. A live guest timed out while the NIC capture
contained a response. Independent inspection of that response also found its
signed message lacked mandatory `RADI`, so it could not have been accepted.
[RFC 10049](https://www.rfc-editor.org/rfc/rfc10049.html) describes mandatory
fields and recommends protocol greasing. The origin of this particular omission
was not established. The [rejection evidence](evidence/navhttps30-guest/failed-capture-verification.json)
is retained.

The poll guard was raised to 50,000,000 while retaining the monotonic deadline,
discontinuity rejection, finite guard and all cryptographic checks. Timeout
logging now records elapsed ticks. The successful run supports the timing
change, although the earlier capture alone cannot prove the precise cause of
the guest timeout. No retries were added to a measurement.

Earlier QAC attempts `ee0b1f59a4034ebca2bf51164a658ff9` and
`198f052439254b2b93e2e7d3b14c1093` exited 1 with a read-only block-node error.
Both released. The isolated staged ESP used the repository's `fat:rw` QEMU
convention on the successful run. Live attempts
`ce1a5c4b59ec4b41bca056755ebeb688` and
`3bd7c5e367484bd4b4282f02649f73d2` failed live acquisition and released.
The latter retained the NIC capture. No other reservation was cancelled.

## Artifact identities and commands

| Artifact | SHA-256 |
| --- | --- |
| Ordinary ELF | `5d645fec09dbcd038c2b405bf1772bff28ff5f806e19d64fd9ba8773572a95c9` |
| Ordinary PE | `6771c821790a4a27dbba0e6fcfe3b832f10e4ee853ae5eb05819d03eef05db10` |
| Qualification ELF | `1a4cd716c6237ec9d93759982f76493f63e21f09d08ccdb381498968a9d9e29c` |
| Qualification PE | `9b3280a543086bda37cdd4d96cb5fda70aa9e813ada8298d6bc2f9a63223c36d` |
| UEFI loader | `01ec0a06e55794ba4e9e7527ecde5e68ec5a1a56bb293de9093235a1a39e5ff2` |

`python -B tools/navhttps30_live_package.py build` and `verify` returned 0.
Build refuses an existing output directory to preserve evidence.
`python -B tools/navhttps30_queued_guest.py --live-package --wait-seconds 1800 --seconds 240`
returned 0 on the successful run. The independent commands
`python -B tools/navhttps30_verify_live.py <guest-serial.log>`,
`python -B tools/navhttps30_verify_capture.py <network.pcap>` and
`python -B tools/navhttps30_verify_transcript.py <guest-serial.log> <fixture.jsonl>`
verify the corresponding records. The queued runner verified the serial and
fixture chains during acceptance. Capture verification ran separately afterward.

The [serial log](evidence/navhttps30-guest/guest-serial.log),
[fixture log](evidence/navhttps30-guest/fixture.jsonl),
[capture](evidence/navhttps30-guest/network.pcap),
[QAC release](evidence/navhttps30-guest/qac-after.json) and
[command](evidence/navhttps30-guest/command.json) are retained. The
[raw archive](evidence/navhttps30-guest/raw-evidence.zip) preserves original
bytes. Text copies use LF where applicable and their hashes are listed in
[sha256.json](evidence/navhttps30-guest/sha256.json). The original raw hashes
are in the archive's `sha256.json`.

## Regressions and preservation

Fresh Roughtime 124/124, NAVHTTPS 106/106, Ed25519 238 hosted and 238
freestanding all passed. Native contract, clock, random, DNS, UDP, TCP,
NAVHTTPS19 (40), NAVHTTPS21 (12) and NAVHTTPS23 (11) checks passed.
[Regression commands, exit codes and hashes](evidence/navhttps30-guest/regression-manifest.json)
and their logs are included. The NAVHTTPS23 script rewrote its tracked report;
the generated version was saved under the regression output and only that
previously clean file was restored from its original Git blob.

All 23 pre-existing libsodium files matched the independent recovery ZIP byte
for byte. Untracked and ignored files and recovery evidence were retained.
The [repository check](evidence/navhttps30-guest/repo-check.json) records
ancestry and connectivity success. The local upstream comparison was four
commits ahead, zero behind before this commit. `git ls-remote origin
refs/heads/NAVIGATOR_GENERAL_IMPROVEMENTS` returned 128 with SSH public-key
authentication denied. The live remote tip is unknown. No credentials or Git
configuration were changed and no push was attempted.

## Remaining authorization requirements

Establish a third independently administered operator with a published bound
key and verified RFC v1 endpoint. Review correlated dependencies and key
lifecycle. Authorize a signed, rollback-safe policy update and demonstrate
the six-response live measurement with cross-boot rollback protection.
Separately authorize time and TLS leases, verify current CRL coverage and
boundaries, and pass the independent public HTTPS release gates. The present
two-operator diagnostic cannot satisfy those requirements.
