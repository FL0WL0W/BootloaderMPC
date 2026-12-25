# Favor throughput for the SHA rounds while keeping the rest of the image small.
set_source_files_properties(SHA256.cpp PROPERTIES COMPILE_OPTIONS "-O3")

add_executable(ProgramKernel "${ProgramKernel_startup}"
    Main.cpp Diagnostics.cpp IsoTp.cpp SHA256.cpp LZ4.cpp Runtime.cpp "${kernel_support_source}")
target_link_libraries(ProgramKernel PRIVATE ProgramKernelOptions BootApi IBoardSupport
    "CANDriver_${can_driver}" "FlashDriver_${MPC_DEVICE}" mpc_build_options)

set_target_properties(ProgramKernel PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}"
    OUTPUT_NAME "${MPC_BOARD}-program-kernel" SUFFIX ".elf")

set(kernel_binary "${PROJECT_BINARY_DIR}/${MPC_BOARD}-program-kernel.bin")
set(kernel_payload "${PROJECT_BINARY_DIR}/${MPC_BOARD}-program-kernel.payload.bin")
set(kernel_packager "${PROJECT_SOURCE_DIR}/tools/package-kernel.py")
add_custom_command(OUTPUT "${kernel_binary}" "${kernel_payload}"
    COMMAND "${E200_LLVM_BIN_DIR}/llvm-objcopy" -O binary $<TARGET_FILE:ProgramKernel> "${kernel_binary}"
    COMMAND "${Python3_EXECUTABLE}" "${kernel_packager}" "${kernel_binary}" "${kernel_payload}"
    DEPENDS ProgramKernel "${kernel_packager}" VERBATIM)
add_custom_target(program_kernel_payload ALL DEPENDS "${kernel_payload}")
set(kernel_payload_path "${kernel_payload}" PARENT_SCOPE)
