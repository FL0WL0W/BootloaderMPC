mpc_board(BoardSupportE78.cpp KERNEL_BASE 0x40014000 KERNEL_RUNTIME_BASE 0x40008000 DEVICE MPC5566 CPU e200z6 INCLUDES ../MPC5xxx)

mpc_board_image(BoardSupport LINKER ../MPC5xxx/BoardSupport.ld)
mpc_board_image(Standalone STARTUP ../MPC5xxx/Standalone.S LINKER ../../../linker/standalone.ld)
mpc_board_image(ProgramKernel STARTUP ../MPC5xxx/ProgramKernel.S LINKER ../MPC5xxx/ProgramKernel.ld)
mpc_board_image(Bootloader STARTUP ../MPC5xxx/Bootloader.S LINKER ../MPC5xxx/Bootloader.ld
    ORIGIN 0x00004000 FLASH_END 0x00300000 WARM_RESET_MASK 0x7C020000
    LINK_OPTIONS "-L${PROJECT_SOURCE_DIR}/linker")
