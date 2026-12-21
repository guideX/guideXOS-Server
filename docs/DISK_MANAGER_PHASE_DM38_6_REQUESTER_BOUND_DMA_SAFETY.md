# DM38-6 — Requester-bound DMA safety

**Outcome — `DM38_DMA_HARDWARE_MAPPING_BLOCKED`.** The software contract and
negative tests are in place. No production hardware mapping backend, PCI
ownership dispatcher, or controller-specific drain proof is available. The
production authority has no backend and denies admission. Physical xHCI and
storage access remain unauthorized. DM38 stays active.

## Baselines and compatibility

Disk Manager started at `ab8bc10820aab74c37836be3a9a996733312b846` on
`DISK_MANAGER_IMPROVEMENTS`. Tracked and untracked state was clean. Ignored
owner files included `guideXOSServer.exe`, `out/` and `third_party/mbedtls/`.
No Git operation was in progress. The cached tracking ref was two commits
behind. A fresh `git ls-remote` failed with `Permission denied (publickey)`.
Current remote ancestry is unverified. No credentials were changed.
`.phase` remains DM37 → DM38.

| Read-only checkout | Branch and HEAD | Evidence |
|---|---|---|
| `D:/dev/guideXOSServer_MODERN_INPUT` | `MODERN_INPUT`, `4dd4e09de034f5c7253c42e1a2ee70604c07023a` | Clean. `.phase-modern-input` records INPUT2 → INPUT3. R17R6 trusted ownership partial, physical boot held. |
| `D:/dev/guideXOSUEFI_MODERN_INPUT` | `MODERN_INPUT`, `f41a59f3ee3f84d361cd25910398579ab91463d7` | Clean. MI7-R3 BAR agreement diagnostics. No `.phase` marker found. |

Server Modern Input supplies `dma_policy.h`, `dma_memory.h`,
`iommu_manager.h`, `iommu_service.h`, `iommu_buffer_pool.h`,
`iommu_route_validation.h`, `intel_dmar.h`, `amd_iommu.h` and `xhci.cpp`.
The unchanged policy header is reused in the kernel contract. Its evidence is
derived inside the registry after kernel backend checks. The R17R6 manager
and serialized service provide useful routing, generation and software pool
records. Their hardware translation, ownership and invalidation producers
remain unavailable. The 64 KiB loader-backed pool is permanently reserved
software backing. It cannot establish device access. The full service is
coupled to Modern Input boot memory handoff and PCI/ACPI observers, so it is
not imported wholesale. The bounded registry here supplies the missing
contract checks and defines the backend boundary for eventual shared service
integration. It is not a second IOMMU implementation.

UEFI MI7 examines firmware PCI resource descriptors and BAR agreement.
The later MI8/MI9 work described in DM38-5 is in separate historical
checkouts. Firmware resource validation covers MMIO, not DMA translation.
No UEFI transport or ownership backend is available for reuse here.

## Address and mapping contract

| Address or state | Meaning |
|---|---|
| Kernel virtual | CPU pointer used by kernel code. |
| CPU physical | Backing page address. AHCI derives it from the kernel load base and link address, with overflow and width checks. NVMe also has a CPU page-table walk. |
| IOVA | Address placed in a device descriptor. A backend must prove the requester can access the specified pages with the requested permissions. |
| Identity mapped | IOVA equals physical only when an established, verified domain permits it. Equality alone proves nothing. |
| Remapped | IOVA is translated by the active hardware domain. It need not equal physical. |
| Unknown or unmapped | Deny admission and descriptor submission. |

AHCI's PRDT and command structures currently use derived physical addresses.
The existing width, alignment and bounce checks do not prove requester
isolation. UHCI uses 32-bit address conversion. Existing paths are unchanged
and remain blocked in physical reconnaissance. An eventual backend must
verify pinned page ownership, address width, mapping granularity, overflow,
reserved regions including RMRR, cache coherency, permissions, and invalidation
completion. It must allocate suitable low IOVAs or bounce buffers where
needed. No firmware protection is disabled.

Intel DMAR and AMD IVRS describe routing and reserved regions. Discovery
does not establish an active domain. R17R6 records route revalidation and
software ownership, including unresolved alias/topology cases. Hardware
root/context installation, cache invalidation, firmware handoff, fault
containment and quiescence remain unproven. No production backend is
registered here.

## Requester and lifecycle

```text
PCI enumeration + kernel owner + generation
                 |
        revalidate requester
                 |
    verified domain and pinned mappings
                 |
         kernel admission gate
                 |
      active descriptor validation
                 |
    stop submissions → drain → unmap
                 |
       invalidate → revoke → release
                 |
      failure → retain in quarantine
```

The kernel records segment, bus, device, function, vendor/device IDs, PCI class,
enumeration generation, owner and address width. A service generation
prevents reuse of stale handles. A claimant must come from trusted kernel
dispatch. Identity and width are rechecked before use. Changed or missing
identity quarantines the record. Explicit lifecycle invalidation also
quarantines it even if PCI IDs remain the same.

`kernel/core/dma_authority_internal.h` owns bounded records for 16
requesters and 32 mappings. It validates page alignment, range overflow,
address width, direction, owner, endpoint, and overlapping backing. The
current admission scope accepts only the xHCI PCI class. Storage controllers
and other USB controller classes are denied. The
kernel backend must validate and pin backing, establish effective hardware
permissions, and report partial installation. A partial install retains the
record in quarantine. Endpoint tags enforce software descriptor ownership
within one controller. They do not provide hardware isolation between USB
devices sharing a requester.

The internal backend is a trusted kernel interface. Drivers receive only
read-only gate decisions. A Boolean supplied by a driver cannot register
identity or establish a domain. C++ visibility does not protect against
hostile code in this monolithic kernel. The production singleton has no
backend and cannot discover or admit a requester. There are no BME writes
or descriptor submissions in this slice.

Admission requires current identity, owned mappings, verified isolation,
and a halted, owned controller with BME observed off. The kernel must commit
the active transition immediately before any BME write under the same
serialization. Descriptor checks bind range, access direction, owner and
endpoint. Revocation stops new submissions and requires a backend drain for
mapped or admitted resources, followed by successful removal and invalidation.
BME clear alone is insufficient. Timeout, reset, ownership transfer, removal
or uncertain state must invalidate authority and retain backing until an
independent recovery proves it safe. Duplicate revoke, stale handles and
double release are rejected. Quarantined records have no automatic release.

The registry is a serialized kernel-service building block. A live integration
still needs a common PCI configuration arbiter, locking, lifecycle
notifications, a trusted dispatcher and atomic BME control. No live driver
can activate this registry today.

## HID and storage

Server xHCI configures one boot keyboard on the first selected connected
port. Reports enter `usb_hid::receive_boot_keyboard_report` and the input
manager. Its generic HID decoder supports mouse reports, but xHCI does not
configure a mouse or general concurrent endpoints. PS/2 keyboard delivery
goes directly to the desktop and PS/2 mouse uses the input manager. Firmware
emulation can make a USB connector appear as PS/2. R12 virtual keyboard
evidence does not qualify physical HID. DM38-7 must first integrate the
trusted backend and prove concurrent endpoint ownership and teardown.

The physical-reconnaissance profile still skips VirtIO block, ATA, AHCI,
NVMe, USB Mass Storage, automatic mounts and storage proof paths. No HID
authorization grants BOT, UAS or SCSI access. A future HID adapter must deny
unknown USB classes. `NVME_WRITE_PROVEN=0` and
`NVME_FLUSH_PROVEN=0` remain set.

## Qualification

Level 1 covers software policy and lifecycle with a test-only backend.
Level 2 requires a production mapping and invalidation backend and remains
blocked. Level 3 requires virtual IOMMU execution of that production path
and remains blocked. Level 4 requires separate physical authorization and
remains unauthorized. The test backend cannot establish any hardware level.

Fresh hosted results are 101 DMA checks, 12 PCI diagnostics and 1,536 storage
checks with zero failures. The storage suite includes 249 USB Mass Storage
checks, PS/2 FIFO 9/9 and Gate H 24/24. Focus, widget, input diagnostics and
shell focus checks passed. Modern Input source tests passed xHCI 330,
USB HID 27, keyboard 56, input manager 25 and IOMMU manager 977.
Modern Input diagnostics passed 163 assertions and trusted ownership passed
70 checks.
The DMA tests cover wrong BDF, owner, generation and identity, missing
isolation, width, alignment, overflow, direction, partial installation,
drain/removal failures, reset invalidation, stale completions and release.
The backend injection is confined to hosted tests.

AMD64 freestanding and UEFI x64 Release normal and recon builds passed.
The initial AMD64 invocation used the wrong shell. The retry used
`SHELL=cmd.exe`. UEFI reported three existing compiler option warnings per
build. The desktop `build.bat` was not run because no desktop source changed.
The artifact directory contains logs and binary hashes.

## QAC and physical boundary

QAC 2.0.0 recon and normal runs both reached the desktop and Navigator smoke
PASS. Recon observed xHCI with DMA blocked and skipped storage startup and
mounts. Normal mode registered USB Mass Storage using a private read-only
fixture. Its SHA-256 remained
`2DAEB1F36095B44B318410B3F4E8B5D989DCC7BB023D1426C492DAB0A3053E74`.
Both runs used fresh exclusive grants, exited 0 after QMP quit, released their
reservations, and had clear postflight censuses. An earlier recon run reached
the same markers but needed a second QMP connection to complete shutdown.
The corrected runner waits for the quit response. No production mapping path
was exercised. No physical DMA,
SPARE-CAR-PC boot, USB-media write or physical storage access was performed.
The prior desktop-only physical observation remains valid.

## Next work

Integrate the Modern Input kernel service's trusted PCI/ACPI route
revalidation and pinned allocation ownership into a shared backend. Prove
firmware handoff and controller quiescence, implement hardware mapping and
invalidation with failure containment, and qualify the production path under
a configured virtual IOMMU. Only then implement concurrent boot HID
interfaces with a strict allowlist. Physical xHCI requires separate owner
authorization after hardware prerequisites are qualified.

## DM38-6R1 follow-up

[DMA mapping and revocation](DISK_MANAGER_PHASE_DM38_6R1_PRODUCTION_DMA_MAPPING.md)
records the bounded ownership pool, software stop sequence and remaining
hardware enforcement gates. Physical xHCI and storage remain unauthorized.
DM38 stays active.
