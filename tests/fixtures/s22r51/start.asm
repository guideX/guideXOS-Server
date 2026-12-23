bits 64
default rel
global _start, notepad_exit, notepad_guard
extern app_main
section .text
_start:
    call app_main
    mov rsp,0x00007f8000003ff0
    mov eax,1
    mov edi,0x53325228
notepad_exit:
    int 0x80
    ud2
notepad_guard:
    repe cmpsb
    ud2
section .note.GNU-stack noalloc noexec nowrite progbits
