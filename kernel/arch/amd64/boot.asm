;
; AMD64 (x86-64) Bootloader Entry Point
;
; Copyright (c) 2024 guideX
;

[BITS 64]

; Boot stack: every kernel_main code path runs here, including the NativeAOT
; launch (VM commit) and the Navigator smoke paths, whose frames reach about
; 270 KiB (DOTNET_RECOVERY3-R3A2 stack audit). 16 KiB overflowed into the BSS
; linked below it. Keep in step with kBootStackBytes/kBootStackPaint in
; arch/boot_stack.h.
%define BOOT_STACK_BYTES 1048576
%define BOOT_STACK_PAINT 0x4B5354534B535453

section .boot
global _start
global _start.halt
global __guidexos_native_terminal_start
global __guidexos_native_terminal_end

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
    
    ; Clear direction flag
    cld

    ; Paint the whole boot stack before first use so the kernel can report
    ; its peak depth (arch/boot_stack.h). RCX (BootInfo*) and RDX (magic)
    ; are kernel_main's arguments; keep them in R12/R13 meanwhile.
    mov r12, rcx
    mov r13, rdx
    mov rdi, boot_stack_bottom
    mov rcx, BOOT_STACK_BYTES / 8
    mov rax, BOOT_STACK_PAINT
    rep stosq
    mov rcx, r12
    mov rdx, r13
    xor eax, eax

    ; Set up stack pointer (will be properly configured by bootloader)
    mov rsp, boot_stack_top
    
    ; Jump to kernel main
    extern kernel_main
    call kernel_main
    
    ; Should never reach here
__guidexos_native_terminal_start:
_start.halt:
    hlt
    jmp _start.halt
__guidexos_native_terminal_end:

section .bss
align 16
global boot_stack_bottom
global boot_stack_top
boot_stack_bottom:
    resb BOOT_STACK_BYTES
boot_stack_top:
