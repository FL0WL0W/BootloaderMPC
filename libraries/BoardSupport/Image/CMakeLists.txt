set(board_support_linker "${CMAKE_CURRENT_SOURCE_DIR}/board-support.ld")
set(board_support_layout "${PROJECT_SOURCE_DIR}/linker/board-support-layout.ld")
add_executable(board_support_image BoardSupportImage.cpp)
target_link_libraries(board_support_image PRIVATE "${board_support_target}" mpc_build_options)
target_link_options(board_support_image PRIVATE
    "-Wl,-T,${board_support_linker}" "-L${PROJECT_SOURCE_DIR}/linker")
set_target_properties(board_support_image PROPERTIES
    OUTPUT_NAME "${MPC_BOARD}-board-support" SUFFIX ".elf"
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}"
    LINK_DEPENDS "${board_support_linker};${board_support_layout}")

set(payload "${PROJECT_BINARY_DIR}/${MPC_BOARD}-board-support.bin")
add_custom_command(OUTPUT "${payload}"
    COMMAND "${E200_LLVM_BIN_DIR}/llvm-objcopy" -O binary $<TARGET_FILE:board_support_image> "${payload}"
    DEPENDS board_support_image
    VERBATIM)
add_custom_target(board_support_payload DEPENDS "${payload}")
set(board_support_payload_path "${payload}" PARENT_SCOPE)
