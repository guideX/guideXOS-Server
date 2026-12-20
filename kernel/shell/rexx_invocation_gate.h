// Nonblocking, SMP-safe admission shared by interpreter invocation and
// process-global callback registration. This is an internal kernel bridge.

#ifndef KERNEL_SHELL_REXX_INVOCATION_GATE_H
#define KERNEL_SHELL_REXX_INVOCATION_GATE_H

#ifdef __cplusplus
extern "C" {
#endif

// The synchronous caller supplies the address of its private, live scope.
// Contenders fail immediately; they never spin or wait.
int guidexos_rexx_invocation_try_acquire(const void* owner);

// Releases only on an exact owner match. The address is local to the caller
// and remains live until release. Admission alone confers no compile permit.
int guidexos_rexx_invocation_release(const void* owner);

#ifdef __cplusplus
}
#endif

#endif // KERNEL_SHELL_REXX_INVOCATION_GATE_H
