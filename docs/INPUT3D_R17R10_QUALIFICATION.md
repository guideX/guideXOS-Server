# INPUT3D-R17R10 qualification

**R17R10_RUNTIME_EVIDENCE_PARTIAL**

Two independently admitted QAC runs booted the authenticated R17R9 image.
Both were marked degraded. Accepted exclusive boots remain **zero**. Physical
boot hold and Gate E remain closed. No production runtime changes were made.

## Provenance

Starting HEAD e7b899080fb90d04995a958ea02f3873ab8597aa on MODERN_INPUT.
The tracked tree was clean at preflight. Ignored files were retained.
Git fsck reported no integrity errors. Fresh SSH remote verification failed
with Permission denied (publickey), so remote synchronization is unverified.
No credentials or history were changed.

The original dist/guideXOS-ModernInput-INPUT3D-R17R9-FirmwareResources-WP-QAC.iso
is 91,293,696 bytes with SHA-256
daf279d88c5e39b29249616dc0c2cf479a849cefa1da32961212d48837c5f6cd.
The static verifier passed ISO9660, UEFI El Torito, FAT32 and all 12 embedded
files against the companion manifest without launching a guest. Source revision
688bc5d66168e8b3a01cc88a8bfbafa1d9666096 was available as a Git commit.
Packaging used a modified build identity in an isolated worktree, as recorded
in the manifest. BootInfo v5 carries resource section v1. Compile flags were
GXOS_INPUT3D_DIAGNOSTICS=1 and GXOS_INPUT3D_SKIP_PCI_AUDIO=1.

| Embedded input | SHA-256 |
| --- | --- |
| BOOTX64.EFI | 675b29747e64e1a7c986f2bbfb5bfd5410aad44326d98f6c52259f8970c910ee |
| kernel.elf | 3ad367cdaa04b0f71740245d6c4027435b49be617511d3209f7a6773268ae324 |
| ramdisk.img | 9063e2ec738915f2eead944da30139a8b5a9a95224e7c1eecb9088731d0671b9 |
| EFI FAT32 image | 2b4a0405a5b0fc3346901d40f83f9c9639a581e6e2c48b2c41b814c734708140 |

ESP/build-identity.txt was preserved at SHA-256
97ce22c77e0fc1b3e5c20f9764f9e26ce3597365e5a5defb62ea82f767072218.
No replacement ISO or production build was needed.

## QAC diagnosis

QAC 2.0.0 was online, PID 12164. Preflight and postflight showed no QEMU,
reservations, queued requests or blocked sessions. Admission was granted for
each run. Both children were registered, ran, exited with code zero and
released their reservations. During both runs the coordinator classified the
registered child as unmanaged and degraded the grant.

| Run | Reservation | Child PID | Owner PID | Result |
| --- | --- | --- | --- | --- |
| Boot1 | c1995a6b94634568a9d3bfd67a2cf1ff | 31720 | 22204 | Functional, degraded |
| InputProbe | 28c6bfb9bc6340cd94a71633cd7c71e4 | 24108 | 18916 | Functional, degraded |

The first child started at 23:02:06.7622232 UTC. Its executable and parent
matched the registered identity. Inspect reported Running with the same
start time and executable while list reported zero reservations and labeled
that same PID and start time unmanaged/foreign. The second run reproduced
the degraded warning. See out/input3d-r17r10/runs for timestamps, command
lines, inspect/list samples, QMP identity, serial logs and release messages.

The QAC source in Reservations.cs orders active entries first, then takes
the last 200 entries. With a full terminal history this drops active entries
from GetReservations. CoordinatorServer.ClassifyQemuProcesses uses that
presentation list to establish ownership, so a registered child can become
foreign in the census. This source defect explains the observed omission.
The historical R17R9 census showed the same PID, path and start time as
the registered child, and zero listed reservations. A transient launch
registration race is also possible, but cannot explain sustained omission.
No evidence establishes an interfering foreign guest. Polling alone cannot
prove uninterrupted exclusivity.

The QAC owner should make ownership classification use the complete active
registry independently of any bounded display history, and bound terminal
history separately. Add regression coverage with over 200 terminal entries
and a running child, matching PID, start time and executable, plus reuse and
foreign-process cases. Requalify the deployed coordinator under its own
owner authorization. No QAC source, process, journal or priority was changed.

## Runtime gate matrix

Both boots used QEMU 11.0.0 v11.0.0-12122-ga4bb4b10c9, q35, 1024 MiB,
EDK II, Intel IOMMU and qemu-xhci, headless display and read-only ISO.
QMP query-name bound each endpoint to a unique guest name. QAC logs and
process samples identify the direct child and command line. Exclusive
contract evidence failed and both runs remain unaccepted.

| Gate | Evidence |
| --- | --- |
| A | Degraded, withheld |
| B–C | Exact ISO, UEFI loader and native main loop observed |
| D–F | Seven firmware handles, queries and records, zero rejected; seven EDK alignment descriptors; native accepted seven and revalidated AHCI BAR |
| G–I | Read-only uncached NX mapping, generation and lease in source; runtime AHCI mapping generation 1 and RETIRED. Late lease, stale token and failure paths hosted only |
| H | 8086:2922 BAR5 81084000 extent 1000, CAP C0141F05, GHC 80000000, PI 0000003F, VS 00010000, six ports. CAP2 and BOHC defaults are unsupported here |
| J | Valid DMAR, one DRHD at FED90000, IVRS absent, service observations bound to generation. xHCI service route unsupported while separate VT-d diagnostic resolved a candidate |
| K | VTD_TRANSLATION_DISABLED_MAPPING_UNAVAILABLE, firmware handoff and drain unknown, DMA blocked. Root not configured and translation disabled in read-only diagnostics |
| L | Desktop event loop active. InputProbe delivered PS/2 A to Notepad. Native USB HID and pointer interaction remain unqualified |
| M | Same hash and topology, matching resource and DMA refusal milestones |
| N | Both QMP quit, child exit zero and matching reservation release. Postflight clean |

## R17R6 debt and lifetime audit

R17R6's original image and R17R8 boots remain separate historical evidence.
R17R9 adds runtime handoff, read-only service observations and generation
markers. The service implementation serializes registry updates and checks
epoch and requester generation on revalidation. Software buffer allocation
and domain association are covered by hosted service and ownership tests.
The current guest does not establish live buffer ownership or hardware
domain association. Explicit generation fault injection, domain association
and buffer lifecycle remain hosted-qualified only. No R17R6 formal acceptance
is inferred from these boots.

Firmware descriptors are freed before ExitBootServices and the bounded
inline handoff is copied and validated by the kernel. Resource matching checks
identity, class, BAR and extent. Scoped AHCI access checks bounds, epoch,
identity and BAR before reads. The lifetime object has eight bounded slots,
nonblocking atomic exclusion, serial tokens and reference checks. Retirement
rejects new leases and unmap follows drain. Failed unmap quarantines the
address. A failed begin/acquire after mapping can leave lifetime state
unavailable and is handled conservatively; the observer is serialized and
no raw mapping pointer is published by this path. Repeated retirement and
stale tokens are rejected. Device disappearance and BAR changes invalidate
subsequent access. Physical change between validation and read remains a
limitation. Mapper unmap can partially progress on failure, so quarantine
must remain in force. Local TLB invalidation assumes the current
single-processor design. SMP shootdown and hostile kernel callers remain
outside the qualified contract. No live retirement failure was induced.

## Tests and builds

Reexecuted existing hosted binaries successfully. R17R4 977, R17R5 27,
R17R6 71, R17R7 443, R17R8 33 and R17R9 117. Ownership model 81,
VT-d offline image 52 and qualification 48, DMAR 92, xHCI 330,
USB controller PASS, HID 27, keyboard 56, input manager 25 and diagnostics
163. QAC policy 17. Python discovery ran 10 tests with two skipped after
the new evidence tests. The new evidence validator passed two test methods with 14 rejection cases. It tests valid and rejected
envelopes, including identity reuse, stale samples, missing cleanup,
historical evidence and degraded grants. It is an offline model and grants
no admission. Logs are under out/input3d-r17r10/hosted.

No production source changed, so prior UEFI and isolated AMD64 build results
were retained without rebuilding. No physical testing occurred. The phase
marker remains INPUT2 / INPUT3. See the requester matrix for Gate E blockers.

## Next scope

After the QAC owner fixes and deploys the classification issue, repeat two
independent admissions with matching identity and nondegraded evidence.
Then qualify device-specific ownership and draining, followed by remapping
and isolation in a separately authorized phase. No live handoff, translation
or native xHCI DMA is authorized. PHYSICAL_BOOT_HOLD remains active.

