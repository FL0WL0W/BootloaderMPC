ENTRY(_start)
INCLUDE Memory.ld
INCLUDE KernelLayout.ld
PROVIDE(__kernel_ram_end = 0x40020000);
__board_support = __board_support_base;
__boot_contract = __board_support_base - 128;

MEMORY
{
    SRAM (rwx) : ORIGIN = __kernel_scratch_end, LENGTH = MIN(__kernel_sram_base + 64K, __kernel_ram_end) - __kernel_scratch_end
}

SECTIONS
{
    .text __kernel_entry : { KEEP(*(.startup)) *(.text .text.*) *(.rodata .rodata.*) } > SRAM
    .data : { *(.data .data.* .sdata .sdata.* .got .got.* .got2) . = ALIGN(8); } > SRAM
    /* E78 places its zeroed runtime below the downloaded image. */
    .bss (DEFINED(__kernel_runtime_base) ? __kernel_runtime_base : .) (NOLOAD) : ALIGN(8) { __kernel_clear_start = .; *(.bss .bss.* .sbss .sbss.* COMMON) } > SRAM
    .stack ALIGN(ADDR(.bss) + SIZEOF(.bss), 16) (NOLOAD) : {
        __kernel_stack_start = .;
        . += 4K;
        __kernel_stack_end = .;
    } > SRAM
    /DISCARD/ : { *(.comment .note.GNU-stack) }
}
ASSERT(ORIGIN(SRAM) >= __board_support_limit, "Kernel overlaps board support")

ASSERT(!DEFINED(__kernel_runtime_base) || __kernel_stack_end <= __kernel_sram_base, "Kernel runtime overlaps standalone image")
ASSERT(_start == __kernel_entry, "Kernel must start at its load address")
