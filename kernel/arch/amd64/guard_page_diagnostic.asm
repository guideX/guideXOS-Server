;
; CPU7D2 opt-in guard-page diagnostic helpers (GUARD_PAGE_DIAGNOSTIC=1|2).
; Assembled only into the diagnostic lanes.
;

[BITS 64]
default rel

section .text align=16

global gxos_cpu7d2_push_until_fault
global gxos_cpu7d2_read_address

; void gxos_cpu7d2_push_until_fault(void*)
; Entered on the task-lifecycle stack (gxos_amd64_call_on_lifecycle_stack).
; Interrupts off, then push until the push into the guard below the stack
; faults. Never returns.
align 16
gxos_cpu7d2_push_until_fault:
    cli
    mov rax, 0xC7D2C7D2C7D2C7D2
.loop:
    push rax
    jmp .loop

; uint64_t gxos_cpu7d2_read_address(uint64_t address)
; RCX=address. One 8-byte load; the fault RIP is this instruction.
align 16
global gxos_cpu7d2_read_site
gxos_cpu7d2_read_address:
gxos_cpu7d2_read_site:
    mov rax, [rcx]
    ret
