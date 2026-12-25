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
| 00:02.0 / 0010 | 8086:10d3 Ethernet 0200 | Firmware ownership unknown / native E1000 initialized | Global NIC reset executed; RX/TX rings and engines enabled; five TX completions recorded. No trusted ownership, drain, or isolation contract |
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
updates, and five TX completions. The executed initialization path writes
`E1000_CTRL_RST` for a global NIC reset, then initializes and enables RX/TX
rings. It has no Gate E or R14 authorization check. This is actual live NIC
reset and DMA/transmit activity and disqualifies the image under the R17R10
constraint. RX engine enablement is evidenced; no received frame is claimed.
Determine firmware network use and current driver
attachment, close submissions, stop TX/RX with bounded acknowledgments,
account for descriptor completions and outstanding transactions, and retain
ring and buffer memory until settlement before any future guest run.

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
