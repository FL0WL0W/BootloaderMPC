file(SIZE "${stub}" stub_size)
file(WRITE "${layout}" "__kernel_entry = __kernel_sram_base + ${stub_size};\n")
