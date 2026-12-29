"""Run the E90 Book E images with Unicorn 2.1 and simulated MMIO.

The VLE/TLB transition, physical clocks, watchdog timing and bus need a bench.
"""
from hashlib import sha256
from pathlib import Path
from struct import pack, unpack
from zlib import crc32

from unicorn import Uc, UC_ARCH_PPC, UC_MODE_PPC32, UC_MODE_BIG_ENDIAN
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE
from unicorn.ppc_const import UC_CPU_PPC32_E500V2_V30, UC_PPC_REG_PC, UC_PPC_REG_3, UC_PPC_REG_4

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / 'build/boards/E90'
LOAD = 0x40008008
SIU = 0xc3f90000
SYSDIV, HALT, ACK, PCS = (SIU + n for n in (0x9a0, 0x9bc, 0x9c0, 0x9dc))
CAN = 0xffe30000
RAM = CAN + 0x4000
CCCR, NBTP = CAN + 0x18, CAN + 0x1c
BOOT = (ROOT / 'Release/Bootloader-E90.bin').read_bytes()
IMAGE = (ROOT / 'Release/Kernel-E90.bin').read_bytes()
STUB = (BUILD / 'apps/ProgramKernel/E90-standalone-stub.bin').read_bytes()
KERNEL = (BUILD / 'E90-program-kernel.bin').read_bytes()


def packaging():
    bridge = IMAGE[:200]
    assert sha256(bridge).hexdigest() == '7e9c10100601b6a503b28c1c689b685bf1b8488f35e9a8e250d30f283fbdfb09'
    assert IMAGE == STUB + KERNEL and IMAGE.count(bridge) == 1
    assert LOAD + len(IMAGE) <= 0x40020000 and len(IMAGE) % 8 == 0
    for name, entry in [('apps/ProgramKernel/E90-standalone-stub.elf', LOAD),
                        ('E90-program-kernel.elf', LOAD + len(STUB))]:
        assert (BUILD / name).read_bytes()[24:28] == pack('>I', entry)
    assert BOOT.startswith(pack('>II', 0x005a0000, 0x800008))
    assert BOOT.endswith(pack('>II', len(KERNEL), crc32(KERNEL)) + KERNEL)
    assert bridge not in BOOT


def check_startup(source, fault=None, legacy=False, valid_layout=True):
    cpu = Uc(UC_ARCH_PPC, UC_MODE_PPC32 | UC_MODE_BIG_ENDIAN)
    cpu.ctl_set_cpu_model(UC_CPU_PPC32_E500V2_V30)
    for address, length in [(0, 0x40000), (0x800000, 0x800000), (0x40008000, 0x38000),
                            (SIU, 0x2000), (CAN, 0x10000), (0xfff30000, 0x10000),
                            (0xfff68000, 0x1000), (0xfffe8000, 0x1000)]:
        cpu.mem_map(address, length)

    def word(address):
        return unpack('>I', cpu.mem_read(address, 4))[0]

    def store(address, value):
        cpu.mem_write(address, pack('>I', value))

    def hook(event, address, callback):
        cpu.hook_add(event, lambda cpu, access, addr, size, val, ctx: callback(val),
                     begin=address, end=address + 3)

    def switch_clock(value):
        if word(SYSDIV) & 0x80000000:
            assert value == word(SYSDIV) & 0x7fffffff
        assert word(ACK) & 3 == 0
        assert word(CCCR) & 1 and word(CCCR + 0x8000) & 1
        if fault != 'pcs':
            store(PCS, (value >> 11) & 6)

    def clock_stop(address):
        assert word(ACK) & 3 == 0
        if not word(address) & 16 and fault != 'stopped':
            store(address, word(address) & ~8)

    frames, handoff = [], []

    def transmit(mask):
        assert word(RAM + 0x100) >> 18 == 0x7e8
        data = cpu.mem_read(RAM + 0x108, 8)
        frames.append(bytes(data[:4][::-1] + data[4:][::-1])[:data[3] + 1])
        store(CAN + 0xd8, mask)

    store(SIU + 4, 0x5777e002 if legacy else 0x5777e010)
    timing = 0x00000e33 if legacy else 0x06000e03
    store(SIU + 12, 0 if fault == 'xosc' else 0x80)
    store(SIU + 0x1204, 0x407)
    store(0xfffe8000, 0x600)
    store(0xfffe8008, 0x10012020 if valid_layout else 0)
    cpu.mem_write(RAM, b'\xaa' * 0x2600)
    cpu.mem_write(LOAD - 8, b'preserve')
    # Serial BAM has released its pads and left M_CAN in reset. A stock
    # launch can have locked PLL settings and unrelated running CAN timing.
    initial = {'bam': 0x1010, 'stock': 0x85002111, 'gated': 0x9010, 'flash': 0x10}[source]
    store(SYSDIV, initial)
    store(PCS, (initial >> 11) & 6)
    store(HALT, 0x103 if source == 'gated' else 0x100)
    store(ACK, 0x103 if fault == 'ack' else word(HALT))
    store(CCCR, {'stock': 0, 'gated': 0x19}.get(source, 1))
    store(CCCR + 0x8000, word(CCCR))
    store(NBTP, 0x04820b02 if source == 'stock' else 0x06000a03)
    hook(UC_HOOK_MEM_WRITE, HALT, lambda v: store(ACK, v) if fault != 'ack' else None)
    hook(UC_HOOK_MEM_WRITE, SYSDIV, switch_clock)
    for reg in (CCCR, CCCR + 0x8000):
        hook(UC_HOOK_MEM_READ, reg, lambda _, reg=reg: clock_stop(reg))
    hook(UC_HOOK_MEM_WRITE, CAN + 0xd0, transmit)
    hook(UC_HOOK_MEM_WRITE, CAN + 0xa8, lambda _: store(CAN + 0xa4, 0))
    hook(UC_HOOK_MEM_READ, CAN + 0x50, lambda _: store(CAN + 0x50, 0))
    entry = LOAD + len(STUB)
    cpu.hook_add(UC_HOOK_CODE, lambda c, a, n, ctx: handoff.append(
        (c.reg_read(UC_PPC_REG_3), c.reg_read(UC_PPC_REG_4))), begin=entry, end=entry)
    if source == 'flash':
        cpu.mem_write(0x800000, BOOT)
        start = 0x800008
    else:
        cpu.mem_write(LOAD, IMAGE)
        start = LOAD + 200
    cpu.emu_start(start, 0x80000000, count=25000000 if fault else 5000000 if source == 'flash' else 250000)
    assert cpu.mem_read(LOAD - 8, 8) == b'preserve'
    if fault == 'stopped':
        assert not frames and handoff == [(20000000, 20000000)]
        assert word(RAM) == 0xaaaaaaaa
        return
    if fault:
        assert not frames and handoff == [(20000000, 0)], (source, fault, handoff, frames)
        return
    assert handoff == [(20000000, 20000000)], handoff
    assert frames == [b'\x01\x99'], (source, frames)
    assert word(SYSDIV) == (initial & ~0x0133b01c) | 0x9010
    assert word(HALT) == 0x100 and word(ACK) == 0x100
    assert word(SIU + 0x1204) == 0x405
    assert cpu.mem_read(SIU + 0xe6, 4) == bytes.fromhex('0ec4 0dc0')
    assert word(CCCR) == 0 and word(CCCR + 0x8000) & 1
    assert word(NBTP) == timing
    prescaler = ((timing >> 16) & (0x3ff if legacy else 0x1ff)) + 1
    tseg1 = ((timing >> 8) & (0x3f if legacy else 0xff)) + 1
    tseg2 = ((timing >> 4) & 15 if legacy else timing & 127) + 1
    assert 10000000 == 500000 * prescaler * (1 + tseg1 + tseg2)
    assert word(CAN + 0xa0) == 16 << 16 and word(CAN + 0xc0) == (8 << 24) | 256
    assert cpu.mem_read(RAM + 0x110, 0x24f0) == bytes(0x24f0)

    def run():
        cpu.emu_start(cpu.reg_read(UC_PPC_REG_PC), 0x80000000, count=30000)

    # Force a bus-off and corrupt timing to verify recovery reprograms it.
    store(CCCR, 1)
    store(NBTP, 0)
    run()
    assert word(CCCR) == 0 and word(NBTP) == timing

    def request(frame, reply):
        frames.clear()
        data = bytes.fromhex(frame).ljust(8, b'\0')
        store(RAM, 0x7e0 << 18)
        store(RAM + 4, 8 << 16)
        cpu.mem_write(RAM + 8, data[:4][::-1] + data[4:][::-1])
        store(CAN + 0xa4, 1)
        run()
        assert frames == [bytes.fromhex(reply)], frames

    request('03 22 f1 a0', '07 62 f1 a0 4d 50 4b 01')
    request('02 10 02', '03 7f 10 22')
    request('04 31 01 ff 02', '03 7f 31 31')
    request('04 31 01 ff 03', '03 7f 31 13')
    request('05 31 01 ff 01 26', '03 7f 31 31')
    # Block 4 is erase-only. An unverified layout also prevents erase,
    # while leaving the main flash readable.
    request('07 34 00 13 60 00 00 08', '03 7f 34 31')
    if not valid_layout:
        request('05 31 01 ff 01 04', '03 7f 31 22')
    store(0xfffffc, 0x12345678)
    request('06 23 13 ff ff fc 04', '05 63 12 34 56 78')


if __name__ == '__main__':
    packaging()
    for mode in ('bam', 'stock', 'gated', 'flash'):
        check_startup(mode)
    check_startup('bam', legacy=True)
    check_startup('bam', valid_layout=False)
    check_startup('gated', 'stopped')
    for error in ('xosc', 'pcs', 'ack'):
        check_startup('stock', error)
    print('E90 packaging, startup, failure handling, CAN recovery and UDS probe passed')
