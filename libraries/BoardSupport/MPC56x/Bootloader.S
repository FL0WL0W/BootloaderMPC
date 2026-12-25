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
#include "InitializeHardware.inc"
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
#include "InstallBoardSupport.inc"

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
    lis 5, __kernel_entry@h
    ori 5, 5, __kernel_entry@l
    add 6, 5, 6
    bl CopyRange
    lis 5, __kernel_entry@h
    ori 5, 5, __kernel_entry@l
    mtctr 5
    isync
    bctr
