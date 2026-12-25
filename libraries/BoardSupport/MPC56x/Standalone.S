    .section .startup,"ax"
    .globl _start
_start:
#define PRESERVE_RAM_MAPPING
#include "InitializeHardware.inc"
    li 2, 0
    li 13, 0
#include "InstallBoardSupport.inc"
#include "StandaloneEntry.inc"
