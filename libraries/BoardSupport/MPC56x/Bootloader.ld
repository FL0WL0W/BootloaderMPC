ENTRY(_start)
PROVIDE(__flash_origin = 0);
INCLUDE Memory.ld
INCLUDE KernelLayout.ld
__board_support = __board_support_base;
MEMORY
{
    FLASH_IMAGE (rx) : ORIGIN = __flash_origin, LENGTH = 16K + 64K + 8
    SRAM (rw) : ORIGIN = 0x003f8000, LENGTH = 32K
}
SECTIONS
{
    INCLUDE boot-contract.ld
    .boot ORIGIN(FLASH_IMAGE) : { KEEP(*(.boot)) } > FLASH_IMAGE
    .text : {
        KEEP(*(.text.BootPublishProgress .text.BootRequestProgrammingMode))
        *(.text .text.*)
    } > FLASH_IMAGE
    .got : { *(.got .got.* .got2) } > FLASH_IMAGE
    .board_support_payload : ALIGN(8) {
        __board_support_load = .;
        KEEP(*(.board_support_payload))
        __board_support_load_end = .;
    } > FLASH_IMAGE
    .board_support_runtime __board_support_base (NOLOAD) : {
        . += SIZEOF(.board_support_payload);
    } > SRAM
    .data : ALIGN(8) {
        __data_start = .;
        /* Compiler-generated GOT entries for constants must point to fixed SRAM. */
        *(.data .data.* .sdata .sdata.* .rodata .rodata.*)
        . = ALIGN(8);
        __data_end = .;
    } > SRAM AT> FLASH_IMAGE
    __data_load = LOADADDR(.data);
    .bss (NOLOAD) : ALIGN(8) {
        __bss_start = .;
        *(.bss .bss.* .sbss .sbss.* COMMON)
        . = ALIGN(8);
    } > SRAM
    .stack (NOLOAD) : ALIGN(16) {
        . += 2048;
        __stack_end = .;
    } > SRAM
    .program_kernel_payload ALIGN(__data_load + SIZEOF(.data), 8) : {
        __kernel_header = .;
        KEEP(*(.program_kernel_payload))
        __kernel_load_end = .;
    } > FLASH_IMAGE
    __data_load_offset = __data_load - ORIGIN(FLASH_IMAGE);
    __board_support_load_offset = __board_support_load - ORIGIN(FLASH_IMAGE);
    __board_support_load_end_offset = __board_support_load_end - ORIGIN(FLASH_IMAGE);
    __kernel_header_offset = __kernel_header - ORIGIN(FLASH_IMAGE);
    __kernel_load_end_offset = __kernel_load_end - ORIGIN(FLASH_IMAGE);
    __publish_progress_offset = BootPublishProgress - ORIGIN(FLASH_IMAGE);
    __request_programming_offset = BootRequestProgrammingMode - ORIGIN(FLASH_IMAGE);
    __flash_image_size = __kernel_load_end - ORIGIN(FLASH_IMAGE);
    .init_array : { KEEP(*(.init_array .init_array.*)) } > FLASH_IMAGE
    /DISCARD/ : { *(.eh_frame* .comment .note.GNU-stack) }
}
ASSERT(_start == 0x100, "MPC56x reset vector must be at 0x100")
ASSERT(SIZEOF(.init_array) == 0, "Use constant initialization for bootloader objects")
ASSERT(__data_start >= __boot_contract_end, "Runtime overlaps retained SRAM")
ASSERT((ORIGIN(FLASH_IMAGE) >> 16) == ((ORIGIN(FLASH_IMAGE) + SIZEOF(.boot) - 1) >> 16),
       "Exception vectors must share a 64 KiB prefix")
ASSERT(__boot_contract_end == __board_support_base,
       "Board support must immediately follow the retained contract")
ASSERT(__data_start >= __board_support_base + SIZEOF(.board_support_payload),
       "Bootloader runtime overlaps board support")
ASSERT(SIZEOF(.board_support_payload) > 0 && (SIZEOF(.board_support_payload) % 8) == 0,
       "Board support image must contain complete ECC doublewords")
ASSERT(SIZEOF(.board_support_payload) <= __board_support_limit - __board_support_base,
       "Board support image exceeds reserved SRAM")
ASSERT(__kernel_header - ORIGIN(FLASH_IMAGE) <= 16K, "Bootloader exceeds 16 KiB before kernel")
ASSERT(SIZEOF(.program_kernel_payload) > 0 && SIZEOF(.program_kernel_payload) <= 64K + 8,
       "Programming kernel must fit its SRAM region")
ASSERT(__stack_end <= __kernel_scratch_start, "Kernel scratch overlaps bootloader runtime")
ASSERT(__flash_image_size <= 0x10000, "Bootloader overlaps application slot")
