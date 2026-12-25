    lis 5, __board_support_base@h
    ori 5, 5, __board_support_base@l
    lis 6, __board_support_load_end@h
    ori 6, 6, __board_support_load_end@l
    lis 7, __board_support_load@h
    ori 7, 7, __board_support_load@l
    subf 6, 7, 6
    add 6, 5, 6
    bl CopyRange

    .pushsection .text.CopyRange,"ax"
CopyRange:
1:  cmplw 5, 6
    bge 2f
    lwz 0, 0(7)
    stw 0, 0(5)
    addi 5, 5, 4
    addi 7, 7, 4
    b 1b
2:  sync
    isync
    blr
    .popsection
