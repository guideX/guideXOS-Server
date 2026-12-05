// Nonblocking, SMP-safe admission shared by interpreter invocation and
// process-global callback registration. This is an internal kernel bridge.

#ifndef KERNEL_SHELL_REXX_INVOCATION_GATE_H
#define KERNEL_SHELL_REXX_INVOCATION_GATE_H

#ifdef __cplusplus
extern "C" {
#endif

// Returns nonzero only when the caller atomically changes the shared gate
// from idle to owned. Contenders fail immediately; they never spin or wait.
int guidexos_rexx_invocation_try_acquire(void);

// Release a gate previously acquired by the current synchronous operation.
void guidexos_rexx_invocation_release(void);

#ifdef __cplusplus
}
#endif

#endif // KERNEL_SHELL_REXX_INVOCATION_GATE_H
