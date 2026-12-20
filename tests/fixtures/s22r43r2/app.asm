bits 64
default rel
global _start, counter_exit, counter_guard
section .text
_start:
    mov eax,0x1101
    mov edi,1
    mov esi,240
    mov edx,96
    xor ecx,ecx
    int 0x80
    test rax,rax
    js exit_setup
    mov r12,rax
    xor r13d,r13d
render:
    mov eax,r13d
    xor edx,edx
    mov ecx,100
    div ecx
    mov [rel digits],al
    mov eax,edx
    xor edx,edx
    mov ecx,10
    div ecx
    mov [rel digits+1],al
    mov [rel digits+2],dl
    xor r14d,r14d
row:
    xor r15d,r15d
half:
    lea r11,[rel upload_pixels]
    mov eax,r14d
    imul eax,30
    mov edx,r15d
    imul edx,15
    add eax,edx
    lea r8,[rel bitmap]
    add r8,rax
    mov r10d,15
byte_loop:
    mov r9b,[r8]
    ; Replace three byte-aligned cells with the current digits.
    cmp r14d,40
    jb pixels
    cmp r14d,47
    jae pixels
    cmp r15d,1
    jne pixels
    cmp r10d,12
    ja pixels
    cmp r10d,10
    jb pixels
    mov eax,12
    sub eax,r10d
    lea rdx,[rel digits]
    movzx eax,byte [rdx+rax]
    imul eax,7
    add eax,r14d
    sub eax,40
    lea rdx,[rel glyphs]
    mov r9b,[rdx+rax]
pixels:
    inc r8
    mov ecx,8
pixel:
    shl r9b,1
    mov eax,0xff203348
    jnc store
    mov eax,0xffe8f4ff
store:
    mov [r11],eax
    add r11,4
    dec ecx
    jnz pixel
    dec r10d
    jnz byte_loop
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
    js close_window
    inc r15d
    cmp r15d,2
    jb half
    inc r14d
    cmp r14d,96
    jb row
poll:
    mov eax,0x1103
    mov edi,1
    mov rsi,r12
    lea rdx,[rel event]
    mov ecx,20
    int 0x80
    test rax,rax
    js close_window
    jz poll
    cmp dword [rel event],4
    je key
    cmp dword [rel event],6
    jne poll
    cmp dword [rel event+8],65
    jl poll
    cmp dword [rel event+12],1
    jne poll
    cmp dword [rel event+4],80
    jl decrement
    cmp dword [rel event+4],160
    jl reset
    jmp increment
key:
    mov eax,[rel event+12]
    cmp eax,'s'
    je security_test
    cmp eax,'q'
    je close_window
    cmp eax,27
    je close_window
    cmp eax,'f'
    je guard_setup
    cmp eax,'+'
    je increment
    cmp eax,'-'
    je decrement
    cmp eax,'r'
    je reset
    jmp poll
increment:
    cmp r13d,999
    jae poll
    inc r13d
    jmp render
decrement:
    test r13d,r13d
    jz poll
    dec r13d
    jmp render
reset:
    xor r13d,r13d
    jmp render
guard_setup:
    mov rsi,0x00007f8000002000
    lea rdi,[rel event]
    mov ecx,1
    cld
counter_guard:
    repe cmpsb
close_window:
    mov eax,0x1105
    mov edi,1
    mov rsi,r12
    xor edx,edx
    xor ecx,ecx
    int 0x80
exit_setup:
    mov eax,1
    mov edi,0x53325228
counter_exit:
    int 0x80
    ud2
 ; Diagnostic control is available only in the opt-in qualification kernel.
 ; All window operations below enter the normal CPL3 syscall gate.
security_test:
    mov eax,0x11f0
    mov edi,1
    mov esi,3
    int 0x80
    test rax,rax
    jz security_fail
    mov r14,rax                 ; live peer token
    mov eax,0x11f0
    mov edi,1
    mov esi,1
    int 0x80
    test rax,rax
    jnz security_fail
    mov eax,0x1101             ; create without grant
    mov edi,1
    mov esi,240
    mov edx,96
    xor ecx,ecx
    int 0x80
    cmp rax,-1
    jne security_fail
    mov eax,0x1104             ; draw without grant
    mov edi,1
    mov rsi,r12
    xor edx,edx
    xor ecx,ecx
    int 0x80
    cmp rax,-1
    jne security_fail
    mov eax,0x11f0
    mov edi,1
    mov esi,2
    int 0x80
    test rax,rax
    jnz security_fail
    mov eax,0x1104             ; forged token
    mov edi,1
    mov rsi,r12
    xor rsi,0x100
    xor edx,edx
    xor ecx,ecx
    int 0x80
    cmp rax,-9
    jne security_fail
    mov eax,0x1104             ; peer redraw
    mov edi,1
    mov rsi,r14
    xor edx,edx
    xor ecx,ecx
    int 0x80
    cmp rax,-1
    jne security_fail
    mov eax,0x1105             ; peer close
    mov edi,1
    mov rsi,r14
    xor edx,edx
    xor ecx,ecx
    int 0x80
    cmp rax,-1
    jne security_fail
    mov eax,0x1105             ; close own window
    mov edi,1
    mov rsi,r12
    xor edx,edx
    xor ecx,ecx
    int 0x80
    test rax,rax
    jnz security_fail
    mov eax,0x1104             ; stale token
    mov edi,1
    mov rsi,r12
    xor edx,edx
    xor ecx,ecx
    int 0x80
    cmp rax,-9
    jne security_fail
    mov eax,0x1101             ; legitimate owner continues
    mov edi,1
    mov esi,240
    mov edx,96
    xor ecx,ecx
    int 0x80
    test rax,rax
    js security_fail
    mov r12,rax
    mov eax,0x11f0
    mov edi,1
    mov esi,4
    int 0x80
    jmp render
security_fail:
    mov eax,0x11f0
    mov edi,1
    mov esi,5
    int 0x80
    jmp close_window
bitmap: incbin "bitmap.bin"
glyphs: incbin "glyphs.bin"
section .data
    dd 42
    times 12 db 0
    dd 0
section .bss
event: resb 20
digits: resb 3
alignb 4
upload: resb 20
upload_pixels: resb 480
