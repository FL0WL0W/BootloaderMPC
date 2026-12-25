/* Shared by the flash loader, board support image and programming kernel. */
__board_support_base = 0x003f8080;
__board_support_limit = __board_support_base + 2K;
__kernel_sram_base = 0x00240000;
__kernel_scratch_start = 0x003fa000;
__kernel_scratch_end = 0x003fe000;
