# The custom source replaces only the driver. Startup and image layout still
# come from the selected board.
macro(mpc_board driver)
    cmake_parse_arguments(board "" "DEVICE;CPU" "INCLUDES" ${ARGN})
    if(board_UNPARSED_ARGUMENTS OR NOT board_DEVICE OR NOT board_CPU)
        message(FATAL_ERROR "Invalid board configuration for ${MPC_BOARD}")
    endif()
    set(MPC_DEVICE "${board_DEVICE}" PARENT_SCOPE)
    set(cpu "${board_CPU}" PARENT_SCOPE)

    if(MPC_BOARD_SUPPORT_SOURCE)
        add_library(BoardSupport_${MPC_BOARD} OBJECT "${MPC_BOARD_SUPPORT_SOURCE}")
    else()
        add_library(BoardSupport_${MPC_BOARD} OBJECT "${driver}")
    endif()
    if(board_INCLUDES)
        target_include_directories(BoardSupport_${MPC_BOARD} PRIVATE ${board_INCLUDES})
    endif()
    target_link_libraries(BoardSupport_${MPC_BOARD} PUBLIC IBoardSupport PRIVATE mpc_build_options)
endmacro()

# Each image gets its own link settings. Startup belongs to the object target
# so the relocatable bootloader used for placement includes the reset vector.
macro(mpc_board_image image)
    cmake_parse_arguments(arg "" "STARTUP;LINKER;ORIGIN;FLASH_END;WARM_RESET_MASK"
        "LINK_OPTIONS;DEPENDS;PLACEMENT_ARGS" ${ARGN})
    if(arg_UNPARSED_ARGUMENTS OR arg_KEYWORDS_MISSING_VALUES OR NOT arg_LINKER)
        message(FATAL_ERROR "Invalid ${image} configuration for ${MPC_BOARD}")
    endif()
    set(options "${image}Options")
    add_library(${options} INTERFACE)
    cmake_path(ABSOLUTE_PATH arg_LINKER NORMALIZE OUTPUT_VARIABLE script)
    # Each image includes Memory.ld from the directory containing its script.
    cmake_path(GET script PARENT_PATH script_dir)
    if("${image}" STREQUAL "Bootloader")
        if(NOT DEFINED arg_ORIGIN OR NOT DEFINED arg_FLASH_END OR NOT DEFINED arg_WARM_RESET_MASK)
            message(FATAL_ERROR "Missing bootloader placement settings for ${MPC_BOARD}")
        endif()
        # Link and package at the same physical flash address.
        set(bootloader_address "${arg_ORIGIN}" PARENT_SCOPE)
        set(flash_end "${arg_FLASH_END}" PARENT_SCOPE)
        set(warm_reset_mask "${arg_WARM_RESET_MASK}" PARENT_SCOPE)
        set(placement_args "${arg_PLACEMENT_ARGS}" PARENT_SCOPE)
        target_link_options(${options} INTERFACE "-Wl,--defsym=__flash_origin=${arg_ORIGIN}")
        list(APPEND arg_DEPENDS "${PROJECT_SOURCE_DIR}/linker/boot-contract.ld")
    endif()
    target_link_options(${options} INTERFACE "-Wl,-T,${script}" "-L${script_dir}"
        ${arg_LINK_OPTIONS})
    set_property(TARGET ${options} PROPERTY INTERFACE_LINK_DEPENDS
        "${script}" "${script_dir}/Memory.ld" ${arg_DEPENDS})
    if(arg_STARTUP)
        cmake_path(ABSOLUTE_PATH arg_STARTUP NORMALIZE OUTPUT_VARIABLE startup)
        set(${image}_startup "${startup}" PARENT_SCOPE)
    endif()
endmacro()
