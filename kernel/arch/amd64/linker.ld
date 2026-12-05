/*
 * AMD64 Kernel Linker Script for MinGW (PE/COFF)
 *
 * Copyright (c) 2024 guideX
 */

/* PE/COFF output - will be converted to ELF64 */
ENTRY(_start)

SECTIONS
{
    /* Start at 1MB - standard kernel load address */
    . = 0x100000;
    
    __kernel_start = .;
    
    /* Boot section at 1MB (must be first, contains _start entry point) */
    .boot : ALIGN(4096)
    {
        *(.boot)
    }
    
    /* Text section (code) */
    .text ALIGN(4096) :
    {
        *(.text)
        *(.text.*)
        *(.text$*)
    }
    __text_start = ADDR(.text);
    __text_end = ADDR(.text) + SIZEOF(.text);
    
    /* Read-only data */
    .rodata ALIGN(4096) :
    {
        *(.rodata)
        *(.rodata.*)
    }
    
    /* Initialized data */
    .data ALIGN(4096) :
    {
        *(.data)
        *(.data.*)
    }
    
    /* Uninitialized data */
    .bss ALIGN(4096) :
    {
        __bss_start = .;
        *(.bss)
        *(.bss.*)
        *(COMMON)
        /* Collect the runtime stack last so it cannot grow down through
           device state near the end of the kernel BSS. */
        . = ALIGN(4096);
        KEEP(*(.kernel_stack))
        __bss_end = .;
    }
    
    __kernel_end = .;
    
    /* Discard unnecessary sections */
    /DISCARD/ :
    {
        *(.eh_frame)
        *(.eh_frame_hdr)
        *(.comment)
        *(.note*)
        *(.pdata)
        *(.xdata)
        *(.debug*)
    }
}
