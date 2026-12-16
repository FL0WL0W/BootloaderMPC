add_library(FlashDriver_MPC5566 STATIC FlashDriver.cpp ../Common/C90Flash.cpp)
target_include_directories(FlashDriver_MPC5566 PRIVATE ../Common)
target_link_libraries(FlashDriver_MPC5566 PUBLIC IFlashDriver PRIVATE mpc_build_options)
