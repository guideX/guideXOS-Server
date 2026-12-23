# Shared IOMMU ownership architecture

## R17R4 bounded foundation

`kernel/core/include/kernel/iommu_manager.h` now provides a caller-owned,
serialized software registry, observation records and an offline domain and
mapping ledger. It has no runtime instance, ACPI route verifier, authoritative
handoff producer, hardware installation, or permission to activate DMA. Its
route flag and memory ownership callback are fixture inputs, not independent
proof. It calls the existing R14 evaluator with hardware evidence unknown;
registration and records cannot grant DMA. No state machine reaches verified
ownership or hardware-active states. Finite slots are not reused; handles must
not survive destruction of their manager. Concurrent use, IRQ use and reentrant
callbacks are prohibited until a kernel serialization and lifetime mechanism
is qualified. The exact implemented and missing features, loader observations,
and test evidence are in [R17R4 qualification](INPUT3D_R17R4_QUALIFICATION.md).
Gate E and PHYSICAL_BOOT_HOLD remain in force.

## Status and constraints

This is the R17R3 design contract. Gate E remains blocked. The hosted model
in `kernel/core/include/kernel/iommu_ownership_model.h` has no live evidence
producer, hardware transport, root installation or DMA authorization path.
Its diagnostic snapshot reports model evidence only. Runtime window integration
and a trusted firmware handoff producer remain future work.

R14 refuses DMA without authorization and addressability evidence. R15 models
mapping ownership and permissions. R16 models register and invalidation
operations, with programming disabled in ordinary builds. R17 and R17R1
account for observed requesters. R17R2 established a RAM boot path with
storage initialization skipped. None establishes effective isolation, firmware
release or safe replacement of a shared root. AMD IVRS behavior is unchanged.
PHYSICAL_BOOT_HOLD remains in force.

## Execution contract

The former `scripts/test-release-iso.ps1` resolved QEMU and unconditionally
called `Start-Process` after ISO existence and alignment checks. The command
printed by `scripts/create-release-iso.ps1` triggered it in R17R2. The guest
was excluded from qualification. The verifier now invokes a fixed Python
static verifier, which validates manifest identity, ISO and El Torito structure,
FAT contents and embedded identity. It creates only temporary regular files.
No QAC availability or guest executable is needed.

For an explicitly requested R17 guest, use the QAC runner and the direct
QAC CLI `run --project guideXOSServer --mode acceptance -- <qemu.exe> ...`
contract. The runner checks status, reservations and queue. These observations
are advisory and can race. The CLI requests admission, receives its grant,
prepares launch, registers the direct child and verifies exit and release.
It owns the reservation token. There is no direct-launch fallback.
The runner checks QAC child evidence and the loopback QMP listener identity
before sending quit, then requires matching release evidence and a zero exit.
If identity or cleanup cannot be established, preserve the evidence and let
QAC retain its conservative recovery state. Never stop a foreign process.
The final census is read-only. QAC is cooperative and cannot prevent unrelated
launchers from bypassing it.

## Evidence and specification boundaries

VT-d revision 4.1, section 3.4.2, describes the legacy root and context
association with source IDs and domains. Section 6.6 requires the root
pointer operation before enable and, without enhanced root-pointer support,
ordered global context, applicable PASID and IOTLB invalidation. A live
replacement must preserve identical translation results for in-flight requests.
Section 6, especially table 25 and section 6.5, describes invalidation and
draining requirements. Device-TLB invalidation is required where applicable.
Register existence grants no ownership of an active unit.

UEFI 2.10 section 7.4.6 terminates boot services and signals exit events.
Section 7.2.3 and its memory type table govern memory ownership and reuse.
Section 10 describes device paths and boot-time access through handles.
These provisions do not certify AHCI command completion or transfer of
controller ownership. Preserve runtime and reserved memory and any memory
still reachable by hardware.

AHCI 1.3.1 sections 3.3.7 and 10.3 describe port command and FIS engines.
A future device owner must stop new submissions, account for completions and
errors, verify command and FIS engine stop readbacks and drain relevant
interrupts and transactions with bounded timeouts. Clearing ST can clear
command state in QEMU, so a later CI/SACT zero cannot prove prior completion.
The upstream QEMU 11.0.0 AHCI implementation is a reference. The installed
build recorded in R17R2 is a later revision. No controller registers were
sampled in R17R3.

QEMU invocation documentation describes intel-iommu caching-mode and
device-iotlb. Neither option establishes guest ownership. Linux DMA API
Howto, sections Types of DMA mappings, Using Coherent DMA mappings and Using
Streaming DMA mappings, illustrates mapping lifetime, direction and ordering.
It is design guidance for guideXOS, not evidence of its implementation.

## Observed boot storage

The loader reads kernel.elf and ramdisk.img before ExitBootServices. R17R2
RAM runs reached the kernel main loop with storage initialization and
persistent mounting skipped. QMP block counters bracketed the boot and showed
CD reads, without attributing individual operations to firmware or kernel.
Firmware initialization, final command completion and interrupt drain were
not traced. Normal boot retains persistent storage dependencies.

| SATA evidence | State |
|---|---|
| Boot dependence | ISO CD reads observed during boot |
| Firmware ownership | Unknown at handoff |
| Kernel ownership | Unknown |
| Outstanding commands | Unknown |
| DMA engine state | Unknown |
| Quiescence | Unverified |
| Handoff | Unverified |

## Requester accounting

R17R2 saved QMP and guest serial records under
`out/input3d-r17r2/runs`. These observations are non-atomic. The baseline
contains the seven functions below. The controlled RAM profile removes
Ethernet and xHCI and adds EDU at 00:04.0. Both report one segment-zero
INCLUDE_ALL DRHD at FED90000 and no RMRR. Routing is the recorded resolver
result. Aliases and complete coverage of hidden sources remain unknown.
BME was one for each observed function. It indicates permission and does
not establish traffic or drain. No PCI Command register was changed.

| BDF | Capability and continuing need | Owner and coordination |
|---|---|---|
| 00:00.0 | Host bridge, independent DMA unverified | Unknown owner. Retain in scope until source behavior is verified |
| 00:01.0 | VGA, GOP/display used | Unknown owner. Preserve display mappings or verify stop |
| 00:02.0 | Ethernet, DMA capable, baseline only | Unknown owner. Driver must drain rings and own buffers |
| 00:03.0 | xHCI, DMA capable, baseline only | Unknown owner. R14 blocks startup |
| 00:1f.0 | ISA bridge, independent DMA unverified | Unknown owner. Class and BME cannot exclude it |
| 00:1f.2 | AHCI, boot CD, DMA capable | Unknown owner. Handoff and drain unverified |
| 00:1f.3 | SMBus, memory DMA capability unverified | Unknown owner. Require model-specific evidence |
| 00:04.0 | EDU, controlled only, DMA capable | Unknown owner. No transfer was started |

Actual DMA traffic is unknown for every row. BME has functional significance
for known PCI DMA engines, and its independent significance for the bridge
and SMBus cases is unverified. Device-specific coordination is required for
each capable source. None has a verified handoff. The design retains all
requesters until routing, aliases and ownership are proven.

## Gate E and alternatives

R16 `ownership` requires virtual-test authorization, no existing root or
enabled facilities, complete scope and inventory, resolved reservations,
clear faults, unique identified routed requesters, BME clear and verified
quiescence. R17R2 `requester_handoff::decide` also requires complete expected
IDs, alias evidence and firmware handoff. It refuses active managed devices
for exclusive replacement. The R16 predicate rejects BME even when traffic
is unknown. The R17R2 model can describe verified non-DMA devices, but no
trusted producer establishes that classification. SATA is unresolved.

| Model | Decision |
|---|---|
| A, exclusive unit | Viable for a controlled profile only after all affected requesters are proven quiesced or verified non-DMA, firmware releases ownership and existing state is accounted for. Current profile fails. |
| B, central manager | Recommended for Server. One owner controls global hardware. Drivers manage authorized domains and buffer lifetimes. Active requesters require verified mapping preservation or coordinated drain during transition. |
| C, inherited translation | Deferred. Requires a documented transfer or coexistence protocol, validated table provenance, mode, mappings, synchronization and lifetime. Arbitrary firmware tables cannot be trusted or mutated. |

VT-d defines translation structures and invalidation. PCI BME controls
permission to initiate transactions. AHCI defines device engine behavior.
UEFI defines boot-service and memory transitions. R14 adds fail-closed
authorization and isolation requirements. R16's exclusive predicate and
blanket BME-clear condition are conservative project restrictions. Removing
them alone would leave the global handoff unsolved.

## Minimal contract

The central manager discovers units and routing, serializes global ownership
and translation mode, owns root and context storage, allocates domain IDs,
publishes mappings, performs invalidation and fault handling, and tracks
hardware-visible memory lifetime. Drivers initialize devices, own buffers and
rings, submit transfers only after authorization, stop submissions, drain
completions and handle device errors. DMA policy verifies ownership,
addressability, permissions, isolation and lifecycle restrictions. Registration
never grants DMA.

The bounded hosted registry records unit identity, requester ID, generation,
route and alias evidence, owner and activity. It rejects duplicates, stale
generations, unknown ownership and incomplete mapping evidence. Its global
record is a model decision. It is not a hardware grant. Its fixed capacity
and lack of live producers intentionally limit it to hosted qualification.

Lifecycle proceeds through discovery, routing, owner identification, transfer
pending, verified ownership, domain association, verified mappings,
authorization, active DMA, quiescing, quiesced, revoked and released.
Unknown or conflicting evidence blocks progress. A failed drain or
invalidation quarantines the state and prevents release. A future removal or
resume must invalidate stale generations and reestablish evidence.

## Coordinated handoff

1. Inventory all units, source IDs, aliases, reserved regions and existing
   translation mode. Establish trusted ownership and identify active mappings.
2. Obtain device-specific release and drain evidence or a verified protocol
   preserving every active mapping. Stop new submissions during the transition.
   If either is unavailable, stop the transition.
3. Serialize the unit, allocate owned translation structures and validate
   permissions, address widths and lifetime. Preserve required mappings.
4. Publish tables with required memory ordering and cache maintenance.
   Follow capability-specific root installation and invalidation rules,
   including device caches where enabled. Verify completion and faults.
5. Admit each driver only after its domain and mappings are verified and
   isolation is established. Retain old structures until all relevant
   invalidations and drains have completed.
6. On failure, keep affected DMA blocked and memory pinned. Roll back only
   when a validated restoration protocol exists. Otherwise quarantine the
   unit and retain evidence. Revocation follows device drain, unmapping,
   invalidation completion and only then memory release.

No live handoff or global replacement is implemented. Future QAC isolation
qualification requires a controlled topology, trusted handoff evidence,
verified requester routing, owned disposable buffers, independently observed
permitted and denied DMA and fault correlation, plus revocation tests.
Repeat positive milestones in two separate managed launches with the same
artifact hash. Physical qualification remains prohibited.

## References

- [Intel VT-d revision 4.1, sections 3.4.2, 6.5, 6.6 and table 25](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf)
- [Requested Intel specification](https://cdrdv2-public.intel.com/831418/vt-directed-io-spec.pdf) was inaccessible during this review.
- [UEFI 2.10 boot services](https://uefi.org/specs/UEFI/2.10/07_Services_Boot_Services.html)
- [AHCI 1.3.1](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/serial-ata-ahci-spec-rev1-3-1.pdf)
- [QEMU invocation](https://www.qemu.org/docs/master/system/invocation.html)
- [QEMU 11.0.0 AHCI source](https://github.com/qemu/qemu/blob/v11.0.0/hw/ide/ahci.c)
- [Linux DMA API Howto](https://docs.kernel.org/core-api/dma-api-howto.html)
- [R17R2 observations](INPUT3D_R17R2_QUALIFICATION.md)

## R17R5 kernel service

The kernel now owns a single statically allocated manager. The service
serializes access with a nonblocking atomic guard. Boot discovery publishes
only routes resolved from validated firmware tables and PCI configuration
observations. Intel supports segment-zero bridge paths and DRHD selection.
AMD uses bounded IVHD alias validation and PCI capability checks. Route
records describe boot observations and require future runtime revalidation.

Software domain reservations and release are serialized. Retired requester
slots are never reused and dependent domains remain quarantined. Driver
reports remain informational. No trusted handoff or quiescence producer is
registered, and no hardware mapping is installed. R14 continues to receive
unknown isolation evidence.

The service has no qualified buffer pinning or hardware ownership producer.
Reset notifications, runtime route revalidation, domain quarantine cleanup,
and device-specific handoff remain open. See INPUT3D_R17R5_QUALIFICATION.md
for qualification results and the SATA evidence requirements.

## R17R6 trusted software evidence

PCI discovery and the validated DMAR/IVRS implementations are the only route
publishers. They reread configuration space and reconstruct segment-zero
bridge ancestry. Proofs retain endpoint identity, header, command, bridge
identities and bus ranges, unit and table identity, effective requester ID,
and the AMD alias path and identity when applicable. Unsupported segments,
ambiguous paths and missing functions remain unresolved. The service compares
fresh observations before reserving a domain or preparing a buffer.

The discovery and route checks are kernel call-path restrictions in a
monolithic kernel. They do not isolate mutually hostile kernel components.
Configuration transactions through MSI are serialized with interrupts
preserved. Legacy direct-port users do not share that lock, so concurrent
multi-processor PCI access remains unqualified. Foreground revalidation checks
the AMD64 interrupt-enable flag. Interrupt handlers may use nonblocking
snapshots and invalidation notifications. NMI use is unsupported.

Lifecycle notifications advance a saturating global epoch. The next registry
operation retires all affected records, invalidates evidence and quarantines
dependent domains and mappings. This conservative scope covers unknown
topology changes. Discovery may publish new slots after a rescan. Requester,
domain and mapping slots remain bounded and are never recycled. Buffer slots
use increasing generations and stop being reusable at exhaustion. A stale
handle cannot resurrect an old record. Exhaustion of the global epoch
permanently blocks publication.

The memory service owns a dedicated 16-page, page-aligned kernel-image span.
Boot initialization checks the linked image bounds, physical-base arithmetic
and an unambiguous non-runtime UEFI LoaderData descriptor. The loader allocates
the image as contiguous pages. The pool remains unavailable if any check
fails. The service never submits its backing to hardware. Each allocation
records its generation, requester, domain, length, alignment and permissions.
Software preparation holds the allocation until explicitly removed. Domain
release is blocked while buffers refer to it. Retirement quarantines records
and retains backing. This pool has no hardware-active transition or hardware
revocation procedure. It does not pin arbitrary heap allocations.

Driver reports remain informational. No qualified AHCI owner currently
publishes handoff or quiescence. The internal AHCI transcript contract checks
device generation, owner registration, the supported BIOS/OS handoff
conditions, submission closure, drain ordering and per-port command and FIS
state. Its results are candidates for future review and cannot grant
authority. A future private AHCI owner must authenticate the transcript
against its command ledger and retained allocation records. Ownership and
quiescence are independent. Platforms without the handoff capability need a
separately qualified transfer procedure.

R14 continues to receive unknown hardware isolation. Future hardware use
requires qualified device quiescence, hardware table publication, completed
invalidation, independent isolation and fault verification, and a revocation
protocol that retains memory until device access is impossible. Software
invalidation cannot stop an already active device. See
INPUT3D_R17R6_QUALIFICATION.md for current evidence and limitations.

## R17R7 AHCI observations

The service revalidates routed AHCI PCI identities and records BAR5 with
the requester generation. Assigned resource lengths are unavailable, so
production MMIO sampling remains blocked. The bounded register interpreter
and owner-led handoff model are qualified through hosted fixtures.
Neither can establish trusted ownership or DMA settlement. A future
resource provider must prove the aperture and mapping before the read-only
adapter can be connected. The complete affected-requester matrix and
remaining Gate E blockers are in [the R17R7 report](INPUT3D_R17R7_QUALIFICATION.md).

## R17R8

The service continues to publish informational AHCI identity only. Resource and mapping authority remain unavailable. The historical requester matrix and unresolved Gate E prerequisites are recorded in INPUT3D_R17R8_QUALIFICATION.md.
## R17R9

The existing service retains the scoped AHCI sample and its resource and
mapping generations. PCI changes invalidate the sample. Resource admission
and read-only MMIO access confer no hardware ownership or DMA authorization.

## R17R10 evidence

The two guest observations retained unknown firmware ownership and drain.
The complete requester inventory and remaining isolation prerequisites are
recorded in INPUT3D_REQUESTER_OWNERSHIP_GAP_MATRIX.md. No hardware
translation or DMA authorization was added.
