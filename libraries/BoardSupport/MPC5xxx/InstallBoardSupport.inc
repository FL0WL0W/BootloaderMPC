    # Install board support at its linked SRAM address with full ECC writes.
    addi 5, 25, __board_support_load_offset@l
    addi 6, 25, __board_support_load_end_offset@l
    lis 7, __board_support_base@h
    ori 7, 7, __board_support_base@l
4:  lwz 30, 0(5)
    lwz 31, 4(5)
    stmw 30, 0(7)
    addi 5, 5, 8
    addi 7, 7, 8
    cmplw 5, 6
    blt 4b
    sync
    lis 5, __board_support_base@h
    ori 5, 5, __board_support_base@l
5:  icbi 0, 5
    addi 5, 5, 8
    cmplw 5, 7
    blt 5b
    sync
    isync
    li 31, 0

