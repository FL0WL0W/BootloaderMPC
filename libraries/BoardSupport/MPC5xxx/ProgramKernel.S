#include "MachineCheck.inc"
    .section .startup,"ax"
    .globl _start
_start:
    wrteei 0
    lis 5, __kernel_clear_start@h
    ori 5, 5, __kernel_clear_start@l
    lis 6, __kernel_stack_end@h
    ori 6, 6, __kernel_stack_end@l
    li 30, 0
    li 31, 0
1:  stmw 30, 0(5)
    addi 5, 5, 8
    cmplw 5, 6
    blt 1b
    addi 1, 6, -16
    lis 5, __kernel_scratch_start@h
    ori 5, 5, __kernel_scratch_start@l
    lis 6, __kernel_scratch_end@h
    ori 6, 6, __kernel_scratch_end@l
2:  stmw 30, 0(5)
    addi 5, 5, 8
    cmplw 5, 6
    blt 2b
    sync
    stw 31, 0(1)

    lis 5, MachineCheck@h
    mtspr 63, 5
    li 5, 0
    ori 5, 5, MachineCheck@l
    mtspr 401, 5
    li 5, 0
    ori 5, 5, DataStorage@l
    mtspr 402, 5
    mtspr 413, 5
    mfmsr 5
    ori 5, 5, 0x1000
    mtmsr 5
    isync
    b ProgramKernelMain

    # bool KernelProbeWord(address, destination). The exception handlers recover only
    # from the single guarded load (unprogrammed flash or bad SRAM ECC).
    .globl KernelProbeWord
KernelProbeWord:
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
    mfspr 5, MACHINE_CHECK_PC
    lis 6, ProbeLoad@h
    ori 6, 6, ProbeLoad@l
    cmpw 5, 6
    bne UnexpectedFault
    mfspr 5, 572
    mtspr 572, 5
    lis 5, ProbeFailed@h
    ori 5, 5, ProbeFailed@l
    mtspr MACHINE_CHECK_PC, 5
    RETURN_FROM_MACHINE_CHECK

    .balign 16
DataStorage:
    mfspr 5, 26
    lis 6, ProbeLoad@h
    ori 6, 6, ProbeLoad@l
    cmpw 5, 6
    bne UnexpectedFault
    lis 5, ProbeFailed@h
    ori 5, 5, ProbeFailed@l
    mtspr 26, 5
    rfi

UnexpectedFault:
    b UnexpectedFault


    .section .text.ClearKernelBootContract,"ax"
    .globl ClearKernelBootContract
ClearKernelBootContract:
    lis 5, __boot_contract@h
    ori 5, 5, __boot_contract@l
    lis 6, __board_support_base@h
    ori 6, 6, __board_support_base@l
    mr 9, 30
    mr 10, 31
    li 30, 0
    li 31, 0
1:  stmw 30, 0(5)
    addi 5, 5, 8
    cmplw 5, 6
    blt 1b
    sync
    mr 30, 9
    mr 31, 10
    blr
