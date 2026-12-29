add_library(CANDriver_MCAN STATIC MCANDriver.cpp)
target_include_directories(CANDriver_MCAN PUBLIC .)
target_link_libraries(CANDriver_MCAN PUBLIC ICANDriver PRIVATE mpc_build_options)
