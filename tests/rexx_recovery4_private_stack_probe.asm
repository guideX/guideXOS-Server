; Hosted probes for the production REXX synchronous stack switch.

bits 64
section .text align=16

extern gxos_amd64_rexx_call_on_private_stack

global rexx_private_stack_shadow_probe
rexx_private_stack_shadow_probe:
    ; Context layout: low, top, observed RSP, entry alignment, shadow checksum,
    ; and in-range flag. The four writes below exercise all 32 shadow bytes.
    mov     [rcx + 16], rsp
    mov     rax, rsp
    and     eax, 15
    mov     [rcx + 24], rax
    mov     r10, rsp
    cmp     r10, [rcx + 0]
    jb      .out_of_range
    cmp     r10, [rcx + 8]
    ja      .out_of_range
    mov     dword [rcx + 40], 1
    jmp     .write_shadow
.out_of_range:
    mov     dword [rcx + 40], 0
.write_shadow:
    mov     r10, 0x1111111111111111
    mov     [rsp + 8], r10
    mov     r10, 0x2222222222222222
    mov     [rsp + 16], r10
    mov     r10, 0x3333333333333333
    mov     [rsp + 24], r10
    mov     r10, 0x4444444444444444
    mov     [rsp + 32], r10
    mov     rax, [rsp + 8]
    xor     rax, [rsp + 16]
    xor     rax, [rsp + 24]
    xor     rax, [rsp + 32]
    mov     [rcx + 32], rax
    mov     eax, 42
    ret

; Seed all eight Microsoft x64 nonvolatile GPRs, call the production switch,
; verify exact RSP restoration and callback-result propagation, then restore
; this probe's caller state. Return bits 0-7=GPRs, bit 8=RSP, bit 9=result.
global rexx_private_stack_nonvolatile_probe
rexx_private_stack_nonvolatile_probe:
    push    rbx
    push    rbp
    push    rdi
    push    rsi
    push    r12
    push    r13
    push    r14
    push    r15
    sub     rsp, 72
    mov     [rsp + 32], rcx
    mov     [rsp + 40], rdx
    mov     [rsp + 48], r8
    mov     [rsp + 56], rsp

    mov     rbx, 0x1122334455667788
    mov     rbp, 0x2233445566778899
    mov     rdi, 0x33445566778899AA
    mov     rsi, 0x445566778899AABB
    mov     r12, 0x5566778899AABBCC
    mov     r13, 0x66778899AABBCCDD
    mov     r14, 0x778899AABBCCDDEE
    mov     r15, 0x8899AABBCCDDEEFF

    mov     rcx, [rsp + 32]
    mov     rdx, [rsp + 40]
    mov     r8,  [rsp + 48]
    call    gxos_amd64_rexx_call_on_private_stack
    mov     [rsp + 64], eax

    xor     eax, eax
    mov     r10, 0x1122334455667788
    cmp     rbx, r10
    jne     .check_rbp
    or      eax, 1
.check_rbp:
    mov     r10, 0x2233445566778899
    cmp     rbp, r10
    jne     .check_rdi
    or      eax, 2
.check_rdi:
    mov     r10, 0x33445566778899AA
    cmp     rdi, r10
    jne     .check_rsi
    or      eax, 4
.check_rsi:
    mov     r10, 0x445566778899AABB
    cmp     rsi, r10
    jne     .check_r12
    or      eax, 8
.check_r12:
    mov     r10, 0x5566778899AABBCC
    cmp     r12, r10
    jne     .check_r13
    or      eax, 16
.check_r13:
    mov     r10, 0x66778899AABBCCDD
    cmp     r13, r10
    jne     .check_r14
    or      eax, 32
.check_r14:
    mov     r10, 0x778899AABBCCDDEE
    cmp     r14, r10
    jne     .check_r15
    or      eax, 64
.check_r15:
    mov     r10, 0x8899AABBCCDDEEFF
    cmp     r15, r10
    jne     .check_rsp
    or      eax, 128
.check_rsp:
    cmp     rsp, [rsp + 56]
    jne     .check_result
    or      eax, 256
.check_result:
    cmp     dword [rsp + 64], 42
    jne     .restore
    or      eax, 512
.restore:
    add     rsp, 72
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rsi
    pop     rdi
    pop     rbp
    pop     rbx
    ret
