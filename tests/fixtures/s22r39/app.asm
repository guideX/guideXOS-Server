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
    jmp service_tests
service_complete:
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
guard_read:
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
exit_interrupt:
    int 0x80
    ud2
align 16
expected:
    incbin "tests/fixtures/s22r36-pacman-resource-app.json"
expected_end:

; Exercise the protected service ABI from the authenticated user image.
service_tests:
    mov eax, 0x1004
    mov edi, 1
    xor esi, esi
    lea rdx, [rel message]
    mov ecx, message_end - message
    int 0x80
    cmp rax, message_end - message
    jne service_failure

    mov eax, 0x1004
    mov edi, 1
    xor esi, esi
    mov rdx, 0x00007f8000002000
    mov ecx, 1
    int 0x80
    cmp rax, -14
    jne service_failure

    mov eax, 0x1004
    mov edi, 1
    xor esi, esi
    lea rdx, [rel message]
    mov ecx, 129
    int 0x80
    cmp rax, -22
    jne service_failure

    mov eax, 0x1001
    mov edi, 1
    mov esi, 2
    xor edx, edx
    xor ecx, ecx
    int 0x80
    cmp rax, -2
    jne service_failure

    xor ebx, ebx
.open:
    mov eax, 0x1001
    mov edi, 1
    mov esi, 1
    xor edx, edx
    xor ecx, ecx
    int 0x80
    test rax, rax
    jle service_failure
    lea rdx, [rel handles]
    mov [rdx + rbx*8], rax
    test ebx, ebx
    jnz .next
    ; Each task receives the other task's live token in private BSS.
    mov r8, 0x00007f8000001300
.wait_peer:
    mov rsi, [r8]
    test rsi, rsi
    jnz .try_peer
    pause
    jmp .wait_peer
.try_peer:
    mov eax, 0x1002
    mov edi, 1
    lea rdx, [rel buffer]
    mov ecx, 1
    int 0x80
    cmp rax, -1
    jne service_failure
.wait_ack:
    cmp qword [r8 + 8], 1
    je .next
    pause
    jmp .wait_ack
.next:
    inc ebx
    cmp ebx, 3
    jb .open

    mov eax, 0x1001
    mov edi, 1
    mov esi, 1
    xor edx, edx
    xor ecx, ecx
    int 0x80
    cmp rax, -24
    jne service_failure

    lea rdx, [rel buffer]
    mov eax, 0x1002
    mov edi, 1
    lea r8, [rel handles]
    mov rsi, [r8]
    mov rdx, 0x00007f8000002000
    mov ecx, 1
    int 0x80
    cmp rax, -14
    jne service_failure

    xor ebx, ebx
.close:
    mov eax, 0x1003
    mov edi, 1
    lea rdx, [rel handles]
    mov rsi, [rdx + rbx*8]
    xor edx, edx
    xor ecx, ecx
    int 0x80
    test rax, rax
    jne service_failure
    inc ebx
    cmp ebx, 3
    jb .close

    mov eax, 0x1003
    mov edi, 1
    lea rdx, [rel handles]
    mov rsi, [rdx]
    xor edx, edx
    xor ecx, ecx
    int 0x80
    cmp rax, -9
    jne service_failure
    jmp service_complete
service_failure:
    jmp failure
message: db "S22R39 protected diagnostic", 10
message_end:
section .data
initialized: dd 42
section .bss
align 16
scratch: resd 1
buffer: resb 256

handles: resq 3
