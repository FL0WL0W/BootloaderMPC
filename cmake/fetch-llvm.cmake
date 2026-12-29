# Download the pinned fork into this build's dependency directory. Only the
# source trees needed by the PowerPC host tools and kernel are materialized.
if(NOT EXISTS "${SOURCE_DIR}/.git")
    execute_process(
        COMMAND "${GIT}" clone --depth 1 --filter=blob:none --sparse --no-checkout
            --single-branch --branch main
            https://github.com/FL0WL0W/llvm-project.git "${SOURCE_DIR}"
        COMMAND_ERROR_IS_FATAL ANY)
endif()

execute_process(COMMAND "${GIT}" -C "${SOURCE_DIR}" cat-file -e "${REVISION}^{commit}"
    RESULT_VARIABLE have_revision ERROR_QUIET)
if(NOT have_revision EQUAL 0)
    execute_process(
        COMMAND "${GIT}" -C "${SOURCE_DIR}" fetch --depth 1 --filter=blob:none origin "${REVISION}"
        COMMAND_ERROR_IS_FATAL ANY)
endif()
execute_process(
    COMMAND "${GIT}" -C "${SOURCE_DIR}" sparse-checkout set cmake llvm clang lld third-party libc libunwind
        compiler-rt/lib/builtins/ppc
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(
    COMMAND "${GIT}" -C "${SOURCE_DIR}" checkout --detach "${REVISION}"
    COMMAND_ERROR_IS_FATAL ANY)
