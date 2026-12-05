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
    
    ; The UEFI handoff trampoline already switches to its separately
    ; allocated stack before entering _start. Keep that stack so deep kernel
    ; frames cannot grow down through the kernel's BSS globals. The legacy
    ; AMD64 Multiboot path supplies its magic in EDX but no handoff stack.
    cmp edx, 0x2BADB002
    jne .stack_ready
    mov rsp, stack_top
.stack_ready:
    ; Keep headroom below the fixed stack boundary for the integrated kernel
    ; entry frame's final spill on the legacy Multiboot stack.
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

section .bss
align 16
stack_bottom:
    resb 16384  ; 16 KB stack
stack_top:
