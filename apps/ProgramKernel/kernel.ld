ENTRY(_start)
INCLUDE board-support-layout.ld
INCLUDE program-kernel-layout.ld
__board_support = __board_support_base;
__boot_contract = 0x40000000;

/* Upper half of the 128 KiB SRAM region available on both MCUs. */
MEMORY
{
    SRAM (rwx) : ORIGIN = __kernel_sram_base, LENGTH = 64K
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
ASSERT(ORIGIN(SRAM) >= __board_support_limit, "Kernel overlaps board support")

ASSERT(_start == ORIGIN(SRAM), "Kernel must start at its load address")
