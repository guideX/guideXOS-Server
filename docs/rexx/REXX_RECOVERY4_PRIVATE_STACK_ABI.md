# RECOVERY4 private-stack ABI

## Ownership and lifetime

kernel::shell::rexx_run_on_private_stack allocates a fresh 1,048,576-byte stack for each synchronous invocation, with a 64-byte low canary and up to 15 alignment bytes in the allocation. It initializes the stack to a known fill, runs the entry, scans high-water use, checks the canary, and frees the allocation after the callback returns. Allocation failure exits before switching. An aligned-address overflow path frees the allocation before returning. No shared lifecycle, IRQ, exception, or CPL3 task stack is reused.

The call context remains on the caller stack, whose lifetime spans the synchronous call. Nested helper calls allocate distinct stacks. No global stack owner or reusable singleton stack is present. The regression harness verifies nested independent allocations and cleanup on callback error. Production callback-driven interpreter reentry and simultaneous SMP invocations were not separately qualified; they remain outside the accepted execution policy.

## Microsoft x64 call contract

The assembly entry is gxos_amd64_rexx_call_on_private_stack. It requires a 16-byte-aligned stack top and non-null entry, saves the original RSP through nonvolatile R12 on the caller stack, switches to the new top, reserves the required 32-byte shadow space, passes the context in RCX, and calls the entry. CALL places the callback at RSP modulo 16 equal to 8. The callback return value stays in EAX while the exact saved RSP and R12 are restored.

The wrapper modifies only volatile argument/temporary registers plus R12, which is saved and restored. The callback is responsible for preserving Microsoft x64 nonvolatile registers. The hosted probe checks all eight nonvolatile GPRs, call-entry alignment, the 32-byte shadow area, repeat calls, and exact original RSP restoration using this production assembly routine.

## Architectural state and compiler assumptions

The selected kernel flags disable the AMD64 red zone, MMX, SSE, and SSE2. The recovered interpreter, C++ adapters, and current allowed callbacks are built under those flags, so the callback cannot use SIMD/FPU instructions through compiler-generated code and the switch does not save XMM or floating-point state. The test proves GPR preservation, not XMM6-XMM15 preservation. If a future build enables SIMD/FPU use or imports a callback that uses it, this ABI is insufficient until that architectural state is preserved.

The helper is an ordinary synchronous call/return stack switch, not a scheduler context switch or interrupt-frame switch. It does not change CR3, privilege level, TSS.RSP0, or interrupt routing.

## Bounds and overflow detection

The kernel heap allocation is contiguous and has no inaccessible guard page. The canary and 0xA5 high-water scan are diagnostic checks after return; neither stops a stack overflow. The hosted test places the tested stack between VirtualAlloc no-access guard pages and exercises the production assembly. That validates the switch boundary in the hosted harness, not the kernel heap mapping.

The internal 110,272-byte estimate leaves 938,304 bytes of nominal capacity, but that figure excludes unresolved external/callback/fault paths and is not a proven margin. The shell command remains disabled with RC 127. No production stack-size budget check prevents an invocation from consuming more than the bound.
