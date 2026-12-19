ENTRY(_start)
PHDRS
{
    code PT_LOAD FLAGS(5);
    data PT_LOAD FLAGS(6);
}
SECTIONS
{
    . = 0x00007f8000000000;
    .text : { *(.text) *(.rodata*) } :code
    . = 0x00007f8000001000;
    .data : { *(.data) } :data
    .bss (NOLOAD) : { *(.bss) *(COMMON) } :data
    /DISCARD/ : { *(.note*) *(.comment*) *(.eh_frame*) }
}
