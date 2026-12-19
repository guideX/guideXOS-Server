bits 64
default rel
global _start
section .text
_start:
    ; No caller, stack aligned to 16. Exercise initialized data and BSS.
    mov eax, [rel initialized]
    add eax, 7
    mov [rel scratch], eax
    cmp dword [rel scratch], 49
    jne failure
    mov eax, 0x1001
    mov edi, 1
    mov esi, 1
    xor edx, edx
    xor ecx, ecx
    int 0x80
    test rax, rax
    js failure
    mov r12, rax
    xor r13d, r13d
read_next:
    mov eax, 0x1002
    mov edi, 1
    mov rsi, r12
    lea rdx, [rel buffer]
    mov ecx, 256
    int 0x80
    test rax, rax
    js failure
    jz read_done
    mov r14, rax
    cmp r14, 256
    ja failure
    lea rsi, [rel expected]
    add rsi, r13
    lea rdi, [rel buffer]
    lea rax, [r13 + r14]
    cmp rax, expected_end - expected
    ja failure
    mov rcx, r14
    cld
    repe cmpsb
    jne failure
    add r13, r14
    jmp read_next
read_done:
    cmp r13, expected_end - expected
    jne failure
    mov eax, 0x1003
    mov edi, 1
    mov rsi, r12
    xor edx, edx
    xor ecx, ecx
    int 0x80
    test rax, rax
    jnz failure
    mov edi, 0
    jmp exit_task
failure:
    mov edi, 1
exit_task:
    mov [rel scratch], edi
    mov edi, 0x53325228 ; existing protected EXIT magic
    mov eax, 1
    int 0x80
    ud2
align 16
expected:
    incbin "tests/fixtures/s22r36-pacman-resource-app.json"
expected_end:
section .data
initialized: dd 42
section .bss
align 16
scratch: resd 1
buffer: resb 256
