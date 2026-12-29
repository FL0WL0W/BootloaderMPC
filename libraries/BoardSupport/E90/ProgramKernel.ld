ENTRY(_start)
INCLUDE Memory.ld
INCLUDE KernelLayout.ld
__board_support = __board_support_base;
__boot_contract = __board_support_base - 128;
MEMORY
{
    IMAGE (rwx) : ORIGIN = __kernel_entry, LENGTH = __boot_contract - __kernel_entry
    RUNTIME (rw) : ORIGIN = __kernel_scratch_end, LENGTH = __kernel_ram_end - __kernel_scratch_end
}
SECTIONS
{
    .text : { KEEP(*(.startup)) *(.text .text.*) *(.rodata .rodata.*) } > IMAGE
    .data : { *(.data .data.* .sdata .sdata.* .got .got.* .got2) . = ALIGN(8); } > IMAGE
    .bss (NOLOAD) : ALIGN(8) {
        __kernel_clear_start = .;
        *(.bss .bss.* .sbss .sbss.* COMMON)
    } > RUNTIME
    .stack (NOLOAD) : ALIGN(16) {
        __kernel_stack_start = .;
        . += 16K;
        __kernel_stack_end = .;
    } > RUNTIME
    /DISCARD/ : { *(.comment .note.GNU-stack) }
}
ASSERT(_start == __kernel_entry, "Entry must immediately follow the standalone stub")
ASSERT((__kernel_entry & 0xffff) < 0xfe00, "Keep exception stubs in one IVPR page")
