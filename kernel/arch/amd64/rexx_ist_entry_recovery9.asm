; RECOVERY8R5 AMD64/Win64 kernel entry. All hardware IST writes and
; normalization stay in the disposable top 256 bytes. Work starts below it.
bits 64
default rel

%define LANDING_BYTES 256
%define FRAME_BYTES 176
%define STACK_BYTES 16384
%define WORK_OFFSET (STACK_BYTES - LANDING_BYTES - FRAME_BYTES)
%define VECTOR 120
%define ERROR 128
%define RIP_SLOT 136
%define CS_SLOT 144

extern gxos_exception_stack
%ifdef GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC
extern gxos_s22r30_irq_stack
%endif
extern gxos_exception_dispatch_active, gxos_ist_terminal_capture
extern gxos_exception_nested_vector, gxos_exception_nested_error
extern gxos_exception_nested_rip, gxos_exception_nested_cs
%ifdef GXOS_REXX_RECOVERY9_NATIVE_DIAGNOSTIC
extern gxos_recovery9_mode, gxos_recovery9_nested_ud_site
extern gxos_rexx_general_exception_entry_stack
%endif
extern irq_dispatch, gxos_native_exception_dispatch
extern gxos_native_fault_recovery_rsp, gxos_native_fault_recovery_rip
extern gxos_protected_task_kernel_resume_rsp, gxos_protected_task_kernel_resume_rip
extern gxos_protected_task_kernel_resume_rflags
extern gxos_protected_task_kernel_fs_base, gxos_protected_task_kernel_gs_base

section .text
global gxos_ist_entry_begin, gxos_ist_entry_end
gxos_ist_entry_begin:

; Exceptions and IRQs retain their respective existing frame contracts.
%macro EXCEPTION_STUB 2
global exception_stub_%1
exception_stub_%1:
%if %2 = 0
    push 0
%endif
    push %1
    push r15
    push r14
    push r13
    push r12
    push r11
    push r10
    push r9
    push r8
    push rdi
    push rsi
    push rbp
    push rbx
    push rdx
    push rcx
    push rax
    jmp ist_admit
%endmacro

%macro IRQ_STUB 1
global irq_stub_%1
irq_stub_%1:
    push 0
    push (32 + %1)
    push rax
    push rcx
    push rdx
    push rbx
    push rbp
    push rsi
    push rdi
    push r8
    push r9
    push r10
    push r11
    push r12
    push r13
    push r14
    push r15
    jmp ist_admit
%endmacro
EXCEPTION_STUB 0, 0
EXCEPTION_STUB 1, 0
EXCEPTION_STUB 2, 0
EXCEPTION_STUB 3, 0
EXCEPTION_STUB 4, 0
EXCEPTION_STUB 5, 0
EXCEPTION_STUB 6, 0
EXCEPTION_STUB 7, 0
EXCEPTION_STUB 8, 1
EXCEPTION_STUB 9, 0
EXCEPTION_STUB 10, 1
EXCEPTION_STUB 11, 1
EXCEPTION_STUB 12, 1
EXCEPTION_STUB 13, 1
EXCEPTION_STUB 14, 1
EXCEPTION_STUB 15, 0
EXCEPTION_STUB 16, 0
EXCEPTION_STUB 17, 1
EXCEPTION_STUB 18, 0
EXCEPTION_STUB 19, 0
EXCEPTION_STUB 20, 0
EXCEPTION_STUB 21, 1
EXCEPTION_STUB 22, 0
EXCEPTION_STUB 23, 0
EXCEPTION_STUB 24, 0
EXCEPTION_STUB 25, 0
EXCEPTION_STUB 26, 0
EXCEPTION_STUB 27, 0
EXCEPTION_STUB 28, 0
EXCEPTION_STUB 29, 1
EXCEPTION_STUB 30, 1
EXCEPTION_STUB 31, 0
IRQ_STUB 0
IRQ_STUB 1
IRQ_STUB 2
IRQ_STUB 3
IRQ_STUB 4
IRQ_STUB 5
IRQ_STUB 6
IRQ_STUB 7
IRQ_STUB 8
IRQ_STUB 9
IRQ_STUB 10
IRQ_STUB 11
IRQ_STUB 12
IRQ_STUB 13
IRQ_STUB 14
IRQ_STUB 15
ist_admit:
    mov r12, rsp
    ; A delivery during entry, release, or handoff must never resume that
    ; code. This also covers the interval before the owner CAS.
    mov eax, [r12 + CS_SLOT]
    and eax, 3
    cmp eax, 3
    je .try_owner
    test eax, eax
    jnz ist_terminal             ; CPL1/2 are unsupported
    mov rax, [r12 + RIP_SLOT]
    lea rdx, [rel gxos_ist_entry_begin]
    cmp rax, rdx
    jb .try_owner
    lea rdx, [rel gxos_ist_entry_end]
    cmp rax, rdx
    jb ist_terminal
.try_owner:
    xor eax, eax
    mov edx, 1
    lock cmpxchg dword [rel gxos_exception_dispatch_active], edx
    jne ist_terminal

    ; Only IRQ0 in the optional timer profile lands and works on IST2.
    lea rdi, [rel gxos_exception_stack + WORK_OFFSET]
%ifdef GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC
    cmp qword [r12 + VECTOR], 32
    jne .work_selected
    lea rdi, [rel gxos_s22r30_irq_stack + WORK_OFFSET]
.work_selected:
%endif
    mov r13, r12
    mov rsi, r12
    mov r12, rdi
    mov rsp, rdi
    mov ecx, FRAME_BYTES / 8
    cld
    rep movsq
    cmp qword [r12 + VECTOR], 32
    jb .exception
    mov rcx, [r12 + VECTOR]
    sub ecx, 32
    mov rdx, r12
    sub rsp, 32
    call irq_dispatch
    add rsp, 32
    mov dword [rel gxos_exception_dispatch_active], 0
    mov rsp, r12
    pop r15
    pop r14
    pop r13
    pop r12
    pop r11
    pop r10
    pop r9
    pop r8
    pop rdi
    pop rsi
    pop rbp
    pop rbx
    pop rdx
    pop rcx
    pop rax
    add rsp, 16
    iretq

.exception:
    mov rcx, r12
    mov rdx, r13
    sub rsp, 32
    call gxos_native_exception_dispatch
    add rsp, 32
    mov dword [rel gxos_exception_dispatch_active], 0
    test rax, rax
    jz .return_exception
    cmp rax, 2
    je .protected_recover
    mov rsp, [rel gxos_native_fault_recovery_rsp]
    jmp [rel gxos_native_fault_recovery_rip]
.return_exception:
    mov rsp, r12
    pop rax
    pop rcx
    pop rdx
    pop rbx
    pop rbp
    pop rsi
    pop rdi
    pop r8
    pop r9
    pop r10
    pop r11
    pop r12
    pop r13
    pop r14
    pop r15
    add rsp, 16
    iretq
.protected_recover:
    mov rsp, [rel gxos_protected_task_kernel_resume_rsp]
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ecx, 0xC0000100
    mov rax, [rel gxos_protected_task_kernel_fs_base]
    mov rdx, rax
    shr rdx, 32
    wrmsr
    mov ecx, 0xC0000101
    mov rax, [rel gxos_protected_task_kernel_gs_base]
    mov rdx, rax
    shr rdx, 32
    wrmsr
    ; Keep IF clear while RIP is inside the guarded IST entry.
    ; The kernel continuation restores flags after leaving this range.
    jmp [rel gxos_protected_task_kernel_resume_rip]

ist_terminal:
    cli
    xor eax, eax
    mov edx, 1
    lock cmpxchg dword [rel gxos_ist_terminal_capture], edx
    jne .halt
    mov rax, [r12 + VECTOR]
    mov [rel gxos_exception_nested_vector], rax
    mov rax, [r12 + ERROR]
    mov [rel gxos_exception_nested_error], rax
    mov rax, [r12 + RIP_SLOT]
    mov [rel gxos_exception_nested_rip], rax
    mov rax, [r12 + CS_SLOT]
    mov [rel gxos_exception_nested_cs], rax
    mov dword [rel gxos_ist_terminal_capture], 2
%ifdef GXOS_REXX_RECOVERY9_NATIVE_DIAGNOSTIC
    ; Report the same-IST diagnostic without using a stack or C++.
    cmp dword [rel gxos_recovery9_mode], 4
    jne .halt
    cmp qword [r12 + VECTOR], 6
    jne .nested_fail
    cmp qword [r12 + ERROR], 0
    jne .nested_fail
    cmp qword [r12 + CS_SLOT], 8
    jne .nested_fail
    lea rax, [rel gxos_recovery9_nested_ud_site]
    cmp [r12 + RIP_SLOT], rax
    jne .nested_fail
    lea rax, [rel gxos_rexx_general_exception_entry_stack + STACK_BYTES - LANDING_BYTES]
    cmp r12, rax
    jb .nested_fail
    lea rax, [rel gxos_rexx_general_exception_entry_stack + STACK_BYTES - FRAME_BYTES]
    cmp r12, rax
    ja .nested_fail
    cmp dword [rel gxos_exception_dispatch_active], 1
    jne .nested_fail
    lea r8, [rel .nested_pass_text]
    jmp .nested_output
.nested_fail:
    lea r8, [rel .nested_fail_text]
.nested_output:
    cld
.next_char:
    mov al, [r8]
    test al, al
    jz .halt
    mov r10b, al
    mov ecx, 65536
.wait_uart:
    mov dx, 0x3FD
    in al, dx
    test al, 0x20
    jnz .send_char
    loop .wait_uart
    jmp .halt
.send_char:
    mov dx, 0x3F8
    mov al, r10b
    out dx, al
    inc r8
    jmp .next_char
.nested_pass_text: db "[RECOVERY9-RESULT] scenario=nested pass=1 vector=6 same_ist=3 terminal=1 cleanup=none", 10, 0
.nested_fail_text: db "[RECOVERY9-RESULT] scenario=nested pass=0 terminal=1 cleanup=none", 10, 0
%endif
.halt:
    hlt
    jmp .halt
gxos_ist_entry_end:
