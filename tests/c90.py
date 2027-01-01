"""Exercise the C90 launchers and kernel drivers with Unicorn 2.1 and simulated MMIO."""
from hashlib import sha256
from pathlib import Path
from struct import pack, unpack
from subprocess import check_output

from unicorn import Uc, UC_ARCH_PPC, UC_MODE_PPC32, UC_MODE_BIG_ENDIAN, UC_HOOK_CODE, UC_HOOK_MEM_WRITE
from unicorn.ppc_const import (UC_CPU_PPC32_E500V2_V30, UC_PPC_REG_LR, UC_PPC_REG_PC,
                               UC_PPC_REG_0, UC_PPC_REG_1, UC_PPC_REG_3, UC_PPC_REG_4)

ROOT = Path(__file__).resolve().parents[1]
PLL = 0xc3f80000
FLASH = 0xc3f88000
BIUCR = FLASH + 0x1c
SRAM = 0x40000000
RESET = 0xff00


def check_e82_mapping(cpu, entry, kernel, can_init, boot):
    # Emulate the MAS register interface and record the pages actually written
    # by the compiled kernel. Unicorn does not model the e200 MMU.
    pages = {3: (0xc0000400, SRAM, SRAM | 0x15)}
    if boot:
        pages[1] = (0xc0000700, 0, 0x15)
    else:
        pages[11] = (0xc0f10400, 0x84003c, 0x200403cf)
        pages[19] = (0xc0000580, 0xc00034, 0xc003f3)
        pages[22] = (0xc0000200, 0xffc01c, 0xffc3ff)
    mas = [0] * 4

    def emulate(cpu, pc, size, op):
        index = (mas[0] >> 16) & 31
        if op == 0x7c000764:  # tlbre
            mas[1:] = pages.get(index, (0, 0, 0))
        elif op == 0x7c0007a4:  # tlbwe
            if mas[1] & 0x80000000:
                pages[index] = tuple(mas[1:])
            else:
                del pages[index]
        else:
            reg = UC_PPC_REG_0 + ((op >> 21) & 31)
            number = (op >> 16) & 3
            if op & 0x100:  # mtspr
                mas[number] = cpu.reg_read(reg)
            else:
                cpu.reg_write(reg, mas[number])
        cpu.reg_write(UC_PPC_REG_PC, pc + 4)

    for i in range(0, len(kernel), 4):
        op = unpack('>I', kernel[i:i+4])[0]
        if op in (0x7c000764, 0x7c0007a4) or op & 0xfc1cfeff == 0x7c109aa6:
            cpu.hook_add(UC_HOOK_CODE, emulate, op, begin=entry+i, end=entry+i)
    cpu.emu_start(entry, can_init, count=200000)
    assert cpu.reg_read(UC_PPC_REG_PC) == can_init
    assert cpu.mem_read(0xc3f90040 + 2 * 83, 4) == pack('>HH', 0x06c4, 0x05c0)
    assert pages.pop(3) == (0xc0000400, SRAM, SRAM | 0x15)
    assert len(pages) == 8
    end = 0
    for i in range(11, 17):
        flags, effective, physical = pages[i]
        assert flags & ~0xf80 == 0x80000000
        assert effective == end | 0xa
        assert physical == (end + (0x800000 if end >= 0x40000 else 0)) | 5
        end += 1024 << ((flags >> 7) & 31)
    assert end == 0x600000
    for i, address in enumerate((0xefc000, 0xffc000), 17):
        assert pages[i] == (0x80000200, address | 0xa, address | 1)


def check(board, load, boot=False, locked=False, failure=None, application=False):
    e82 = board == 'E82'
    z7 = board in ('E82', 'E92', 'GPEC2A')
    timing = 0x14a57 if e82 else 0x16b55 if z7 else 0x14bfd
    prefetch = 0x50 if z7 else 0xf0
    build = ROOT / 'build/boards' / board
    kernel = (build / f'{board}-program-kernel.bin').read_bytes()
    entry = load + len((build / f'apps/ProgramKernel/{board}-standalone-stub.bin').read_bytes())
    cpu = Uc(UC_ARCH_PPC, UC_MODE_PPC32 | UC_MODE_BIG_ENDIAN)
    cpu.ctl_set_cpu_model(UC_CPU_PPC32_E500V2_V30)
    for address, size in [(0, 0x600000), (SRAM, 0x40000), (PLL, 0x20000), (0xfff90000, 0x10000)]:
        cpu.mem_map(address, size)

    if e82:
        cpu.mem_map(0x840000, 0x5c0000)
        cpu.mem_map(0xfff30000, 0x10000)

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
            if failure == 'final' and len(clock_writes) == (5 if e82 else 3 if z7 else 2):
                store(PLL + 4, 0)

    cpu.hook_add(UC_HOOK_MEM_WRITE, trace, begin=PLL, end=PLL + 0xffff)
    store(BIUCR, timing if locked else RESET)
    store(PLL + 4, 0 if failure == 'initial' else 0xc8)
    swt = []
    if e82:
        # Unicorn does not advance the e200 time base. Model 1000 ticks per read.
        ticks = 0xfffff800

        def advance(cpu, pc, size, ctx):
            nonlocal ticks
            ticks = (ticks + 1000) & 0xffffffff
            cpu.reg_write(UC_PPC_REG_0 + ((word(pc) >> 21) & 31), ticks)
            cpu.reg_write(UC_PPC_REG_PC, pc + 4)

        board_image = (build / 'E82-board-support.bin').read_bytes()
        for i in range(0, len(board_image), 4):
            if unpack('>I', board_image[i:i+4])[0] & 0xfc1fffff == 0x7c0c42a6:
                pc = SRAM + 0x80 + i
                cpu.hook_add(UC_HOOK_CODE, advance, begin=pc, end=pc)
        store(0xfff38000, 0x80000047 if locked else 0)
        cpu.hook_add(UC_HOOK_MEM_WRITE, lambda cpu, access, addr, size, value, ctx: swt.append(value),
                     begin=0xfff38010, end=0xfff38013)
        if locked:
            store(PLL + 8, 0xf009004a)
            store(PLL + 12, 0xe00001)
            store(0xc3f909a0, 0x80002110)
    elif locked:
        store(PLL, 4 << 23)  # Stock E39A already at 128 MHz.
    if boot:
        origin = 0x20000 if e82 else 0x4000
        compact = (ROOT / f'Release/Bootloader-{board}.bin').read_bytes()
        if e82:
            full = (ROOT / 'Release/Bootloader-E82-Full.bin').read_bytes()
            assert len(full) == 0x600000 and len(compact) <= 0x10000
            assert full == (b'\xff' * origin + compact).ljust(len(full), b'\xff')
            assert compact.startswith(pack('>II', 0x005a0000, origin + 8))
        cpu.mem_write(origin, compact)
        start = word(origin + 4)
    else:
        cpu.mem_write(load, (ROOT / f'Release/Kernel-{board}.bin').read_bytes())
        start = load
        if e82:
            # Unicorn starts at Book E. Check the shared VLE prefix separately.
            bridge = cpu.mem_read(load, 200)
            assert sha256(bridge).hexdigest() == '7e9c10100601b6a503b28c1c689b685bf1b8488f35e9a8e250d30f283fbdfb09'
            assert word(load + 200) == 0x7c000146
            start += 200
    if application:
        if e82:
            # The first alternative RCHW points at a packed offset in the address gap.
            store(0x30000, 0x045a0000)
            store(0x30004, 0x80000)
            store(0x80000, 0x60000000)
        entry = 0x880000 if e82 else 0x80000
        store(0x10000, 0x045a0000)
        store(0x10004, entry)
        store(entry, 0x60000000)
    cpu.emu_start(start, entry, count=25000000)
    assert bool(clock_writes) != locked
    assert cpu.reg_read(UC_PPC_REG_PC) == entry, (hex(cpu.reg_read(UC_PPC_REG_PC)), hex(entry), clock_writes)
    if failure:
        assert word(BIUCR) == RESET and cpu.reg_read(UC_PPC_REG_4) == 0
        return
    assert writes[-2:] == [timing & ~prefetch, timing]
    if e82:
        assert word(0xc3f909a0) == 0x80002110
        assert word(FLASH + 0x28) == 0
        assert swt == ([0xa602, 0xb480] * (len(swt) // 2) if locked else [])
        if locked:
            assert len(swt) >= 4
        else:
            assert clock_writes == [15, 0x7009004a, 7, 3, 1]
        if not application:
            assert cpu.reg_read(UC_PPC_REG_3) == 40000000
    if application:
        return
    assert cpu.reg_read(UC_PPC_REG_4) == (180000000 if e82 else 256000000 if z7 else 128000000)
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

    if e82:
        check_e82_mapping(cpu, entry, kernel, symbol('FlexCANDriver::Initialize('), boot)
    assert call('Initialize')
    if e82:
        blocks = call('GetBlockLayout', SRAM + 0x4000)
        assert word(SRAM + 0x4000) == 24
        end = 0
        for i, size in enumerate([0x4000]*8 + [0x10000]*2 + [0x20000]*2 + [0x40000]*2 + [0x80000]*10):
            assert cpu.mem_read(blocks + i * 8, 8) == pack('>II', end, size)
            end += size
        assert end == 0x600000
        assert not call('StartErase', 24)
        assert not call('CanWrite', end - 8, 16)
    suspended = timing & ~prefetch
    expected = [suspended, suspended & ~1, suspended, timing]
    # Block 14 uses both controllers on the MPC5674F.
    target = 0x580000 if e82 else 0x100000 if z7 else 0x140000
    for good in (True, False):
        writes.clear()
        for base in (FLASH, FLASH + 0x4000):
            store(base, 0x600 if good else 0x400)
        assert call('StartErase', 23 if e82 else 14)
        if e82:
            assert word(FLASH + 0x14) == word(FLASH + 0x4014) == 1 << 9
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
                    ('E82', 0x40020000), ('E92', 0x40010000), ('GPEC2A', 0x40010000)]:
    check(board, load)
    check(board, load, boot=True)
    check(board, load, boot=True, application=True)
    check(board, load, failure='initial')
    check(board, load, failure='final')
    if board in ('E39A', 'E82'):
        check(board, load, locked=True)
    print(board, 'flash timing passed')
