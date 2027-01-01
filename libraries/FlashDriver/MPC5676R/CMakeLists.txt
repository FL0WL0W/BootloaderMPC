add_library(FlashDriver_MPC5676R STATIC ../Common/InterleavedFlash.cpp ../Common/C90Flash.cpp)
target_include_directories(FlashDriver_MPC5676R PRIVATE ../Common)
target_link_libraries(FlashDriver_MPC5676R PUBLIC IFlashDriver PRIVATE mpc_build_options)
