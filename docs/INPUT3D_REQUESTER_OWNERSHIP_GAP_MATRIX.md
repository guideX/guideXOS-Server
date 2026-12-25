# DMA requester ownership gaps

Both R17R10 Q35 runs enumerated the same seven segment-zero functions.
The read-only inventory observed PCI Command 0007 for each. BME alone
establishes neither active DMA nor a drain. The candidate DRHD was FED90000.
Effective aliasing remains unknown. The separate xHCI VT-d diagnostic resolved
the candidate unit while the central service reported its route unsupported.
No hardware translation or isolation was established.

| BDF / RID | ID and class | Firmware / kernel owner | Quiescence and first blocker |
| --- | --- | --- | --- |
| 00:00.0 / 0000 | 8086:29c0 host bridge 0600 | Unknown / platform | Independent endpoint capability unverified. Establish platform role and scope |
| 00:01.0 / 0008 | 1234:1111 VGA 0300 | GOP use observed / graphics | Unknown. Establish exact model DMA behavior and retained framebuffer ownership |
| 00:02.0 / 0010 | 8086:10d3 Ethernet 0200 | Firmware ownership unknown / R17R11 restricted policy denies native operations | Policy denial precedes the first E1000 MMIO read/reset; no PCI bus-master write exists in the driver. Inherited BME and engine state remain unknown; no firmware release, drain, or isolation contract |
| 00:03.0 / 0018 | 1b36:000d xHCI 0c03 | Unknown / DMA refused | No trusted ring ownership or drain |
| 00:1f.0 / 00f8 | 8086:2918 ISA bridge 0601 | Unknown / platform | Independent DMA endpoint not established. Resolve platform scope and aliases |
| 00:1f.2 / 00fa | 8086:2922 SATA 0106 | Unknown / read-only observer | Firmware release and command/FIS drain unknown |
| 00:1f.3 / 00fb | 8086:2930 SMBus 0c05 | Unknown / unknown | Independent DMA capability and ownership unverified |

All rows retain unknown hardware isolation. The RIDs above are observed
PCI identities, with effective requester aliases unverified. Bridge presence
does not establish independent endpoint DMA. The inventory is complete for
the observed PCI enumeration, with affected requester scope and aliases
still unqualified.

## Device obligations

SATA has a bounded read-only observer and hosted handoff model. AHCI 1.0
reported no supported BOHC path. Establish a platform-specific firmware
transfer, a qualified native AHCI owner, submission closure, command ledger
and completion accounting. Stop command and FIS engines in specification
order with bounded readback and independent transaction settlement. Retain
command lists, received FIS, PRDT and data buffers until settlement. A reset
or cleared CI/SACT cannot prove completion. Timeout retains reachable memory.

The observed VGA identity corresponds to QEMU standard VGA. Firmware GOP
supplied the framebuffer used by the kernel. Framebuffer CPU writes alone
do not establish device DMA. No exclusion is certified. Establish exact
model behavior, firmware ownership and retained mappings or a qualified
stop and drain before exclusion or transfer.

The Ethernet identity corresponds to Intel 82574L / E1000E. The R17R9 serial
log at `out/input3d-r17r9/runs/Boot1-06c5ab3345ef41efb054c6c4c291a18e/serial.log`
shows native E1000 initialization, DHCP discovery, five TX descriptor-tail
updates, and five TX completions. That image performed a global NIC reset,
RX/TX ring programming and engine activation, followed by network transmission.
It remains refused by the R17R10 host runner as historical containment.

R17R11 adds requester admission to the shared DMA policy architecture. The
restricted qualification build names Intel requester IDs 8086:100e, 8086:10d3
and 8086:153a and denies controller reset, bus-master enable, descriptor
programming, RX/TX activation, interrupt activation and network transmission.
BootInfo and PCI-scan entry paths check admission before NIC MMIO access. A
denied BootInfo path cannot retry through PCI scan; send, receive, interrupt
and DHCP paths also check the policy. The current NIC driver has no PCI command
write or bus-master enable implementation. This is software-path containment;
it does not establish inherited-device quiescence, firmware release, DMA drain
or hardware isolation. The candidate must report inherited state as unknown
unless separately observed, and no hardware-absence claim follows from serial
silence alone. Before any future authorized NIC DMA phase, determine firmware
network use and driver attachment, close submissions, stop TX/RX with bounded
acknowledgments, account for descriptors and outstanding transactions, and
retain rings and buffers until settlement.

The xHCI capability walk reported no USBLEGSUP. This does not prove firmware
release or drained DMA. Existing legacy handoff code and historical USB
tests do not qualify current ownership. Establish operational state, command
and event ring ownership, endpoint contexts and scratchpad lifetime,
outstanding transfers and device-specific stop evidence. R14 refuses DMA.
No rings or engines were activated for this qualification.

## Gate E

**Blocked.** Resolve affected scope and alias routing, identify every
independent requester or establish a device-specific exclusion, and obtain
trusted firmware transfer and kernel owner evidence. Preserve continuing
devices' mappings and buffers through handoff. Establish independent
settlement, remapping-unit ownership and qualified root/context tables,
invalidation, draining and isolation verification before any separately
authorized hardware phase. Software domains and MMIO observations confer
no DMA authorization. Physical boot hold remains active.

## R17R11 qualification status — 2026-12-25

**R17R11_HOST_QUALIFIED_GUEST_PENDING.** The restricted NIC requester policy,
20 hosted regressions, 26 policy/source-order assertions, AMD64 kernel and
UEFI build, authenticated build identity, and static ISO verification passed.
The final candidate source commit is `d1a2f67eaed41e7504fcc65b584f0dfcab2649ff`;
ISO SHA-256 is
`f8da85eb4fc4cd96cc52c51ee99e4577d511cd033625bc6dbfc4662a667d67c8`.
The policy denies NIC reset, bus-master enable, descriptor programming, RX/TX
activation, interrupt activation and network transmission. Its embedded
policy SHA-256 is
`aa0d44bb6145d57f82a1d54b1aa555c4cf5127d65919e53c7c19a6894cee9a0d`.

The final candidate's QAC Boot1 log records `RESTRICTED_POLICY` before the NIC
reset and no forbidden software markers. QAC degraded the reservation because
its process census was incomplete; no accepted exclusive boot is claimed and
Boot2 was not launched. Inherited hardware activity remains unproven. BME,
engine state, firmware handoff, quiescence, drain, effective requester aliases
and isolation remain unknown. Gate E stays blocked; this containment result
does not authorize xHCI DMA or advance the phase marker.
See [the R17R11 qualification report](INPUT3D_R17R11_NIC_DMA_ADMISSION.md) for
the full build, policy and hosted evidence.
