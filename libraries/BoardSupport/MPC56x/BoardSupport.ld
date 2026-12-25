ENTRY(__board_support)
INCLUDE Memory.ld
MEMORY
{
    BOARD_SRAM (rwx) : ORIGIN = __board_support_base,
        LENGTH = __board_support_limit - __board_support_base
}

SECTIONS
{
    .board_image ORIGIN(BOARD_SRAM) :
    {
        KEEP(*(.board_header))
        *(.text .text.* .rodata .rodata.* .sdata2 .sdata2.*)
        *(.got .got.* .got2)
        *(.data .data.* .sdata .sdata.*)
        /* Emit zero initializers with the image to seed ECC during the copy. */
        *(.bss .bss.* .sbss .sbss.* COMMON)
        . = ALIGN(8);
    } > BOARD_SRAM

    .init_array : { KEEP(*(.init_array .init_array.*)) } > BOARD_SRAM
    /DISCARD/ : { *(.eh_frame* .comment .note.GNU-stack) }
}
ASSERT(__board_support == ORIGIN(BOARD_SRAM), "Board support header must start the SRAM image")
ASSERT(SIZEOF(.init_array) == 0, "Board support requires constant initialization")
