# RECOVERY4 callback qualification

## ADDRESS KERNEL

The production shell adapter still accepts only environment KERNEL and the exact lower-case command version, with optional ASCII spaces. Approved input invokes only the read-only version writer and returns RC 0. Rejected environments, mixed-case or argument-bearing commands, tabs, embedded NULs, overlong input, and version-service failure return RC 127 before unrestricted shell dispatch. The allowlist has not expanded.

The hosted bridge regression compiles the integrated shell adapter and recovered CLI and runs the callback on the production private-stack assembly. It covers allowed and rejected commands, malformed inputs, repeated callback use, version-service failure, return-code propagation, and callback cleanup. The shell command itself still returns RC 127 before loading a guest script; the test exercises the C CLI callback boundary, not an enabled shell execution path.

## Output and VFS adapters

The VFS regression invokes the integrated C ABI bridge on the private stack. It covers OPEN_READ, path resolution, short reads, not-found versus other open errors, overlong paths, close, and cleanup on failures. The host harness substitutes kernel VFS and output services, so this is adapter/control-flow coverage rather than a live kernel VFS or hardware claim.

Current compiler records include a 320-byte frame for guidexos_rexx_vfs_open and 720 bytes for kernel::vfs::open. The callback chain also includes path resolution, VFS status queries, file-size/read/close, heap allocation, and output writing. The actual VFS translation unit records individual frames, but a fully enumerated cumulative path through all filesystem implementations and external service calls was not established.

## Reentrancy and limitations

The stack helper supports nested synchronous stack ownership and the regression checks nested independent stacks. A production callback that starts a second REXX CLI while an outer CLI is active was not qualified. Concurrent invocations were not stress-tested. The REXX graph contains indirect call placeholders and the output writer and allocator call outside the REXX graph. These gaps prevent a complete callback stack bound.

No guest script is enabled. Input/stream services and existing REXX built-in limitations remain as documented in RECOVERY3. No new shell capability or command dispatch path was added.
