    # A standalone download has no retained programming request or boot API.
    lis 5, __boot_contract@h
    ori 5, 5, __boot_contract@l
    lis 6, __board_support_base@h
    ori 6, 6, __board_support_base@l
    li 30, 0
    li 31, 0
1:  stmw 30, 0(5)
    addi 5, 5, 8
    cmplw 5, 6
    blt 1b
    # Borrow the bootloader's runtime RAM until the kernel installs its stack.
    lis 1, __kernel_scratch_start@h
    ori 1, 1, __kernel_scratch_start@l
    # Seed the temporary stack with full doubleword writes for SRAM ECC.
    addi 5, 1, -2048
2:  stmw 30, 0(5)
    addi 5, 5, 8
    cmplw 5, 1
    blt 2b
    addi 1, 1, -16
    b StandaloneMain
