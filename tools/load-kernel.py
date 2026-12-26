#!/usr/bin/env python3
"""Load an E38 or E67 standalone kernel over MPC56x BDM using PySerial.

Use an ST-Link V2 dongle flashed with the BDMToy New BDM profile.
Example: python3 tools/load-kernel.py E38 --port /dev/ttyACM0
E38 and E67 share the CS2 mapping. Their IMMR part IDs differ.
"""

import argparse
from pathlib import Path
import struct
import sys
import time

import serial


PART_IDS = {"E38": 0x35, "E67": 0x33}
# The standalone stub preserves the loader's SIUMCR pin configuration.
SIUMCR = {"E38": 0x004008E0, "E67": 0x006008E0}
RAM_BASE = 0x00240000
RAM_SIZE = 128 * 1024
MEMORY_MAP = (
    # Suspend the on-chip software watchdog during the RAM transfer.
    (0x002FC004, 0x030DFF8B),
    (0x002FC104, 0xFFE00020), (0x002FC100, 0x109),
    (0x002FC10C, 0xFFFC0020), (0x002FC108, 0x00200009),
    (0x002FC114, 0xFFFE0000), (0x002FC110, 0x00240823),
)


class TargetError(RuntimeError):
    pass


def words(value):
    return value & 0xFFFF, value >> 16


class Adapter:
    def __init__(self, port):
        self.port = port

    def command(self, opcode, *args):
        return self.batch(((opcode, *args),))[0]

    def batch(self, commands):
        body = tuple(word for opcode, *args in commands
                     for word in (opcode, 2 + len(args), *args))
        request = (2 + len(body), len(commands), *body)
        self.port.write(struct.pack(f"<{len(request)}H", *request))
        header = self.port.read(2)
        if len(header) != 2:
            raise RuntimeError(f"BDMToy command {commands[0][0]:#04x} timed out on USB")
        count, = struct.unpack("<H", header)
        if not 4 <= count <= 1024:
            raise RuntimeError(f"Invalid BDMToy reply length {count}")
        payload = self.port.read(2 * (count - 1))
        if len(payload) != 2 * (count - 1):
            raise RuntimeError("Incomplete BDMToy reply")
        reply = struct.unpack(f"<{count - 1}H", payload)
        results = []
        for opcode, *_ in commands:
            if len(reply) < 3:
                raise RuntimeError(f"Missing BDMToy reply for {opcode:#04x}")
            command, status, length = reply[:3]
            if command != opcode or not 3 <= length <= len(reply):
                raise RuntimeError(f"Unexpected BDMToy reply for {opcode:#04x}")
            if status:
                raise TargetError(f"BDMToy command {opcode:#04x} returned {status:#06x}")
            results.append(reply[3:length])
            reply = reply[length:]
        if reply:
            raise RuntimeError("Unexpected data at end of BDMToy reply")
        return results

    def read(self, address, length):
        halfwords = self.command(0x40, *words(address), *words(length))
        if len(halfwords) != length // 2:
            raise RuntimeError("Unexpected memory read length")
        return struct.pack(f">{length // 4}I", *(
            low | high << 16 for low, high in zip(halfwords[::2], halfwords[1::2])
        ))

    def write(self, address, data):
        values = struct.unpack(f">{len(data) // 4}I", data)
        self.command(0x41, *words(address), *words(len(data)),
                     *(halfword for value in values for halfword in words(value)))

    def identify(self, board):
        self.command(0x13)
        low, high = self.command(0x60, 32 + 638, 4)
        # IMMR[8:15] is the silicon mask revision. Keep the reset mapping
        # check because the register addresses below assume a zero base.
        part = high >> 8
        revision = high & 0xff
        if part != PART_IDS[board] or low != 0:
            raise RuntimeError(f"Unexpected {board} IMMR {high:04x}{low:04x}, "
                               f"expected {PART_IDS[board]:02x}xx0000")
        print(f"{board} IMMR {high:04x}{low:04x}, part {part:#04x}, mask {revision:#04x}")
        status, = self.command(0x40, *words(0x002FC288), 2, 0)
        print(f"Reset status {status:#06x}, on-chip watchdog flag "
              f"{'set' if status & 0x1000 else 'clear'}", flush=True)

    def reconnect(self):
        ram_map = (MEMORY_MAP[1], *MEMORY_MAP[5:7])
        self.batch(((0x13,), *((0x41, *words(address), 4, 0, *words(value))
                               for address, value in ram_map)))

    def write_words(self, registers):
        # Three writes fit in a single 64-byte USB packet with room to spare.
        for offset in range(0, len(registers), 3):
            self.batch(tuple((0x41, *words(address), 4, 0, *words(value))
                             for address, value in registers[offset:offset + 3]))

    def configure_launch(self, board):
        # The standalone stub initializes the board clocks after entry.
        self.write_words((*MEMORY_MAP, (0x002FC000, SIUMCR[board])))
        # E67 board support sets C4 and C5 together after configuring the pads.
        clock_setup = (
            (0x002FC384, 0x55CCAA33), (0x002FC284, 0x00900040),
            (0x002FC380, 0x55CCAA33), (0x002FC280, 0x00105300),
        )
        if board == "E38":
            clock_setup += ((0x002FC02C, 0x08000000),)
        self.write_words(clock_setup)

    def launch(self):
        self.batch(((0x61, 32 + 26, 4, *words(RAM_BASE)),
                    (0x61, 32 + 27, 4, *words(0x1002)), (0x14,)))


def retry_target(operation, description, reconnect=None):
    # Only retry explicit target failures. A lost USB response leaves the
    # adapter state unknown, especially after an execution request.
    for attempt in range(20):
        try:
            if attempt and reconnect:
                reconnect()
            return operation()
        except TargetError as error:
            if attempt == 19:
                raise RuntimeError(f"{description} failed after 20 attempts: {error}") from error


def upload(adapter, image, chunk_size):
    # External SRAM retains verified chunks across watchdog resets while powered.
    entries = 0
    refresh_at = 0.0

    def reconnect():
        nonlocal entries, refresh_at
        adapter.reconnect()
        # A watchdog reset can let the installed bootloader copy its own
        # kernel over chunks we already verified. Re-enter debug before the
        # next read/write/read would approach the ~60 ms E67 reset window.
        refresh_at = time.monotonic() + 0.025
        entries += 1

    def transfer(address, data):
        if adapter.read(address, len(data)) != data:
            adapter.write(address, data)
            if adapter.read(address, len(data)) != data:
                raise TargetError("Chunk readback differed")

    retry_target(reconnect, "RAM setup")
    for offset in range(0, len(image), chunk_size):
        data = image[offset:offset + chunk_size]
        address = RAM_BASE + offset
        if time.monotonic() >= refresh_at:
            retry_target(reconnect, "RAM refresh")
        retry_target(lambda: transfer(address, data), f"Upload at {address:#010x}", reconnect)
        if offset % 512 == 0 or offset + len(data) == len(image):
            print(f"{offset + len(data)}/{len(image)} bytes verified, {entries} BDM entries", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("board", type=str.upper, choices=("E38", "E67"))
    parser.add_argument("--port", required=True)
    parser.add_argument("--chunk-size", type=int, default=4, choices=(4, 8, 16, 32))
    parser.add_argument("--upload-only", action="store_true")
    args = parser.parse_args()
    kernel = Path(__file__).resolve().parents[1] / "Release" / f"Kernel-{args.board}.bin"
    image = kernel.read_bytes()
    print(f"Loading {kernel.name} over BDM at {RAM_BASE:#010x}")
    if not image or len(image) > RAM_SIZE or len(image) % 4:
        parser.error("kernel must be a nonempty, word-aligned binary of at most 128 KiB")
    with serial.Serial(args.port, 115200, timeout=3, write_timeout=3, exclusive=True) as port:
        port.reset_input_buffer()
        adapter = Adapter(port)
        adapter.command(1, 1, 0x8000, *words(1_000_000))
        try:
            retry_target(lambda: adapter.identify(args.board), "Target identification")
            upload(adapter, image, args.chunk_size)
            if not args.upload_only:
                def prepare():
                    adapter.reconnect()
                    adapter.configure_launch(args.board)

                retry_target(prepare, "Launch setup")
                adapter.launch()
                print(f"BDM start acknowledged at {RAM_BASE:#010x}", flush=True)
        finally:
            # TARGETINITPORT floats the adapter pins. ReleaseTarg (0x71)
            # would also reset the ECU and discard the running RAM kernel.
            try:
                adapter.command(0x11)
            except (OSError, RuntimeError, TargetError) as error:
                print(f"Could not confirm BDM pins released ({error}). "
                      "Unplug the adapter before cycling ECU power.", file=sys.stderr)


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError, ValueError) as error:
        raise SystemExit(str(error))
