#!/usr/bin/env python3
"""Prepend a big-endian length and CRC32 to an aligned SRAM kernel image."""

import argparse
from pathlib import Path
from struct import pack
from zlib import crc32

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("kernel", type=Path)
parser.add_argument("output", type=Path)
args = parser.parse_args()
image = args.kernel.read_bytes()
if not image:
    parser.error("kernel image is empty")
image += bytes(-len(image) % 8)
args.output.write_bytes(pack(">II", len(image), crc32(image)) + image)
