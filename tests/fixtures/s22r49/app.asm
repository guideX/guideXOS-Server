bits 64
default rel
global _start, paint_exit, paint_guard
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
    lea rbx,[poll]
    jmp full_render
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
    mov eax,[event]
    cmp eax,4
    je key
    cmp eax,3
    je stop_stroke
    cmp eax,7
    je stop_stroke
    cmp eax,6
    je mouse_down
    cmp eax,5
    jne poll
    cmp dword [drawing],0
    je poll
    jmp stroke
stop_stroke:
    mov dword [drawing],0
    jmp poll
key:
    mov eax,[event+12]
    cmp eax,'q'
    je close_window
    cmp eax,27
    je close_window
    cmp eax,'f'
    je guard_setup
    cmp eax,'p'
    je pen
    cmp eax,'e'
    je eraser
    cmp eax,'c'
    je clear_canvas
    jmp poll
mouse_down:
    cmp dword [event+12],1
    jne poll
    mov eax,[event+4]
    cmp eax,240
    jae poll
    mov edx,[event+8]
    cmp edx,96
    jae poll
    cmp edx,16
    jae .canvas
    mov dword [drawing],0
    cmp eax,80
    jb pen
    cmp eax,160
    jb eraser
    jmp clear_canvas
.canvas:
    mov dword [drawing],1
    mov [last_x],eax
    mov [last_y],edx
    jmp stroke
pen:
    mov dword [erase],0
    jmp poll
eraser:
    mov dword [erase],1
    jmp poll
clear_canvas:
    mov dword [drawing],0
    lea rdi,[canvas]
    xor eax,eax
    mov ecx,300
    rep stosq
    lea rbx,[poll]
    jmp full_render
stroke:
    mov eax,[event+4]
    cmp eax,240
    jae poll
    mov edx,[event+8]
    cmp edx,16
    jb poll
    cmp edx,96
    jae poll
    mov [target_x],eax
    mov [target_y],edx
    mov dword [left_edge],240
    mov dword [top_edge],96
    mov dword [right_edge],0
    mov dword [bottom_edge],0
    mov r13d,[last_x]
    mov r14d,[last_y]
    mov eax,[target_x]
    sub eax,r13d
    mov dword [step_x],1
    jns .dx
    neg eax
    mov dword [step_x],-1
.dx:
    mov [delta_x],eax
    mov eax,[target_y]
    sub eax,r14d
    mov dword [step_y],1
    jns .dy
    neg eax
    mov dword [step_y],-1
.dy:
    mov [delta_y],eax
    neg eax
    add eax,[delta_x]
    mov r15d,eax
stroke_loop:
    jmp brush
stroke_brushed:
    cmp r13d,[target_x]
    jne .advance
    cmp r14d,[target_y]
    je .done
.advance:
    lea eax,[r15+r15]
    mov ebx,eax
    mov ecx,[delta_y]
    neg ecx
    cmp eax,ecx
    jl .skip_x
    sub r15d,[delta_y]
    add r13d,[step_x]
.skip_x:
    cmp ebx,[delta_x]
    jg stroke_loop
    add r15d,[delta_x]
    add r14d,[step_y]
    jmp stroke_loop
.done:
    mov eax,[target_x]
    mov [last_x],eax
    mov eax,[target_y]
    mov [last_y],eax
    lea rbx,[poll]
    jmp render_region
; Draw a 3 by 3 brush, clipping to the canvas and accumulating damage.
brush:
    mov r8d,r14d
    dec r8d
    cmp r8d,16
    jge .row
    mov r8d,16
.row:
    cmp r8d,96
    jge .done
    mov r9d,r13d
    dec r9d
    jns .col
    xor r9d,r9d
.col:
    cmp r9d,240
    jge .next
    mov eax,r8d
    sub eax,16
    imul eax,240
    add eax,r9d
    cmp dword [erase],0
    jne .clear
    lea rdx,[canvas]
    bts dword [rdx],eax
    jmp .bounds
.clear:
    lea rdx,[canvas]
    btr dword [rdx],eax
.bounds:
    cmp r9d,[left_edge]
    jge .right
    mov [left_edge],r9d
.right:
    lea eax,[r9+1]
    cmp eax,[right_edge]
    jle .top
    mov [right_edge],eax
.top:
    cmp r8d,[top_edge]
    jge .bottom
    mov [top_edge],r8d
.bottom:
    lea eax,[r8+1]
    cmp eax,[bottom_edge]
    jle .next_col
    mov [bottom_edge],eax
.next_col:
    inc r9d
    mov eax,r13d
    inc eax
    cmp r9d,eax
    jle .col
.next:
    inc r8d
    mov eax,r14d
    inc eax
    cmp r8d,eax
    jle .row
.done:
    jmp stroke_brushed
full_render:
    mov dword [left_edge],0
    mov dword [top_edge],0
    mov dword [right_edge],240
    mov dword [bottom_edge],96
; Upload at most 120 pixels per request.
render_region:
    mov r14d,[top_edge]
.row:
    mov r13d,[left_edge]
.segment:
    mov r15d,[right_edge]
    sub r15d,r13d
    jle .next
    cmp r15d,120
    jle .fill
    mov r15d,120
.fill:
    xor r10d,r10d
.pixel:
    mov eax,r14d
    imul eax,240
    add eax,r13d
    add eax,r10d
    cmp r14d,16
    jae .canvas
    lea rdx,[toolbar]
    bt dword [rdx],eax
    jmp .color
.canvas:
    sub eax,3840
    lea rdx,[canvas]
    bt dword [rdx],eax
.color:
    mov eax,0xff203348
    jnc .store
    mov eax,0xffe8f4ff
.store:
    lea rdx,[pixels]
    mov [rdx+r10*4],eax
    inc r10d
    cmp r10d,r15d
    jb .pixel
    mov [upload],r13d
    mov [upload+4],r14d
    mov [upload+8],r15d
    mov dword [upload+12],1
    lea eax,[r15*4]
    mov [upload+16],eax
    add eax,20
    mov ecx,eax
    mov eax,0x1102
    mov edi,1
    mov rsi,r12
    lea rdx,[upload]
    int 0x80
    test rax,rax
    js close_window
    add r13d,r15d
    cmp r13d,[right_edge]
    jb .segment
.next:
    inc r14d
    cmp r14d,[bottom_edge]
    jb .row
    jmp rbx
guard_setup:
    mov rsi,0x00007f8000002000
    lea rdi,[event]
    mov ecx,1
    cld
paint_guard:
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
paint_exit:
    int 0x80
    ud2
toolbar: incbin "toolbar.bin"
section .data
drawing: dd 0
erase: dd 0
last_x: dd 0
last_y: dd 0
target_x: dd 0
target_y: dd 0
step_x: dd 0
step_y: dd 0
delta_x: dd 0
delta_y: dd 0
left_edge: dd 0
top_edge: dd 0
right_edge: dd 0
bottom_edge: dd 0
section .bss
alignb 8
canvas: resb 2400
event: resb 20
upload: resb 20
pixels: resb 480
