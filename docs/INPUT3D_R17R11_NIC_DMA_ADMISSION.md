# INPUT3D R17R11 — NIC DMA Admission and Safe Qualification

**R17R11_HOST_QUALIFIED_GUEST_PENDING**

The restricted requester policy, hosted qualification, AMD64 kernel/UEFI build,
authenticated policy metadata, and a structurally verified ISO are complete.
One corrected-candidate QAC boot reached the kernel and recorded denial before
the E1000 reset, with no forbidden software markers. QAC then marked the run
degraded because its process census was incomplete. No accepted exclusive
guest boot is claimed. Gate E, the physical boot hold, and the INPUT2 / INPUT3
phase marker remain unchanged.

## Provenance and candidate

The task began in `D:\dev\guideXOSServer_MODERN_INPUT` on branch
`MODERN_INPUT` at checkpoint `afcbce719b0eb3730a5b49f7fd05605832bcd37f`.
The tracked tree was clean, the branch already contained one local commit not
on the remote, and `git fsck --connectivity-only --no-reflogs` reported no
connectivity errors. Dangling objects and all existing qualification outputs
were preserved. R17R9 remains refused by its existing host runner and was not
used as this candidate.

The final candidate build source commit is
`d1a2f67eaed41e7504fcc65b584f0dfcab2649ff`. The ISO and its manifest are in
`out/input3d-r17r11-candidate-worktree-final/dist/`:

| Item | Value |
| --- | --- |
| ISO | `guideXOS-INPUT3D-R17R11-NIC-Restricted-QAC-CONSTINIT.iso` |
| Size | 91,293,696 bytes |
| SHA-256 | `f8da85eb4fc4cd96cc52c51ee99e4577d511cd033625bc6dbfc4662a667d67c8` |
| Embedded kernel SHA-256 | `2e63c7010d565a9e67b1c2564864012617571aada4167e3a95a2637147cc83af` |
| UEFI loader SHA-256 | `213562c2f23d2ccfa2d6bf2b3b5b3d0242d56bce978062e5e240696d712c7387` |
| Ramdisk SHA-256 | `264209868906e907793123c786aea1f5ac8852a2e8ce90ca42817d4de5dc22f9` |
| Embedded build-identity SHA-256 | `c75461117e827d8bd85255116e992ebceb285033b18c18bea48df0126a657f45` |
| Requester policy | `INPUT3D-R17R11-RESTRICTED-DENY-ALL-NIC`, version 1 |
| Requester-policy SHA-256 | `aa0d44bb6145d57f82a1d54b1aa555c4cf5127d65919e53c7c19a6894cee9a0d` |

The build flags are `GXOS_INPUT3D_DIAGNOSTICS=1`,
`GXOS_INPUT3D_SKIP_PCI_AUDIO=1`, and
`GXOS_INPUT3D_R17R11_NIC_RESTRICTED=1`. The canonical AMD64 build completed
in an isolated worktree with the UEFI loader. This host's MinGW make invokes a
POSIX shell while the Makefile otherwise selects Windows `if not exist`
commands; the build used `OS=Linux` and `MAKEFLAGS=LD=ld` so the shell and
installed linker matched the makefile commands. ISO packaging then used the
release script's validated prebuilt ESP input path. Static release verification
passed against the final ISO and companion manifest: 13 embedded ESP files,
FAT32 boot image, and UEFI El Torito entry `0xEF`. The ISO SHA-256 was checked
again independently.

The first two guest candidates are preserved beside the final ISO. Their
QAC serial logs reported `decision=MISSING_POLICY`, so those artifacts were
superseded. The final kernel makes `build_policy()` and the stored NIC policy
constant-initialized; the freestanding kernel does not run a global C++
constructor table. The build script also passes the combined CFLAGS through
the make process environment to avoid Windows PowerShell 5.1 splitting a
space-containing native make argument.

The release manifest records `worktreeCleanAtPackagingStart=false` because
the isolated build generated tracked `ESP/build-identity.txt` and
`ESP/ramdisk.img`, plus the new `ESP/requester-policy.txt`. It lists the source
commit and hashes each embedded file. The signed-off DeveloperStudio package
used in the ESP was taken from the preserved pre-existing ESP because the
repository's current Apps payload does not match the build script's required
signed-off ELF hash; the exact packaged app manifest and ELF hashes are in the
release manifest. No files in the main working tree's ESP were changed.

## Admission and initialization audit

The policy extends the existing shared DMA policy architecture. Restricted
builds deny controller reset, PCI bus-master enable, descriptor programming,
RX/TX activation, interrupt activation, and network transmission for supported
Intel E1000 requester IDs `8086:100e`, `8086:10d3`, and `8086:153a`. Missing,
invalid, or incomplete policy and missing requester identity fail closed.
Authorized builds retain the explicit legacy E1000 policy; direct make builds
without a policy do not silently become authorized.

The BootInfo and PCI-scan paths establish the requester identity and check
admission before the first E1000 MMIO register access. A restricted denial
sets a terminal probe state, so BootInfo failure cannot retry through PCI
scan. The PCI scan reads configuration space to discover identity, but the
driver contains no PCI command-register write or bus-master enable path.
Inherited BME is not cleared or treated as proof of safety.

`init_e1000` checks before reading or writing the reset register. RX and TX
setup check before descriptor-ring MMIO programming and check again before
enabling each engine. Interrupt activation checks before reading interrupt
cause or writing the interrupt mask. The denied initialization does not reach
these paths or publish descriptor ownership. The ring arrays are statically
allocated in kernel memory; this candidate does not add a NIC allocation or
retirement mechanism. There is no shutdown/drain implementation for already
active firmware-owned hardware, so the restricted path reports inherited state
and quiescence as unknown and does not attempt an unauthorized stop/reset.

The send, receive, and interrupt paths also check admission. DHCP send,
discover, and release suppress network activity on denial; the startup path
does not retry initialization or DHCP after a terminal admission denial.
Diagnostic output includes operation, decision, requester BDF and ID,
`inherited=UNKNOWN`, and `quiescence=UNKNOWN`.

This is software-path containment. It prevents the restricted guideXOS path
from initiating the listed operations; it does not prove inherited hardware
was inactive, firmware released the device, DMA drained, or hardware isolation
was established. Absence of serial markers would not independently prove
absence of hardware activity.

## Hosted qualification and artifact checks

`scripts/run-input3d-r17r11-hosted.ps1` passed all 20 hosted executables. The
set includes missing, restricted, and authorized NIC policy modes; requester
handoff (31), AHCI observation (443), PCI resource contract (33), PCI firmware
resources (117), IOMMU manager (977), ownership model (81), service (27),
trusted ownership (71), VT-d image (52), VT-d qualification (48), Intel DMAR
(92), xHCI (330), USB controller, HID (27), keyboard (56), diagnostics (163),
and input-manager keyboard (25). The NIC cases cover repeated denial,
all six prohibited operations, unknown and active inherited-state variants,
missing requester, missing/invalid policy, authorized regression, and a failed
admission that publishes no DMA resource. Existing PCI/IOMMU/AHCI hosted suites
cover mapping retirement and failure behavior. No NIC-specific retirement of
inherited resources is implemented or claimed.

`tests/test-input3d-r17r11-policy.ps1` passed 26 policy and source-order
checks, including denial before reset, descriptor programming, engine
activation and send, DHCP suppression, fallback suppression, and rejection of
incompatible candidate policy. The actual release manifest passed the R17R11
candidate-policy preflight. `scripts/test-release-iso.ps1` passed against the
final ISO and manifest and did not launch a guest.

## QAC and guest evidence

The first read-only census found an active managed acceptance reservation and
left it untouched. A later census reported QAC 2.0.0 online with zero QEMU
processes, reservations, queued requests, or blocked sessions, so the
candidate was tried through the QAC runner.

Two superseded Boot1 artifacts booted with clean QAC release evidence but the
kernel logged `decision=MISSING_POLICY`. They produced no forbidden software
markers, but their running policy did not match the authenticated build
identity, so neither run qualifies. Both ISO files and run directories remain
preserved.

| Candidate ISO SHA-256 | Reservation / child | NIC result | QAC result |
| --- | --- | --- | --- |
| `6874070fdbb180abbe5851ea13ae1a83072ec86d219b83e7a30eee90641b374c` | `2917f05620d44c5a95cebb700a27e328` / PID 25652 | `MISSING_POLICY` | Released cleanly |
| `715f80409957a709138f4f2464556b4c3c6318a58c603740a9fe5b235c65ac1b` | `9a0b98da17fe46959866627f6687323c` / PID 27512 | `MISSING_POLICY` | Released cleanly |
| `f8da85eb4fc4cd96cc52c51ee99e4577d511cd033625bc6dbfc4662a667d67c8` | `fcdd789857364cd4bb83718578927a6d` / PID 10832 | `RESTRICTED_POLICY` | Degraded: process census incomplete |

The final `CONSTINIT` candidate's Boot1 booted and reached the kernel. Serial
evidence records `operation=controller-reset decision=RESTRICTED_POLICY` for
requester `00:02.00`, ID `8086:10d3`, followed by the kernel message that PCI
fallback and DHCP were suppressed. The runner found no E1000 initialization,
descriptor-tail, TX-completion, or DHCP-discover markers. QMP identity was
verified and quit; the QAC child exited zero and released its reservation.
However, QAC warned that its QEMU process census was incomplete and degraded
reservation `fcdd789857364cd4bb83718578927a6d` (child PID 10832). The result
records `qacExclusiveClean=false`, `hardwareAbsenceProven=false`, and inherited
quiescence `UNKNOWN`. No Boot2 was launched after the degraded ownership
result. Postflight showed QAC online and idle.

The corrected guest therefore supplies software-path evidence for the denial,
but it is not an accepted exclusive boot. No independent hardware instrumentation
proved that inherited hardware was inactive. Outcome A is not claimed. The
current outcome remains **R17R11_HOST_QUALIFIED_GUEST_PENDING**.

## Remaining ownership gaps

Gate E remains blocked. The restricted admission policy is not a firmware
handoff, quiescence, or DMA isolation contract. The inherited PCI command/BME
state, active engines, firmware ownership, outstanding transactions, effective
requester aliases, remapping-unit ownership, and hardware drain are unknown.
The matrix's VGA, xHCI, SATA, and other requester obligations also remain
unresolved. NIC containment does not authorize xHCI DMA, enable translation,
or permit physical boot. The phase marker remains `last_completed=INPUT2`,
`next_expected=INPUT3`.

Disk Manager DM38 readiness is **not established in this checkout**. The
R17R7 report refers to a separate Disk Manager checkout at commit
`0837dc4e5bf10e1c5b890c55645289633faaa516` and its
`docs/DISK_MANAGER_PHASE_DM38_PHYSICAL_STORAGE_QUALIFICATION.md` report. That
checkout/report is not present here; no DM38 files or changes were imported.

Remote synchronization was attempted without force. The local branch remains
ahead of its configured remote; SSH authentication did not permit an ordinary
push. No remote history was changed.
