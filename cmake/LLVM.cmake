include(ExternalProject)
find_package(Git REQUIRED)

set(E200_LLVM_REVISION "4a058e7d89f1a7be3b58a4ba5aba4e88197204f3" CACHE STRING
    "Commit of the FL0WL0W LLVM fork")
set(E200_LLVM_BUILD_JOBS 8 CACHE STRING "Parallel jobs for the LLVM host build")
set(llvm_source "${CMAKE_BINARY_DIR}/_deps/llvm-src")
set(llvm_binary "${CMAKE_BINARY_DIR}/_deps/llvm-build")
set(E200_LLVM_BIN_DIR "${llvm_binary}/bin")
# Re-run the download step when the sparse-checkout recipe changes.
file(SHA256 "${CMAKE_CURRENT_LIST_DIR}/fetch-llvm.cmake" fetch_recipe)

ExternalProject_Add(llvm_toolchain
    PREFIX "${CMAKE_BINARY_DIR}/_deps/llvm"
    SOURCE_DIR "${llvm_source}"
    SOURCE_SUBDIR llvm
    BINARY_DIR "${llvm_binary}"
    DOWNLOAD_COMMAND "${CMAKE_COMMAND}"
        "-DGIT=${GIT_EXECUTABLE}" "-DSOURCE_DIR=${llvm_source}"
        "-DREVISION=${E200_LLVM_REVISION}" "-DFETCH_RECIPE_HASH=${fetch_recipe}" -P "${CMAKE_CURRENT_LIST_DIR}/fetch-llvm.cmake"
    UPDATE_COMMAND ""
    CMAKE_GENERATOR "Unix Makefiles"
    LIST_SEPARATOR "|"
    CMAKE_ARGS
        -DCMAKE_TOOLCHAIN_FILE:FILEPATH=
        -DCMAKE_BUILD_TYPE=Release
        -DLLVM_ENABLE_PROJECTS=clang|lld
        -DLLVM_TARGETS_TO_BUILD=PowerPC
        -DLLVM_DEFAULT_TARGET_TRIPLE=powerpc-none-eabi
        -DLLVM_INCLUDE_TESTS=OFF
        -DLLVM_INCLUDE_BENCHMARKS=OFF
        -DLLVM_INCLUDE_EXAMPLES=OFF
        -DLLVM_ENABLE_ZLIB=OFF
        -DLLVM_ENABLE_ZSTD=OFF
        -DLLVM_ENABLE_LIBXML2=OFF
        -DCLANG_ENABLE_CIR=OFF
        -DCLANG_ENABLE_STATIC_ANALYZER=OFF
    BUILD_COMMAND "${CMAKE_COMMAND}" -E env --unset=MAKEFLAGS --unset=MFLAGS
        "${CMAKE_COMMAND}" --build "${llvm_binary}" --parallel "${E200_LLVM_BUILD_JOBS}"
        --target clang lld llvm-ar llvm-ranlib llvm-objcopy llvm-size
    BUILD_ALWAYS TRUE
    BUILD_BYPRODUCTS
        "${E200_LLVM_BIN_DIR}/clang" "${E200_LLVM_BIN_DIR}/clang++"
        "${E200_LLVM_BIN_DIR}/ld.lld" "${E200_LLVM_BIN_DIR}/llvm-ar"
        "${E200_LLVM_BIN_DIR}/llvm-ranlib" "${E200_LLVM_BIN_DIR}/llvm-objcopy"
    INSTALL_COMMAND ""
    USES_TERMINAL_BUILD TRUE)
