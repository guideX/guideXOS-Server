;
; CPU7D3 opt-in Native ELF runtime stack diagnostic entries
; (RUNTIME_STACK_DIAGNOSTIC=1|2|3). Assembled only into the diagnostic lanes.
;
; Each is an application entry point: gxos_native_call_on_stack calls it on
; the runtime stack slot with RCX=context (Microsoft x64), exactly as it calls
; a loaded Native ELF.
;

[BITS 64]
default rel

section .text align=16

global gxos_cpu7d3_probe_entry
global gxos_cpu7d3_ud2_entry
global gxos_cpu7d3_ud2_site
global gxos_cpu7d3_push_until_fault
global gxos_cpu7d3_read_guard_entry
global gxos_cpu7d3_read_site
global gxos_cpu7d3_entry_rsp
global gxos_cpu7d3_read_target

; gx_result probe(gx_app_context*): records the entry RSP, then writes one
; pattern qword in each of the 24 pages below it (96 KiB of real stack use),
; and returns GX_OK.
align 16
gxos_cpu7d3_probe_entry:
    mov [rel gxos_cpu7d3_entry_rsp], rsp
    mov rax, rsp
    mov rdx, 0xC7D3C7D3C7D3C7D3
    mov ecx, 24
.touch:
    sub rax, 4096
    mov [rax], rdx
    dec ecx
    jnz .touch
    xor eax, eax
    ret

; An ordinary, recoverable runtime fault: #UD with RSP on the runtime stack.
align 16
gxos_cpu7d3_ud2_entry:
    mov [rel gxos_cpu7d3_entry_rsp], rsp
gxos_cpu7d3_ud2_site:
    ud2
    xor eax, eax
    ret

; A genuine overflow: interrupts off, push until the push into the guard
; below the runtime stack faults. Never returns.
align 16
gxos_cpu7d3_push_until_fault:
    mov [rel gxos_cpu7d3_entry_rsp], rsp
    cli
    mov rax, 0xC7D3C7D3C7D3C7D3
.loop:
    push rax
    jmp .loop

; A direct read of the guard (address in gxos_cpu7d3_read_target) while RSP
; is on the runtime stack and the recovery continuation is armed.
align 16
gxos_cpu7d3_read_guard_entry:
    mov [rel gxos_cpu7d3_entry_rsp], rsp
    mov rcx, [rel gxos_cpu7d3_read_target]
gxos_cpu7d3_read_site:
    mov rax, [rcx]
    xor eax, eax
    ret

section .data align=8
gxos_cpu7d3_entry_rsp:
    dq 0
gxos_cpu7d3_read_target:
    dq 0
