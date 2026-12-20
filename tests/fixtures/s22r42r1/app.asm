bits 64
default rel
global _start, pilot_exit, pilot_guard
section .text
_start:
    ; Read the authorized manifest before displaying its summary.
    mov eax,0x1001
    mov edi,1
    mov esi,1
    xor edx,edx
    xor ecx,ecx
    int 0x80
    test rax,rax
    js pilot_exit
    mov r12,rax
    xor r13d,r13d
p_read:
    mov eax,0x1002
    mov edi,1
    mov rsi,r12
    lea rdx,[rel scratch]
    mov ecx,128
    int 0x80
    test rax,rax
    js p_resource_close
    jz p_read_done
    add r13,rax
    jmp p_read
p_read_done:
    cmp r13,956
    jne p_resource_close
    mov eax,0x1003
    mov edi,1
    mov rsi,r12
    xor edx,edx
    xor ecx,ecx
    int 0x80
    mov eax,0x1101
    mov edi,1
    mov esi,240
    mov edx,96
    xor ecx,ecx
    int 0x80
    test rax,rax
    js pilot_exit
    mov r12,rax
    xor r13d,r13d
p_render:
    xor r14d,r14d
p_row:
    xor r15d,r15d
p_half:
    lea r11,[rel upload_pixels]
    mov eax,r14d
    imul eax,30
    mov edx,r15d
    imul edx,15
    add eax,edx
    lea r8,[rel bitmap]
    add r8,rax
    mov r10d,15
p_byte:
    mov r9b,[r8]
    inc r8
    mov ecx,8
p_pixel:
    shl r9b,1
    mov eax,0xff203348
    jnc p_background
    mov eax,0xffe8f4ff
    jmp p_store
p_background:
    test r13d,1
    jz p_store
    mov eax,0xff28523b
p_store:
    mov [r11],eax
    add r11,4
    dec ecx
    jnz p_pixel
    dec r10d
    jnz p_byte
    mov eax,r15d
    imul eax,120
    mov [rel upload],eax
    mov [rel upload+4],r14d
    mov dword [rel upload+8],120
    mov dword [rel upload+12],1
    mov dword [rel upload+16],480
    mov eax,0x1102
    mov edi,1
    mov rsi,r12
    lea rdx,[rel upload]
    mov ecx,500
    int 0x80
    test rax,rax
    js p_close
    inc r15d
    cmp r15d,2
    jb p_half
    inc r14d
    cmp r14d,96
    jb p_row
p_poll:
    mov eax,0x1103
    mov edi,1
    mov rsi,r12
    lea rdx,[rel event]
    mov ecx,20
    int 0x80
    test rax,rax
    js p_close
    jz p_poll
    cmp dword [rel event],6
    je p_select
    cmp dword [rel event],4
    jne p_poll
    mov eax,[rel event+12]
    cmp eax,'q'
    je p_close
    cmp eax,27
    je p_close
    cmp eax,'f'
    je p_fault
    jmp p_poll
p_select:
    xor r13d,1
    jmp p_render
p_fault:
    mov rsi,0x00007f8000002000
    lea rdi,[rel scratch]
    mov ecx,1
    cld
pilot_guard:
    repe cmpsb
p_resource_close:
    mov eax,0x1003
    mov edi,1
    mov rsi,r12
    xor edx,edx
    xor ecx,ecx
    int 0x80
p_close:
    mov eax,0x1105
    mov edi,1
    mov rsi,r12
    xor edx,edx
    xor ecx,ecx
    int 0x80
pilot_exit:
    mov edi,0x53325228
    mov eax,1
    int 0x80
    ud2
bitmap:
    incbin "bitmap.bin"
section .data
    dd 42
    times 12 db 0
    dd 0
section .bss
event: resb 20
scratch: resb 128
alignb 4
upload: resb 20
upload_pixels: resb 480
