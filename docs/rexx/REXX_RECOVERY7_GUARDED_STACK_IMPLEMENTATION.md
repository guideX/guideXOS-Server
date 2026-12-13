# RECOVERY7 guarded supervisor stack

**Status:** implemented and hosted-qualified for mapping ownership and rollback; native kernel mapping and fault delivery remain unqualified.

**Source commits:** `03a62b16832c297d719b08a335c3c2142ed8fc6b` (guarded mapping and private-stack integration), `d00c2131720d9b4d1a37194db513191e7f85dc32` (opt-in build wiring), `9d77eaa76b015fa2a9baacf307674f1881999f80` (emergency exception entry), `e0891c98ee7b5eef056398d1d72571d2b3358dd7` (hosted regressions).

## Mapping contract

RECOVERY7 extends the existing physical-frame owner with `FrameKind::KernelSupervisorStack`. It uses the existing AMD64 `AddressSpacePlatform` services for current CR3, physical mapping, NX, safe invalidation, and single-core interrupt exclusion. It does not route this CPL0 stack through `TaskAddressSpace` or its user-accessible stack API.

| Region | Virtual range | Contract |
| --- | --- | --- |
| Lower guard | `0x0000007F00000000–0x0000007F00001000` | One absent 4 KiB page |
| Usable stack | `0x0000007F00001000–0x0000007F00101000` | 1 MiB, 256 pages, supervisor writable and NX |
| Top | `0x0000007F00101000` | Exclusive, 16-byte aligned stack top |

The fixed reservation occupies PML4[0]/PDPT[508]/PD[0], a branch already shared by cloned task roots. The mapper requires the kernel PML4[0] branch to be present, writable, and supervisor-only; it rejects an occupied PDPT slot. It clears both 512-entry tables, installs the 256 leaves and frame ownership bits, then publishes the parent entry. The guard leaf is never installed.

Each reservation owns 256 stack frames and two `PageTableStorage` frames under the fixed REXX owner ID. The global reservation and RECOVERY6 invocation gate admit one active stack at a time. Reservation is refused unless NX and safe TLB invalidation are available.

## Teardown and failures

After the assembly switch has returned to the caller's original RSP, teardown clears usable leaves and invalidates the guard plus all usable pages. It then unlinks the child and parent table entries, invalidates the range again, and only then releases frames. Allocation failures before publishing the parent roll back every owned frame. If invalidation or ownership cleanup cannot be proven, the mapping is quarantined in a retryable active handle; interpreter entry is refused and a later call can retry teardown. Frame-owner checks prevent double release.

The guarded path is compiled only for AMD64 `REXX_INTEGRATION=1` under `GXOS_REXX_RECOVERY7_GUARDED_STACK`. The default profile does not compile its source or enable the stack-probe flag. The production shell still returns RC 127.

## Evidence

- `evidence/recovery7/memory-foundation.log`: hosted memory foundation pass, including supervisor permissions, guard placement, shared mapping, duplicate reservation, rollback, invalidation failure quarantine/retry, repeated allocation, and exact frame accounting.
- `evidence/recovery7/private-stack.log`: Win64 stack-switch ABI, exact RSP restoration, repeated calls, invocation admission, and callback unwind. This harness tests the stack-switch boundary; guarded mapping behavior is exercised separately by the memory foundation harness.
- `evidence/recovery7/amd64-integration-build.log`: opt-in PE and ELF kernel builds succeeded.
- `evidence/recovery7/default-off-isolation.json`: default dry run contains no REXX source/object or `GXOS_REXX_*` compile flags.

These are hosted tests and builds, not native CR3/TLB or hardware fault-delivery qualification.
