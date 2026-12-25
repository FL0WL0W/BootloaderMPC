    .section .startup,"ax"
    .globl _start
_start:
    li 0, 0
    mtspr 81, 0
    # External RAM BSS and the CALRAM stack are separate ranges.
    lis 5, __kernel_clear_start@h
    ori 5, 5, __kernel_clear_start@l
    lis 6, __kernel_clear_end@h
    ori 6, 6, __kernel_clear_end@l
    bl ClearRange
    lis 5, __kernel_stack_start@h
    ori 5, 5, __kernel_stack_start@l
    lis 6, __kernel_stack_end@h
    ori 6, 6, __kernel_stack_end@l
    bl ClearRange
    addi 1, 6, -16
    lis 5, __kernel_scratch_start@h
    ori 5, 5, __kernel_scratch_start@l
    lis 6, __kernel_scratch_end@h
    ori 6, 6, __kernel_scratch_end@l
    bl ClearRange
    # ETR uses absolute branches at eight-byte intervals in CALRAM.
    lis 5, 0x40
    addi 5, 5, -0x2000
    lis 6, UnexpectedFault@h
    ori 6, 6, UnexpectedFault@l
    oris 6, 6, 0x4800
    ori 6, 6, 2
    li 7, 32
    mtctr 7
1:  stw 6, 0(5)
    stw 0, 4(5)
    addi 5, 5, 8
    bdnz 1b
    lis 5, 0x40
    addi 5, 5, -0x2000
    lis 6, ProbeException@h
    ori 6, 6, ProbeException@l
    oris 6, 6, 0x4800
    ori 6, 6, 2
    stw 6, 0x10(5)
    stw 6, 0x18(5)
    stw 6, 0x98(5)
    stw 6, 0xa0(5)
    lis 6, 0x4800
    ori 6, 6, 0x102
    stw 6, 8(5)
    sync
    li 6, 0x10c0
    mtspr 560, 6
    mfmsr 6
    ori 6, 6, 0x1040
    mtmsr 6
    isync
    b ProgramKernelMain

ClearRange:
    li 0, 0
1:  cmplw 5, 6
    bge 2f
    stw 0, 0(5)
    addi 5, 5, 4
    b 1b
2:  sync
    blr
    .globl ClearKernelBootContract
ClearKernelBootContract:
    lis 5, __boot_contract@h
    ori 5, 5, __boot_contract@l
    lis 6, __board_support_base@h
    ori 6, 6, __board_support_base@l
    b ClearRange
    .globl KernelReadWord
KernelReadWord:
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
