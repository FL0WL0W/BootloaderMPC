mpc_board(BoardSupportE38.cpp DEVICE MPC56x CPU rcpu INCLUDES ../MPC56x)

mpc_board_image(BoardSupport LINKER ../MPC56x/BoardSupport.ld)
mpc_board_image(ProgramKernel STARTUP ../MPC56x/ProgramKernel.S LINKER ../MPC56x/ProgramKernel.ld)
mpc_board_image(Bootloader STARTUP ../MPC56x/Bootloader.S LINKER ../MPC56x/Bootloader.ld
    ORIGIN 0 FLASH_END 0x00200000 WARM_RESET_MASK 0xffd8 PLACEMENT_ARGS --mpc56x
    LINK_OPTIONS "-L${PROJECT_SOURCE_DIR}/linker")
target_compile_definitions(BootloaderOptions INTERFACE MPC_SIUMCR=0x004008e0)
