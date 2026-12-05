# RECOVERY6 invocation ownership

## Policy and implementation

The interpreter is single-owner: at most one invocation may be active through the production-equivalent private-stack entry. A contender is rejected immediately with `RexxPrivateStackStatus::InvocationBusy`; it never waits or spins. Admission happens after argument validation and before allocator use, stack initialization, callback state access, or interpreter initialization.

`kernel/shell/rexx_invocation_gate.cpp` holds one 32-bit gate. GCC/Clang use a compile-time lock-free assertion and acquire/release `__atomic` compare/exchange and store operations. MSVC uses `InterlockedCompareExchange` and `InterlockedExchange`. The primitive has one shared symbol and is used both by the private-stack wrapper and the process-global callback registration setters.

An RAII admission object in `rexx_private_stack.cpp` owns the gate through stack allocation, interpreter execution, post-return high-water measurement, and allocation release. Every early return releases it, including allocation failure and address-overflow validation. The stack allocation is therefore freed before another interpreter can enter. A denied caller touches no stack allocator or interpreter state.

`rexx_os_set_vfs_operations` and `rexx_os_set_address_dispatcher` acquire the same gate around copying or clearing their function pointers and borrowed context pointers. They return `REXX_OS_IO_BUSY` if an interpreter owns the gate. Sequential idle registration remains allowed. Per-VM mutable providers retain their existing VM execution-active checks and callback lifetime contracts.

## Qualification

The hosted private-stack harness passed these cases:

- Initial and repeated sequential entry, followed by successful reuse.
- Nested entry attempted from the entry callback, ADDRESS, output, and VFS callbacks; each returns BUSY without allocating another private stack.
- VFS and ADDRESS registration-change attempts during the callback; each returns BUSY and leaves the active target intact.
- Stack-allocation failure followed by a successful new invocation, proving no stale owner state.
- A competing thread while an owner is paused in a callback; the contender returns BUSY within the bounded join window, with no deadlock or leaked stack allocation.
- Existing stack switch, RSP restoration, canary, high-water, cleanup, and error-unwind regressions.

Evidence: `evidence/recovery6/hosted-d8cd9b065c804081b6bb35583b359c1e/`, `evidence/recovery6/bridge/recovery3-bridge.result.json`, and `evidence/recovery6/sanitizer/private-stack-bridge/result.json`.

The MinGW hosted private-stack test returned 0 and reported a scenario-specific high-water of 80,832 bytes. MSVC ASan returned 0 with 88,664 bytes; clang-cl UBSan returned 0 with 82,304 bytes. These are separate finite hosted measurements, not a stack maximum. The recovery3 bridge test also returned 0, exercised the real CLI callback on the private stack, exact ADDRESS KERNEL allowlist, mocked VFS open/read/close and cleanup paths, and confirmed `shell_cmd_rexx_line` stays RC 127.

## Scope and remaining lifetime rule

This is an admission boundary, not a global scheduler or lock framework. It does not protect callers that bypass `rexx_run_on_private_stack` and call the exported CLI directly. The future production shell must use the boundary for every invocation. The borrowed `context` stored with a global VFS or ADDRESS registration must remain alive until registration is replaced or cleared; the gate only prevents replacement while executing. The disabled shell currently installs no interpreter callbacks.
