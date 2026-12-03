; Synchronous AMD64 stack switch for one REXX invocation.
;
; int32_t gxos_amd64_rexx_call_on_private_stack(
;     uintptr_t stack_top, int32_t (*entry)(void*), void* context)
; Microsoft x64 arguments: RCX=stack_top, RDX=entry, R8=context.
;
; This is a normal call/return boundary, not a task or interrupt context switch.
; The kernel build disables MMX/SSE/SSE2, so the callback has no SIMD state to
; preserve. R12 holds the saved original RSP and is restored before return.

bits 64
section .text align=16

global gxos_amd64_rexx_call_on_private_stack
gxos_amd64_rexx_call_on_private_stack:
    test    rcx, 15
    jnz     .invalid
    test    rcx, rcx
    jz      .invalid
    test    rdx, rdx
    jz      .invalid

    ; Save R12 on the caller's stack and keep that exact post-push RSP in R12.
    ; The callee must preserve R12 under the Microsoft x64 ABI.
    push    r12
    mov     r12, rsp

    ; R8 is volatile. Once copied, it becomes the target's first argument.
    mov     r10, rcx
    mov     r11, rdx
    mov     rax, r8

    ; stack_top is 16-byte aligned. Reserve the mandatory caller shadow space;
    ; CALL then gives the target the required entry RSP%16 == 8.
    mov     rsp, r10
    sub     rsp, 32
    mov     rcx, rax
    call    r11

    ; Preserve EAX as the callback result while restoring the exact caller RSP.
    mov     rsp, r12
    pop     r12
    ret

.invalid:
    mov     eax, -1
    ret
