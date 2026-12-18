# IA64-RECOVERY2 recovery assessment

**Outcome B — `IA64_RECOVERY2_PARTIAL`.** Host contracts pass. WSL shell access remains blocked, so pinned tools and a new target candidate could not be qualified. No guest execution was authorized or performed.

## Repository and evidence

Starting branch IA64_SUPPORT, HEAD `fbc767ca8fc8a24b865f77eba1648872021315ab`. Tracking origin/IA64_SUPPORT at the same commit, ahead/behind 0/0. One worktree. The initial tracked tree was clean. The existing untracked `docs/IA64_REPOSITORY_RESTORATION_RECOVERY1.md` was preserved. Status including ignored entries showed no ignored paths. Python runs used -B. The final local commit is the commit adding this assessment; resolve its identity with `git log -1 --format=%H` after closeout.

RECOVERY1 documented sound Git integrity and synchronization with the live branch. Its recorded historical checkpoints include 5AR9, 5AR11 and 5AR12. The 5AR10 report and source history also survive. The 5AR12R1 report and reported commit `1316ccfb2d38612ed189214d528da7bea159d56c` remain unavailable locally. No branch movement was attempted.

The historical 5AR11 r3 run reached A's first resumption and failed its low stack marker. 5AR12 records static qualification of r5 r2. The 5AR13 report records zero guest launches. The r5 r2 ELF, manifest and candidate-specific static log remain missing from the checkout. Their recorded SHA-256 values are respectively `8209d2f779363fdde9cdb23f5ec68ae88884a87d01d75aeb5955128eb1a1c4c1`, `43a6897c903f18c73435659c98a7856bc75d0e0d956231f21d5529c19a5599f9` and `83c32c9a157274779191f87697e820a3aae0ca6045e805321278b25861fca7d3`. These are historical identities.

Earlier reports retain bounded authentic kernel execution, CPU initialization, Break and General Exception, Unaligned Reference, Register NaT Consumption, stacked NaT/RSE exercise and the historical A→B→A demonstration. IA64-4G's recorded kernel SHA-256 is `ab13fabb6a92ebe039afa2afd9729f6f6ceb2529b63be2b47b0c87cf264d960c`. None of those runtime results was reproduced here.

## WSL diagnostics

| Inspection | Result |
|---|---|
| `wsl --status`, 12 s timeout | Exit 0, default Ubuntu-24.04, WSL 2; WSL1 unsupported message |
| `wsl --list --verbose`, 12 s timeout | Exit 0, Ubuntu-24.04 Running, version 2 |
| `wsl -d Ubuntu-24.04 --exec /bin/bash --noprofile --norc -c` with inspection commands, 20 s timeout | Timed out, empty stdout and stderr, no exit status from the inspection |
| Windows processes and services | vmmemWSL, wslhost, wslrelay and wslservice present; WSLService and vmcompute running |
| Distribution registration and disk | Ubuntu-24.04 registered as WSL2 under the user's AppData Local wsl directory; ext4.vhdx present, 12,939,427,840 bytes |
| Fixed disks | C: 78,552,461,312 bytes free; D: 638,060,429,312; E: 5,261,934,310,528 |
| Event logs | No matching WSL log returned by the log-name query. Recent System sample contained Hyper-V virtual-switch information events, without a demonstrated disk failure |

The shell inspection stalled before producing output. Host listing and services responded. These observations do not establish disk corruption or the root cause. The running distribution may contain unrelated workloads. No shutdown, service restart, repair, reset or disk operation was performed.

The narrow next step is owner review of active Ubuntu workloads and approval for a distribution termination and restart if the stall persists. Termination stops all processes in Ubuntu-24.04 and can lose unsaved work. Preserve the distribution and backing disk, ensure workloads are quiesced and arrange a consistent backup before any disk repair. A global WSL shutdown would affect other distributions and requires separate assessment.

## Toolchain and source

The historical GCC 13.5.0 path is `/home/guidex/opt/ia64-gcc-13.5.0-cxx/bin/ia64-linux-gcc`, recorded SHA-256 `7f5fa542213540793625d9c802c8025df60c67a3ef773dee54322392e41699fa`. Historical Ski 1.5.1 at `/home/guidex/opt/ski-dfc2902/bin/ski` has recorded SHA-256 `ff6b19cb87dbf2db39cda4478d0e49995c9a5ec9ddd05aac83191f4ba1e40b45`. Binutils 2.41 is required. RECOVERY1 reported missing target binutils and Mbed TLS sources. Current executable paths, versions, triples, hashes, libraries and Python modules could not be verified inside WSL. No substitute toolchain was installed.

The standalone source retains outgoing/incoming arguments in out0/out1, switch input mapping to r14/r15, setup preservation of b0 and PFS in stacked registers, and guarded separate 64 KiB stacks and 512-byte-aligned RSE stores. Source includes BSP bounds and frame checks, distinct branch sentinels, six-bit EC values 0x15 and 0x2a, PFS/EC save and restore, B first-entry state and suspended continuations. The switch flushes RSE, freezes it, saves RNAT and its defined-bit mask, installs BSPSTORE before RNAT, and preserves caller and spill UNAT. These are source contracts; target instructions and runtime behavior remain unverified.

The independent A marker literals are 0x415f535441434b30 and 0x415f535441434b31. Separate expected constants and fixed host expectations protect the initializer and checks. A seeds at entry SP minus 4096 and checks immediately and after both resumptions. The source and layout validators check bounds, alignment and separation from B, RSE and metadata. The historical stack [0x115010,0x125010) and marker [0x124010,0x124020) require confirmation in a new ELF. The source matches the documented 5AR12 marker design on inspection; equivalence to the missing r5 r2 bytes is unproven. The marker covers 16 bytes only.

Added negative fixtures for coordinated initializer/expectation changes and removal of each resumed check. Existing fixtures cover missing or delayed initialization, incorrect geometry and self-derived expectations.

## Debugger policy and proposed plan

The existing generator uses at most six simultaneous program breakpoints. Ski's documented ten IDs describe capacity. Host parser tests cover symbol and slot resolution, duplicates, count enforcement, command validation, incremental captures and cleanup contracts. The six frontiers are A markers seeded, B bootstrap, B EC assertion passed, first B→A call, first A resumption and final A resumption. At A resumptions capture both marker words and check their independent expectations. Use bounded incremental state snapshots and continuation evidence for the second A→B, B resumed continuation and final B→A. Stop at intentional SSC exit or the first unexpected failure. Validate candidate-resolved slots, distinct targets, command counts and cleanup before any future run. The plan remains unexecuted and requires a new ELF for address resolution.

## Validation and limits

The final host suite ran 216 tests, 208 passed, 8 skipped, zero failures. Focused cooperative, debugger and marker suites ran 100 tests successfully. Python AST parsing passed for 27 files. Bash syntax checks passed for the five build and runner scripts. Git whitespace checks passed. Negative fixture diagnostics are expected.

Target ELF build, structural checks, readelf lint, target objdump, source-to-disassembly verification and candidate-specific debugger plan remain blocked by WSL access. FP code generation and Mbed TLS profile verification remain blocked by the target tools and absent third_party/mbedtls. There is no new ELF, manifest or corresponding hash, provenance record, target disassembly or artifact inventory to certify. No historical artifact was replaced.

Next recover bounded WSL shell access with owner approval for disruptive action if needed. Verify the existing pinned tools and dependencies, then build into a fresh IA64-RECOVERY2 directory and independently validate and hash the candidate and manifest. A separately authorized standalone runtime qualification can follow only after static readiness. No kernel build, Ski guest, QEMU, QAC, scheduler integration or push occurred.

Git `fsck --full --strict --no-progress` completed with exit 0 and no diagnostics.
