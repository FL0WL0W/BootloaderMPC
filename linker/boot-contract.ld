/* Include first inside SECTIONS. The application must exclude this range
   from its stack, data, BSS, and SRAM ECC initialization. */
.boot_contract ORIGIN(SRAM) (NOLOAD) :
{
    __boot_contract = .;
    . += 128;
    __boot_contract_end = .;
} > SRAM
