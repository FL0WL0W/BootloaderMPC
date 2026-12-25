add_executable(board_support_image)
target_link_libraries(board_support_image PRIVATE BoardSupportOptions
    "BoardSupport_${MPC_BOARD}" mpc_build_options)
set_target_properties(board_support_image PROPERTIES
    OUTPUT_NAME "${MPC_BOARD}-board-support" SUFFIX ".elf"
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")

set(payload "${PROJECT_BINARY_DIR}/${MPC_BOARD}-board-support.bin")
add_custom_command(OUTPUT "${payload}"
    COMMAND "${E200_LLVM_BIN_DIR}/llvm-objcopy" -O binary $<TARGET_FILE:board_support_image> "${payload}"
    DEPENDS board_support_image
    VERBATIM)
add_custom_target(board_support_payload DEPENDS "${payload}")
set(board_support_payload_path "${payload}" PARENT_SCOPE)
