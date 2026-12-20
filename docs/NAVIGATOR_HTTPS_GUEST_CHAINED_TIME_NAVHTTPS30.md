# NAVHTTPS30 — Isolated builds and guest qualification

This records the earlier blocked attempt. The subsequent managed guest results
are in [NAVHTTPS30 guest qualification](NAVIGATOR_HTTPS_GUEST_LIVE_NAVHTTPS30.md).

**Outcome B — package prepared and verified, guest acceptance pending.**
The EFI defect is repaired. QAC reported recovery required before admission,
so no guest was launched. Production time, TLS leases, the production CRL time
gate, general G5 trust and public HTTPS remain disabled.

## Repository and baseline

The repository was `D:\dev\guideXOSServer_NAVIGATOR_GENERAL` on
`NAVIGATOR_GENERAL_IMPROVEMENTS`. The requested `8deeb3e2` was an ancestor
of the starting HEAD `fa619614196b186d20105da6e5fd7a0fb370c383`.
The intervening commit enforces the per-response uncertainty limit in the
accepted NAVHTTPS29 coordinator and its hosted checks. Two host-diagnostics
commits, `1733b0b1` and `ba612553`, appeared during this work. Their
changes and the 23 pre-existing modified libsodium files were retained.
The ignored Mbed TLS trees, recovery evidence, prior qualification outputs,
untracked Python cache and unrelated worktree files were left in place.
The concurrent host report records a separate overwrite of 102 untracked
NAVHTTPS25 generated files and the lack of verified original bytes. Its
inventory and recovery evidence remain available in that report.

## External incident

NAVHTTPS29 reported 180 overwritten `.o` and `.d` files in `D:\obj`
after an empty build-directory expansion. The read-only inventory is
`out/navhttps30-guest-qualification/evidence/external-obj-inventory.csv`.
It records each full path, size, SHA-256 and UTC modification time. The
90 object/dependency pairs are consistent with a Navigator/Mbed TLS build.
The comparison in `external-origin-comparison.json` found 89 matching
relative paths and hashes in the preserved NAVHTTPS29 QAC build. This
identifies the apparent replacement build, not the prior owner.

No verified pre-incident originals were found in the available local
manifests and artifacts. The overwritten original bytes cannot be recovered
from the replacements. The owner of the original object tree remains
unestablished. The read-only `external-bin-inventory.json` records
`D:\bin\kernel.elf`, 2,882,416 bytes, modified 2026-12-06 01:31:29 UTC,
SHA-256 `809d0a69880ad67030eae850073f6532080c0ce59be5c3349572402bb3e6bdec`.
It predates the incident. No matching historical hash was found, so its
integrity and provenance are unproven. An incremental link using the
overwritten tree could consume mixed objects.

The owning project should identify its source revision, configuration and
toolchain from its own manifests, rebuild into a new owner-controlled
directory, compare outputs and obtain owner approval before any recovery.
No build, restoration or deletion was performed in `D:\obj` or `D:\bin`.

## Isolation and EFI repair

The kernel Makefile rejects empty and redirected output paths before
including dependency files. `tools/build_output_guard.py` checks resolved
absolute paths and rejects symlinks and Windows reparse points. The
NAVHTTPS30 profile also fixes each output path beneath
`out/navhttps30-guest-qualification/build/{ordinary,qualification}`.
The build wrapper supplies explicit paths, cleans build-related environment
overrides and isolates temporary files. The smoke runner validates its
artifact and kernel-build directories. Negative checks rejected empty
`BUILD_DIR` and `D:/obj` before compilation.

The NAVHTTPS29 runner expected `ESP/EFI/BOOT/BOOTX64.EFI` and copied an
existing loader from the default ESP or an explicit loader path. Its
kernel build did not produce that loader. The default source was absent,
so staging stopped before admission. The accepted Recovery2/NAVHTTPS24
procedure builds the separate `guideXOSBootLoader.vcxproj` UEFI project
and stages the resulting x64 EFI application alongside the kernel ELF.
The isolated MSBuild profile uses checked-in loader headers, explicit
`OutDir` and `IntDir`, and the project's NASM handoff target. No kernel
executable was renamed to an EFI image.

The build selects the qualification feature flags before compiling the
kernel. The deterministic package procedure stages the loader, qualification
kernel, startup script and controlled FAT32 runtime image. The latter contains
the fixture CA, controlled HTTPS policy and unapproved source-policy manifest.
The package also inventories the fixture inputs and source-policy copy.
The bounded read-only verifier checks the file hashes, x64 PE/EFI subsystem,
ELF architecture, PE import directories, FAT32 contents, source inputs and
production authorization defaults. The QAC input is a separately verified
copy. The source record covers 524 dependency and loader inputs.

| Artifact | SHA-256 |
| --- | --- |
| Package manifest | `4e620431181f34d4b0c0db8a91f1922e611ee5844ac3d34afd1166398bf7f8e9` |
| Source inputs | `e78acd8aa7d94b3447ebe15f329272d5723048f409035791289ab60d0c2d73a1` |
| BOOTX64.EFI | `82802425dcf56e4c3a1322247e75023302b800549544c1d9bdbf9f94d8f70afd` |
| Qualification kernel ELF | `63bfbca3a4957f652d8e61efb77362f319e58935a489edcb08516ee7beaf6168` |
| Qualification kernel PE | `102ea87fe67fdc2d7e62a263f33f02d4f8196feffff1b16f1785e4ec3da7428b` |
| Ordinary kernel ELF | `7513724abc45e412e9b9aa69a943db14f880e50059318b52b8238bfc3b0a9a7f` |
| Ordinary kernel PE | `e1ba2d2c6ed50395c9c2597e08a43e0e5419680c94a96d40a56b7078f6d779f3` |
| RAM disk | `86e8236abcc3f14f085411ff054d13f7c65de27d91569d06d2b51e8f0e0f98dd` |

The build records HEAD ba6125530190a6959ce0be4466b097b34f626dbe and the working-tree input hashes. The complete inventories and configuration are in
`out/navhttps30-guest-qualification/package/manifest.json` and
`evidence/source-inputs.json` beneath the same output root. Initial
packages and builds were retained separately. Both fresh AMD64 builds
passed. Both link the existing coordinator. The guest diagnostics are
linked only in the qualification profile. PE import, bound import, IAT and
delay-import directories are empty. ELF undefined-symbol sets match the
NAVHTTPS29 recheck, with 19 ordinary and 20 qualification entries.
`evidence/binary-check.json` records symbols and section headers. Fixed
transcript and workspace bounds are inherited from NAVHTTPS29. Runtime
stack high-water usage remains unmeasured without guest execution. Static disassembly showed local stack allocations of 0x3c8 for the guest checker, 0x868 for the coordinator and 0x968 for the agreement evaluator, each with eight saved registers. These are individual frames, not a total call-chain bound.

## Fresh hosted results

| Check | Result |
| --- | --- |
| Roughtime | 124/124 |
| NAVHTTPS Python suite | 106/106, including three new fixture tests and the host report test |
| Strict Ed25519 | 238/238 hosted and 238/238 freestanding |
| HTTPS qualification contract | 7/7 |
| NAVHTTPS19 Name Constraints | 40/40 |
| NAVHTTPS21 distrust-after | 12/12 |
| NAVHTTPS23 G5 candidate | 11/11 |
| NAVHTTPS24 candidate and NAVHTTPS25 scoped CRL | 6 and 20 Python checks respectively, passed |
| Clock assurance, secure random, trust profile | Passed |
| DNS | 13 protocol scenarios and 6 controlled fixture checks |
| UDP/socket bounds | 6/6 |
| TCP/IPv4 attribution and cleanup | Passed |
| Hosted Navigator | 286 checks passed in a loopback-only build |

The standard hosted smoke includes two public-origin HTTPS checks. An
isolated test copy omitted those checks and restricted HTTP requests and
redirects to loopback. The first smoke lacked the runtime font and icon
assets and failed 25 checks. The recheck supplied those assets and passed.
No public-origin HTTPS was requested. Logs are in
`evidence/hosted-recheck` and `build/hosted-smoke` under the output root.
Earlier failed harness attempts are retained.

## Guest A–F and QAC

QAC was online with zero QEMU processes and one recovery-required reservation
(`a8fb667bd6e2476f83511e107fa0e64f`). The recorded owner PID 11064 had
exited. The coordinator reported uncertain reservation ownership after
restart. The reservation was left for its owner or QAC recovery procedure.
The runner verified the package and copied input, then stopped before
requesting admission. No QEMU process or reservation was created or stopped.
See `evidence/qac-preflight.log` and `evidence/qac-input-verification.json`.

* **A — pending.** The qualification kernel calls the existing coordinator.
  Three explicitly labeled test identities and keys serve six responses.
  The coordinator randomizes the first pass and repeats that order on the
  second pass. The serial diagnostic emits per-step hashes, nonces, random
  inputs and intervals. The loopback fixture logs full packets, and a separate
  reference verifier checks the chain and signatures. No guest transcript
  exists yet.
* **B — pending.** The bounded fixture covers wrong nonce, signature,
  unknown key, missing response, wrong order, replay, inconsistent intervals,
  excessive uncertainty and invalid or expired delegation. The guest also
  checks duplicate operator configuration and expired evidence. Hosted
  fixture tests passed. Guest rejection decisions remain unobserved.
* **C — pending.** The qualification path checks that the measurement
  cannot approve policy or time and that a TLS lease is unavailable. Guest
  observation of the CRL gate, unchanged CMOS/system time and reboot lease
  invalidation remains outstanding. Fixture identities never authorize
  production time.
* **D — pending.** Hosted scoped CRL checks passed at controlled historical
  time. A bounded runtime scenario exercising issuer, scope, signature,
  certificate/reason coverage, GOOD, REVOKED and unavailable/invalid cases
  is still needed. Historical GOOD grants no current authorization.
* **E — pending.** Fresh hosted NAVHTTPS23/24 checks passed. Run the existing
  NAVHTTPS24 G5 candidate and NAVHTTPS17 controlled HTTPS scenarios through
  QAC when available. Preserve the exact G5 fingerprint, hostname and chain
  rejection, fixture-scoped time, HTTP 200 and lease invalidation.
* **F — pending.** NAVHTTPS21's hosted callback checks passed. A guest
  scenario must drive the restricted-root callback with the SCT-dependent
  restriction unavailable and observe rejection. No new SCT verifier was
  added.

## Production boundary and next phase

The candidate source policy remains unapproved. Only SIDN Labs TimeNL and
Tanner Ryan were previously verified as public operators. Their shared
implementation and unverified infrastructure dependencies remain limitations.
No third operator was invented or sought in this phase. Three distinct
operators remain required for production policy. No production time or TLS
lease is authorized, the production CRL time gate remains closed, and public
HTTPS remains disabled.

NAVHTTPS31 should begin with owner-controlled QAC recovery, then verify the
unchanged package and capture the bounded A–C serial and fixture transcript.
Run D–F using the applicable controlled scenarios and retain their evidence
separately. Review any actual guest failures before changing the coordinator.
Production source-policy approval and public HTTPS remain outside this scope.
