    .section .boot,"ax"
    # Support the compact reset slot as well as the ordinary reset vector.
    .org 8
    ba ResetEntry
    .org 0x100
    .globl _start
_start:
    ba ResetEntry
    .org 0x200
    b ProbeException
    .org 0x300
    b ProbeException
    .org 0x500
    b UnexpectedFault
    .org 0x600
    b UnexpectedFault
    .org 0x700
    b UnexpectedFault
    .org 0x800
    b UnexpectedFault
    .org 0x900
    b UnexpectedFault
    .org 0xc00
    b UnexpectedFault
    .org 0xd00
    b UnexpectedFault
    .org 0xe00
    b UnexpectedFault
    .org 0x1000
    b UnexpectedFault
    .org 0x1300
    b ProbeException
    .org 0x1400
    b ProbeException
    .org 0x1c00
    b UnexpectedFault
    .org 0x1d00
    b UnexpectedFault
    .org 0x1e00
    b UnexpectedFault
    .org 0x1f00
    b UnexpectedFault

    .section .text.ResetEntry,"ax"
ResetEntry:
    li 0, 0
    mtspr 81, 0
    # Use low, unrelocated exception vectors while booting.
    mtspr 560, 0
    li 3, 0x1002
    mtmsr 3
    isync
    li 3, 7
    mtspr 158, 3
    isync
    # Internal watchdog service and board memory map. BR0 is the boot chip select.
    lis 5, 0x30
    li 3, 0x556c
    sth 3, -0x3ff2(5)
    li 3, -21959
    sth 3, -0x3ff2(5)
    # Enable the software watchdog with the stock 40 ms timeout at 40 MHz.
    lis 3, 0x030d
    ori 3, 3, 0xff8f
    stw 3, -0x3ffc(5)
    lis 3, 0xffe0
    ori 3, 3, 0x20
    stw 3, -0x3efc(5)
    li 3, 0x109
    stw 3, -0x3f00(5)
    lis 3, 0xfffc
    ori 3, 3, 0x20
    stw 3, -0x3ef4(5)
    lis 3, 0x20
    ori 3, 3, 9
    stw 3, -0x3ef8(5)
    lis 3, 0xfffe
    stw 3, -0x3eec(5)
    lis 3, 0x24
    ori 3, 3, 0x823
    stw 3, -0x3ef0(5)
    # Board-specific SIU pin configuration, with burst accesses disabled.
    lis 3, (MPC_SIUMCR >> 16)
    ori 3, 3, (MPC_SIUMCR & 0xffff)
    stw 3, -0x4000(5)
    sync
    isync

    lis 5, __data_start@h
    ori 5, 5, __data_start@l
    lis 6, __stack_end@h
    ori 6, 6, __stack_end@l
    bl ClearRange
    lis 5, __data_start@h
    ori 5, 5, __data_start@l
    lis 6, __data_end@h
    ori 6, 6, __data_end@l
    lis 7, __data_load@h
    ori 7, 7, __data_load@l
    bl CopyRange
    lis 5, __board_support_base@h
    ori 5, 5, __board_support_base@l
    lis 6, __board_support_load_end@h
    ori 6, 6, __board_support_load_end@l
    lis 7, __board_support_load@h
    ori 7, 7, __board_support_load@l
    subf 6, 7, 6
    add 6, 5, 6
    bl CopyRange
    lis 1, __stack_end@h
    ori 1, 1, __stack_end@l
    li 0, 0
    stwu 0, -16(1)
    li 2, 0
    li 13, 0
    li 3, 0
    lis 4, __flash_image_size@h
    ori 4, 4, __flash_image_size@l
    lis 5, __kernel_header@h
    ori 5, 5, __kernel_header@l
    lis 6, __kernel_load_end@h
    ori 6, 6, __kernel_load_end@l
    lis 7, BootPublishProgress@h
    ori 7, 7, BootPublishProgress@l
    lis 8, BootRequestProgrammingMode@h
    ori 8, 8, BootRequestProgrammingMode@l
    bl BootMain
    mtctr 3
    isync
    bctr

    .globl ClearContract
ClearContract:
    lis 5, __boot_contract@h
    ori 5, 5, __boot_contract@l
    lis 6, __boot_contract_end@h
    ori 6, 6, __boot_contract_end@l
ClearRange:
    li 0, 0
1:  cmplw 5, 6
    bge 2f
    stw 0, 0(5)
    addi 5, 5, 4
    b 1b
2:  sync
    blr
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
ProbeException:
    mfsrr0 5
    lis 6, ProbeLoad@h
    ori 6, 6, ProbeLoad@l
    cmpw 5, 6
    bne UnexpectedFault
    lis 5, ProbeFailed@h
    ori 5, 5, ProbeFailed@l
    mtsrr0 5
    rfi
UnexpectedFault:
    b UnexpectedFault

    .globl LaunchProgrammingKernel
LaunchProgrammingKernel:
    addi 7, 5, 8
    subf 6, 7, 6
    lis 5, __kernel_sram_base@h
    ori 5, 5, __kernel_sram_base@l
    add 6, 5, 6
    bl CopyRange
    lis 5, __kernel_sram_base@h
    ori 5, 5, __kernel_sram_base@l
    mtctr 5
    isync
    bctr
