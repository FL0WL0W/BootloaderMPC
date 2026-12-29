    # VLE -> Book E bridge adapted from
    # ECUService/bootloaders/e92/e92_vle_to_booke.S. LLVM only assembles
    # Book E here, so encode the initial VLE instructions as big-endian words.
    .balign 4
    .long 0x7062e00f, 0x7c709ba6  # MAS0: temporary TLB1 entry 15
    .long 0x7070e000, 0x7060c400, 0x7c719ba6  # MAS1: 256 KiB
    .long 0x706ae000, 0x7060c00a, 0x7c729ba6  # MAS2: 0x50000000 alias
    .long 0x7068e000, 0x7060c03f, 0x7c739ba6  # MAS3: maps 0x40000000
    .long 0x7c0007a4
    .short 0x0001, 0x7800, 0x0005, 0x0083  # se_isync, e_bl, se_mflr
    .long 0x1c630012, 0x7082e000
    .short 0x0443, 0x00b3, 0x0006, 0x4400  # branch via alias

    li 3, 0
    mtspr 630, 3
    lis 4, 0x4000              # find the loader mapping for lower SRAM
    tlbsx 0, 4
    tlbre
    mfspr 3, 625
    lis 5, 0xbfff
    ori 5, 5, 0xffff
    and 3, 3, 5
    oris 3, 3, 0x8000
    mtspr 625, 3
    mfspr 3, 626
    lis 5, 0xffff
    ori 5, 5, 0xffdf
    and 3, 3, 5
    mtspr 626, 3
    msync
    tlbwe
    isync
    bl 1f
1:  mflr 3
    addi 3, 3, 2f-1b
    addis 3, 3, -4096
    mtctr 3
    bctr
2:  lis 3, 0x100f
    mtspr 624, 3
    li 3, 0
    mtspr 625, 3
    tlbwe
    isync
    nop                         # fall through into the standalone image
