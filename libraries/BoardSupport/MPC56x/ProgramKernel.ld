ENTRY(_start)
INCLUDE Memory.ld
INCLUDE KernelLayout.ld
__board_support = __board_support_base;
__boot_contract = __board_support_base - 128;

MEMORY
{
    SRAM (rwx) : ORIGIN = __kernel_entry, LENGTH = __kernel_sram_base + 128K - __kernel_entry
    CALRAM_STACK (rw) : ORIGIN = 0x003ff000, LENGTH = 4K
}

SECTIONS
{
    .text : { KEEP(*(.startup)) *(.text .text.*) *(.rodata .rodata.*) } > SRAM
    .data : { *(.data .data.* .sdata .sdata.* .got .got.* .got2) . = ALIGN(8); } > SRAM
    .bss (NOLOAD) : ALIGN(8) {
        __kernel_clear_start = .;
        *(.bss .bss.* .sbss .sbss.* COMMON)
        . = ALIGN(4);
        __kernel_clear_end = .;
    } > SRAM
    .stack (NOLOAD) : ALIGN(16) {
        __kernel_stack_start = .;
        . += LENGTH(CALRAM_STACK);
        __kernel_stack_end = .;
    } > CALRAM_STACK
    /DISCARD/ : { *(.comment .note.GNU-stack) }
}
ASSERT(__kernel_stack_start >= 0x003fe100, "Kernel stack overlaps exception table")
ASSERT(__kernel_stack_end <= 0x00400000, "Kernel stack exceeds CALRAM")

ASSERT(_start == ORIGIN(SRAM), "Kernel must start at its load address")
