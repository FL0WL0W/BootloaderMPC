    .section .boot,"ax"
BootHeader:
    .long 0x005a0000  # MPC5xxx boot ID with SWT and WTE clear
    .long _start

    .globl _start
_start:
    wrteei 0
    bl 1f
1:  mflr 25
    addi 25, 25, BootHeader-1b

    mfspr 27, 63
    mfspr 28, 401
    mfspr 29, 402
    addi 3, 25, MachineCheck-BootHeader
    rlwinm 4, 3, 0, 0, 15
    mtspr 63, 4
    clrlwi 3, 3, 16
    mtspr 401, 3
    addi 3, 25, DataStorage-BootHeader
    clrlwi 3, 3, 16
    mtspr 402, 3
    mfmsr 26
    ori 3, 26, 0x1000
    mtmsr 3
    isync

    li 30, 0
    li 31, 0
    lis 5, __data_start@h
    ori 5, 5, __data_start@l
    lis 6, __stack_end@h
    ori 6, 6, __stack_end@l
    bl ClearRange

    # Initialize the flash bootloader runtime.
    lis 5, __data_start@h
    ori 5, 5, __data_start@l
    lis 6, __data_end@h
    ori 6, 6, __data_end@l
    addi 7, 25, __data_load_offset@l
2:  cmplw 5, 6
    bge 3f
    lwz 3, 0(7)
    stw 3, 0(5)
    addi 7, 7, 4
    addi 5, 5, 4
    b 2b
3:  sync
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

    lis 1, __stack_end@h
    ori 1, 1, __stack_end@l
    stwu 31, -16(1)
    mr 3, 25
    lis 4, __flash_image_size@h
    ori 4, 4, __flash_image_size@l
    lis 5, __kernel_header_offset@h
    ori 5, 5, __kernel_header_offset@l
    add 5, 5, 25
    lis 6, __kernel_load_end_offset@h
    ori 6, 6, __kernel_load_end_offset@l
    add 6, 6, 25
    addi 7, 25, __publish_progress_offset@l
    addi 8, 25, __request_programming_offset@l
    bl BootMain

    # Restore BAM's exception state before jumping to application startup.
    mtspr 63, 27
    mtspr 401, 28
    mtspr 402, 29
    mtmsr 26
    mtctr 3
    isync
    bctr

    .globl ClearContract
ClearContract:
    lis 5, __boot_contract@h
    ori 5, 5, __boot_contract@l
    lis 6, __boot_contract_end@h
    ori 6, 6, __boot_contract_end@l
    # stmw needs the final two GPRs to emit exactly two words.
    mr 9, 30
    mr 10, 31
    li 30, 0
    li 31, 0
    mflr 11
    bl ClearRange
    mtlr 11
    mr 30, 9
    mr 31, 10
    blr

ClearRange:
1:  cmplw 5, 6
    bge 2f
    stmw 30, 0(5)
    addi 5, 5, 8
    b 1b
2:  sync
    blr

    # bool ReadWord(address, destination). The exception handlers recover only
    # from the single guarded load (unprogrammed flash or bad SRAM ECC).
    .globl ReadWord
ReadWord:
ProbeLoad:
    lwz 5, 0(3)
    stw 5, 0(4)
    li 3, 1
    blr
ProbeFailed:
    li 3, 0
    blr

    .balign 16
MachineCheck:
    mfspr 5, 570
    mfspr 6, 63
    mfspr 7, 401
    add 6, 6, 7
    addi 6, 6, ProbeLoad-MachineCheck
    cmpw 5, 6
    bne UnexpectedFault
    mfspr 5, 572
    mtspr 572, 5
    addi 5, 5, ProbeFailed-ProbeLoad
    mtspr 570, 5
    rfmci

    .balign 16
DataStorage:
    mfspr 5, 26
    mfspr 6, 63
    mfspr 7, 402
    add 6, 6, 7
    addi 6, 6, ProbeLoad-DataStorage
    cmpw 5, 6
    bne UnexpectedFault
    addi 5, 5, ProbeFailed-ProbeLoad
    mtspr 26, 5
    rfi

UnexpectedFault:
    b UnexpectedFault

    .section .text.LaunchProgrammingKernel,"ax"
    .globl LaunchProgrammingKernel
LaunchProgrammingKernel:
    addi 5, 5, 8  # Skip the kernel payload header.
    lis 7, __kernel_sram_base@h
    ori 7, 7, __kernel_sram_base@l
1:  lwz 30, 0(5)
    lwz 31, 4(5)
    stmw 30, 0(7)
    dcbst 0, 7
    addi 5, 5, 8
    addi 7, 7, 8
    cmplw 5, 6
    blt 1b
    sync
    lis 5, __kernel_sram_base@h
    ori 5, 5, __kernel_sram_base@l
    mr 6, 5
2:  icbi 0, 6
    addi 6, 6, 8
    cmplw 6, 7
    blt 2b
    sync
    mtctr 5
    isync
    bctr
