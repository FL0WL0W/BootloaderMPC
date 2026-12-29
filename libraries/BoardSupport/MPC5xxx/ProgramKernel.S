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
#ifdef MPC5777C
    li 5, 0
    ori 5, 5, DataTlb@l
#endif
    mtspr 413, 5
    mfmsr 5
    ori 5, 5, 0x1000
    mtmsr 5
    isync
    b ProgramKernelMain

    # Recover only from the guarded loads (unprogrammed flash or bad SRAM ECC).
    # MPC5777C also distinguishes a missing translation (return value 2).
#ifdef MPC5777C
    .globl KernelProbeByte
KernelProbeByte:
    lbz 5, 0(3)
    stb 5, 0(4)
    li 3, 1
    blr
#endif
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

    .macro check_probe
    lis 6, ProbeLoad@h
    ori 6, 6, ProbeLoad@l
    cmpw 5, 6
#ifdef MPC5777C
    beq 1f
    addi 6, 6, KernelProbeByte-ProbeLoad
    cmpw 5, 6
1:
#endif
    bne UnexpectedFault
    .endm

    .balign 16
MachineCheck:
    mfspr 5, MACHINE_CHECK_PC
    check_probe
    mfspr 5, 572
    mtspr 572, 5
    lis 5, ProbeFailed@h
    ori 5, 5, ProbeFailed@l
    mtspr MACHINE_CHECK_PC, 5
    RETURN_FROM_MACHINE_CHECK

#ifdef MPC5777C
    # Distinguish a missing translation from an ECC fault. Only the
    # former permits adding a TLB entry for the probed flash block.
    .balign 16
DataTlb:
    mfspr 5, 26
    check_probe
    lis 5, MissingTranslation@h
    ori 5, 5, MissingTranslation@l
    mtspr 26, 5
    rfi
MissingTranslation:
    li 3, 2
    blr
#endif

    .balign 16
DataStorage:
    mfspr 5, 26
    check_probe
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
