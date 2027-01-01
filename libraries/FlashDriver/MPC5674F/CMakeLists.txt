add_library(FlashDriver_MPC5674F STATIC ../Common/InterleavedFlash.cpp ../Common/C90Flash.cpp)
target_include_directories(FlashDriver_MPC5674F PRIVATE ../Common)
target_link_libraries(FlashDriver_MPC5674F PUBLIC IFlashDriver PRIVATE mpc_build_options)
