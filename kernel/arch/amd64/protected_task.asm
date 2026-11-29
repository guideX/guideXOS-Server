;
; Narrow AMD64 privilege-transition helpers for the development-only CPL3 task.
; All calls and returns use the Microsoft x64 ABI used by the freestanding kernel.
;
; Provenance (DOTNET_RECOVERY3-R1):
;   Adapted from CPU Improvements 38693e65 kernel/arch/amd64/protected_task.asm
;   (blob 1ee274e6), which is Main Integration S22R28 14be308b (blob 441ddf76)
;   plus the CPU7C1 `cld` in the exit stub.
; .NET changes:
;   1. Assembled only in the CPL3 diagnostic profile (kernel/Makefile
;      CPL3_DIAGNOSTIC=1). Any other assembly of this file is an error.
;   2. Selector, RFLAGS, MSR and stack-size literals come from
;      amd64_privilege_contract.inc, which the hosted regression checks
;      against the shared C++ contract header.
;   3. The exit stub restores the kernel FS/GS base MSRs again *after*
;      reloading the FS/GS selectors. In long mode a selector load into FS/GS
;      replaces the hidden base with the descriptor base (0), which would
;      erase the NativeAOT TLS bridge (IA32_GS_BASE). Main's order restored
;      the bases first and then overwrote them with the selector reload.
; Ownership: Main Integration owns the protected-task lifecycle. .NET carries
; this copy only until it can consume the shared implementation.
;
; R1 status: no C++ declaration of gxos_amd64_enter_user exists in the .NET
; kernel, no vector 0x80 gate is installed, and the exit dispatcher halts.
; Nothing can reach CPL3 through this file in RECOVERY3-R1.
;

%ifndef GXOS_ENABLE_CPL3_DIAGNOSTIC
%error "protected_task.asm is CPL3-diagnostic only; build with CPL3_DIAGNOSTIC=1"
%endif

%include "amd64_privilege_contract.inc"

bits 64
section .text align=16

global gxos_amd64_call_on_lifecycle_stack
global gxos_amd64_enter_user
global gxos_amd64_user_exit_stub
global gxos_amd64_user_exit_stub_end
extern gxos_protected_task_kernel_resume_rsp
extern gxos_protected_task_kernel_resume_rip
extern gxos_protected_task_kernel_resume_rflags
extern gxos_protected_task_kernel_fs_base
extern gxos_protected_task_kernel_gs_base
extern gxos_amd64_user_exit_dispatch

; void gxos_amd64_call_on_lifecycle_stack(void (*entry)(void*), void* arg)
; RCX=entry, RDX=arg. Keep the desktop/boot stack untouched while task setup,
; entry, return, and off-stack cleanup run on a separate kernel-owned stack.
gxos_amd64_call_on_lifecycle_stack:
    push rbp
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    mov r15, rsp
    lea rsp, [rel gxos_task_lifecycle_stack_top]
    and rsp, -16
    sub rsp, 32
    mov rax, rcx
    mov rcx, rdx
    call rax
    mov rsp, r15
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    pop rbp
    ret

; void gxos_amd64_enter_user(uint64_t entry, uint64_t userRsp)
; RCX=entry, RDX=userRsp. The caller has already activated the task CR3 and
; configured the TSS RSP0. Save a normal kernel continuation, then construct
; the five-qword CPL3 IRETQ frame with interrupts and I/O privilege disabled.
gxos_amd64_enter_user:
    push rbp
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    ; Keep the call arguments in saved nonvolatile registers while the MSR
    ; sequence below reuses RCX, RDX, RAX, and RDX.
    mov r12, rcx
    mov r13, rdx
    mov [rel gxos_protected_task_kernel_resume_rsp], rsp
    lea rax, [rel .kernel_resume]
    mov [rel gxos_protected_task_kernel_resume_rip], rax
    pushfq
    pop rax
    mov [rel gxos_protected_task_kernel_resume_rflags], rax
    cli

    ; User code starts with no inherited FS/GS bases. Preserve the kernel
    ; values so the exit path can restore them before resuming kernel C++.
    mov ecx, GXOS_MSR_FS_BASE
    rdmsr
    shl rdx, 32
    or rax, rdx
    mov [rel gxos_protected_task_kernel_fs_base], rax
    xor eax, eax
    xor edx, edx
    wrmsr
    mov ecx, GXOS_MSR_GS_BASE
    rdmsr
    shl rdx, 32
    or rax, rdx
    mov [rel gxos_protected_task_kernel_gs_base], rax
    xor eax, eax
    xor edx, edx
    wrmsr

    ; Long-mode DS/ES checks still apply to data selectors. Install the
    ; flat DPL3 data selector before IRETQ; the exit stub restores kernel DS/ES.
    mov ax, GXOS_USER_DATA_SELECTOR
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    push qword GXOS_USER_DATA_SELECTOR ; user SS (RPL3)
    push r13                           ; user RSP
    push qword GXOS_USER_RFLAGS        ; sanitized RFLAGS: reserved bit 1, IF=0, IOPL=0
    push qword GXOS_USER_CODE_SELECTOR ; user CS (RPL3)
    push r12                           ; user RIP

    ; Do not disclose kernel caller register contents to the user diagnostic.
    xor eax, eax
    xor ebx, ebx
    xor ecx, ecx
    xor edx, edx
    xor esi, esi
    xor edi, edi
    xor ebp, ebp
    xor r8d, r8d
    xor r9d, r9d
    xor r10d, r10d
    xor r11d, r11d
    xor r12d, r12d
    xor r13d, r13d
    xor r14d, r14d
    xor r15d, r15d
    iretq

.kernel_resume:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    pop rbp
    ret

; CPL3-only vector 0x80 gate. The CPU switches to the current TSS RSP0 and
; pushes SS:RSP:RFLAGS:CS:RIP. Save every GPR before the Microsoft-ABI call.
; The push order below defines amd64_protected_task::UserExitFrame (r15 at
; offset 0 ... rax at 112, then the CPU frame at 120).
gxos_amd64_user_exit_stub:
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
    ; CPU7C1: CPL3 controls DF and the interrupt gate does not clear it. The
    ; Microsoft x64 ABI requires DF=0 at the C++ call. The kernel continuation
    ; below restores its own saved RFLAGS, so user DF never reaches it.
    cld
    mov rcx, rsp
    sub rsp, 32

    ; Restore trusted kernel segment bases before entering C++ dispatch.
    mov ecx, GXOS_MSR_FS_BASE
    mov rax, [rel gxos_protected_task_kernel_fs_base]
    mov rdx, rax
    shr rdx, 32
    wrmsr
    mov ecx, GXOS_MSR_GS_BASE
    mov rax, [rel gxos_protected_task_kernel_gs_base]
    mov rdx, rax
    shr rdx, 32
    wrmsr
    lea rcx, [rsp + 32]
    call gxos_amd64_user_exit_dispatch

    mov rsp, [rel gxos_protected_task_kernel_resume_rsp]
    mov ax, GXOS_KERNEL_DATA_SELECTOR
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    ; .NET: the selector loads above zeroed the FS/GS hidden bases. Restore
    ; the kernel values last so the NativeAOT GS-based TLS survives.
    mov ecx, GXOS_MSR_FS_BASE
    mov rax, [rel gxos_protected_task_kernel_fs_base]
    mov rdx, rax
    shr rdx, 32
    wrmsr
    mov ecx, GXOS_MSR_GS_BASE
    mov rax, [rel gxos_protected_task_kernel_gs_base]
    mov rdx, rax
    shr rdx, 32
    wrmsr
    push qword [rel gxos_protected_task_kernel_resume_rflags]
    popfq
    jmp qword [rel gxos_protected_task_kernel_resume_rip]
gxos_amd64_user_exit_stub_end:

section .bss align=16
global gxos_amd64_user_entry_stack_bottom
global gxos_amd64_user_entry_stack_top
global gxos_task_lifecycle_stack_top

gxos_amd64_user_entry_stack_bottom:
    resb GXOS_TRANSITION_STACK_BYTES
gxos_amd64_user_entry_stack_top:

align 16
gxos_task_lifecycle_stack_bottom:
    resb GXOS_LIFECYCLE_STACK_BYTES
gxos_task_lifecycle_stack_top:
