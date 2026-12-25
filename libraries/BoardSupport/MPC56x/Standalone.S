    .section .startup,"ax"
    .globl _start
_start:
#ifdef MPC_BOARD_E38
#define PRESERVE_RAM_MAPPING
#endif
#include "InitializeHardware.inc"
    li 2, 0
    li 13, 0
#include "InstallBoardSupport.inc"
#include "StandaloneEntry.inc"
