ENTRY(_start)
PHDRS { code PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); }
SECTIONS {
 . = 0x00007f8000000000;
 .text : { *(.text*) } :code
 ASSERT(SIZEOF(.text) <= 4096, "Notepad code exceeds one page")
 . = 0x00007f8000001000;
 .data : { *(.data*) *(.rodata*) BYTE(0) } :data
 .bss (NOLOAD) : { *(.bss*) *(COMMON) } :data
 ASSERT(SIZEOF(.data) + SIZEOF(.bss) <= 4096, "Notepad state exceeds one page")
 /DISCARD/ : { *(.note*) *(.comment*) *(.eh_frame*) *(.llvm*) }
}
