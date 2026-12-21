# NAVHTTPS32 guest qualification

## Scope and baseline

The branch is `NAVIGATOR_GENERAL_IMPROVEMENTS`. The requested
`8e833f1e92e9b09a22c44f91624c590d737e41c7` was an ancestor of the starting
HEAD `bcd35d07bce7e5a3184c54b2b1fe7ffdd3cd41a1`. The concurrent
`d6e1969e5972c284ff72509003a25096479d2167` commit was preserved.
The 23 pre-existing libsodium modifications, recovery outputs and unrelated
untracked files were left untouched. I219-LM tracking was unchanged.

## Accepted evidence

The [NAVHTTPS31 guest archive](evidence/navhttps31-guest/raw-evidence.zip)
has SHA-256 `2502e2b236e07f5d45668e03246294f15a8430f68fb48df48dbceca7f5f9ae5e`.
Its six verified responses used three simulated operators. The independent
verifier checked signatures, packet hashes, nonce chaining and repeated order.
Its rejection cases passed as listed below. The original C observation covered
production lease denial only.

## Assertion matrix

| Scenario | Assertion | Result and evidence |
| --- | --- | --- |
| A | Six responses, three identities, repeated randomized order | PASS, NAVHTTPS31 and repeated NAVHTTPS32 |
| A | Signatures, nonce chain, packet hashes, causality | PASS, independent transcript verification |
| A | Independent public operators | NOT_RUN, simulated identities only |
| B | Wrong nonce, signature, unknown key, missing response, wrong order, replay | PASS, exercised guest cases |
| B | Causal conflict, uncertainty, expired and invalid delegation | PASS, exercised guest cases |
| B | Duplicate operator, stale evidence | PASS, exercised guest cases |
| B | Separate insufficient-agreement case | NOT_RUN, no guest observation |
| C | Production source/time approval and TLS lease denied | PASS, controlled chain |
| C | Production CRL time authority closed | PASS, direct gate observation |
| C | RTC, wall time and monotonic elapsed time consistent | PASS, bounded before/after comparison |
| C | Reset with active fixture lease, fresh boot has no retained lease | PASS, QMP reset and two boot markers |
| C | Host system clock unchanged throughout | FAIL for an absolute claim, Windows logged a service time adjustment |
| D | GOOD and REVOKED | PASS, historical synthetic chain and CRLs |
| D | Invalid signature, distribution point mismatch, reason partition | PASS, rejected by parser or verifier |
| D | Stale and future CRLs | PASS, verification rejected both |
| D | Wrong issuer and missing CRL | PASS, exact issuer check and missing-evidence rejection |
| D | Certificate reason partition and CRL issuer form | PASS, verification rejected both |
| D | Missing intermediate CRL, duplicate issuer CRLs | PASS, synthetic coverage rejection |
| D | Full production verdict path | NOT_RUN, production authorization remains closed |
| E | Exact G5 fingerprint, disabled candidate and path checks | PASS, 10/10 offline guest checks |
| E | Controlled HTTPS, HTTP 200, certificate and hostname validation | PASS, fixture-scoped lease and TLS 1.2 |
| E | Wrong hostname, downgrade, missing intermediate and invalid signatures | PASS, hostname and downgrade in HTTPS smoke, chain cases in offline G5 checks |
| E | Fixture lease invalidation | PASS, post-TLS invalidation |
| F | Restricted-root callback rejects without SCT enforcement | PASS, direct callback with pinned root and leaf inputs |

The CRL checks use a historical fixture time and synthetic certificates. They
exercise Mbed TLS parsing and verification with explicit issuer coverage checks.
The production authorization gate remains closed. The
restricted-root check invokes the production callback with ordered certificate
inputs. It does not establish a complete signed path through that root. Neither
check grants production trust.

## Guest execution

The final qualification image repeated A/B after the qualification code changed.
The independent verifier passed on the first boot's six-response transcript.
The controlled HTTPS smoke passed, including HTTP 200, hostname rejection and
downgrade rejection. The separate G5 image passed all ten offline checks with
the exact candidate fingerprint
`018e13f0772532cf809bd1b17281867283fc48c6e13be9c69812854a490c1b05`.
The candidate remained disabled.

The reset run observed a live fixture-only lease before QMP reset and no
retained lease on the second boot. The runner initially applied the single-boot
transcript verifier to both boots. It was corrected to verify the first boot
and the saved transcript passed independently. The earlier non-reset run
also demonstrated explicit post-TLS invalidation.

The final run used reservation `54b4c68cbe1a4174924884faf6e07c1a` and
released it with QEMU exit 0. QAC reported an incomplete process census and
marked that reservation degraded. It waited for the acceptance lane in FIFO
order. The preceding reset run `3e4bf6e08e73479f87a9d3967fe7e866` also
released with exit 0. The preceding successful HTTPS run
(`ea583c4ae8884ca89d0197ac31c299d3`) released normally. No foreign
process was stopped. Earlier queued attempts were bounded and only the
task-owned waiting reservation was cancelled. Cleanup verified the task's
fixture ports were free. A later QAC check showed one different verified
owner running, which was left untouched.

## Evidence and builds

The [raw evidence archive](evidence/navhttps32-guest/raw-evidence.zip) has
SHA-256 `dc30f789c1919a68daffaae71c03e08ea14d43531cac67338bb005a597db85f2`.
The [manifest](evidence/navhttps32-guest/manifest.json) records each entry's
source, size and SHA-256. The archive contains serial, fixture, packet, QAC,
server, build and hosted logs. The final reset run is
`run-b2e072d024c34a73a15d68c071943c30`, and the normal HTTPS run is
`run-2a98ff5dfee1407a91235c2e38d1c13c`.

| Artifact | SHA-256 |
| --- | --- |
| Final qualification ELF | `8993e39c9293a625b61eab5fb0f115988600aaa38ad628895106e25dd5a8e90d` |
| Final qualification PE | `ed510904ee25ff093c79bd9b0c55dfca08b437b22df808169df88ace8067fd35` |
| Ordinary ELF | `5d645fec09dbcd038c2b405bf1772bff28ff5f806e19d64fd9ba8773572a95c9` |
| Ordinary PE | `deccffe5f2fd75e38772ef6a04ee1eee0874a84d31ac7f0d19b355244ccec140` |
| G5 ELF | `e0a5b9fbe516baf50ac0a05f6bc2deca527e48da074b774772551fa14a11ff5c` |
| UEFI loader | `82802425dcf56e4c3a1322247e75023302b800549544c1d9bdbf9f94d8f70afd` |
| Controlled RAM disk | `86e8236abcc3f14f085411ff054d13f7c65de27d91569d06d2b51e8f0e0f98dd` |
| Normal HTTPS serial | `283b1b40a7df1fa9bb30804a1932c5caf9fea74865b460aecf7f0c912a81f8d2` |
| Normal HTTPS fixture | `1d2903a2f44cb6b38d4d394c25770764fd57a559d2de271bccd54c4b94d5f0d9` |
| Normal HTTPS capture | `089f868e9727829cba1521c5e38d1cb570f0ce1b9907a45c47693eeae4c5058580` |
| Reset serial | `aa506bc1c2e5d59b33a1f205be601fb35420248aa20db836f52e594644b47840` |
| Reset fixture | `307375018dfd14b31286d383d11d59e99720292f3c94f999a78b6f9a05986a2e` |
| Reset capture | `9e4d9f61708a1c484bdc1647b7ceb50864d2a60e5402017a5c15898293c691c6` |

Ordinary and qualification AMD64 builds passed with zero PE import, bound
import, IAT and delay import directories. Hosted NAVHTTPS 125/125,
Roughtime 125/125, strict Ed25519 238/238 in both modes, HTTPS contract 7/7,
NAVHTTPS21 12/12 and NAVHTTPS23 11/11 passed.
The runner result checks passed three unit tests and validation against the
saved final guest transcript. The runner rejects a failed qualification marker
and requires the reset and fresh-boot markers for reboot qualification.

The guest RTC and wall-clock elapsed times agreed with monotonic elapsed
time within the bounded tolerance. No clock-setting operation was performed
by this task. The Windows event log recorded a roughly 1.068-second adjustment
by `svchost.exe` during the work. Host clock immutability cannot be claimed.
The [event records](evidence/navhttps32-guest/manifest.json) are in the archive.

## Build and security boundaries

The failing NAVHTTPS31 link log contained approximately 70,000 characters
between the link banner and Windows error 87, including 290 absolute repository
path occurrences. The expanded command exceeded the Windows process command
line limit. A GNU linker response file and short task-local paths resolved the
failure. No output was directed to `D:\obj` or `D:\bin`. The NAVHTTPS29
incident and its unresolved original-byte recovery limitation remain recorded
in [NAVHTTPS30](NAVIGATOR_HTTPS_GUEST_CHAINED_TIME_NAVHTTPS30.md).

Production authenticated time remains unapproved, production TLS leases remain
denied, the production CRL time gate remains closed, and public HTTPS remains
disabled. The qualification code is compile-time gated. No system clock write
was introduced. Simulated operators confer no production authority.

Production release still requires independently reviewed operator custody,
an approved signed source policy, fresh authenticated time and rollback
protection, and current scoped CRL authorization. Public HTTPS remains
disabled. No push or merge was performed.
