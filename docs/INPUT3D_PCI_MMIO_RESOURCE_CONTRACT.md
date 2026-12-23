# PCI MMIO resource contract

PCI configuration reads establish programmed addresses and BAR encodings.
They do not establish sizes. The loader's NIC BAR sizing routine writes
configuration space and can substitute a default size. It is unsuitable for
this contract. Root bridge apertures and UEFI memory descriptors do not identify
individual BAR extents.

UEFI 2.10, section 14, defines
[EFI_PCI_IO_PROTOCOL.GetBarAttributes](https://uefi.org/specs/UEFI/2.10/14_Protocols_PCI_Bus_Support.html).
The returned allocated resource descriptors are boot-services data. A proposed
handoff should enumerate PCI I/O handles before ExitBootServices, resolve each
device path and segment/BDF, query the individual BAR, parse bounded ACPI
descriptors and free the returned buffer. Reject ambiguous ranges, incomplete
topology and conflicting assignments. Copy normalized records into reserved
loader-owned pages, extend the versioned boot contract and validate its size,
count, memory-map ownership and checksum before copying into kernel storage.
Revalidate identity and BARs after boot. Retire records on topology changes.
No such handoff currently exists. No firmware interface is called after exit.

The kernel header pci_resource_contract.h validates candidate records and
decodes 32-bit and paired 64-bit BARs. Its origin fields are declarations for
the future trusted producer, and cannot authenticate arbitrary callers.
The validator requires a complete conflict inventory and a separately supplied
aperture. A software lease models bounds and retirement. Neither is a hardware
mapping or an authority source.

The existing AMD64 mapper uses a reserved window, UC PAT, supervisor and NX
attributes, and checks physical width. Its legacy API lacks generation-bound
handles and a serialized lifetime contract. A future owner must reserve a
contiguous range, roll back partial failures, enforce read-only access, serialize
readers with retirement and perform required TLB shootdowns before reuse.
Until those requirements and trusted resource handoff exist, no AHCI mapping
or register read is performed.

## R17R9

The inline BootInfo v5 handoff and scoped read-only mapping replace the
proposed interface above. See [the handoff contract](INPUT3D_FIRMWARE_PCI_RESOURCE_HANDOFF.md)
for admission rules, firmware limitations and mapping lifetime.
