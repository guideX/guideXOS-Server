# NAVHTTPS30 — Host diagnostics and QAC qualification

**Outcome C — NAVHTTPS30_GUEST_QUALIFICATION_BLOCKED.** Two public operators
verified on the host. QAC remained in recovery-required state, so no guest
was admitted. Production time, TLS leases, CRL time authorization and public
HTTPS remain unapproved.

## Repository and preservation

The starting branch was `NAVIGATOR_GENERAL_IMPROVEMENTS` at
`fa619614196b186d20105da6e5fd7a0fb370c383`. The requested commit was HEAD
and its ancestry check passed. The local upstream comparison was 0 ahead,
0 behind. `git fsck --connectivity-only --no-dangling` returned 0.
`git ls-remote origin refs/heads/NAVIGATOR_GENERAL_IMPROVEMENTS` returned
128 with SSH public-key authentication denied. The live remote tip remains
unknown. No push, credential change, Git configuration change, reset, clean,
stash or branch switch was performed.

The 23 pre-existing libsodium working files matched their independent
copies byte for byte at the preservation check. The initial inventory contained
21,792 untracked files. Recovery evidence is in
`D:\dev\NAVHTTPS30-recovery-20261220-01`, including the tracked binary
patch, working-file ZIP, status and inventory. Additional changes to
`kernel/Makefile`, `kernel/core/main.cpp`,
`scripts/test-navhttps23-digicert-offline.ps1` and new NAVHTTPS30 files appeared
during the assessment. They were left untouched and excluded from this
host-diagnostics commit.

The first combined NAVHTTPS test invocation used the historical default
output directory and rewrote 102 generated files under
`out/navhttps25-20261201`, including synthetic certificates and CMake files.
No original bytes were backed up for those untracked files. The initial
inventory and `rewritten-untracked-incident.json` in the recovery directory
record their original sizes and modification times and current hashes.
[The affected path inventory](evidence/navhttps30-rewritten-artifacts.json)
is also retained with this report.
Other generated copies were found, but their identities differ. No verified
originals were available for restoration. Shadow-copy inspection required
elevated privileges and was not performed. The test now defaults to a
unique temporary directory; the explicit `NAVHTTPS25_OUTPUT_ROOT` option
remains available for isolated evidence. The combined suite was rerun with
that option pointing to a new directory.

## Public operators

The [SIDN Labs page](https://nts.time.nl/) and
[Tanner Ryan page](https://time.txryan.com/) published the same keys and
UDP endpoints as the NAVHTTPS29 candidate. Fresh host probes verified
signatures, nonce binding, Merkle proofs, endpoint attribution and bounded
delay for both. The four-response chain repeated the randomized order,
derived each subsequent nonce from the complete prior response and fresh
randomness, and passed pairwise causal checks. The offline test revalidated
the transcript and rejected replay. See
[recorded packets and evidence](evidence/navhttps30-host-operators.json).
The original CRLF capture has SHA-256
`20b75d1b051afbce12807a4d83c78071310bc5cb190181724a98e78fff907b01`.
The Git blob's LF-normalized bytes have SHA-256
`61a08c541a002c582ee2ae7cc1d46b0bff8568797ed3e84cb3fbc643bae35114`.
These are host diagnostics with two operators and four chained responses.
The production coordinator still requires three distinct operators and six
responses.

Administrative identities and keys are distinct. SIDN publishes use of
Tanner Ryan's implementation, creating software correlation. Tanner's
service identifies OVH hosting and stratum-two synchronization. Separate
hosting, key custody, rotation procedures and upstream-clock independence
have not been audited. SIDN describes the service as experimental, and
Tanner offers no uptime or accuracy guarantee.

[Cloudflare's documentation](https://developers.cloudflare.com/time-services/roughtime/recipes/)
publishes a key and endpoint. Two bounded v1 UDP probes to
`162.159.200.1` and `162.159.200.123` timed out. The
[Aiden service](https://timeservices.aiden.lgbt/) advertises RFC 10049
but has no published key. [Roughtime.se](https://roughtime.se/) advertises
draft 19. The [int08h page](https://int08h.com/post/public-roughtime-server/)
documents a historical endpoint and key, and current final-v1 interoperability
was not established. None was counted as a third operator. The
[RFC 10049](https://www.rfc-editor.org/rfc/rfc10049.html) measurement
requirements remain the acceptance boundary.

## Fresh offline results

All commands below returned 0 unless stated otherwise. Logs and generated
images are in `out/navhttps30-20261220-01/`. The
[run manifest](evidence/navhttps30-run-manifest.json) records commands,
exit codes, artifact sizes and log hashes.

| Command | Result |
| --- | --- |
| `python -B -m unittest discover -s tests -p 'test_roughtime*.py' -v` | PASS, 124/124 |
| `NAVHTTPS25_OUTPUT_ROOT=<new isolated directory>` then `python -B -m unittest discover -s tests -p 'test_navhttps*.py' -v` | PASS, 102/102 before the new offline report test |
| `python -B -m unittest discover -s tests -p 'test_navhttps*.py' -v` with the repaired default | PASS, 103/103 |
| `python -B tests/test_ed25519_strict.py` | PASS, 238 hosted and 238 freestanding, zero failures |
| `python -B -m unittest discover -s tests -p 'test_navhttps30_host_report.py' -v` | PASS, 1/1 |
| `python -B -m unittest discover -s tests -p 'test_navhttps25_revocation.py' -v` | PASS, 20/20 with the repaired default output isolation |
| `python -B scripts/qualify-navhttps30-operators.py --output out/navhttps30-20261220-01/operators-final` | PASS, 2 individual and 4 chained responses |
| `scripts/test-navigator-https-qualification-contract.ps1` | PASS, 7/7 |
| `scripts/test-navhttps19-name-constraints.ps1 -BuildDir <new directory>` | PASS, 40/40 |
| `scripts/test-navhttps21-distrust-after.ps1 -BuildDir <new directory>` | PASS, 12/12 |
| NAVHTTPS23 CMake/Ninja verifier build and invocation using the pinned fixture inputs | PASS, 11/11 |
| `scripts/test-clock-assurance.ps1`, `scripts/smoke-secure-random-contract.ps1` | PASS |
| `scripts/smoke-dns-resolution.ps1` | PASS, 13 protocol and 6 fixture checks |
| `scripts/smoke-udp-wire-bounds.ps1`, `scripts/smoke-tcp-connect-cleanup.ps1` | PASS |

The full public-origin Navigator smoke was omitted to keep public HTTPS
disabled. The historical CRLs were tested at their scoped fixture times.
The leaf CRL's recorded nextUpdate was December 8 and does not establish
current freshness. Hosted results cover signature, order, nonce, replay,
causal conflict, uncertainty, duration and fail-closed policy cases.

### Build identities

Both AMD64 profiles linked the NAVHTTPS29 coordinator. The ordinary and
qualification builds used separate fresh directories with
`mingw32-make -C kernel ARCH=amd64 BUILD_DIR=<absolute profile directory> SHELL=cmd.exe -j4`.
The qualification profile additionally supplied
`EXTRA_CFLAGS=-DGXOS_NAVIGATOR_HTTP_SMOKE_ACTIVE -DGXOS_NAVIGATOR_TLS_CAPABILITY_CONTRACT_NEGATIVE_TEST_ACTIVE -DGXOS_KERNEL_TEXT_WRITE_GUARD -DGXOS_NAVHTTPS13_GUEST_QUALIFICATION_ACTIVE -DGXOS_NAVHTTPS15_GUEST_QUALIFICATION_ACTIVE -DGXOS_NAVHTTPS16_GUEST_QUALIFICATION_ACTIVE -DGXOS_NAVHTTPS17_GUEST_QUALIFICATION_ACTIVE -DGXOS_NAVHTTPS29_GUEST_QUALIFICATION_ACTIVE`
as one argument. Both PE images are AMD64 with zero import, bound-import,
IAT and delay-import directories.

| Artifact | SHA-256 |
| --- | --- |
| Ordinary ELF | `163859b666d69fc1ba14fbbf166f80e31f0c9159bcb48ec90e71dd48426c7fa6` |
| Ordinary PE | `5aaa6ca19e21ff9e5d32473bb0bd1743c4cbd8c2a069196b83478d414c56d5fc` |
| Qualification ELF | `074b4f0ec02fa81c8afa47a375498b8a2ade11c632f1244773a483aed678e6dd` |
| Qualification PE | `79f58d0b7434b443a21d1c0224f942e2eae1b75d435013d388ca6a4441da121e` |
| UEFI loader | `01ec0a06e55794ba4e9e7527ecde5e68ec5a1a56bb293de9093235a1a39e5ff2` |

The first isolated MSBuild loader build returned 1 with unresolved
`__chkstk`. A fresh isolated retry of
`guideXOSBootLoader/guideXOSBootLoader.vcxproj` in Debug x64 with
process-local `CL=/Gs9999999` returned 0. The resulting AMD64 image has
EFI application subsystem 10 and zero import directories. Its boot
compatibility has not been verified.

The Roughtime, NAVHTTPS and Ed25519 log hashes respectively are
`19a37f79f3e888e5df768ec8a6754375f7341958a5d24d5edc62b302e488b414`,
`b7321a4e64acad41a0b987e04d21de867faf2236540779ce157d6393e11763b8`
and `968ca6f22dc13f71133595d195b73393911997acec978fc3be1cfc020de89b41`.

## QAC and authorization

Read-only `qac status`, `list`, `queue` and `inspect` returned 0.
QAC 2.0.0 reported zero QEMU processes and one blocked acceptance
reservation, `a8fb667bd6e2476f83511e107fa0e64f`, owned by PID 11064
with owner liveness Exited and state Recovery Required after coordinator
restart. This is a pre-existing reservation. It was not cancelled,
released or modified. No NAVHTTPS30 reservation or guest process was
created. Guest boot, networking, clock, live exchanges, controlled guest
negatives, shutdown and reservation release are **BLOCKED / NOT RUN**.
There is no guest serial log. QAC must resolve the quarantined reservation
through its authorized recovery procedure before a managed guest run.

The coordinator's three-source configuration validation, six-response
ordering, nonce chaining, signature verification and causal rejection
remain in force. The unapproved candidate cannot issue a production time
lease. CRL time authorization remains closed without authenticated time,
and public HTTPS remains disabled. No trust anchors or validation rules
were changed.

Production authorization still requires a third independently administered
operator with a published bound key and verified v1 endpoint, review of
key lifecycle and correlated dependencies, a signed and rollback-safe policy
update mechanism, an accepted six-response live transcript, cross-boot
rollback protection, separately authorized time and TLS leases, current
CRL coverage and boundary checks, and independent public HTTPS release
gates. The current guest must then pass QAC-exclusive boot, network,
clock, transcript and negative-case checks with verified shutdown and
reservation release.
