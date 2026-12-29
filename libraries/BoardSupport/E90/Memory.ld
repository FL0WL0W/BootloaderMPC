/* Keep the complete VLE-prefixed image, executable board support and
   runtime in the lower 256 KiB covered by the bridge. */
__kernel_sram_base = 0x40008008;
__board_support_base = 0x40020080;
__board_support_limit = __board_support_base + 2K;
__kernel_scratch_start = 0x40022000;
__kernel_scratch_end = 0x40028000;
__kernel_ram_end = 0x40040000;
ASSERT(__kernel_sram_base >= 0x40000000 && __kernel_sram_base < __board_support_base - 128,
       "E90 image must start in lower SRAM before the boot contract")
ASSERT((__kernel_sram_base & 7) == 0, "E90 image requires doubleword alignment")
