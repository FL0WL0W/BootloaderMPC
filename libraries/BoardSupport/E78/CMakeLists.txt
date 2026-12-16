add_library(BoardSupport_E78 STATIC BoardSupportE78.cpp)
target_include_directories(BoardSupport_E78 PRIVATE ../Common)
target_link_libraries(BoardSupport_E78 PUBLIC IBoardSupport PRIVATE mpc_build_options)
