# AHCI observation and handoff contract

R17R7 permits informational observation and hosted simulation only. Gate E
requires independently established ownership and settlement for the complete
affected requester scope. Physical qualification remains on PHYSICAL_BOOT_HOLD.

## Reference and scope

The architectural reference is Intel's [AHCI 1.3.1 specification](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/serial-ata-ahci-spec-rev1-3-1.pdf),
sections 3.1, 3.3, 5.5, 6.2 and 10.6. Section 10.6 describes the optional
CAP2.BOH mechanism. OS software requests ownership with BOHC.OOS and waits
for BIOS ownership to clear. The specification describes a 25 ms observation
interval and at least two seconds for BIOS work when BIOS busy is asserted
within that interval. A platform without this capability needs a separately
qualified ownership procedure.

The installed QEMU reports 11.0.0, revision
`a4bb4b10c9d43d416f6e8bc9bb5c8f372fd80769`. Its
[ICH9 model](https://github.com/qemu/qemu/blob/a4bb4b10c9d43d416f6e8bc9bb5c8f372fd80769/hw/ide/ich.c)
registers an AHCI memory BAR and six ports. The
[AHCI model](https://github.com/qemu/qemu/blob/a4bb4b10c9d43d416f6e8bc9bb5c8f372fd80769/hw/ide/ahci.c)
initializes its version to 1.0 and implements its own command processing.
These source observations do not establish the running firmware's behavior,
physical-controller behavior, or independent DMA settlement.

## Observation

`ahci_observation.h` provides bounded register interpretation through a
read-only adapter. It requires a verified identity, current generation,
memory decoding, matching assigned resource extent and verified mapping.
It checks arithmetic and bounds each aligned read. CAP2 is considered only
for supported revisions, and BOHC only when BOH is set. PI may be sparse.
Implemented port registers are sampled without following CLB or FB pointers.
Repeated command and global reads reject detected changes. The samples are
non-atomic and can miss changes between reads.

The current production PCI interface exposes BAR values without verified
assigned resource lengths. The boot service therefore revalidates routed
AHCI PCI identities and records BAR5, but does not map or read the ABAR.
MMIO state, firmware ownership, activity and engines remain unknown.
Mapping a guessed span or sizing a BAR by writing configuration space is
outside this phase. The service has no public register-snapshot publisher.
The stored observation is retired on lifecycle epoch changes and rejected
when its requester generation is no longer current.

An idle-looking snapshot is informational. BME, BOHC release, clear CI/SACT,
and stopped engines cannot independently establish settled transactions.
No observation grants a kernel owner, a verified drain, or DMA permission.
The R14 policy continues receiving unknown hardware evidence.

## Future owner-led procedure

The hosted-only model in `tests/ahci_handoff_model.h` represents a supported
handoff, bounded acknowledgment, closure of submissions, command completion,
command-engine stop, FIS-engine stop and independent drain evidence. It retains
backing on failure and requires a fresh assessment before retry. A busy
observation within 25 ms requires the modeled two-second allowance. Its
events stand for evidence supplied by a future qualified owner. They are
synthetic and cannot be published to the kernel service.

The actual owner must identify firmware and driver responsibility, prevent
new submissions, account for commands and completions, stop engines in the
specification's permitted order and verify readback with timeouts. It must
retain command-list, FIS, PRDT and data backing until independently verified
transaction settlement. Clearing ST can clear CI/SACT and cannot itself
prove successful completion. Unexpected reset, changed identity or route,
expired evidence, invalid reads, busy firmware and unproven drain invalidate
the attempt. Failure quarantines reachable memory and leaves global
remapping ownership ineligible.

Global eligibility additionally requires complete requester and alias
accounting, coordinated ownership of each affected device and the remapping
unit, preserved mappings for continuing devices, and separately qualified
hardware programming and isolation. No live handoff or engine stop is
implemented in this phase.

## R17R8

BAR decoding is checked before the service records AHCI identity. Trusted per-BAR extents and a generation-bound mapping owner remain unavailable. No register reads are enabled. See INPUT3D_PCI_MMIO_RESOURCE_CONTRACT.md.
## R17R9

The boot observer may use a validated firmware BAR and an exclusive read-only
mapping. Its lease ends before unmapping. A valid sample remains informational
and establishes no ownership or DMA drain. See
[the firmware handoff contract](INPUT3D_FIRMWARE_PCI_RESOURCE_HANDOFF.md).

## R17R10 evidence

Both guest runs observed AHCI 1.0 with six implemented ports and retired
the read-only mapping. Firmware handoff and drain remain unknown. No
ownership request or engine-control write was performed. See the requester
ownership gap matrix for the future owner prerequisites.
