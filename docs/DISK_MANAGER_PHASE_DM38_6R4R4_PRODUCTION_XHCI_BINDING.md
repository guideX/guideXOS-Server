# DM38-6R4R4 — Production xHCI binding and Modern Input dependency

**Outcome: `DM38_MODERN_INPUT_DEPENDENCY_IDENTIFIED`.** The Disk Manager
branch has an xHCI session and a low-level VT-d backend, but the boot path has
no caller and no trustworthy platform provider. The Modern Input branch owns
the existing boot xHCI lifecycle and HID integration, while its current R17
work still blocks DMA because firmware ownership, independent drain and live
VT-d mapping are unresolved. Building another provider in Disk Manager would
duplicate the central controller/IOMMU boundary without satisfying its hard
hardware gates. No source adapter was added and no admission contract was
relaxed.

The independent fence result is **unavailable** in both current production
paths. This is the reason the missing provider cannot be assembled locally.
Physical xHCI, physical DMA, USB storage, physical disk access and physical
flashing remain unauthorized.

## Repository state

| Item | Result |
|---|---|
| Disk Manager branch | `DISK_MANAGER_IMPROVEMENTS` |
| Starting source HEAD | `db8d1a08fbc70dcd73afa539fe70eb0ccf813af4` |
| Expected HEAD | Match |
| `.phase` | `last_completed=DM37`; `next_expected=DM38` |
| Starting tracked/index/untracked worktree | Clean |
| Cached `origin/DISK_MANAGER_IMPROVEMENTS` | `0c4fbef738367db9a8b92402a42c020271dca654`; local branch ahead by one preserved commit |
| Live remote verification | `git ls-remote` failed with SSH `Permission denied (publickey)`; remote synchronization is unverified and no push was attempted |
| Existing ignored state | `guideXOSServer.exe`, `kernel/build/`, `out/`, `third_party/mbedtls/`; retained in the primary checkout |
| Existing validation worktree | `E:/CodexArtifacts/.../dm38-6r4r3-dma-drain/validation-checkout` at `0c4fbef7`; left untouched |

Validation builds for this report ran in a separate detached worktree at the
starting source HEAD. Only the ignored Mbed TLS dependency was copied there.
The primary checkout, old validation checkout, old DM38 artifacts and `.phase`
were not modified by those builds.

## Production boot trace

The UEFI loader prepares BootInfo and the final memory map, calls
`ExitBootServices`, then enters the kernel through its AMD64 trampoline and
`kernel_main`. The relevant loader code is in `guideXOSBootLoader/main.cpp`;
the AMD64 entry is `kernel/arch/amd64/boot.asm`.

### Current disconnected path

```text
UEFI loader
  -> ExitBootServicesWithMemoryMapInBuffer
  -> AMD64 kernel entry -> kernel_main                         [main.cpp]
  -> validate BootInfo; reserve image DMA records; parse DMAR  [main.cpp / dma_authority.cpp]
  -> log "translation inactive"
  -> physical-reconnaissance only:
       print_pci_boot_census -> read-only PCI scan              [usb_hci.cpp]
       -> publish_boot_xhci -> PciXhciOwner::publish            [dma_authority.cpp]
       -> publish boot VT-d membership snapshot
       -> no BAR bind, PCI claim, session construction or MMIO
  -> normal profile:
       storage policy -> existing non-xHCI storage/HCI startup  [main.cpp]
  -> input manager -> existing usb_hid initialization/polling   [main.cpp / input_manager.cpp]
       -> no XhciLiveTransport connection
```

`print_pci_boot_census` is called from the physical-reconnaissance profile
branch in `kernel/core/main.cpp`. The AMD64 census in
`kernel/arch/amd64/usb_hci.cpp` identifies xHCI and calls
`publish_boot_xhci`; it reads PCI identity and route metadata and does not
map the controller BAR, write PCI command bits or start the controller. The
normal storage callback is guarded by `storage_boot_policy`; it does not call
`XhciControllerSession::initialize`. `kernel/core/input_manager.cpp` invokes
the existing `usb_hid` subsystem, but `kernel/core/xhci_live_transport.cpp`
has no USB HID or input-manager call.

The only production-source definition of
`XhciControllerSession::initialize` is in
`kernel/core/xhci_controller_session.cpp`. The only `XhciPlatformBinding`
definition is its header. A repository-wide source search found no production
caller and no provider registration. Hosted test invocation is not a boot
caller.

### Why the current session cannot be called safely

`XhciControllerSession::initialize` requires a non-null `admitted` callback
and a `bind` callback. After it claims the current published PCI function,
`bind` must supply live MMIO and PCI access callbacks, a `VtdPlatform`, BAR
extent, host address width and provider-owned context with session-long
lifetime. `VtdPlatform` then requires current requester observation, shared
unit authorization, physical allocation ownership, readiness and drain
callbacks, a validated DMAR route, and complete requester membership.

The session orders controller ownership/quiesce, PCI owner completion, VT-d
backend initialization, requester registration, workspace mapping, and
transport start. `XhciLiveTransport::start` is reached only after those steps.
The `VtdBackend` can construct and publish mapping structures, but it refuses
to initialize unless provider authorization proves the whole affected DRHD
safe. The image DMA pool is software-owned backing; its existence does not
make the pages device-visible or enable translation.

### Proposed connected path after the central dependency is satisfied

```text
UEFI handoff + validated PCI resource metadata
  -> kernel PCI/IOMMU owner captures requester identity, topology and generation
  -> explicit virtual-QAC profile selects the qualified xHCI provider
  -> provider verifies ownership, firmware release, BAR extent and safe pre-init state
  -> provider constructs XhciPlatformBinding + VtdPlatform
  -> PCI dispatcher claims function and constructs a long-lived session
  -> xHCI closes submissions; controller and independent platform fence settle
  -> central VT-d owner verifies every requester in the shared DRHD
  -> install requester IOVA mappings; complete and read back required invalidations
  -> session starts XhciLiveTransport
  -> USB class allowlist admits HID only; HID reports enter input_manager
  -> shutdown: stop, independent fence, revoke mappings, invalidate, then release pages
```

This graph is a dependency contract, not an implementation claim. No ordinary
physical boot profile may select the virtual provider. Physical
reconnaissance continues to deny xHCI execution.

## Boundary inventory

| Required boundary | Disk Manager current state | Server Modern Input current state |
|---|---|---|
| xHCI discovery | Read-only census can publish one boot identity in reconnaissance mode. No current runtime enumerator dispatches it. | UEFI PCI handle/resource collection and kernel PCI observations exist. R17R10 still reports effective requester aliases and complete global ownership unresolved. |
| Exclusive PCI ownership | `PciXhciOwner` has generation-bound publish/claim/quarantine operations, but no production dispatcher calls `claim`. | xHCI validates PCI identity/resource and rejects startup when BME is already on. There is no accepted evidence of a lifecycle-wide exclusive PCI owner with coordinated reset/removal and shared config serialization. |
| Firmware xHCI handoff | `XhciOwnership::acquire` has legacy semaphore handling, but no provider binds or executes it at boot. | xHCI has a bounded legacy capability handoff path. R17R10's observed QEMU controller lacked USBLEGSUP; firmware transfer and drain remain unknown. |
| Controller lifecycle | Session and one-slot live transport code exist but are disconnected. | `xhci.cpp` has controller initialization, ring setup, enumeration and HID-report functions, and `main.cpp` calls initialization. Production guest admission stops at DMA prerequisites. |
| DMA allocation and mapping | Dedicated image-pool and mapping code exist. No production provider proves map ownership, IOVA visibility or hardware activation. | Static xHCI workspace and UEFI memory ownership checks exist. IOMMU buffer/domain APIs reserve software records; they do not install device-visible mappings. |
| Independent controller/fabric quiescence | Ownership protocol requires settle and fence callbacks. There is no production producer for either independent result. | No qualified xHCI drain or fabric-completion producer. Controller register observations, BME and software accounting do not establish settlement. |
| VT-d integration | DMAR parsing, membership checks and a low-level unit backend exist. Boot logs translation inactive; no provider authorizes the unit or preserves all shared requesters. | DMAR/IVRS parsing, route diagnostics and a software IOMMU service exist. R17R10 reports `VTD_TRANSLATION_DISABLED_MAPPING_UNAVAILABLE`; no active root/context table, translation enable or real IOVA mapping was established. |
| USB HID transport | Existing `usb_hid` is not bound to `XhciLiveTransport`. | Boot keyboard HID transport and input-manager paths exist in source, but R17R10 says native USB HID/pointer remains unqualified. |
| Boot-time provider selection | None for xHCI. The session is never constructed. | `main.cpp` invokes xHCI initialization directly; no trusted, separately qualified DMA provider is selected. The IOMMU service initialization is not a provider selection or admission grant. |

Modern Input's latest checkout is `D:\dev\guideXOSServer_MODERN_INPUT`, branch
`MODERN_INPUT`, HEAD `b893571403d8fc8a6e5d114a37b9024f9972e3ad`; its tracked tree
was clean. The historical E: checkout does not exist. The latest report is
`docs/INPUT3D_R17R10_QUALIFICATION.md`, outcome
`R17R10_RUNTIME_EVIDENCE_PARTIAL`. Two QAC runs were marked degraded; accepted
exclusive boots remain zero. The R17R9 resource observation and R17R10
read-only controller/route observations are useful diagnostics, not xHCI DMA
authorization. Its hosted suites pass as listed in that report, but it has no
accepted active, denied or revoked xHCI DMA evidence.

## Ownership decision and required contract

**Path B: Server Modern Input must supply the missing central capability.**
It already owns the production xHCI controller lifecycle, USB HID transport
and input-manager path. It also owns the current central IOMMU service and
requester diagnostics. Disk Manager should consume a published kernel service
when that service has a real hardware provider and qualified fencing. It
should not create a second PCI/IOMMU authority.

### Public interfaces Modern Input must publish

1. **Requester claim and resource lease.** Return current segment/BDF,
   vendor/device/class, monotonic enumeration generation, complete upstream
   bridge path, effective requester/alias identity, assigned BAR base/length,
   and a token for exclusive ownership. Serialize every PCI configuration
   path and invalidate the token on reset, removal, topology change or identity
   reuse.
2. **Firmware transfer and MMIO binding.** Return verified firmware release
   evidence, mapped BAR access with bounds and current-token checks, a safe
   controller pre-initialization snapshot, and readback/error results. An
   unsupported handoff mechanism must return unavailable and deny startup.
3. **Pinned DMA memory and mapping.** Allocate or validate pinned physical
   pages, retain them through uncertain failures, return requester-specific
   device-visible IOVAs and permissions, enforce address width/alignment and
   reserved-region rules, and complete context/IOTLB invalidation before
   reporting a mapping usable or revoked.
4. **Shared remapping-unit ownership.** Publish the complete affected
   requester and alias inventory for each DRHD. Preserve existing mappings or
   prove every affected requester is quiesced/non-DMA before unit-wide table
   replacement or global invalidation. Serialize table, context, IOTLB and
   PCI ownership operations through one central service.
5. **Independent drain result.** Provide separate evidence for submission
   closure, xHCI command/endpoint/event settlement, supported controller stop
   and readback, BME transition/readback, outstanding transaction settlement,
   and late-event containment. It must identify the producer and evidence
   generation. A software counter, HCHalted, or BME clear alone is not a fence.
6. **A session adapter.** With the services above, construct the existing
   `XhciPlatformBinding` and `VtdPlatform` from kernel-owned objects. Keep
   callback context alive through initialization, use and failure retention.
   Gate any virtual activation behind an explicit QAC-only profile that
   cannot select on physical hardware.
7. **HID-only class admission.** Route only the supported HID interface to
   the existing input manager. Reject BOT/UAS and all other USB storage
   interfaces even when the controller itself is admitted.

### Lifecycle and minimum deliverable

The central owner must publish one bounded API for discovery → claim →
firmware handoff verification → safe pre-init → provider binding → controller
fence → DRHD authorization → mapping/invalidation → activation → HID delivery
→ stop/fence → revocation/invalidation → memory release. On any uncertain
transition it must quarantine the controller and retain potentially
DMA-visible pages and translations.

The minimum integration deliverable belongs in Modern Input: a kernel-owned
production provider and xHCI session caller for one explicitly virtual QAC
profile, connected to its central PCI/IOMMU owner, with independent drain
evidence and fail-closed lifecycle tests. Disk Manager can then add only the
thin adapter required by its session and rerun its production-linked tests.
No branch merge or Modern Input source change was made here.

### Required qualification before Disk Manager consumes the API

- Caller reaches session initialization from the real virtual boot path;
  missing provider, stale/invalid PCI generation, BAR mismatch and incomplete
  DRHD membership deny admission.
- Firmware handoff and pre-init state are established on the selected virtual
  controller. Failures and unsupported capability paths remain blocked.
- Production provider error propagation, partial mapping, incomplete drain,
  shared-DRHD conflicts, late events and stale reset/removal generations are
  fault-injected. Potentially reachable allocations remain retained.
- An active virtual IOMMU demonstrates a permitted xHCI transfer, a denied
  unauthorized transaction with emulated fault evidence, and revocation with
  stale authority rejected. Hosted tests alone do not satisfy this gate.
- USB HID reaches the input manager through the admitted session while USB
  Mass Storage remains denied. Run the ordinary virtual storage regression
  separately.
- Obtain a fresh authoritative QAC exclusive reservation and clean pre/post
  process census before launching. Do not run DMA gates B–D unless production
  admission gate A passes.

## DMA fence and storage result

The Disk Manager stop protocol closes submissions, requests xHCI halt, checks
Run/Stop, HCHalted, CNR and command-ring state, invokes settlement, clears PCI
BME with readback, then requires an independent platform fence. The
`VtdBackend` additionally requires controller drain, platform drain, repeated
membership/authorization checks, and unit invalidation/drain. These are
appropriate fail-closed requirements. The absent provider means no real
source can establish platform-wide outstanding-transaction settlement or
safe shared-unit ownership. A timeout cannot be turned into proof; no
speculative reset sequence was added. On uncertainty the session invalidates
its claim and retains its lifetime object/mappings.

No controller was activated. Physical reconnaissance still does not enter
storage controller startup, and its xHCI scan remains read-only. The
quarantine for VirtIO block, ATA/IDE, AHCI, NVMe, USB BOT/UAS, SCSI, automatic
mount, filesystem repair and storage proof operations remains unchanged.
`NVME_WRITE_PROVEN=0` and `NVME_FLUSH_PROVEN=0` remain in force.

## Qualification

No production or test source changed. Existing DM38-6R4R3 hosted results are
retained as software-only regressions; they do not prove a boot caller or
active IOMMU enforcement.

| Existing suite | Retained result |
|---|---:|
| xHCI transport integration | 315/315 |
| xHCI ownership | 91/91 |
| DMA authority | 101/101 |
| DMA mapping lifecycle | 138/138 |
| Offline VT-d image | 52/52 |
| Production VT-d fixtures | 66/66 |
| PCI requester membership | 22/22 |
| PCI diagnostics | 12/12 |
| ACPI DMAR handoff | 6/6 |
| DMA memory ownership | 10/10 |
| Storage manager, including USB Mass Storage checks | 1,538/1,538 |

Modern Input's R17R10 report records xHCI 330, HID 27, keyboard 56, input
manager 25, diagnostics 163, IOMMU manager 977, IOMMU service 27 and trusted
ownership 71 checks, plus earlier R17 regressions. These are hosted or
diagnostic evidence and do not establish live xHCI DMA. No hosted tests were
rerun because this phase made no code changes.

AMD64 freestanding kernel, both UEFI x64 Release loader profiles and
`build.bat` were run against the isolated checkout at the expected source
HEAD. The exact results and logs are recorded in the external evidence
directory and its hash manifest. `git diff --check` is run against this
documentation change before commit.

QAC gate A was **BLOCKED** by the absent production caller/provider and
independent fence. No reservation was requested and no guest was launched.
Gates B–D and revocation were **NOT RUN** because gate A did not pass. The
QAC state was not queried because no guest launch was eligible. No QEMU
process, QAC reservation, physical device or boot medium was changed.

## Artifacts and delivery

The report is `docs/DISK_MANAGER_PHASE_DM38_6R4R4_PRODUCTION_XHCI_BINDING.md`.
Build logs, validation checkout and SHA-256 manifest are under:

`E:/CodexArtifacts/guideXOSServer_DiskManagerImprovements/out/dm38/dm38-6r4r4-production-binding/`

The manifest covers this report, state record and build logs/artifacts. The
build worktree is detached at the starting `db8d1a08` source; it does not
change the primary branch. The report commit does not advance `.phase`.
Remote synchronization remains unverified due SSH public-key failure; retain
the local report commit and do not force-push.

## Next action

Implement and qualify the central PCI/requester, firmware handoff, VT-d
ownership and independent fence provider in
`D:\dev\guideXOSServer_MODERN_INPUT`. Keep Gate A limited to an explicit
virtual QAC profile. Once that API and a real production caller pass, return
to this repository to add the thin provider adapter and validate the actual
boot-to-HID path. Until then, leave this xHCI session disconnected and
continue to deny physical xHCI and storage execution.
