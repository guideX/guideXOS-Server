bits 64
default rel
global _start, calculator_exit, calculator_guard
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
render:
    mov eax,[value]
    test eax,eax
    jns .positive
    neg eax
.positive:
    xor edx,edx
    mov ecx,100
    div ecx
    mov [digits],al
    mov eax,edx
    xor edx,edx
    mov ecx,10
    div ecx
    mov [digits+1],al
    mov [digits+2],dl
    xor r14d,r14d
row:
    xor r15d,r15d
half:
    lea r11,[upload_pixels]
    mov eax,r14d
    imul eax,30
    mov edx,r15d
    imul edx,15
    add eax,edx
    lea r8,[bitmap]
    add r8,rax
    mov r10d,15
byte_loop:
    mov r9b,[r8]
    cmp r14d,8
    jb pixels
    cmp r14d,15
    jae pixels
    cmp r15d,1
    jne pixels
    cmp r10d,13
    jne .digit
    cmp dword [value],0
    jge pixels
    mov r9b,0
    cmp r14d,11
    jne pixels
    mov r9b,0xf8
    jmp pixels
.digit:
    cmp r10d,12
    ja pixels
    cmp r10d,10
    jb pixels
    mov eax,12
    sub eax,r10d
    lea rdx,[digits]
    movzx eax,byte [rdx+rax]
    imul eax,7
    add eax,r14d
    sub eax,8
    lea rdx,[glyphs]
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
    mov [upload],eax
    mov [upload+4],r14d
    mov dword [upload+8],120
    mov dword [upload+12],1
    mov dword [upload+16],480
    mov eax,0x1102
    mov edi,1
    mov rsi,r12
    lea rdx,[upload]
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
    lea rdx,[event]
    mov ecx,20
    int 0x80
    test rax,rax
    js close_window
    jz poll
    cmp dword [event],4
    je key
    cmp dword [event],6
    jne poll
    cmp dword [event+12],1
    jne poll
    mov eax,[event+4]
    cmp eax,240
    jae poll
    xor edx,edx
    mov ecx,60
    div ecx
    mov ebx,eax
    mov eax,[event+8]
    sub eax,32
    cmp eax,64
    jae poll
    xor edx,edx
    mov ecx,16
    div ecx
    lea eax,[rbx+rax*4]
    lea rdx,[buttons]
    movzx eax,byte [rdx+rax]
    jmp action
key:
    mov eax,[event+12]
action:
    cmp eax,'q'
    je close_window
    cmp eax,27
    je close_window
    cmp eax,'f'
    je guard_setup
    cmp eax,'c'
    je clear
    cmp eax,'C'
    je clear
    cmp eax,'+'
    je operate
    cmp eax,'-'
    je operate
    cmp eax,'*'
    je operate
    cmp eax,'/'
    je operate
    cmp eax,'='
    je operate
    cmp eax,13
    jne .number
    mov eax,'='
    jmp operate
.number:
    cmp eax,'0'
    jb poll
    cmp eax,'9'
    jbe digit
    jmp poll
digit:
    sub eax,'0'
    cmp dword [fresh],0
    je .append
    mov dword [value],0
    mov dword [fresh],0
.append:
    mov ecx,[value]
    test ecx,ecx
    js poll
    imul ecx,10
    add ecx,eax
    cmp ecx,999
    ja poll
    mov [value],ecx
    jmp render
clear:
    mov dword [value],0
    mov dword [stored],0
    mov dword [operation],0
    mov dword [fresh],1
    jmp render
operate:
    mov ebx,eax
    cmp dword [operation],0
    je .save
    cmp dword [fresh],1
    je .save
    mov eax,[stored]
    mov ecx,[value]
    cmp dword [operation],'+'
    je .add
    cmp dword [operation],'-'
    je .sub
    cmp dword [operation],'*'
    je .mul
    test ecx,ecx
    jz clear
    cdq
    idiv ecx
    jmp .result
.add:
    add eax,ecx
    jmp .result
.sub:
    sub eax,ecx
    jmp .result
.mul:
    imul eax,ecx
.result:
    cmp eax,999
    jg clear
    cmp eax,-999
    jl clear
    mov [value],eax
.save:
    mov eax,[value]
    mov [stored],eax
    mov [operation],ebx
    mov dword [fresh],1
    cmp ebx,'='
    jne render
    mov dword [operation],0
    jmp render
guard_setup:
    mov rsi,0x00007f8000002000
    lea rdi,[event]
    mov ecx,1
    cld
calculator_guard:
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
calculator_exit:
    int 0x80
    ud2
bitmap: incbin "bitmap.bin"
glyphs: incbin "glyphs.bin"
buttons: db '7','8','9','/','4','5','6','*','1','2','3','-','0','c','=','+'
section .data
value: dd 0
stored: dd 0
operation: dd 0
fresh: dd 1
section .bss
event: resb 20
digits: resb 3
alignb 4
upload: resb 20
upload_pixels: resb 480
