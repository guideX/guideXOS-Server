;
; Hosted harness for kernel/arch/amd64/exception_entry.asm (CPU7C1, CPU7C2).
;
; DOTNET_RECOVERY3-R2: adapted from CPU Improvements CPU7C2 95065ba2
; tests/amd64_exception_entry_probe.asm. Changes: the dispatcher shim is
; gxos_amd64_exception_dispatch, and the IRETQ continuation also records the
; FS/GS selectors and the GS-based TEB self pointer (gs:[0x30]), so the test
; can prove that the entry never touches FS/GS (NativeAOT keeps its TLS in
; the kernel GS base). The same deliver routine also drives the legacy
; page_fault_stub, which the script extracts from kernel/core/interrupts.cpp.
;
; gxos_test_deliver builds the same 64-bit frame the CPU builds for an
; exception (align RSP to 16, push SS, RSP, RFLAGS, CS, RIP and, for
; error-code vectors, the error word), loads 15 known GPR values and jumps to
; the production stub. A same-privilege IRETQ is legal at CPL3, so the
; production resume path returns to .continuation. This exercises the real
; stub object but is not hardware exception delivery.
;
; CPU7C2 additions:
;   REQ_INTERRUPTED_RSP  run the "interrupted context" on that stack (for
;                        example inside the production IRQ stack), as an
;                        IST0 exception taken there would see it.
;   REQ_IST_TOP          switch to that stack after recording the interrupted
;                        RSP, as the CPU does for an IST gate.
;   gxos_test_deliver_nested  raise a second exception on the current stack
;                        from inside the dispatcher shim, as an IST0 fault
;                        in the dispatcher would.
;   gxos_test_halt_landing    target of the test's vectored exception handler
;                        when production code reaches CLI on a fail-stop path.
;
; The production stub calls gxos_amd64_exception_dispatch, which this file
; provides as a shim. It records the entry RSP and RFLAGS (to check alignment,
; shadow space and DF) and forwards to the C++ fixture.
;

bits 64
default rel

section .text

gxos_test_text_begin:
global gxos_test_deliver
global gxos_test_fault_site
global gxos_test_continuation
global gxos_test_text_begin
global gxos_test_text_end
global gxos_test_deliver_nested
global gxos_test_recover_label
global gxos_test_halt_landing
global gxos_amd64_exception_dispatch
extern gxos_test_dispatch_record

; Request layout (C++ DeliveryRequest)
%define REQ_STUB             0
%define REQ_PUSH_ERROR       8
%define REQ_ERROR            16
%define REQ_RFLAGS_SET       24
%define REQ_GPRS             32      ; 15 qwords, frame order rax..r15
%define REQ_INTERRUPTED_RSP  152
%define REQ_IST_TOP          160
%define REQ_RIP_OVERRIDE     168
; Result layout (C++ DeliveryResult)
%define RES_GPRS        0
%define RES_RFLAGS      120
%define RES_INTERRUPTED 128
%define RES_RSP_AFTER   136
%define RES_PATH        144
%define RES_HALT_RSP    152
%define RES_FS_SEL      160
%define RES_GS_SEL      168
%define RES_GS_SELF     176

; Build the CPU frame on the current RSP (or on [rcx+REQ_IST_TOP]) for the
; request in RCX, with R10 = interrupted RSP and the CPU-saved RIP in RAX,
; load the request GPRs and jump to the stub.
%macro DELIVER_FROM_RCX 0
    mov r10, rsp
    cmp qword [rcx + REQ_IST_TOP], 0
    je %%no_ist
    mov rsp, [rcx + REQ_IST_TOP]
%%no_ist:
    and rsp, -16
    mov r11, rax                    ; continuation
    cmp qword [rcx + REQ_RIP_OVERRIDE], 0
    je %%no_rip_override
    mov r11, [rcx + REQ_RIP_OVERRIDE] ; .NET: a chosen "faulting" RIP
%%no_rip_override:
    xor eax, eax
    mov ax, ss
    push rax                        ; SS
    push r10                        ; RSP
    pushfq
    pop rax
    or rax, [rcx + REQ_RFLAGS_SET]
    push rax                        ; RFLAGS (DF may be set here)
    xor eax, eax
    mov ax, cs
    push rax                        ; CS
    push r11                        ; RIP
    cmp qword [rcx + REQ_PUSH_ERROR], 0
    je %%no_error
    push qword [rcx + REQ_ERROR]    ; hardware error word
%%no_error:
    mov rax, [rcx + REQ_STUB]
    mov [harness_target], rax
    ; Interrupt gates do not clear DF, so the handler starts with the
    ; interrupted context's live DF. Reproduce that before entering the stub.
    test qword [rcx + REQ_RFLAGS_SET], 0x400
    jz %%live_df_clear
    std
%%live_df_clear:
    mov r15, rcx
    mov rax, [r15 + REQ_GPRS + 0]
    mov rcx, [r15 + REQ_GPRS + 8]
    mov rdx, [r15 + REQ_GPRS + 16]
    mov rbx, [r15 + REQ_GPRS + 24]
    mov rbp, [r15 + REQ_GPRS + 32]
    mov rsi, [r15 + REQ_GPRS + 40]
    mov rdi, [r15 + REQ_GPRS + 48]
    mov r8,  [r15 + REQ_GPRS + 56]
    mov r9,  [r15 + REQ_GPRS + 64]
    mov r10, [r15 + REQ_GPRS + 72]
    mov r11, [r15 + REQ_GPRS + 80]
    mov r12, [r15 + REQ_GPRS + 88]
    mov r13, [r15 + REQ_GPRS + 96]
    mov r14, [r15 + REQ_GPRS + 104]
    mov r15, [r15 + REQ_GPRS + 112]
    jmp [harness_target]
%endmacro

; uint64_t gxos_test_deliver(const DeliveryRequest* rcx, DeliveryResult* rdx)
gxos_test_deliver:
    push rbx
    push rbp
    push rdi
    push rsi
    push r12
    push r13
    push r14
    push r15
    ; Abandoned fail-stop paths return here through the landing, so keep the
    ; Microsoft x64 nonvolatile XMM registers as well.
    sub rsp, 168
    movdqu [rsp + 0], xmm6
    movdqu [rsp + 16], xmm7
    movdqu [rsp + 32], xmm8
    movdqu [rsp + 48], xmm9
    movdqu [rsp + 64], xmm10
    movdqu [rsp + 80], xmm11
    movdqu [rsp + 96], xmm12
    movdqu [rsp + 112], xmm13
    movdqu [rsp + 128], xmm14
    movdqu [rsp + 144], xmm15
    mov [harness_saved_rsp], rsp
    mov [harness_request], rcx
    mov [harness_result], rdx

    ; Simulated interrupted stack pointer, deliberately 8 mod 16 so that the
    ; CPU-style alignment below actually moves RSP.
    sub rsp, 72
    mov rax, rsp
    and rax, 0xF
    cmp rax, 8
    je .misaligned
    sub rsp, 8
.misaligned:
    cmp qword [rcx + REQ_INTERRUPTED_RSP], 0
    je .interrupted_ready
    mov rsp, [rcx + REQ_INTERRUPTED_RSP]
.interrupted_ready:
    mov [harness_interrupted_rsp], rsp
    mov rax, [harness_result]
    mov [rax + RES_INTERRUPTED], rsp
    lea rax, [gxos_test_continuation]
    DELIVER_FROM_RCX

; .NET: a 2-byte instruction directly before the continuation. A request
; with ripOverride = gxos_test_fault_site models a fault on it; an
; expected-PF hook that advances by 2 resumes at gxos_test_continuation.
; It is never executed unless a resume is wrongly sent back to the site.
gxos_test_fault_site:
    mov al, [rcx]
gxos_test_continuation:
    ; Reached only through the stub's IRETQ. Capture before touching flags.
    mov [harness_scratch], rax
    pushfq
    pop rax
    mov [harness_scratch_flags], rax
    mov [harness_scratch_rsp], rsp
    mov rax, [harness_result]
    mov [rax + RES_GPRS + 8], rcx
    mov [rax + RES_GPRS + 16], rdx
    mov [rax + RES_GPRS + 24], rbx
    mov [rax + RES_GPRS + 32], rbp
    mov [rax + RES_GPRS + 40], rsi
    mov [rax + RES_GPRS + 48], rdi
    mov [rax + RES_GPRS + 56], r8
    mov [rax + RES_GPRS + 64], r9
    mov [rax + RES_GPRS + 72], r10
    mov [rax + RES_GPRS + 80], r11
    mov [rax + RES_GPRS + 88], r12
    mov [rax + RES_GPRS + 96], r13
    mov [rax + RES_GPRS + 104], r14
    mov [rax + RES_GPRS + 112], r15
    mov rcx, [harness_scratch]
    mov [rax + RES_GPRS + 0], rcx
    mov rcx, [harness_scratch_flags]
    mov [rax + RES_RFLAGS], rcx
    mov rcx, [harness_scratch_rsp]
    mov [rax + RES_RSP_AFTER], rcx
    xor ecx, ecx
    mov cx, fs
    mov [rax + RES_FS_SEL], rcx
    mov cx, gs
    mov [rax + RES_GS_SEL], rcx
    mov rcx, [gs:0x30]
    mov [rax + RES_GS_SELF], rcx
    mov qword [rax + RES_PATH], 1
    jmp harness_finish

gxos_test_recover_label:
    ; Reached through the stub's recovery jump, with RSP set to
    ; gxos_amd64_exception_recovery_rsp and no IRETQ.
    mov [harness_scratch_rsp], rsp
    pushfq
    pop rcx
    mov rax, [harness_result]
    mov [rax + RES_RFLAGS], rcx
    mov rcx, [harness_scratch_rsp]
    mov [rax + RES_RSP_AFTER], rcx
    mov qword [rax + RES_PATH], 2
    jmp harness_finish

; RAX = path code, RDX = RSP at the fail-stop instruction (set by the VEH).
gxos_test_halt_landing:
    mov rcx, [harness_result]
    mov [rcx + RES_PATH], rax
    mov [rcx + RES_HALT_RSP], rdx

harness_finish:
    cld
    mov rsp, [harness_saved_rsp]
    movdqu xmm6, [rsp + 0]
    movdqu xmm7, [rsp + 16]
    movdqu xmm8, [rsp + 32]
    movdqu xmm9, [rsp + 48]
    movdqu xmm10, [rsp + 64]
    movdqu xmm11, [rsp + 80]
    movdqu xmm12, [rsp + 96]
    movdqu xmm13, [rsp + 112]
    movdqu xmm14, [rsp + 128]
    movdqu xmm15, [rsp + 144]
    add rsp, 168
    pop r15
    pop r14
    pop r13
    pop r12
    pop rsi
    pop rdi
    pop rbp
    pop rbx
    xor eax, eax
    ret

; uint64_t gxos_test_deliver_nested(const DeliveryRequest* rcx)
; Called from inside the dispatcher fixture, i.e. on the exception stack.
; Builds an IST0-style frame on the current stack and enters the stub. The
; production entry must not resume it; if it does, this returns 1.
gxos_test_deliver_nested:
    push rbx
    push rbp
    push rdi
    push rsi
    push r12
    push r13
    push r14
    push r15
    mov [nested_saved_rsp], rsp
    lea rax, [.nested_resumed]
    DELIVER_FROM_RCX
.nested_resumed:
    cld
    mov rsp, [nested_saved_rsp]
    pop r15
    pop r14
    pop r13
    pop r12
    pop rsi
    pop rdi
    pop rbp
    pop rbx
    mov eax, 1
    ret

; uint64_t gxos_amd64_exception_dispatch(const ExceptionFrame* rcx)
; Shim reached by the production stub's CALL.
gxos_amd64_exception_dispatch:
    mov [shim_entry_rsp], rsp
    pushfq
    pop rax
    mov [shim_entry_rflags], rax
    ; The caller owns 32 bytes of shadow space at [rsp+8]; the callee may use
    ; it. Fill it to prove it lies inside the caller's stack allocation.
    mov rax, 0x5AD0_5AD0_5AD0_5AD0
    mov [rsp + 8], rax
    mov [rsp + 16], rax
    mov [rsp + 24], rax
    mov [rsp + 32], rax
    ; Clobber every volatile GPR the Microsoft x64 ABI allows a callee to use.
    mov rax, 0xDEAD_0000_0000_0000
    mov rdx, rax
    mov r8, rax
    mov r9, rax
    mov r10, rax
    mov r11, rax
    sub rsp, 40
    mov rdx, [shim_entry_rsp]
    mov r8, [shim_entry_rflags]
    call gxos_test_dispatch_record
    add rsp, 40
    ret

gxos_test_text_end:

section .bss
align 16
harness_saved_rsp:        resq 1
harness_request:          resq 1
harness_result:           resq 1
harness_target:           resq 1
harness_interrupted_rsp:  resq 1
harness_scratch:          resq 1
harness_scratch_flags:    resq 1
harness_scratch_rsp:      resq 1
shim_entry_rsp:           resq 1
shim_entry_rflags:        resq 1
nested_saved_rsp:         resq 1
