cmake_minimum_required(VERSION 3.25)
set(supported_boards E78 E82 E92 GPEC2A E39A E38 E67 E90)
set(MPC_BOARD "ALL" CACHE STRING "Target board or ALL")
set_property(CACHE MPC_BOARD PROPERTY STRINGS ALL ${supported_boards})

# The outer project builds the native LLVM tools before configuring firmware.
# Only the nested board projects enable the cross-compilers.
if(MPC_FIRMWARE_BUILD)
    project(BootloaderMPC LANGUAGES CXX ASM)
else()
    project(BootloaderMPC LANGUAGES NONE)
endif()
set(MPC_PROGRESS_THRESHOLD "5" CACHE STRING "Maximum distance from the first failed progress count")
set(MPC_FAILURE_LIMIT "3" CACHE STRING "Matching failures before entering programming mode")
set(MPC_BOARD_SUPPORT_SOURCE "" CACHE FILEPATH "Optional custom board support image source")

if(NOT MPC_FIRMWARE_BUILD)
    if(MPC_BOARD STREQUAL "ALL")
        set(selected_boards ${supported_boards})
    elseif(MPC_BOARD IN_LIST supported_boards)
        set(selected_boards ${MPC_BOARD})
    else()
        message(FATAL_ERROR "Unsupported MPC_BOARD '${MPC_BOARD}'. Choose ALL or ${supported_boards}.")
    endif()
    include(cmake/LLVM.cmake)
    if(CMAKE_VERSION VERSION_GREATER_EQUAL "3.28")
        set(jobserver_option JOB_SERVER_AWARE TRUE)
    endif()
    foreach(board IN LISTS selected_boards)
        set(board_build_dir "${CMAKE_BINARY_DIR}/boards/${board}")
        add_custom_target(${board} ALL
            COMMAND "${CMAKE_COMMAND}" -S "${CMAKE_SOURCE_DIR}" -B "${board_build_dir}"
                -G "${CMAKE_GENERATOR}"
                "-DCMAKE_TOOLCHAIN_FILE=${CMAKE_SOURCE_DIR}/cmake/clang-powerpc.cmake"
                "-DE200_LLVM_BIN_DIR=${E200_LLVM_BIN_DIR}"
                "-DE200_LLVM_SOURCE_DIR=${llvm_source}"
                "-DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}"
                "-DMPC_BOARD=${board}"
                -DMPC_FIRMWARE_BUILD=ON
                "-DMPC_PROGRESS_THRESHOLD=${MPC_PROGRESS_THRESHOLD}"
                "-DMPC_FAILURE_LIMIT=${MPC_FAILURE_LIMIT}"
                "-DMPC_BOARD_SUPPORT_SOURCE=${MPC_BOARD_SUPPORT_SOURCE}"
            COMMAND "${CMAKE_COMMAND}" --build "${board_build_dir}"
            ${jobserver_option} USES_TERMINAL VERBATIM)
        add_dependencies(${board} llvm_toolchain)
        set_property(DIRECTORY APPEND PROPERTY ADDITIONAL_CLEAN_FILES "${board_build_dir}")
    endforeach()
    return()
endif()

if(NOT MPC_BOARD IN_LIST supported_boards)
    message(FATAL_ERROR "Unsupported MPC_BOARD '${MPC_BOARD}'. Choose ${supported_boards}.")
endif()

add_library(BootApi INTERFACE)
target_include_directories(BootApi INTERFACE "${PROJECT_SOURCE_DIR}/include")

add_library(mpc_build_options INTERFACE)
add_subdirectory(libraries/IBoardSupport)
include(cmake/BoardSupport.cmake)
add_subdirectory("libraries/BoardSupport/${MPC_BOARD}")

target_compile_features(mpc_build_options INTERFACE cxx_std_20)
target_compile_definitions(mpc_build_options INTERFACE "${MPC_DEVICE}" "MPC_BOARD_${MPC_BOARD}")
target_compile_options(mpc_build_options INTERFACE -mcpu=${cpu} -mbig-endian
    $<$<COMPILE_LANGUAGE:CXX>:-Oz;-flto=full;-Wall;-Wextra;-ffreestanding;-fPIE;-fno-exceptions;-fno-rtti;-fno-unwind-tables;-fno-asynchronous-unwind-tables;-ffunction-sections;-fdata-sections>)
target_link_options(mpc_build_options INTERFACE -mcpu=${cpu} --ld-path=${E200_LLVM_BIN_DIR}/ld.lld
    -flto=full -nostdlib -static -Wl,--gc-sections)

add_subdirectory(libraries/IFlashDriver)
add_subdirectory(libraries/ICANDriver)
if(MPC_DEVICE STREQUAL "MPC5777C")
    set(kernel_support_source MPC5777C.cpp)
    set(can_driver MCAN)
elseif(MPC_DEVICE STREQUAL "MPC56x")
    set(kernel_support_source MPC56x.cpp)
    set(can_driver TouCAN)
elseif(MPC_DEVICE STREQUAL "MPC5566" OR MPC_DEVICE STREQUAL "MPC5674F" OR MPC_DEVICE STREQUAL "MPC5676R")
    target_include_directories(BoardSupport_${MPC_BOARD} PRIVATE libraries/FlashDriver/Common)
    set(kernel_support_source MPC5xxx.cpp)
    set(can_driver FlexCAN)
else()
    message(FATAL_ERROR "Unsupported MCU: ${MPC_DEVICE}")
endif()
add_subdirectory("libraries/CANDriver/${can_driver}")

set(flash_driver_dir "${PROJECT_SOURCE_DIR}/libraries/FlashDriver/${MPC_DEVICE}")
if(EXISTS "${flash_driver_dir}/CMakeLists.txt")
    add_subdirectory("libraries/FlashDriver/${MPC_DEVICE}")
endif()

add_subdirectory(libraries/BoardSupport/Image)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_subdirectory(apps/ProgramKernel)
add_subdirectory(apps/Bootloader)

# Refresh the release copies even when the firmware is already up to date.
set(release_dir "${PROJECT_SOURCE_DIR}/Release")
set(image_prefix "${PROJECT_BINARY_DIR}/${MPC_BOARD}")
add_custom_target(release_images ALL
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${release_dir}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${image_prefix}-bootloader.bin" "${release_dir}/Bootloader-${MPC_BOARD}.bin"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${image_prefix}-Bootloader-Full.bin" "${release_dir}/Bootloader-${MPC_BOARD}-Full.bin"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${image_prefix}-standalone-kernel.bin" "${release_dir}/Kernel-${MPC_BOARD}.bin"
    COMMENT "Collecting ${MPC_BOARD} images in Release"
    VERBATIM)
add_dependencies(release_images bootloader program_kernel_payload)
