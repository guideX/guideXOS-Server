# NAVHTTPS33 clock and gate qualification

**Controlled guest qualification passed. Production release remains blocked.**

## Clock diagnosis

The NAVHTTPS32 failure concerned the absolute host-clock claim. The retained
Windows event records show `svchost.exe` adjusting system time by -1068 ms
at 2026-12-21 00:40:44 UTC, followed by two sub-millisecond adjustments.
The event establishes a host adjustment during the earlier work. It does not
establish that the guest or this project requested it. The final NAVHTTPS32
reset run began later, at 01:36 UTC. There is insufficient evidence to attribute
the host adjustment to a particular cause beyond the recorded process.

The guest reads CMOS through `get_current_datetime`; the wall-clock helper
derives its estimate from RTC data. QEMU was configured with `-rtc
base=utc,clock=host`. PIT ticks measure elapsed guest time independently of the
RTC representation. The original guest consistency assertion passed, but its
serial output did not contain the samples needed to reconstruct the comparison.
The new qualification logs both samples and the elapsed values. Both new runs
observed five seconds of RTC and wall progression and four whole PIT seconds.
These values satisfy the existing bounded comparison. The one-second difference
is consistent with whole-second quantization and the sampling order.

No clock policy or comparison tolerance changed. The reviewed clock and
Roughtime paths read time and use PIT timestamps. The qualification-only
Mbed TLS time callback supplies a fixed historical fixture time and is restored
after the CRL tests. No system-clock write was introduced. The host event record
and the bounded guest samples cannot prove absolute clock immutability between
samples. No unauthorized clock-setting call was identified in the reviewed paths.

## Assertion matrix

| Scenario | Assertion | Result |
| --- | --- | --- |
| A | Six signed responses, three simulated operators, repeated randomized order and nonce chaining | PASS, independent transcript verification |
| A | Independently approved public operators | NOT_RUN, fixture identities only |
| B | Invalid nonce, signature, key, missing response, order, replay, causal conflict, uncertainty and delegation | PASS |
| B | Duplicate operator, stale evidence and insufficient agreement | PASS, single verified token rejected by the two-operator quorum |
| C | Production time approval and TLS lease denied | PASS |
| C | Production CRL time authority closed and public HTTPS disabled | PASS |
| C | Bounded RTC/wall/PIT consistency | PASS in both runs |
| C | Reset with active fixture lease, fresh boot has no retained lease | PASS, QMP reset |
| C | Absolute host-clock immutability | FAIL for the historical claim, host service adjustment recorded |
| D | Historical synthetic GOOD, REVOKED, bad signature, scope, reasons, stale, future and wrong issuer | PASS |
| D | Certificate reason partition, CRL issuer form, missing and duplicate coverage | PASS |
| D | Production final verdict rejects missing coverage, revoked and invalid flags | PASS, direct production verdict check with gate closed |
| D | Authorized live production revocation verdict | BLOCKED, production time authority remains closed |
| E | Controlled HTTPS, hostname rejection, downgrade rejection and lease invalidation | PASS |
| E | Exact G5 candidate and offline path checks | PASS, retained NAVHTTPS32 G5 image, unchanged |
| F | Restricted-root callback rejects without SCT enforcement | PASS, direct callback with pinned root and leaf |

The synthetic CRL tests use historical fixture time and certificates. The
restricted-root callback test does not establish a complete signed path through
that root. The production final-check test uses controlled failure inputs and
does not issue a production verdict.

## Evidence and builds

The [manifest](evidence/navhttps33/manifest.json) records per-file hashes and
binary checks. The [raw archive](evidence/navhttps33/raw-evidence.zip) includes
serial, fixture, packet, QAC, server, build and hosted logs, plus historical
host clock events. Archive SHA-256
`5d600bc4ca22b632f3302a0edc4ce0faa84b15e38da9483d217c7af48e03c47e`.

| Run | Serial SHA-256 | Fixture SHA-256 | Packet trace SHA-256 |
| --- | --- | --- | --- |
| Normal | `aff4eb35ccb577abaf459baa6b5801cf6600158b74296fb5d1e10346b2cc044c` | `4e493f5bfb77071e84d991152f49a2b77b8ebfed03fd7480fc3112dae291f40d` | `68b2b73a3ea6183df773357d2eac8500b2b7214214013337d075dbd3621783f6` |
| Reset | `1c6f0d6273fad4149acc7c3ce322f86d1ce94465e097492c3370becea8aa3fde` | `cb4a57e93f858afb2c33adf37e527209f76f695a60b065ca7194ddc714e29cf7` | `99c926b13f13b04b3269176fe5073a6b0d3350bd2a882eadaa18c29f27d2fca0` |

The capture comparison matched 57 and 84 fixture datagrams respectively.
The reset run's second fixture log is partial because the runner stops after
the fresh-boot marker. Its SHA-256 is
`e6d684a2e6512c50829688a52af8f9abfdcd62b07bca3d68c748d60cd0fbf34e`.
The Windows System log query found no Kernel-General time-change events during
the final runs' 23:18–23:21 UTC window. Event absence has limited coverage.

| Artifact | SHA-256 |
| --- | --- |
| Ordinary ELF | `5d645fec09dbcd038c2b405bf1772bff28ff5f806e19d64fd9ba8773572a95c9` |
| Ordinary PE | `fc97008d2dcccb6d044d577e54e240b07407a96ea76459310528793fce7866a` |
| Qualification ELF | `e830c4d2567ccbc1b8293600f6c574e2b368e8d4af46aae311da4630bed906c9` |
| Qualification PE | `0073920fefc617b663c14877e54e240b07407a96ea76459310528793fce7866a` |
| x64 UEFI loader | `82802425dcf56e4c3a1322247e75023302b800549544c1d9bdbf9f94d8f70afd` |
| RAM disk | `86e8236abcc3f14f085411ff054d13f7c65de27d91569d06d2b51e8f0e0f98dd` |

Both AMD64 builds passed in isolated task-local directories. PE import, bound
import, IAT and delay-import directories are zero. The loader is an AMD64
PE32+ EFI application with a nonzero entry point. The ordinary ELF matches the
NAVHTTPS32 ordinary ELF. Qualification code is compile-time gated. Focused
hosted suites passed 125 Roughtime, 20 revocation, 3 guest fixture, 7
authorization, 15 NAVHTTPS32 and 3 NAVHTTPS33 tests.

## QAC and preservation

The final normal and reset reservations `ad6d742962a146fcb66d6348918ee5f2`
and `bcbdc165413f46249c0b9451a18bc0d0` were granted and released with QEMU exit 0.
Post-run status reported zero reservations and zero QEMU processes. No foreign
process was terminated. The NAVHTTPS32 degraded warning came from QAC's
incomplete census. QAC treats any census warning as unreliable and can omit a
process when its executable identity or start time is unavailable or changes.
The retained NAVHTTPS32 warning lacks the underlying PID and exception, so its
specific cause cannot be established. The new runs retained periodic QAC list
snapshots and the coordinator's release logs.

The 23 pre-existing libsodium modifications and unrelated untracked outputs
remain outside this commit. I219-LM tracking is unchanged. The NAVHTTPS29
incident and unresolved original-byte recovery limitation remain documented in
[NAVHTTPS30](NAVIGATOR_HTTPS_GUEST_CHAINED_TIME_NAVHTTPS30.md). No external build
output tree was used.

## Release gates

Production time authorization remains disabled, production TLS leases denied,
production CRL authorization closed and public HTTPS disabled. Release still
requires independent operator custody review, an approved signed source policy,
fresh authenticated time with cross-boot rollback protection, and current scoped
CRL authorization. No push or merge was performed.
