# S22R42R1 protected window runtime qualification

Outcome `S22R42R1_PROTECTED_WINDOW_RUNTIME_PARTIAL`.

## Provenance and baseline

The S22R42 branch was verified at `ae74ae051e44877a826fe50f95182000e89f4bb0`. Its recovery bundle SHA-256 matched `f0567f0a83e8a5fcd723622b6183c92d5409d893cf5331557f212da1caeb8461`. The accepted S22R41 commit `aab97dbc8af7400689192bc1331a34f3db1a609f` was an ancestor. Its recovery bundle and 79 inventory entries verified. Main was left unchanged.

Default and diagnostic builds succeeded from clean detached worktrees at `f86a0c53fda027461477f78baeb17bf8d120daeb`. Build receipts, identities, ISO verification reports and artifact hashes accompany the delivery. The diagnostic ISO SHA-256 is `6dfa1937f16568069977b6829d2457411ae340e8ab6f12afb3a8f2b155938e2f`. The pinned pilot SHA-256 is `5523c8dfed4d31b439fb2f8aa575febca13d3a1ad3a8142e2ee9ef042172e5a6`.

## Hosted results

The window runtime state test passed for upload bounds, overflow, pixel application, queue capacity and reset, owner and generation checks, and transfer bounds. Additional hosted assertions passed for window grant denial, cancellation ownership and repeated cleanup predicates. S22R37 through S22R42 hosted regressions passed, alongside the AMD64 context switch, multitask scheduler, protected task, termination, timer, extended state, exception recovery, protected resource syscall and CPL3 fault recovery contract tests. Native ELF security policy checks passed. Individual logs are in the external hosted evidence directory.

These tests do not establish live page-table validation, allocation failure rollback, compositor behavior, task resource accounting or guest execution. Those integration checks remain open.

## Managed guest evidence

QAC 2.0.0 was online. Both FXSAVE and XSAVE admission attempts exited with code 3 before guest launch. An unrelated reservation was in Recovery Required state after the coordinator lost contact before recording process identity. QAC reported zero QEMU processes and zero foreign processes. The unrelated reservation was left untouched. The two attempted reservations were cancelled or automatically retired without starting a guest. The per-profile reports and coordinator logs record the attempts.

No gate below is qualified on the final ISO.

| Gate | Pending evidence |
| --- | --- |
| A | Real launch creates a visible protected window |
| B | CPL3 execution and authenticated identity |
| C | Visible content, movement and exposure redraw |
| D | Keyboard delivery to the focused window |
| E | Mouse interaction and focus routing |
| F | Two isolated protected instances |
| G | Actual unauthorized operations denied |
| H | Fault removes only the affected window |
| I | Cancellation releases owned resources |
| J | Normal close and relaunch |
| K | Desktop, legacy applications and PIT progress |
| L | No leaked windows, surfaces, handles or task resources |

After QAC admission is restored, qualify this exact ISO under both supported profiles. Capture visual, input, serial and resource-accounting evidence for each gate. Any binary change requires a fresh qualification run.

