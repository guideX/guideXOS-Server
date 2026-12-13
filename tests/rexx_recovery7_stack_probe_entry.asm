bits 64
section .text align=16

global gxos_recovery7_stack_entry_alignment
gxos_recovery7_stack_entry_alignment:
    mov     rax, rsp
    and     eax, 15
    cmp     eax, 8
    sete    al
    movzx   eax, al
    ret
