    .section .startup,"ax"
    .globl _start
_start:
#ifdef MPC5676R
#include "Bridge.inc"
#endif
    wrteei 0
    lis 25, __kernel_sram_base@h
    ori 25, 25, __kernel_sram_base@l
#include "InstallBoardSupport.inc"
#include "StandaloneEntry.inc"
