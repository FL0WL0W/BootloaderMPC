mpc_board(BoardSupportE38.cpp DEVICE MPC56x CPU rcpu INCLUDES ../MPC56x)

# Port C outputs driven high during flash commands.
target_compile_definitions(mpc_build_options INTERFACE MPC_FLASH_WRITE_MASK=0x08u)

mpc_board_image(BoardSupport LINKER ../MPC56x/BoardSupport.ld)
mpc_board_image(Standalone STARTUP ../MPC56x/Standalone.S LINKER ../../../linker/standalone.ld)
mpc_board_image(ProgramKernel STARTUP ../MPC56x/ProgramKernel.S LINKER ../MPC56x/ProgramKernel.ld)
mpc_board_image(Bootloader STARTUP ../MPC56x/Bootloader.S LINKER ../MPC56x/Bootloader.ld
    ORIGIN 0 FLASH_END 0x00200000 WARM_RESET_MASK 0xffd8 PLACEMENT_ARGS --mpc56x
    LINK_OPTIONS "-L${PROJECT_SOURCE_DIR}/linker")
foreach(options IN ITEMS BootloaderOptions StandaloneOptions)
    target_compile_definitions(${options} INTERFACE MPC_SIUMCR=0x004008e0)
endforeach()
