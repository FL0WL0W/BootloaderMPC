# Favor throughput for the SHA rounds while keeping the rest of the image small.
set_source_files_properties(SHA256.cpp PROPERTIES COMPILE_OPTIONS "-O3")

configure_file(StandalonePayload.S.in StandalonePayload.S @ONLY)
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/StandalonePayload.S" PROPERTIES
    OBJECT_DEPENDS "${board_support_payload_path}")
add_executable(Standalone "${Standalone_startup}" Standalone.cpp StandalonePayload.S)
add_dependencies(Standalone board_support_payload)
target_include_directories(Standalone PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(Standalone PRIVATE StandaloneOptions IBoardSupport BootApi mpc_build_options)
set_target_properties(Standalone PROPERTIES OUTPUT_NAME "${MPC_BOARD}-standalone-stub" SUFFIX ".elf")

set(stub "${CMAKE_CURRENT_BINARY_DIR}/${MPC_BOARD}-standalone-stub.bin")
set(layout "${PROJECT_BINARY_DIR}/KernelLayout.ld")
set(layout_script "${PROJECT_SOURCE_DIR}/cmake/KernelLayout.cmake")
add_custom_command(OUTPUT "${stub}" "${layout}"
    COMMAND "${E200_LLVM_BIN_DIR}/llvm-objcopy" -O binary $<TARGET_FILE:Standalone> "${stub}"
    COMMAND "${CMAKE_COMMAND}" "-Dstub=${stub}" "-Dlayout=${layout}" -P "${layout_script}"
    DEPENDS Standalone "${layout_script}" VERBATIM)
add_custom_target(kernel_layout DEPENDS "${layout}" "${stub}")

add_executable(ProgramKernel "${ProgramKernel_startup}"
    Main.cpp KernelMemory.cpp Diagnostics.cpp IsoTp.cpp SHA256.cpp LZ4.cpp Runtime.cpp "${kernel_support_source}")
target_link_libraries(ProgramKernel PRIVATE ProgramKernelOptions BootApi IBoardSupport
    "CANDriver_${can_driver}" "FlashDriver_${MPC_DEVICE}" mpc_build_options)

# Keep Runtime.cpp's byte copy for older toolchains without the assembly file.
set(ppc_memcpy "${E200_LLVM_SOURCE_DIR}/compiler-rt/lib/builtins/ppc/memcpy.S")
if(cpu MATCHES "^(rcpu|e200z[3467])$" AND EXISTS "${ppc_memcpy}")
    target_sources(ProgramKernel PRIVATE "${ppc_memcpy}")
    set_source_files_properties(Runtime.cpp PROPERTIES COMPILE_DEFINITIONS MPC_HAVE_PPC_MEMCPY)
endif()

add_dependencies(ProgramKernel kernel_layout)
set_target_properties(ProgramKernel PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}"
    OUTPUT_NAME "${MPC_BOARD}-program-kernel" SUFFIX ".elf")

set(kernel_binary "${PROJECT_BINARY_DIR}/${MPC_BOARD}-program-kernel.bin")
set(standalone_binary "${PROJECT_BINARY_DIR}/${MPC_BOARD}-standalone-kernel.bin")
set(kernel_payload "${PROJECT_BINARY_DIR}/${MPC_BOARD}-program-kernel.payload.bin")
set(kernel_packager "${PROJECT_SOURCE_DIR}/tools/package-kernel.py")
add_custom_command(OUTPUT "${standalone_binary}" "${kernel_binary}" "${kernel_payload}"
    COMMAND "${E200_LLVM_BIN_DIR}/llvm-objcopy" -O binary $<TARGET_FILE:ProgramKernel> "${kernel_binary}"
    COMMAND "${Python3_EXECUTABLE}" "${kernel_packager}" "${kernel_binary}" "${kernel_payload}"
    COMMAND "${CMAKE_COMMAND}" -E cat "${stub}" "${kernel_binary}" > "${standalone_binary}"
    DEPENDS ProgramKernel "${stub}" "${kernel_packager}" VERBATIM)
add_custom_target(program_kernel_payload ALL DEPENDS "${kernel_payload}" "${standalone_binary}")
set(kernel_payload_path "${kernel_payload}" PARENT_SCOPE)
