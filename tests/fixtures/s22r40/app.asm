bits 64
default rel
global _start, pilot_exit, pilot_guard
section .text
_start:
    mov dword [rel initialized], 42
    mov dword [rel result], 1
    ; An undeclared resource must be denied.
    mov eax, 0x1001
    mov edi, 1
    mov esi, 2
    xor edx, edx
    xor ecx, ecx
    int 0x80
    cmp rax, -1
    jne pilot_exit
    mov eax, 0x1001
    mov edi, 1
    mov esi, 1
    xor edx, edx
    xor ecx, ecx
    int 0x80
    test rax, rax
    js pilot_exit
    mov r12, rax
    xor r13d, r13d
read_next:
    mov eax, 0x1002
    mov edi, 1
    mov rsi, r12
    lea rdx, [rel buffer]
    mov ecx, 128
    int 0x80
    test rax, rax
    js close_failed
    jz read_done
    mov r14, rax
    add r13, rax
    ; Convert CRLF to LF for the bounded diagnostic output service.
    lea rsi, [rel buffer]
    lea rdi, [rel output]
    mov rcx, r14
    xor r15d, r15d
compact:
    lodsb
    cmp al, 13
    je skip_byte
    stosb
    inc r15
skip_byte:
    loop compact
    test r15, r15
    jz read_next
    mov eax, 0x1004
    mov edi, 1
    xor esi, esi
    lea rdx, [rel output]
    mov rcx, r15
    int 0x80
    cmp rax, r15
    jne close_failed
    jmp read_next
read_done:
    cmp r13, 956
    jne close_failed
    mov eax, 0x1003
    mov edi, 1
    mov rsi, r12
    xor edx, edx
    xor ecx, ecx
    int 0x80
    test rax, rax
    jnz pilot_exit
    mov eax, 0x1003
    mov edi, 1
    mov rsi, r12
    xor edx, edx
    xor ecx, ecx
    int 0x80
    cmp rax, -9
    jne pilot_exit
    mov dword [rel result], 0
    jmp pilot_exit
close_failed:
    mov eax, 0x1003
    mov edi, 1
    mov rsi, r12
    xor edx, edx
    xor ecx, ecx
    int 0x80
    jmp pilot_exit
pilot_guard:
    ; Reserved for the kernel's controlled fault qualification.
    repe cmpsb
pilot_exit:
    mov edi, 0x53325228
    mov eax, 1
    int 0x80
    ud2
section .data
initialized: dd 0
             times 12 db 0
result:      dd 1
section .bss
buffer: resb 128
output: resb 128
