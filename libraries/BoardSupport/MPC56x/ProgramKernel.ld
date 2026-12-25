ENTRY(_start)
INCLUDE Memory.ld
INCLUDE KernelLayout.ld
__board_support = __board_support_base;
__boot_contract = __board_support_base - 128;

MEMORY
{
    SRAM (rwx) : ORIGIN = __kernel_entry, LENGTH = __kernel_sram_base + 128K - __kernel_entry
}

SECTIONS
{
    .text : { KEEP(*(.startup)) *(.text .text.*) *(.rodata .rodata.*) } > SRAM
    .data : { *(.data .data.* .sdata .sdata.* .got .got.* .got2) . = ALIGN(8); } > SRAM
    .bss (NOLOAD) : ALIGN(8) { __kernel_clear_start = .; *(.bss .bss.* .sbss .sbss.* COMMON) } > SRAM
    .stack (NOLOAD) : ALIGN(16) {
        __kernel_stack_start = .;
        . += 4K;
        __kernel_stack_end = .;
    } > SRAM
    /DISCARD/ : { *(.comment .note.GNU-stack) }
}
ASSERT(__kernel_stack_end <= __kernel_scratch_start, "Kernel overlaps board support")

ASSERT(_start == ORIGIN(SRAM), "Kernel must start at its load address")
