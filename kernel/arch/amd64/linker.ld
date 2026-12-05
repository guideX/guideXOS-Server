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
    }

    /* Keep the runtime stack outside ordinary globals so it can grow down
       without overwriting device state near the end of the kernel BSS. */
    .kernel_stack ALIGN(4096) (NOLOAD) :
    {
        KEEP(*(.kernel_stack))
    }
    __bss_end = .;
    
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
