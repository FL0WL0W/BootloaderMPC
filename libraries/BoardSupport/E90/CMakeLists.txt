mpc_board(BoardSupportE90.cpp DEVICE MPC5777C CPU e200z7 INCLUDES ../MPC5xxx)
mpc_board_image(BoardSupport LINKER ../MPC5xxx/BoardSupport.ld MEMORY_DIR .)
mpc_board_image(Standalone STARTUP Standalone.S LINKER ../../../linker/standalone.ld)
mpc_board_image(ProgramKernel STARTUP ../MPC5xxx/ProgramKernel.S LINKER ProgramKernel.ld)

# MPC5777C RM table 51-6. The full image covers the contiguous main array.
mpc_board_image(Bootloader STARTUP ../MPC5xxx/Bootloader.S LINKER ../MPC5xxx/Bootloader.ld
    MEMORY_DIR . ORIGIN 0x00800000 FLASH_END 0x01000000 WARM_RESET_MASK 0x405A0000
    LINK_OPTIONS "-L${PROJECT_SOURCE_DIR}/linker" PLACEMENT_ARGS --mpc5777c)
