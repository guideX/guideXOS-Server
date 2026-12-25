# INPUT3D R17R11 — NIC DMA Admission and Safe Qualification

**R17R11_HOST_QUALIFIED_GUEST_PENDING**

The restricted requester policy, hosted qualification, AMD64 kernel/UEFI build,
authenticated policy metadata, and a structurally verified ISO are complete.
No guest was launched: QAC had an active managed acceptance reservation, which
was left untouched. Guest evidence is pending. Gate E, the physical boot hold,
and the INPUT2 / INPUT3 phase marker remain unchanged.

## Provenance and candidate

The task began in `D:\dev\guideXOSServer_MODERN_INPUT` on branch
`MODERN_INPUT` at checkpoint `afcbce719b0eb3730a5b49f7fd05605832bcd37f`.
The tracked tree was clean, the branch already contained one local commit not
on the remote, and `git fsck --connectivity-only --no-reflogs` reported no
connectivity errors. Dangling objects and all existing qualification outputs
were preserved. R17R9 remains refused by its existing host runner and was not
used as this candidate.

The candidate build source commit is
`ca97d31b4fda03af845f53bb8d51b6933590d704`. The ISO and its manifest are in
`out/input3d-r17r11-candidate-worktree-final/dist/`:

| Item | Value |
| --- | --- |
| ISO | `guideXOS-INPUT3D-R17R11-NIC-Restricted-QAC.iso` |
| Size | 91,293,696 bytes |
| SHA-256 | `6874070fdbb180abbe5851ea13ae1a83072ec86d219b83e7a30eee90641b374c` |
| Embedded kernel SHA-256 | `23825dc931eda03900bbc03fa0dc22d48c1a6fb0f9c1b89bf753496f79fa8193` |
| UEFI loader SHA-256 | `a2fd19d775c8d0a0e6f233d8a61c93834e9d6aa06fc236ec73ad9ec18d5854e8` |
| Ramdisk SHA-256 | `264209868906e907793123c786aea1f5ac8852a2e8ce90ca42817d4de5dc22f9` |
| Embedded build-identity SHA-256 | `1be5e454e0ca289c791dab21c3f0854d6fe79e926804944423bf8b501f154ae7` |
| Requester policy | `INPUT3D-R17R11-RESTRICTED-DENY-ALL-NIC`, version 1 |
| Requester-policy SHA-256 | `3fc22aa57df521e65376f4339f9a141267030601bc35cddb848c173028cba455` |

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

`tests/test-input3d-r17r11-policy.ps1` passed 22 policy and source-order
checks, including denial before reset, descriptor programming, engine
activation and send, DHCP suppression, fallback suppression, and rejection of
incompatible candidate policy. The actual release manifest passed the R17R11
candidate-policy preflight. `scripts/test-release-iso.ps1` passed against the
final ISO and manifest and did not launch a guest.

## QAC and guest evidence

The read-only QAC census on 2026-12-25 reported coordinator 2.0.0 online,
one active managed acceptance reservation, one QEMU child, and no queued or
blocked reservations. The active `guideXOSServer · acceptance` reservation
was `71a542098cf24d97b50f979339658d93` (QEMU PID 32056, owner PID 24216).
It was left untouched. No R17R11 QAC runner was invoked and no candidate
reservation or guest was created.

There is no guest evidence for this candidate. Independent exclusive boots,
software serial checks, QMP evidence, and any device instrumentation remain
pending. `hardwareAbsenceProven` is false and inherited device quiescence is
unknown. Outcome A is not claimed. The current outcome is
**R17R11_HOST_QUALIFIED_GUEST_PENDING**.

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
