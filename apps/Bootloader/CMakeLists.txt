configure_file(BoardSupportPayload.S.in BoardSupportPayload.S @ONLY)
set(board_payload_source "${CMAKE_CURRENT_BINARY_DIR}/BoardSupportPayload.S")
set_source_files_properties("${board_payload_source}" PROPERTIES OBJECT_DEPENDS "${board_support_payload_path};${kernel_payload_path}")
add_library(bootloader_objects OBJECT Bootloader.cpp Startup.S "${board_payload_source}")
add_dependencies(bootloader_objects board_support_payload program_kernel_payload)
target_link_libraries(bootloader_objects PRIVATE IBoardSupport mpc_build_options)
target_compile_definitions(bootloader_objects PRIVATE
    MPC_FLASH_END=${flash_end} MPC_WARM_RESET_MASK=${warm_reset_mask}
    MPC_PROGRESS_THRESHOLD=${MPC_PROGRESS_THRESHOLD} MPC_FAILURE_LIMIT=${MPC_FAILURE_LIMIT})
add_executable(bootloader $<TARGET_OBJECTS:bootloader_objects>)
target_link_libraries(bootloader PRIVATE mpc_build_options)

set(placement_object "${PROJECT_BINARY_DIR}/${MPC_BOARD}-bootloader.o")
add_custom_command(OUTPUT "${placement_object}"
    COMMAND "${E200_LLVM_BIN_DIR}/ld.lld" -m elf32ppc -r
        -o "${placement_object}" $<TARGET_OBJECTS:bootloader_objects>
    DEPENDS bootloader_objects $<TARGET_OBJECTS:bootloader_objects>
    COMMAND_EXPAND_LISTS VERBATIM)
add_custom_target(bootloader_placement ALL DEPENDS "${placement_object}")
add_dependencies(bootloader bootloader_placement)

set(bootloader_linker "${PROJECT_SOURCE_DIR}/linker/bootloader.ld")
set(placement_tool "${PROJECT_SOURCE_DIR}/tools/place-image.py")
target_link_options(bootloader PRIVATE "-Wl,--defsym=__flash_origin=${bootloader_address}"
    "-Wl,-T,${bootloader_linker}" "-L${PROJECT_SOURCE_DIR}/linker")
set_target_properties(bootloader PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}"
    OUTPUT_NAME "${MPC_BOARD}-bootloader" SUFFIX ".elf"
    LINK_DEPENDS "${placement_tool};${bootloader_linker};${PROJECT_SOURCE_DIR}/linker/boot-contract.ld;${PROJECT_SOURCE_DIR}/linker/board-support-layout.ld;${PROJECT_SOURCE_DIR}/linker/program-kernel-layout.ld")
add_custom_command(TARGET bootloader POST_BUILD
    COMMAND "${E200_LLVM_BIN_DIR}/llvm-objcopy" -O binary --gap-fill=0xff $<TARGET_FILE:bootloader>
        "$<TARGET_FILE_DIR:bootloader>/${MPC_BOARD}-bootloader.bin"
    COMMAND "${Python3_EXECUTABLE}" "${placement_tool}"
        "${PROJECT_BINARY_DIR}/${MPC_BOARD}-bootloader.bin" "${bootloader_address}"
        "${PROJECT_BINARY_DIR}/${MPC_BOARD}-Bootloader-Full.bin" --full-size "${flash_end}"
    BYPRODUCTS "${PROJECT_BINARY_DIR}/${MPC_BOARD}-bootloader.bin"
        "${PROJECT_BINARY_DIR}/${MPC_BOARD}-Bootloader-Full.bin"
    VERBATIM)
