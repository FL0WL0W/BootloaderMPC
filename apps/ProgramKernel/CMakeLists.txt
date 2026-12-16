add_executable(ProgramKernel Startup.S Main.cpp Diagnostics.cpp IsoTp.cpp SHA256.cpp LZ4.cpp Runtime.cpp)
target_link_libraries(ProgramKernel PRIVATE BootApi IBoardSupport "KernelSupport_${MPC_BOARD}" mpc_build_options)

set(kernel_linker "${CMAKE_CURRENT_SOURCE_DIR}/kernel.ld")
target_link_options(ProgramKernel PRIVATE "-Wl,-T,${kernel_linker}" "-L${PROJECT_SOURCE_DIR}/linker")
set_target_properties(ProgramKernel PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}"
    OUTPUT_NAME "${MPC_BOARD}-program-kernel" SUFFIX ".elf"
    LINK_DEPENDS "${kernel_linker};${PROJECT_SOURCE_DIR}/linker/board-support-layout.ld;${PROJECT_SOURCE_DIR}/linker/program-kernel-layout.ld")

set(kernel_binary "${PROJECT_BINARY_DIR}/${MPC_BOARD}-program-kernel.bin")
set(kernel_payload "${PROJECT_BINARY_DIR}/${MPC_BOARD}-program-kernel.payload.bin")
set(kernel_packager "${PROJECT_SOURCE_DIR}/tools/package-kernel.py")
add_custom_command(OUTPUT "${kernel_binary}" "${kernel_payload}"
    COMMAND "${E200_LLVM_BIN_DIR}/llvm-objcopy" -O binary $<TARGET_FILE:ProgramKernel> "${kernel_binary}"
    COMMAND "${Python3_EXECUTABLE}" "${kernel_packager}" "${kernel_binary}" "${kernel_payload}"
    DEPENDS ProgramKernel "${kernel_packager}" VERBATIM)
add_custom_target(program_kernel_payload ALL DEPENDS "${kernel_payload}")
set(kernel_payload_path "${kernel_payload}" PARENT_SCOPE)
