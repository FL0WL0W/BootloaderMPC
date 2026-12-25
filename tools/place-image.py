#!/usr/bin/env python3
"""Set the reset vector in a relocatable bootloader binary."""

import argparse
from pathlib import Path
import struct

RCHW_CANDIDATES = (0x0, 0x4000, 0x10000, 0x1C000, 0x20000, 0x30000)
RESET_VECTOR_OFFSET = 4
ENTRY_OFFSET = 8


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path, help="combined bootloader .bin from the CMake build")
    parser.add_argument("address", type=lambda value: int(value, 0), choices=RCHW_CANDIDATES,
                        help="physical address of the bootloader's RCHW")
    parser.add_argument("output", type=Path, help="combined binary to flash at address")
    parser.add_argument("--full-size", type=lambda value: int(value, 0), metavar="BYTES",
                        help="produce an image of this size based at address zero, filled with 0xff")
    parser.add_argument("--mpc56x", action="store_true", help="fixed reset vectors at address zero")
    args = parser.parse_args()
    if args.binary.resolve() == args.output.resolve():
        parser.error("choose a separate output file to preserve the input binary")

    image = bytearray(args.binary.read_bytes())
    if len(image) <= ENTRY_OFFSET:
        parser.error("bootloader binary is too short")
    if args.mpc56x:
        if args.address != 0 or len(image) <= 0x100:
            parser.error("MPC56x images must be installed at zero")
    else:
        header, entry = struct.unpack_from(">II", image)
        if (header >> 16) & 0xff != 0x5a or entry - ENTRY_OFFSET not in RCHW_CANDIDATES:
            parser.error("expected a bootloader binary beginning with a BAM RCHW and reset vector")
        struct.pack_into(">I", image, RESET_VECTOR_OFFSET, args.address + ENTRY_OFFSET)
    if args.full_size is not None:
        end = args.address + len(image)
        if end > args.full_size:
            parser.error("bootloader does not fit in the requested full image")
        image = b"\xff" * args.address + image + b"\xff" * (args.full_size - end)
    args.output.write_bytes(image)


if __name__ == "__main__":
    main()
