;
; AMD64 (x86-64) Bootloader Entry Point
;
; Copyright (c) 2024 guideX
;

[BITS 64]

section .boot
global _start

_start:
    ; Disable interrupts
    cli
    
    ; Set up segment registers
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    
    ; The UEFI stack's low virtual address overlaps the kernel's linked image.
    ; Switch to the dedicated stack section placed after all kernel BSS data.
    mov rsp, stack_top
    ; Reserve the Microsoft x64 ABI shadow space for kernel_main.
    sub rsp, 0x20
    
    ; Clear direction flag
    cld
    
    ; Jump to kernel main
    extern kernel_main
    call kernel_main
    
    ; Should never reach here
.halt:
    hlt
    jmp .halt

section .kernel_stack nobits align=4096
align 16
stack_bottom:
    resb 65536  ; 64 KB stack, isolated after the kernel's ordinary BSS
stack_top:
