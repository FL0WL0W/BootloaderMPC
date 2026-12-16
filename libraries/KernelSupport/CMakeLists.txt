add_library(KernelSupport_${MPC_BOARD} STATIC KernelSupport.cpp)
target_include_directories(KernelSupport_${MPC_BOARD} PUBLIC . PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/${MPC_BOARD}")
target_link_libraries(KernelSupport_${MPC_BOARD} PUBLIC CANDriver_FlexCAN "FlashDriver_${MPC_DEVICE}"
    PRIVATE mpc_build_options)
