    .section .startup,"ax"
    .globl _start
_start:
#include "../MPC5xxx/Bridge.inc"
BookEEntry:
    wrteei 0
    lis 3, 0xc000
    mtspr 336, 3
    isync

    # Match the loader handoff. Both SWTs may be armed. Leave hard-locked
    # watchdogs to the polling loop.
    .macro stop_swt offset
    lis 4, 0xfff3
    ori 4, 4, \offset
    lwz 3, 0(4)
    andi. 5, 3, 0x20
    bne 1f
    li 5, 0
    ori 5, 5, 0xc520
    stw 5, 16(4)
    xori 5, 5, 0x1c08
    stw 5, 16(4)
    lwz 3, 0(4)
    rlwinm 3, 3, 0, 0, 30
    stw 3, 0(4)
    sync
1:
    .endm
    stop_swt 0x8000
    stop_swt 0x4000

    # Flush the loader's cache before installing the SRAM-resident board.
    mfspr 3, 1010
    andi. 4, 3, 1
    beq 3f
    lis 4, __kernel_sram_base@h
    ori 4, 4, __kernel_sram_base@l
    clrrwi 4, 4, 5              # first cache line containing the image
    lis 5, __kernel_ram_end@h
2:  dcbf 0, 4
    addi 4, 4, 32
    cmplw 4, 5
    blt 2b
    msync
    isync
    rlwinm 3, 3, 0, 0, 30
    mtspr 1010, 3
    msync
    isync
3:  mfmsr 3
    oris 3, 3, 0x0200
    mtmsr 3
    isync
    lis 25, __kernel_sram_base@h
    ori 25, 25, __kernel_sram_base@l
#include "../MPC5xxx/InstallBoardSupport.inc"
#include "StandaloneEntry.inc"
