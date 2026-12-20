# NAVHTTPS31 — Guest qualification

**Outcome B — candidate verified, guest qualification blocked by QAC occupancy.**
No guest or fixture was launched. Production time, TLS lease and CRL authorization
remain disabled, and public HTTPS remains disabled.

## Baseline and isolation

The checkout was on `NAVIGATOR_GENERAL_IMPROVEMENTS` at
`d340690074f45d58af86f446b65a7cd94ee052d1`. The initial status contained the
23 pre-existing modified libsodium files and 28,932 untracked files. All were
left in place. The I219-LM phase tracking was unchanged.

No build was needed or performed. The NAVHTTPS30 build wrapper, Makefile profile
and output guard were inspected. The profile fixes the output directories below
`out/navhttps30-guest-qualification/build` and rejects redirected paths before
dependency inclusion. NAVHTTPS31 wrote only its own evidence below
`out/navhttps31-guest-qualification`. No cleanup, repair or build was performed
in `D:\obj` or `D:\bin`. The NAVHTTPS29 overwrite incident and its read-only
inventory remain documented in the [NAVHTTPS30 report](NAVIGATOR_HTTPS_GUEST_CHAINED_TIME_NAVHTTPS30.md).

## Candidate verification

`python -B tools/navhttps30_package.py verify` passed. The verifier checked
the recorded source inputs, build and staged artifact hashes, x64 ELF and PE
headers, the EFI application subsystem, and the controlled FAT32 contents and
unapproved source policy. The independently hashed staged files matched.

| Artifact | SHA-256 |
| --- | --- |
| Package manifest | `4e620431181f34d4b0c0db8a91f1922e611ee5844ac3d34afd1166398bf7f8e9` |
| Qualification kernel ELF | `63bfbca3a4957f652d8e61efb77362f319e58935a489edcb08516ee7beaf6168` |
| x64 UEFI loader | `82802425dcf56e4c3a1322247e75023302b800549544c1d9bdbf9f94d8f70afd` |
| RAM disk | `86e8236abcc3f14f085411ff054d13f7c65de27d91569d06d2b51e8f0e0f98dd` |
| Source input record | `e78acd8aa7d94b3447ebe15f329272d5723048f409035791289ab60d0c2d73a1` |

The loader matches the separately built `guideXOSBootLoader.exe` and is an
AMD64 PE32+ EFI application. No artifacts were rebuilt or substituted.

## QAC and evidence

The initial status and list showed QAC 2.0.0 online, zero reservations and
zero QEMU processes. At the runner's preflight, QAC reported one running
acceptance reservation `9122eb4171574900865402babb229734`, verified owner PID
2172 and child QEMU PID 18416. Its command line pointed to the separate
SQL recovery diagnostic. The subsequent status and list still showed that
reservation. The runner returned `NAVHTTPS31_QAC=BLOCKED` before launching
any fixture or requesting admission. No process or reservation was stopped,
released or recovered. No task-owned QAC resources required cleanup.

Evidence is in
`out/navhttps31-guest-qualification/fdbcc3b641ac41ec9b35b043f1e1670c/`.
It contains package verification, the preflight status and process listing,
and the subsequent QAC status and list. No serial log, fixture exchange or
packet trace exists for this attempt. The task-local runner
`tools/navhttps31_guest.py` passed syntax validation and exercised package
verification and the blocked preflight. Its admitted execution path remains
unverified.

## Guest coverage

| Scenario | Result | Evidence or remaining work |
| --- | --- | --- |
| A | BLOCKED | Six-response chain, repeated randomized order, signatures and nonce derivation need guest and reference verification. |
| B | BLOCKED | Wrong nonce, bad signature, unknown key, missing response, wrong order, replay, causal inconsistency, excessive uncertainty, expired or invalid delegation, duplicate operator and stale evidence need guest decisions. |
| C | BLOCKED | Production policy, time and TLS lease rejection need guest observation. CRL gate, unchanged guest clock and reboot lease invalidation remain unobserved. |
| D | NOT_RUN | Scoped CRL issuer, scope, signature, coverage, GOOD, REVOKED and unavailable or invalid cases need a bounded guest scenario. |
| E | NOT_RUN | Exact G5 candidate, hostname and chain rejection, controlled HTTP 200 and lease invalidation need the applicable controlled guest scenarios. |
| F | NOT_RUN | Restricted-root callback rejection with unavailable SCT enforcement needs a guest scenario. |

No guest cases passed or failed in this attempt. Guest work stopped at QAC
occupancy. The existing production gates and certificate verification were
unchanged. The unapproved policy still requires three independent operators.
Simulated operators provide no production authenticated time. The system clock
was not set by this work. Guest clock behavior was not measured.

## Build and hosted results

No production source changed, so no fresh build or hosted regression run was
required. NAVHTTPS30's recorded ordinary and qualification builds passed.
Its hosted results include Roughtime 124/124, NAVHTTPS 106/106, strict Ed25519
238/238 in both modes, HTTPS contract 7/7, NAVHTTPS19 40/40, NAVHTTPS21 12/12,
NAVHTTPS23 11/11, and 286 loopback-only hosted Navigator checks. The historical
logs remain under `out/navhttps30-guest-qualification`.

## Remaining blocker

Wait for the verified QAC owner to finish and QAC to grant exclusive admission.
Then recheck status and the exact package hashes before running A–C. D–F need
their controlled guest scenarios and separate evidence. Production time
authorization, production TLS and CRL authorization, and public HTTPS must
remain disabled throughout.

## Retry after the checkout advanced

The branch advanced to `0a6ee9cecc50022b84d6ed8d2ece4cdd490c49ce`.
That commit records a separate live qualification using a different kernel.
The retry retained the original NAVHTTPS30 package specified above. Its
source input record was checked against current files and the exact recorded
bytes of two changed files from `ac70d7ec5508eda42356c1856a56a21a0ba327f1`.
The original package, loader and kernel hashes matched. No rebuild occurred.

QAC initially reported zero reservations. Before the launch request, the
second check reported reservation `891e89514c15452c833a3b554fa16c25`,
verified owner PID 14236 and managed QEMU PID 19324 for a separate S22R43
session. The retry stopped. The controlled fixture had reported readiness and
was terminated by its owning runner, with no exchanges recorded. No QAC run
was requested and the other session was untouched. The cleanup check still
showed that session running.

Retry evidence is in
`out/navhttps31-guest-qualification/875000e219324286bc1fd2016ff1c429/`.
All A–C remain BLOCKED and D–F remain NOT_RUN. No guest serial or packet trace
was produced. Production authorization and I219-LM tracking remain unchanged.
