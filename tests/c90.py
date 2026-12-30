"""Exercise the C90 launchers and kernel drivers with Unicorn 2.1 and simulated MMIO."""
from pathlib import Path
from struct import pack, unpack
from subprocess import check_output

from unicorn import Uc, UC_ARCH_PPC, UC_MODE_PPC32, UC_MODE_BIG_ENDIAN, UC_HOOK_MEM_WRITE
from unicorn.ppc_const import (UC_CPU_PPC32_E500V2_V30, UC_PPC_REG_LR, UC_PPC_REG_PC,
                               UC_PPC_REG_1, UC_PPC_REG_3, UC_PPC_REG_4)

ROOT = Path(__file__).resolve().parents[1]
PLL = 0xc3f80000
FLASH = 0xc3f88000
BIUCR = FLASH + 0x1c
SRAM = 0x40000000
RESET = 0xff00


def check(board, load, boot=False, locked=False, failure=None, application=False):
    z7 = board in ('E92', 'GPEC2A')
    timing = 0x16b55 if z7 else 0x14bfd
    prefetch = 0x50 if z7 else 0xf0
    build = ROOT / 'build/boards' / board
    kernel = (build / f'{board}-program-kernel.bin').read_bytes()
    entry = load + len((build / f'apps/ProgramKernel/{board}-standalone-stub.bin').read_bytes())
    cpu = Uc(UC_ARCH_PPC, UC_MODE_PPC32 | UC_MODE_BIG_ENDIAN)
    cpu.ctl_set_cpu_model(UC_CPU_PPC32_E500V2_V30)
    for address, size in [(0, 0x400000), (SRAM, 0x40000), (PLL, 0x20000), (0xfff90000, 0x10000)]:
        cpu.mem_map(address, size)

    def store(address, value):
        cpu.mem_write(address, pack('>I', value))

    def word(address):
        return unpack('>I', cpu.mem_read(address, 4))[0]

    writes = []
    clock_writes = []

    def trace(cpu, access, address, size, value, ctx):
        assert address != BIUCR + 0x4000
        if address == BIUCR:
            assert size == 4 and SRAM <= cpu.reg_read(UC_PPC_REG_PC) < SRAM + 0x40000
            if (word(BIUCR) ^ value) & 1:
                assert not ((word(BIUCR) | value) & prefetch)
            writes.append(value)
        elif address in (FLASH, FLASH + 0x4000) and value & 0x15:
            assert not word(BIUCR) & prefetch
        elif PLL <= address < PLL + 16:
            assert word(BIUCR) == RESET
            clock_writes.append(value)
            if failure == 'final' and len(clock_writes) == (3 if z7 else 2):
                store(PLL + 4, 0)

    cpu.hook_add(UC_HOOK_MEM_WRITE, trace, begin=PLL, end=PLL + 0xffff)
    store(BIUCR, timing if locked else RESET)
    store(PLL + 4, 0 if failure == 'initial' else 0xc8)
    if locked:
        store(PLL, 4 << 23)  # Stock E39A already at 128 MHz.
    if boot:
        cpu.mem_write(0x4000, (ROOT / f'Release/Bootloader-{board}.bin').read_bytes())
        start = word(0x4004)
    else:
        cpu.mem_write(load, (ROOT / f'Release/Kernel-{board}.bin').read_bytes())
        start = load
    if application:
        entry = 0x80000
        store(0x10000, 0x045a0000)
        store(0x10004, entry)
        store(entry, 0x60000000)
    cpu.emu_start(start, entry, count=25000000)
    assert bool(clock_writes) != locked
    assert cpu.reg_read(UC_PPC_REG_PC) == entry
    if failure:
        assert word(BIUCR) == RESET and cpu.reg_read(UC_PPC_REG_4) == 0
        return
    assert writes[-2:] == [timing & ~prefetch, timing]
    if application:
        return
    assert cpu.reg_read(UC_PPC_REG_4) == (256000000 if z7 else 128000000)
    assert cpu.mem_read(entry, len(kernel)) == kernel

    # Invoke the actual SRAM driver with simulated flash completion and lock registers.
    symbols = check_output(['nm', '-C', build / f'{board}-program-kernel.elf'], text=True)

    def symbol(name):
        return next(int(line.split()[0], 16) for line in symbols.splitlines() if name in line)

    def call(method, *args):
        cpu.reg_write(UC_PPC_REG_1, SRAM + 0x3000)
        cpu.reg_write(UC_PPC_REG_LR, 0x80000000)
        cpu.reg_write(UC_PPC_REG_3, symbol('::driver'))
        for i, value in enumerate(args, 1):
            cpu.reg_write(UC_PPC_REG_3 + i, value)
        cpu.emu_start(symbol('C90Flash::' + method + '('), 0x80000000, count=10000)
        assert cpu.reg_read(UC_PPC_REG_PC) == 0x80000000
        return cpu.reg_read(UC_PPC_REG_3)

    assert call('Initialize')
    suspended = timing & ~prefetch
    expected = [suspended, suspended & ~1, suspended, timing]
    # Block 14 uses both controllers on the MPC5674F.
    target = 0x100000 if z7 else 0x140000
    for good in (True, False):
        writes.clear()
        for base in (FLASH, FLASH + 0x4000):
            store(base, 0x600 if good else 0x400)
        assert call('StartErase', 14)
        assert writes == [suspended]
        assert call('Poll') == (2 if good else 3)  # Success or Failed
        assert writes == expected
        if good:
            writes.clear()
            data = bytes(range(32))
            cpu.mem_write(SRAM + 0x4000, data)
            assert call('StartProgram', target, SRAM + 0x4000, len(data))
            assert call('Poll') == 1  # Busy
            assert writes == [suspended]
            assert call('Poll') == 2
            assert writes == expected
            assert cpu.mem_read(target, len(data)) == data


for board, load in [('E78', 0x40014000), ('E39A', 0x40008000),
                    ('E92', 0x40010000), ('GPEC2A', 0x40010000)]:
    check(board, load)
    check(board, load, boot=True)
    check(board, load, boot=True, application=True)
    check(board, load, failure='initial')
    check(board, load, failure='final')
    if board == 'E39A':
        check(board, load, locked=True)
    print(board, 'flash timing passed')
