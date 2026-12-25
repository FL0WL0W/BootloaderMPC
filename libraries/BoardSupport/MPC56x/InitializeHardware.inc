#ifdef PRESERVE_RAM_MAPPING
    # Standalone RAM handoff: disable interrupts but retain the loader's exception
    # state until kernel startup installs its own vectors.
    li 3, 0
    mtspr 81, 3
#else
    li 0, 0
    mtspr 81, 0
    # Use low, unrelocated exception vectors while booting.
    mtspr 560, 0
    li 3, 0x1002
    mtmsr 3
#endif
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
#ifdef PRESERVE_RAM_MAPPING
    # Running from CS2: retain the loader's RAM chip selects and pin routing.
    lwz 3, -0x4000(5)
    rlwinm 3, 3, 0, 29, 27  # Clear BURST_EN only.
#else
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
#endif
    stw 3, -0x4000(5)
    sync
    isync

