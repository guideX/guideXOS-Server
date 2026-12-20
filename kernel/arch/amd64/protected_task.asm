;
; Narrow AMD64 privilege-transition helpers for the development-only CPL3 task.
; All calls and returns use the Microsoft x64 ABI used by the freestanding kernel.
;

bits 64
section .text align=16

global gxos_amd64_call_on_lifecycle_stack
%ifdef GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC
global gxos_amd64_call_s22r30_scheduler_stack
%endif
%ifdef GXOS_ENABLE_S22R31_CPL3_TERMINATION_DIAGNOSTIC
global gxos_amd64_abandon_irq0_to_kernel_continuation
%endif
global gxos_amd64_enter_user
global gxos_amd64_user_exit_stub
global gxos_amd64_user_exit_stub_end
%ifdef GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC
global gxos_s22r36_resource_payload_begin
global gxos_s22r36_resource_payload_end
global gxos_s22r36_resource_payload_spin
global gxos_s22r36_resource_payload_workload_begin
global gxos_s22r36_resource_payload_workload_end
global gxos_s22r36_resource_expected_bytes
%endif
%ifdef GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC
global gxos_amd64_entry_probe_stub
extern gxos_amd64_entry_probe_dispatch
global gxos_amd64_s22r34_save_state
global gxos_amd64_s22r34_restore_state
global gxos_amd64_s22r34_initialize_fxsave_state
global gxos_amd64_s22r34_restore_kernel_state
extern gxos_s22r34_state_format
extern gxos_s22r34_state_mask
extern gxos_s22r34_state_initialized
extern gxos_s22r34_kernel_state_buffer
extern gxos_s22r34_user_fs_base
extern gxos_s22r34_user_gs_base
%endif
global gxos_amd64_user_kernel_resume
extern gxos_protected_task_kernel_resume_rsp
extern gxos_protected_task_kernel_resume_rip
extern gxos_protected_task_kernel_resume_rflags
extern gxos_protected_task_kernel_fs_base
extern gxos_protected_task_kernel_gs_base
extern gxos_amd64_user_exit_dispatch
%ifdef GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC
extern gxos_s22r30_irq_stack
%endif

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

%ifdef GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC
; void gxos_amd64_call_s22r30_scheduler_stack(void (*entry)(void*),
;                                              void* arg, uint64_t stackTop)
; RCX/RDX/R8 follow Microsoft x64. This runs only after an eligible IRQ0 has
; saved its complete frame on the dedicated IST stack. IF remains clear.
gxos_amd64_call_s22r30_scheduler_stack:
    push rbp
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    mov r15, rsp
    mov r12, rcx
    mov r13, rdx
    mov r14, r8
    mov rsp, r14
    and rsp, -16
    sub rsp, 32
    mov rcx, r13
    call r12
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
%endif

%ifdef GXOS_ENABLE_S22R31_CPL3_TERMINATION_DIAGNOSTIC
; Called only after IRQ0 has been acknowledged and the kernel has committed a
; generation-checked terminal state. Abandon the active IST2/dispatcher frames,
; switch to the kernel root, restore kernel segment bases, then rejoin the
; existing continuation saved by gxos_amd64_enter_user. No interrupt frame is
; fabricated and this path never executes IRETQ.
gxos_amd64_abandon_irq0_to_kernel_continuation:
    cli
    mov r12, rcx
    mov cr3, r12
    mov rax, cr3
    cmp rax, r12
    jne .s22r31_bad_kernel_cr3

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

    mov rsp, [rel gxos_protected_task_kernel_resume_rsp]
    push qword [rel gxos_protected_task_kernel_resume_rflags]
    popfq
    ; The validated saved RIP is gxos_amd64_user_kernel_resume.
    jmp qword [rel gxos_protected_task_kernel_resume_rip]

.s22r31_bad_kernel_cr3:
    cli
.s22r31_bad_kernel_cr3_halt:
    hlt
    jmp .s22r31_bad_kernel_cr3_halt
%endif

%ifdef GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC
; Resume a previously validated, task-owned IRQ frame after selective reaping.
; RCX points to the stable 176-byte InterruptContext and RDX is that task's
; validated CR3. The frame is copied to IST2 before switching roots; the
; common IRQ register layout is then restored and returned with IRETQ.
global gxos_amd64_resume_s22r32_context
gxos_amd64_resume_s22r32_context:
    cli
    cld
    mov r12, rdx
    mov r13, rcx
    lea rdi, [rel gxos_s22r30_irq_stack + 16384 - 176]
    mov rsi, r13
    mov ecx, 22
    rep movsq
    sub rdi, 176
    mov cr3, r12
    mov rsp, rdi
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
; S22R33 lifecycle work must not reuse the suspended continuation's C++ stack.
global gxos_amd64_call_s22r33_cleanup_stack
gxos_amd64_call_s22r33_cleanup_stack:
    cli
    mov r12, rcx
    mov r13, rdx
    lea rsp, [rel gxos_s22r33_cleanup_stack_top]
    and rsp, -16
    sub rsp, 32
    mov rcx, r13
    call r12
.s22r33_cleanup_returned:
    cli
    hlt
    jmp .s22r33_cleanup_returned
%endif

; void gxos_amd64_enter_user(uint64_t entry, uint64_t userRsp, uint64_t flags)
; RCX=entry, RDX=userRsp, R8=sanitized user RFLAGS. The caller has already
; activated the task CR3 and configured the TSS RSP0. Save a normal kernel continuation, then construct
; the five-qword CPL3 IRETQ frame with sanitized RFLAGS. The preemption-only
; task enables maskable interrupts; ordinary protected tasks keep IF clear.
gxos_amd64_enter_user:
    push rbp
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
%ifdef GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC
    ; S22R33 can re-enter this saved continuation after running lifecycle C++
    ; on the same kernel stack. Keep the caller's return address and callee-saved
    ; state outside that stack.
    mov rax, [rsp + 64]
    mov [rel gxos_protected_task_kernel_resume_return_address], rax
    mov [rel gxos_protected_task_kernel_resume_rbp], rbp
    mov [rel gxos_protected_task_kernel_resume_rbx], rbx
    mov [rel gxos_protected_task_kernel_resume_rsi], rsi
    mov [rel gxos_protected_task_kernel_resume_rdi], rdi
    mov [rel gxos_protected_task_kernel_resume_r12], r12
    mov [rel gxos_protected_task_kernel_resume_r13], r13
    mov [rel gxos_protected_task_kernel_resume_r14], r14
    mov [rel gxos_protected_task_kernel_resume_r15], r15
%endif
    ; Keep the call arguments in saved nonvolatile registers while the MSR
    ; sequence below reuses RCX, RDX, RAX, and RDX.
    mov r12, rcx
    mov r13, rdx
    mov r14, r8
    mov [rel gxos_protected_task_kernel_resume_rsp], rsp
    lea rax, [rel gxos_amd64_user_kernel_resume]
    mov [rel gxos_protected_task_kernel_resume_rip], rax
    pushfq
    pop rax
    mov [rel gxos_protected_task_kernel_resume_rflags], rax
    cli

    ; Preserve kernel FS/GS bases before changing selectors. In long mode,
    ; loading FS/GS selectors may replace their MSR bases, so task bases are
    ; written only after all four data selectors are installed.
    mov ecx, 0xC0000100
    rdmsr
    shl rdx, 32
    or rax, rdx
    mov [rel gxos_protected_task_kernel_fs_base], rax
    mov ecx, 0xC0000101
    rdmsr
    shl rdx, 32
    or rax, rdx
    mov [rel gxos_protected_task_kernel_gs_base], rax

    ; Install flat DPL3 data selectors before setting task FS/GS bases.
    mov ax, 0x1B
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

%ifdef GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC
    mov ecx, 0xC0000100
    mov rax, [rel gxos_s22r34_user_fs_base]
    mov rdx, rax
    shr rdx, 32
    wrmsr
    mov ecx, 0xC0000101
    mov rax, [rel gxos_s22r34_user_gs_base]
    mov rdx, rax
    shr rdx, 32
    wrmsr
%else
    mov ecx, 0xC0000100
    xor eax, eax
    xor edx, edx
    wrmsr
    mov ecx, 0xC0000101
    xor eax, eax
    xor edx, edx
    wrmsr
%endif

%ifdef GXOS_ENABLE_S22R42_PROTECTED_WINDOWS
    ; A desktop slice resumes only a kernel-owned, previously validated IRQ frame.
    extern gxos_s22r42_resume_frame
    cmp qword [rel gxos_s22r42_resume_frame], 0
    je .s22r42_initial
    mov rcx, [rel gxos_s22r42_resume_frame]
    mov rdx, cr3
    jmp gxos_amd64_resume_s22r32_context
.s22r42_initial:
%endif
    push qword 0x1B       ; user SS (RPL3)
    push r13              ; user RSP
    push r14              ; validated RFLAGS: reserved bit 1, IOPL=0
    push qword 0x23       ; user CS (RPL3)
    push r12              ; user RIP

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

gxos_amd64_user_kernel_resume:
%ifdef GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC
    ; Restore the saved kernel image before resuming lifecycle C++.
    sub rsp, 40
    call gxos_amd64_s22r34_restore_kernel_state
    add rsp, 40
%endif
%ifdef GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC
    ; The continuation may be entered again after C++ lifecycle work has reused
    ; its original stack slots. Restore from stable kernel-owned storage and
    ; return through the untouched caller return address above the saved frame.
    mov r15, [rel gxos_protected_task_kernel_resume_r15]
    mov r14, [rel gxos_protected_task_kernel_resume_r14]
    mov r13, [rel gxos_protected_task_kernel_resume_r13]
    mov r12, [rel gxos_protected_task_kernel_resume_r12]
    mov rdi, [rel gxos_protected_task_kernel_resume_rdi]
    mov rsi, [rel gxos_protected_task_kernel_resume_rsi]
    mov rbx, [rel gxos_protected_task_kernel_resume_rbx]
    mov rbp, [rel gxos_protected_task_kernel_resume_rbp]
    mov rsp, [rel gxos_protected_task_kernel_resume_rsp]
    lea rsp, [rsp + 64]
    mov rax, [rel gxos_protected_task_kernel_resume_return_address]
    mov [rsp], rax
    ret
%else
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    pop rbp
    ret
%endif

; CPL3-only vector 0x80 gate. The CPU switches to the current TSS RSP0 and
; pushes SS:RSP:RFLAGS:CS:RIP. Save every GPR before the Microsoft-ABI call.
; The dispatcher validates a fixed exit request, restores kernel CR3, and
; records terminal state. This stub then resumes the saved kernel continuation
; directly; it never irets to the exiting task.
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
    mov rcx, rsp
    sub rsp, 32

%ifdef GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC
    ; Legacy EXIT requests keep the original kernel-base behavior. Service
    ; calls must let C++ capture the task's real FS/GS bases before switching
    ; to the kernel bases.
    cmp qword [rsp + 144], 1
    jne .s22r36_service_entry
%ifdef GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC
    extern gxos_s22r38_active
    cmp dword [rel gxos_s22r38_active], 0
    jne .s22r36_service_entry
%endif
%endif
    ; Install kernel data selectors first, then use the kernel FS/GS bases.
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
%ifdef GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC
    jmp .s22r36_dispatch
.s22r36_service_entry:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
.s22r36_dispatch:
%endif
    lea rcx, [rsp + 32]
    call gxos_amd64_user_exit_dispatch

%ifdef GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC
    cmp rax, 1
    jne .s22r36_kernel_continuation
    ; The dispatcher restored the caller's FS/GS bases. Restore the user data
    ; selectors, pop the saved GPRs, then return through the hardware IRETQ
    ; frame left by the CPL3 interrupt gate.
    add rsp, 32                     ; release Microsoft x64 shadow space
    mov ax, 0x1B
    mov ds, ax
    mov es, ax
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
    iretq
.s22r36_kernel_continuation:
%endif

    mov rsp, [rel gxos_protected_task_kernel_resume_rsp]
    push qword [rel gxos_protected_task_kernel_resume_rflags]
    popfq
    jmp qword [rel gxos_protected_task_kernel_resume_rip]
gxos_amd64_user_exit_stub_end:

%ifdef GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC
; This is copied byte-for-byte into each diagnostic's private CPL3 code frame.
; The only resource is the accepted, read-only PacMan manifest. Task B waits
; for the kernel to publish A's live token and requires -EPERM. It also exercises bad
; resource IDs, ABI versions, unsupported calls, and invalid read buffers.
; Both then read and byte-compare 956 bytes in four bounded calls, request EOF,
; run a bounded preemption workload, close, and
; publish task-private result markers for the timer scheduler.
gxos_s22r36_resource_payload_begin:
    mov r14, 0x00007F8000001000
    cmp qword [r14 + 40], 1
    jne s22r36_res_negative_open
    mov ecx, 100000000
s22r36_res_wait_for_owner:
    cmp qword [r14 + 32], 0
    jne s22r36_res_owner_ready
    pause
    dec ecx
    jnz s22r36_res_wait_for_owner
    jmp s22r36_res_failure
s22r36_res_owner_ready:
    mov eax, 0x1002
    mov edi, 1
    mov rsi, [r14 + 32]
    lea rdx, [rsp - 1024]
    mov ecx, 16
    int 0x80
    cmp rax, -1
    jne s22r36_res_failure
    mov qword [r14 + 48], 1
s22r36_res_negative_open:
    mov eax, 0x1001
    mov edi, 1
    mov esi, 2
    xor edx, edx
    xor ecx, ecx
    int 0x80
    cmp rax, -2
    jne s22r36_res_failure
    mov eax, 0x1001
    mov edi, 2
    mov esi, 1
    xor edx, edx
    xor ecx, ecx
    int 0x80
    cmp rax, -22
    jne s22r36_res_failure
    mov eax, 0xFFFF
    int 0x80
    cmp rax, -38
    jne s22r36_res_failure
    mov eax, 0x1001
    mov edi, 1
    mov esi, 1
    xor edx, edx
    xor ecx, ecx
    int 0x80
    test rax, rax
    js s22r36_res_failure
    mov r12, rax
    mov [r14 + 8], rax
    mov eax, 0x1002
    mov edi, 1
    mov rsi, r12
    mov rdx, 0x00007F8000002000
    mov ecx, 16
    int 0x80
    cmp rax, -14
    jne s22r36_res_failure
    mov eax, 0x1002
    mov edi, 1
    mov rsi, r12
    mov rdx, 0x0000800000000000
    mov ecx, 16
    int 0x80
    cmp rax, -14
    jne s22r36_res_failure
    mov eax, 0x1002
    mov edi, 1
    mov rsi, r12
    lea rdx, [rsp - 1024]
    mov ecx, 513
    int 0x80
    cmp rax, -22
    jne s22r36_res_failure
    mov qword [r14 + 88], 1
    lea r13, [rel gxos_s22r36_resource_expected_bytes]
    xor r15d, r15d
    xor r11d, r11d
s22r36_res_read_chunk:
    mov eax, 0x1002
    mov edi, 1
    mov rsi, r12
    lea rdx, [rsp - 1024]
    mov ecx, 256
    int 0x80
    test rax, rax
    jle s22r36_res_failure
    mov r8, rax
    lea r9, [r13 + r15]
    xor ebx, ebx
s22r36_res_compare_byte:
    cmp rbx, r8
    jae s22r36_res_chunk_verified
    mov dl, [r9 + rbx]
    cmp byte [rsp + rbx - 1024], dl
    jne s22r36_res_failure
    inc rbx
    jmp s22r36_res_compare_byte
s22r36_res_chunk_verified:
    add r15, r8
    inc r11
    cmp r15, 956
    jb s22r36_res_read_chunk
    mov eax, 0x1002
    mov edi, 1
    mov rsi, r12
    lea rdx, [rsp - 1024]
    mov ecx, 1
    int 0x80
    test rax, rax
    jne s22r36_res_failure
    mov qword [r14 + 16], 956
    mov [r14 + 24], r11
    mov qword [r14 + 64], 1
    mov qword [r14 + 72], 0
    xor eax, eax
    mov ecx, 100000000
gxos_s22r36_resource_payload_workload_begin:
    inc rax
    cmp rax, rcx
    jb gxos_s22r36_resource_payload_workload_begin
gxos_s22r36_resource_payload_workload_end:
    mov eax, 0x1003
    mov edi, 1
    mov rsi, r12
    xor edx, edx
    xor ecx, ecx
    int 0x80
    test rax, rax
    jne s22r36_res_failure
    mov qword [r14 + 56], 1
    mov qword [r14], 42
    mov qword [r14 + 72], 1
    cmp qword [r14 + 40], 1
    jne s22r36_res_marker_b
    mov rax, 0xB236000000000002
    jmp s22r36_res_publish_marker
s22r36_res_marker_b:
    mov rax, 0xA236000000000001
s22r36_res_publish_marker:
    mov [r14 + 16], rax
    mov qword [r14 + 80], 956
gxos_s22r36_resource_payload_spin:
    jmp gxos_s22r36_resource_payload_spin
s22r36_res_failure:
    mov rax, 0xE236000000000001
    mov [r14 + 56], rax
s22r36_res_failure_spin:
    jmp s22r36_res_failure_spin

align 16
gxos_s22r36_resource_expected_bytes:
    incbin "../tests/fixtures/s22r36-pacman-resource-app.json"
gxos_s22r36_resource_payload_end:
%endif

%ifdef GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC
; RCX points at a validated, kernel-owned, correctly aligned task state area.
; Format 1 is FXSAVE/FXRSTOR; format 2 is XSAVE/XRSTOR with the negotiated
; XCR0 mask. C++ validates feature support and area size before these helpers.
gxos_amd64_s22r34_save_state:
    cmp dword [rel gxos_s22r34_state_format], 2
    je .xsave
    fxsave64 [rcx]
    ret
.xsave:
    mov rax, [rel gxos_s22r34_state_mask]
    mov rdx, rax
    shr rdx, 32
    xsave64 [rcx]
    ret

gxos_amd64_s22r34_restore_state:
    cmp dword [rel gxos_s22r34_state_format], 2
    je .xrstor
    fxrstor64 [rcx]
    ret
.xrstor:
    mov rax, [rel gxos_s22r34_state_mask]
    mov rdx, rax
    shr rdx, 32
    xrstor64 [rcx]
    ret

gxos_amd64_s22r34_restore_kernel_state:
    cmp dword [rel gxos_s22r34_state_initialized], 1
    jne .kernel_state_uninitialized
    lea rcx, [rel gxos_s22r34_kernel_state_buffer]
    jmp gxos_amd64_s22r34_restore_state
.kernel_state_uninitialized:
    ret

; Create a legal initial legacy FPU/SSE image. The caller saves the current
; kernel image first and restores it after this routine returns.
gxos_amd64_s22r34_initialize_fxsave_state:
    fninit
    ldmxcsr [rel gxos_s22r34_default_mxcsr]
    pxor xmm0, xmm0
    pxor xmm1, xmm1
    pxor xmm2, xmm2
    pxor xmm3, xmm3
    pxor xmm4, xmm4
    pxor xmm5, xmm5
    pxor xmm6, xmm6
    pxor xmm7, xmm7
    pxor xmm8, xmm8
    pxor xmm9, xmm9
    pxor xmm10, xmm10
    pxor xmm11, xmm11
    pxor xmm12, xmm12
    pxor xmm13, xmm13
    pxor xmm14, xmm14
    pxor xmm15, xmm15
    fxsave64 [rcx]
    ret

; Diagnostic-only DPL3 vector 0x81, IST=0. The hardware entry frame is on the
; active task's TSS.RSP0 stack. Keep the saved frame in place so the dispatcher
; can verify the actual stack and return through the original user frame.
gxos_amd64_entry_probe_stub:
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
    mov r12, rsp
    and rsp, -16
    sub rsp, 32
    mov rcx, r12
    call gxos_amd64_entry_probe_dispatch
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
    iretq
%endif

section .rodata align=4
%ifdef GXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC
gxos_s22r34_default_mxcsr:
    dd 0x1F80
%endif

section .bss align=16
global gxos_amd64_user_entry_stack_bottom
global gxos_amd64_user_entry_stack_top
global gxos_task_lifecycle_stack_bottom
global gxos_task_lifecycle_stack_top
%ifdef GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC
global gxos_s22r30_scheduler_stack_bottom
global gxos_s22r30_scheduler_stack_top
%endif

%ifdef GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC
align 8
gxos_protected_task_kernel_resume_return_address: resq 1
gxos_protected_task_kernel_resume_rbp: resq 1
gxos_protected_task_kernel_resume_rbx: resq 1
gxos_protected_task_kernel_resume_rsi: resq 1
gxos_protected_task_kernel_resume_rdi: resq 1
gxos_protected_task_kernel_resume_r12: resq 1
gxos_protected_task_kernel_resume_r13: resq 1
gxos_protected_task_kernel_resume_r14: resq 1
gxos_protected_task_kernel_resume_r15: resq 1
%endif

align 16
gxos_amd64_user_entry_stack_bottom:
    resb 16384
gxos_amd64_user_entry_stack_top:

align 16
gxos_task_lifecycle_stack_bottom:
    resb 16384
gxos_task_lifecycle_stack_top:

align 16
%ifdef GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC
gxos_s22r30_scheduler_stack_bottom:
    resb 16384
gxos_s22r30_scheduler_stack_top:
%endif

%ifdef GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC
align 16
global gxos_s22r33_cleanup_stack_bottom
global gxos_s22r33_cleanup_stack_top
gxos_s22r33_cleanup_stack_bottom:
    resb 16384
gxos_s22r33_cleanup_stack_top:
%endif
