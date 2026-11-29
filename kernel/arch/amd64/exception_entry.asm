;
; AMD64 CPU exception entry (vectors 0-31), Microsoft x64 ABI.
;
; DOTNET_RECOVERY3-R2 adaptation of CPU Improvements CPU7C2
; (95065ba2397d6725a6eeba8c13a65aadf22fc8d2, blob 2dcf3d0d). The only
; differences from that file are this header, the build gate below and three
; symbol renames, because .NET Support has no Native ELF runtime:
;   gxos_native_exception_dispatch -> gxos_amd64_exception_dispatch
;   gxos_native_fault_recovery_rsp -> gxos_amd64_exception_recovery_rsp
;   gxos_native_fault_recovery_rip -> gxos_amd64_exception_recovery_rip
; The .NET dispatcher never returns the recovery disposition and both
; recovery words stay zero, so that path always fail-stops in R2.
; Assembled only with kernel/Makefile EXCEPTION_ENTRY_PORT=1.
;
%ifndef GXOS_ENABLE_EXCEPTION_ENTRY_PORT
%error "exception_entry.asm is assembled only in the EXCEPTION_ENTRY_PORT=1 profile"
%endif
;
; CPU7C1. Each vector has its own IDT target. A vector for which the CPU
; pushes a hardware error code keeps that word. Every other vector pushes a
; synthetic zero in the same slot, so the C++ code always sees one
; normalized frame (kernel::amd64_exception_entry::ExceptionFrame):
;
;   [frame +   0] rax rcx rdx rbx rbp rsi rdi r8 r9 r10 r11 r12 r13 r14 r15
;   [frame + 120] vector
;   [frame + 128] error code (hardware or synthetic zero)
;   [frame + 136] rip, cs, rflags, rsp, ss   (pushed by the CPU)
;
; Hardware error code: 8 #DF, 10 #TS, 11 #NP, 12 #SS, 13 #GP, 14 #PF,
; 17 #AC, 21 #CP, 29 #VC, 30 #SX. Everything else has none, including
; 16 #MF, 18 #MC, 19 #XM, 20 #VE, 28 #HV and the reserved vectors. This must
; match kernel::amd64_exception_entry::exception_vector_has_hardware_error_code().
;
; CPU7C2 stack ownership (see arch/interrupt_stacks.h):
;
;   Ordinary vectors (all but 2, 8, 18) use IST0. At CPL0 the CPU pushes the
;   hardware frame on the interrupted stack; from CPL3 it uses TSS RSP0. The
;   stub pushes the normalized frame there, then the common entry runs C++ on
;   gxos_exception_stack, but only when no exception is being dispatched
;   (gxos_amd64_exception_depth == 0), no fatal path has started
;   (gxos_amd64_fatal_latch == 0), and the frame itself is not on the
;   exception stack. Otherwise the exception is a rejected nested entry: the
;   frames above it are left untouched and the report runs on the separate
;   nested-fatal stack, then the CPU fail-stops. A nested exception is never
;   resumed.
;
;   NMI (IST2), #DF (IST3) and #MC (IST4) enter gxos_amd64_emergency_common
;   on the stack the CPU loaded from the TSS. They are fatal: the first one
;   claims the fatal latch, reports on its own IST stack and halts without
;   IRETQ, so the CPU keeps NMIs blocked. An NMI that arrives while another
;   fatal report is running is counted and returns, so that report can finish.
;   Any other emergency or ordinary entry after the latch is set halts
;   without reporting.
;
; Dispatcher return contract (RAX), ordinary vectors only:
;   0 resume: restore every GPR, drop exactly the vector and error words, IRETQ.
;   1 recovery: continue at the recorded kernel continuation (unused by .NET R2).
;   anything else, or recovery without a recorded continuation: fail-stop.
; Before either continuation the exception stack canary must be intact.
;
; DF is cleared after the interrupted GPRs are saved and before C++ runs. The
; interrupted RFLAGS (including DF) stay in the CPU frame and IRETQ restores
; them on the resume path. IF is already clear because every vector uses an
; interrupt gate; this file does not change that policy.
;

bits 64
default rel

section .text align=16

extern gxos_amd64_exception_dispatch
extern gxos_amd64_exception_recovery_rsp
extern gxos_amd64_exception_recovery_rip
extern gxos_amd64_exception_stack_intact
extern gxos_amd64_nested_exception_fatal
extern gxos_amd64_emergency_fatal

%define GXOS_EXCEPTION_RESUME   0
%define GXOS_EXCEPTION_RECOVER  1
%define GXOS_FRAME_VECTOR       120

global gxos_amd64_exception_common
global gxos_amd64_exception_nested
global gxos_amd64_exception_fail_stop
global gxos_amd64_secondary_fatal
global gxos_amd64_emergency_common
global gxos_amd64_emergency_halt
global gxos_amd64_exception_entry_begin
global gxos_amd64_exception_entry_end

gxos_amd64_exception_entry_begin:

%macro EXCEPTION_STUB_NO_ERROR 1
global exception_stub_%1
align 16
exception_stub_%1:
    push qword 0                    ; synthetic error code
    push qword %1
    jmp gxos_amd64_exception_common
%endmacro

%macro EXCEPTION_STUB_HW_ERROR 1
global exception_stub_%1
align 16
exception_stub_%1:
    push qword %1                   ; hardware error code is already at [rsp]
    jmp gxos_amd64_exception_common
%endmacro

; Emergency vectors: same normalized frame, separate fatal entry.
%macro EMERGENCY_STUB_NO_ERROR 1
global exception_stub_%1
align 16
exception_stub_%1:
    push qword 0
    push qword %1
    jmp gxos_amd64_emergency_common
%endmacro

%macro EMERGENCY_STUB_HW_ERROR 1
global exception_stub_%1
align 16
exception_stub_%1:
    push qword %1
    jmp gxos_amd64_emergency_common
%endmacro

%macro SAVE_GPRS 0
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
%endmacro

%macro RESTORE_GPRS 0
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
%endmacro

EXCEPTION_STUB_NO_ERROR 0           ; #DE
EXCEPTION_STUB_NO_ERROR 1           ; #DB
EMERGENCY_STUB_NO_ERROR 2           ; NMI (IST2)
EXCEPTION_STUB_NO_ERROR 3           ; #BP
EXCEPTION_STUB_NO_ERROR 4           ; #OF
EXCEPTION_STUB_NO_ERROR 5           ; #BR
EXCEPTION_STUB_NO_ERROR 6           ; #UD
EXCEPTION_STUB_NO_ERROR 7           ; #NM
EMERGENCY_STUB_HW_ERROR 8           ; #DF (IST3, error always zero)
EXCEPTION_STUB_NO_ERROR 9           ; reserved (legacy coprocessor overrun)
EXCEPTION_STUB_HW_ERROR 10          ; #TS
EXCEPTION_STUB_HW_ERROR 11          ; #NP
EXCEPTION_STUB_HW_ERROR 12          ; #SS
EXCEPTION_STUB_HW_ERROR 13          ; #GP
EXCEPTION_STUB_HW_ERROR 14          ; #PF
EXCEPTION_STUB_NO_ERROR 15          ; reserved
EXCEPTION_STUB_NO_ERROR 16          ; #MF
EXCEPTION_STUB_HW_ERROR 17          ; #AC (always zero)
EMERGENCY_STUB_NO_ERROR 18          ; #MC (IST4)
EXCEPTION_STUB_NO_ERROR 19          ; #XM
EXCEPTION_STUB_NO_ERROR 20          ; #VE (Intel)
EXCEPTION_STUB_HW_ERROR 21          ; #CP
EXCEPTION_STUB_NO_ERROR 22          ; reserved
EXCEPTION_STUB_NO_ERROR 23          ; reserved
EXCEPTION_STUB_NO_ERROR 24          ; reserved
EXCEPTION_STUB_NO_ERROR 25          ; reserved
EXCEPTION_STUB_NO_ERROR 26          ; reserved
EXCEPTION_STUB_NO_ERROR 27          ; reserved
EXCEPTION_STUB_NO_ERROR 28          ; #HV (AMD)
EXCEPTION_STUB_HW_ERROR 29          ; #VC (AMD SEV-ES)
EXCEPTION_STUB_HW_ERROR 30          ; #SX (AMD)
EXCEPTION_STUB_NO_ERROR 31          ; reserved

align 16
gxos_amd64_exception_common:
    SAVE_GPRS
    cld                             ; Microsoft x64: DF=0 on every call
    mov r12, rsp                    ; nonvolatile: survives the calls
    ; Nesting guard. Nothing has been written below the interrupted stack
    ; except this frame. Decide ownership before touching any other stack.
    cmp qword [gxos_amd64_fatal_latch], 0
    jne gxos_amd64_exception_nested
    cmp qword [gxos_amd64_exception_depth], 0
    jne gxos_amd64_exception_nested
    lea rax, [gxos_exception_stack]
    cmp r12, rax
    jbe .owner_ok
    lea rax, [gxos_exception_stack_end]
    cmp r12, rax
    jbe gxos_amd64_exception_nested ; frame on the exception stack at depth 0
.owner_ok:
    mov qword [gxos_amd64_exception_depth], 1
    mov [gxos_amd64_exception_active_frame], r12
    lea rsp, [gxos_exception_stack_end]
    and rsp, -16
    sub rsp, 32                     ; shadow space; RSP is 16-aligned at CALL
    mov rcx, r12
    call gxos_amd64_exception_dispatch
    mov rbx, rax                    ; nonvolatile; interrupted RBX is in the frame
    call gxos_amd64_exception_stack_intact
    test al, al
    jz gxos_amd64_exception_fail_stop
    cmp rbx, GXOS_EXCEPTION_RESUME
    je .resume
    cmp rbx, GXOS_EXCEPTION_RECOVER
    jne gxos_amd64_exception_fail_stop
    mov rcx, [gxos_amd64_exception_recovery_rsp]
    mov rdx, [gxos_amd64_exception_recovery_rip]
    test rcx, rcx
    jz gxos_amd64_exception_fail_stop
    test rdx, rdx
    jz gxos_amd64_exception_fail_stop
    mov rsp, rcx                    ; leave the exception stack first
    mov qword [gxos_amd64_exception_active_frame], 0
    mov qword [gxos_amd64_exception_depth], 0
    jmp rdx

.resume:
    mov rsp, r12                    ; leave the exception stack first
    mov qword [gxos_amd64_exception_active_frame], 0
    mov qword [gxos_amd64_exception_depth], 0
    RESTORE_GPRS
    add rsp, 16                     ; vector + (hardware or synthetic) error code
    iretq

; Rejected nested entry. R12 is the nested frame. The active frame and the
; dispatcher frames above it are preserved; the report runs on its own stack.
align 16
gxos_amd64_exception_nested:
    mov rbx, [r12 + GXOS_FRAME_VECTOR]
    lea rcx, [rbx + 1]
    xor eax, eax
    lock cmpxchg [gxos_amd64_fatal_latch], rcx  ; claim only if no fatal path yet
    jnz gxos_amd64_secondary_fatal
    lea rsp, [gxos_amd64_nested_fatal_stack_end]
    and rsp, -16
    sub rsp, 32
    mov rcx, r12
    mov rdx, [gxos_amd64_exception_active_frame]
    call gxos_amd64_nested_exception_fatal
    jmp gxos_amd64_exception_fail_stop

; A fatal path is already running: record and stop without reporting.
gxos_amd64_secondary_fatal:
    mov [gxos_amd64_secondary_fatal_vector], rbx
    lock inc qword [gxos_amd64_secondary_fatal_count]
gxos_amd64_exception_fail_stop:
    cli
.halt:
    hlt
    jmp .halt

; NMI, #DF and #MC. R12 is the frame on the IST stack the CPU selected.
align 16
gxos_amd64_emergency_common:
    SAVE_GPRS
    cld
    mov r12, rsp
    mov rbx, [r12 + GXOS_FRAME_VECTOR]
    cmp qword [gxos_amd64_fatal_latch], 0
    je .claim
    cmp rbx, 2
    je .nmi_during_fatal
.claim:
    lea rcx, [rbx + 1]
    xor eax, eax
    lock cmpxchg [gxos_amd64_fatal_latch], rcx  ; the first fatal entry keeps the latch
    jnz gxos_amd64_secondary_fatal
    and rsp, -16                    ; stay on this IST stack, below the frame
    sub rsp, 32
    mov rcx, r12
    call gxos_amd64_emergency_fatal
    jmp gxos_amd64_emergency_halt

.nmi_during_fatal:
    lock inc qword [gxos_amd64_nmi_during_fatal_count]
    mov rsp, r12
    RESTORE_GPRS
    add rsp, 16
    iretq

gxos_amd64_emergency_halt:
    cli
.halt:
    hlt
    jmp .halt

gxos_amd64_exception_entry_end:

; ---------------------------------------------------------------------------
; Interrupt and exception stacks, and nesting state. One separator page
; between stacks (mapped, not a guard page). Sizes and IST slots must match
; arch/interrupt_stacks.h, which validates the linked layout at boot.
; ---------------------------------------------------------------------------
section .bss bss align=4096

%macro INTERRUPT_STACK 3            ; name, bytes, end name
    alignb 4096
    resb 4096                       ; separator
global %1
global %3
%1:
    resb %2
%3:
%endmacro

global gxos_amd64_interrupt_stacks_begin
global gxos_amd64_interrupt_stacks_end
alignb 4096
gxos_amd64_interrupt_stacks_begin:
INTERRUPT_STACK gxos_exception_stack, 16384, gxos_exception_stack_end
INTERRUPT_STACK gxos_amd64_nested_fatal_stack, 8192, gxos_amd64_nested_fatal_stack_end
INTERRUPT_STACK gxos_amd64_irq_stack, 16384, gxos_amd64_irq_stack_end
INTERRUPT_STACK gxos_amd64_nmi_stack, 8192, gxos_amd64_nmi_stack_end
INTERRUPT_STACK gxos_amd64_double_fault_stack, 8192, gxos_amd64_double_fault_stack_end
INTERRUPT_STACK gxos_amd64_machine_check_stack, 8192, gxos_amd64_machine_check_stack_end
    resb 4096                       ; trailing separator
gxos_amd64_interrupt_stacks_end:

alignb 64
global gxos_amd64_exception_depth
global gxos_amd64_exception_active_frame
global gxos_amd64_fatal_latch
global gxos_amd64_secondary_fatal_count
global gxos_amd64_secondary_fatal_vector
global gxos_amd64_nmi_during_fatal_count
gxos_amd64_exception_depth:         resq 1
gxos_amd64_exception_active_frame:  resq 1
gxos_amd64_fatal_latch:             resq 1
gxos_amd64_secondary_fatal_count:   resq 1
gxos_amd64_secondary_fatal_vector:  resq 1
gxos_amd64_nmi_during_fatal_count:  resq 1
