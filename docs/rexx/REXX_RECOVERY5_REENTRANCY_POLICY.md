# RECOVERY5 reentrancy policy

## Effective production policy

REXX execution from the shell is disabled. shell_cmd_rexx returns RC 127 before calling the CLI. This is the only production policy currently enforced at the shell boundary.

The link-visible private-stack helper gives each call a fresh stack and its API permits nested helper calls. That ownership property prevents two invocations from sharing one stack, but it does not bound nested calls, cumulative heap use, the original shell stack, or callback-driven interpreter recursion. It is not permission to reenter the production interpreter.

## Current callback ownership

- VM state, clock/input/address/output callbacks, and byte-stream providers are stored per VM. The API documents that concurrent VM access is unsupported. Some setters require quiescent state, and byte-stream/output-capability paths have callback-active checks.
- VFS operation registration and the low-level ADDRESS dispatcher are process-global mutable state in rexx_os_io.c. They have no SMP lock or invocation ownership token.
- The REXX allocation shim uses global live-allocation and byte counters that are plain size_t values, not atomic.
- The kernel shell output and VFS callbacks enter kernel services. Their full downstream stack and reentry behavior are not bounded in the current reports.
- A caller can pass an arbitrary RexxPrivateStackEntry to the stack helper. Production shell execution currently never reaches that call through the disabled command.

## Enforced policy for any future execution path

Until the implementation and acceptance gates below are complete:

1. Do not call the REXX CLI recursively or concurrently from ADDRESS, output, VFS, allocator, clock, PULL, byte-stream, or other callbacks.
2. Do not retain callback context beyond the synchronous VM invocation. Do not hand callback work to an asynchronous continuation that may outlive the VM or stack owner.
3. Treat the process-global VFS and ADDRESS registries as immutable while a VM is live; do not replace them concurrently.
4. Do not interpret distinct private-stack allocations as evidence that unlimited nesting is safe.

Before any shell enablement, either convert mutable registries and diagnostics to invocation-owned/SMP-safe state or add a kernel SMP-safe try gate that rejects a nested or concurrent interpreter call before allocating/switching stacks. Define the callback allowlist and stack budget, then qualify nested rejection and concurrent attempts under hosted and native builds. The current code has no such invocation gate, so the execution gate remains closed.
