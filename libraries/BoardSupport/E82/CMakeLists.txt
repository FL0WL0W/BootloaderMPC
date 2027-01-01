mpc_board(BoardSupportE82.cpp KERNEL_BASE 0x40020000 DEVICE MPC5676R CPU e200z7 INCLUDES ../MPC5xxx)

mpc_board_image(BoardSupport LINKER ../MPC5xxx/BoardSupport.ld)
mpc_board_image(Standalone STARTUP ../MPC5xxx/Standalone.S LINKER ../../../linker/standalone.ld)
mpc_board_image(ProgramKernel STARTUP ../MPC5xxx/ProgramKernel.S LINKER ../MPC5xxx/ProgramKernel.ld
    LINK_OPTIONS "-Wl,--defsym=__kernel_ram_end=0x40040000")
mpc_board_image(Bootloader STARTUP ../MPC5xxx/Bootloader.S LINKER ../MPC5xxx/Bootloader.ld
    ORIGIN 0x00020000 FLASH_END 0x00600000 WARM_RESET_MASK 0x7BC20000
    LINK_OPTIONS "-L${PROJECT_SOURCE_DIR}/linker")
