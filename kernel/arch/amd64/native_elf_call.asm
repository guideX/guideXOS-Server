;
; Call an amd64 Native ELF entry point on an app-owned stack.
; The kernel and guideXOS C ABI both use the Microsoft x64 register ABI on
; this target: entry=RCX, context=RDX, stackTop=R8.  The loaded application
; receives RCX=context and returns a gx_result in RAX.
;

[BITS 64]

section .text
global gxos_native_call_on_stack
global gxos_native_call_on_stack_end
extern gxos_native_set_fault_recovery

gxos_native_call_on_stack:
    push rbp
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    ; CPU7D3: keep the caller's RFLAGS. Exception entry uses interrupt gates,
    ; so the recovery continuation (.fault_return) arrives with IF=0 and no
    ; IRETQ; it restores this word so the caller resumes with its own IF/DF.
    pushfq
    mov r15, rsp
    mov r11, rcx

    ; Record the kernel-side stack and the recovery label before entering an
    ; external ELF.  Exception entry can abandon the app stack and jump back
    ; here after the native fault dispatcher has captured the full frame.
    ; CPU7D3: the nine pushes leave RSP 0 mod 16; reserve the 32-byte home
    ; space so the Microsoft x64 call is aligned and cannot overwrite the
    ; saved registers. RSP is replaced by the app stack below.
    mov r14, r11
    mov r13, rdx
    sub rsp, 32
    mov rcx, r15
    lea rdx, [rel .fault_return]
    call gxos_native_set_fault_recovery
    mov r11, r14

    mov rsp, r8
    and rsp, -16
    sub rsp, 32
    mov rcx, r13
    call r11

.normal_return:
    mov rsp, r15
    add rsp, 8                     ; saved RFLAGS: a normal return keeps the app's
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    pop rbp
    ret

.fault_return:
    mov eax, 0xFFFFFFFC            ; GX_ERROR_FAILED
    ; The exception stub installed the saved kernel stack in RSP.
    popfq                          ; CPU7D3: the caller's IF and DF, not the gate's
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    pop rbp
    ret

gxos_native_call_on_stack_end:

; CPU7D3: the Native ELF runtime stack slot (amd64_native_elf_stack.h).
; One page-aligned 16 KiB guard directly below the 128 KiB usable stack, in
; kernel BSS that nothing else owns. The guard is made non-present only while
; a runtime holds the slot. Sizes must equal runtime_stack::kGuardBytes and
; runtime_stack::kUsableBytes.
%define GXOS_RUNTIME_STACK_GUARD_BYTES 16384
%define GXOS_RUNTIME_STACK_BYTES 131072

section .bss bss align=4096
global gxos_native_runtime_stack_guard
global gxos_native_runtime_stack_bottom
global gxos_native_runtime_stack_top

alignb 4096
gxos_native_runtime_stack_guard:
    resb GXOS_RUNTIME_STACK_GUARD_BYTES
gxos_native_runtime_stack_bottom:
    resb GXOS_RUNTIME_STACK_BYTES
gxos_native_runtime_stack_top:
