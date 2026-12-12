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
    
    ; Set up stack pointer (will be properly configured by bootloader)
    mov rsp, stack_top
    ; Keep headroom below the fixed stack boundary for the integrated kernel
    ; entry frame's final spill; stack_top itself is one-past the BSS stack.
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

; CPU7D2: the boot (desktop) stack sits directly above a 16 KiB guard that
; the kernel makes non-present before the first STI (amd64_kernel_guard_pages.h).
; The guard size must equal guard_pages::kGuardBytes; build_plan() checks it.
%define GXOS_STACK_GUARD_BYTES 16384

section .bss bss align=4096
global gxos_amd64_boot_stack_guard
global gxos_amd64_boot_stack_bottom
global gxos_amd64_boot_stack_top
alignb 4096
gxos_amd64_boot_stack_guard:
    resb GXOS_STACK_GUARD_BYTES
gxos_amd64_boot_stack_bottom:
stack_bottom:
    resb 16384  ; 16 KB stack
stack_top:
gxos_amd64_boot_stack_top:
