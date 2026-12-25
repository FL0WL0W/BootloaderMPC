ENTRY(_start)
INCLUDE Memory.ld
__board_support = __board_support_base;
__boot_contract = __board_support_base - 128;

SECTIONS
{
    .stub __kernel_sram_base : {
        KEEP(*(.startup))
        *(.text .text.* .rodata .rodata.* .got .got.* .got2)
        *(.data .data.* .sdata .sdata.*)
        . = ALIGN(8);
        __board_support_load = .;
        KEEP(*(.board_support_payload))
        __board_support_load_end = .;
        . = ALIGN(16);
        __kernel_entry = .;
    }
    __board_support_load_offset = __board_support_load - __kernel_sram_base;
    __board_support_load_end_offset = __board_support_load_end - __kernel_sram_base;
    .bss (NOLOAD) : { *(.bss .bss.* .sbss .sbss.* COMMON) }
    /DISCARD/ : { *(.comment .note.GNU-stack .eh_frame*) }
}
ASSERT(_start == __kernel_sram_base, "Standalone stub must start at the download address")
ASSERT(SIZEOF(.bss) == 0, "Standalone stub cannot have uninitialized data")
ASSERT(__board_support_load_end_offset < 32768, "Board copy offset exceeds signed immediate")
ASSERT(__kernel_scratch_start - __board_support_limit >= 2048, "Insufficient temporary stack")
