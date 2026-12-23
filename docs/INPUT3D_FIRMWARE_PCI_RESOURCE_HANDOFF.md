# Firmware PCI resource handoff

BootInfo v5 embeds a bounded resource section in the existing loader-data page.
The kernel also accepts the exact v4 layout without the section. The section
uses little-endian bytes, a 32-byte header and up to 64 fixed 40-byte records.
The header carries magic, version, header and total sizes, record size, count,
completeness and a byte-sum checksum. The checksum detects accidental damage.
Records contain segment/BDF, BAR index and width, PCI identity and class,
host base, length, PCI I/O provenance and validation flags. No firmware
pointer or handle crosses the boundary.

The loader locates PCI I/O handles and uses GetLocation, configuration reads
and GetBarAttributes before the final memory map. It frees each resource
buffer, the handle array and the scratch map before the first exit attempt.
The exit loop uses the preallocated destination and calls only GetMemoryMap
and ExitBootServices after the first attempt. Failure halts without returning
to partially shut-down firmware.

[UEFI 2.11 section 14.4.18](https://uefi.org/specs/UEFI/2.11/14_Protocols_PCI_Bus_Support.html#efi-pci-io-protocol-getbarattributes)
defines the QWORD descriptor and End Tag. This implementation accepts one
untranslated memory range with consistent bounds and rejects other shapes.
For firmware identifying itself as EDK II, the loader also recognizes the
alignment mask returned in AddrRangeMax by
[PciBusDxe](https://github.com/tianocore/edk2/blob/master/MdeModulePkg/Bus/Pci/PciBusDxe/PciIo.c).
This requires the mask to equal the explicit length minus one and the base
to match the programmed BAR and its alignment. Record flag 3 identifies this
interpretation. The vendor string is a compatibility hint and provides no
authentication. Other inconsistent maxima are rejected.
The returned allocation has no length output. A memory-map check bounds
the 48-byte read to a firmware data region, and the fixed descriptor shape
relies on conforming firmware allocating the described pool buffer. A memory
map cannot prove the allocation's exact size. Multiple descriptors and
translated ranges remain unsupported.

The kernel validates and copies the section once, rejects duplicate or
overlapping records and requires a complete inventory. It checks the current
PCI identity, class, BAR encoding and base, and excludes overlapping RAM and
firmware memory from mapping admission. A topology epoch change invalidates
the handoff. Reuse of a BDF cannot restore it.

The boot-only AHCI observer uses the existing MMIO mapper with exclusive,
supervisor-only, uncached, NX, read-only leaves. The mapper requires CR0.WP
for read-only mappings. It rejects existing window
and identity aliases. The scoped owner holds a generation-bound lease and
retires the mapping after the last reader. Failed unmapping quarantines the
mapping and prevents further observation. This path relies on the current
single-processor kernel and local TLB invalidation. Multiprocessor support
requires a qualified cross-processor shootdown protocol.

AHCI observations remain informational. Neither resource validation nor
register snapshots establish firmware handoff, DMA drain, device ownership
or isolation. R14 authorization remains fail-closed.
