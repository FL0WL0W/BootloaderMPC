/* Shared by the flash loader, board support image and programming kernel. */
__board_support_base = 0x40000080;
__board_support_limit = __board_support_base + 2K;
PROVIDE(__kernel_sram_base = 0x40010000);
__kernel_scratch_start = 0x40002000;
__kernel_scratch_end = DEFINED(__kernel_runtime_base) ? __kernel_runtime_base : __kernel_sram_base;
