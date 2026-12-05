# RECOVERY6 indirect-call reconciliation

## Counts

The preserved compiler graphs reconcile the historical totals as follows:

| Evidence set | `__indirect_call` records | Interpretation |
| --- | ---: | --- |
| RECOVERY4 documentation | 44 | Historical text count; three records have no matching entry in the preserved raw graphs. |
| RECOVERY4 preserved `.ci` files | 41 | 37 records from REXX translation units and four from unrelated kernel translation units. |
| RECOVERY5 original `REXX_SUPPORT` C compilation | 36 | Ten REXX C translation units. |
| RECOVERY5 integration compilation | 37 | The same 36 C records plus one C++ private-stack entry record. |

The four unrelated RECOVERY4 records are in the memory-foundation, interrupts, and native-ELF graphs. That leaves 37 REXX records in the preserved RECOVERY4 reports, matching RECOVERY5 integration. The seven-record difference between the old documented 44 and the integration 37 therefore consists of those four unrelated records plus three records absent from the preserved RECOVERY4 reports. Available files cannot identify or classify the missing three further; no synthetic call sites are added to make the totals agree.

The integration 37 records refer to 27 unique source locations and expressions. Ten are repeated graph records: eight extra instances of the VM output-writer expression at `rexx_vm.c:2391`, one repeat at `rexx_os_io.c:319`, and one repeat at `rexx_os_io.c:390` emitted in separate graph contexts. The original source snapshot and integrated adapters differ in `rexx_builtin.c`, `rexx_cli.c`, and `rexx_cli.h`, but both compiled C snapshots report 36 C edges. The additional integration edge is the C++ stack entry thunk.

## Source-site index

The machine inventory contains every emitted record, its graph filename and line, the source path from that report, and a three-line source expression context. The 27 unique locations group this way:

| Source | Locations | Callback family |
| --- | --- | --- |
| `rexx_builtin.c` | 4685, 4688 | Context-aware and legacy built-in descriptor dispatch |
| `rexx_cli.c` | 54 | Optional output-capability reader |
| `rexx_data_stack.c` | 48, 76, 150 | Per-VM data-stack allocation and release |
| `rexx_os_io.c` | 272, 275, 283, 305, 319, 390 | VFS operations, close cleanup, and ADDRESS fallback |
| `rexx_output.c` | 172, 190 | Host write and flush |
| `rexx_private_stack.cpp` | 35 | Invocation entry callback |
| `rexx_vm.c` | 415, 1670, 2051, 2152, 2204, 2230, 2391, 2493, 2498, 3519, 6139, 6141 | Clock, output capability, byte stream, output, command dispatch, and input callbacks |

This report count is compiler output, not a count of target functions or a proof that every target stack is bounded. RECOVERY6 closes the supported default callback choices in the next matrix; user-provided/optional service callbacks remain unavailable in the production shell and therefore are not credited as bounded production targets.

Evidence and reproduction: `evidence/recovery6/indirect-call-inventory.json` and `evidence/recovery6/indirect_call_inventory.py`.
