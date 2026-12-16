add_library(BoardSupport_E92 STATIC BoardSupportE92.cpp)
target_include_directories(BoardSupport_E92 PRIVATE ../Common)
target_link_libraries(BoardSupport_E92 PUBLIC IBoardSupport PRIVATE mpc_build_options)
