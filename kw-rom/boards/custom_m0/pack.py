#!/usr/bin/env python3
"""Pack one raw Cortex-M0 firmware payload for the custom_m0 board's PRD1 loader.

The product owns this example file format. Its header is 40 bytes, all integers
little-endian. The two CRCs cover the first 36 bytes and the unpadded payload.
"""
import argparse
import struct
import zlib
from pathlib import Path

BLOCK_SIZE = 512
SLOT_SIZE = 0x70000
CODE_RAM_SIZE = 0x20000
LOAD = 0x10000000


def pack(payload, *, version=1, product=0x42, block=2):
    """Return a slot image. The vector table begins at the first payload byte."""
    size = len(payload)
    if not 8 <= size <= CODE_RAM_SIZE:
        raise ValueError('payload must be 8 to 131072 bytes')
    if not 0 <= version <= 0xffffffff or not 0 <= product <= 0xffff:
        raise ValueError('version must fit in 32 bits and product in 16 bits')
    offset = block * BLOCK_SIZE
    padded = (size + BLOCK_SIZE - 1) // BLOCK_SIZE * BLOCK_SIZE
    if block < 1 or offset + padded > SLOT_SIZE:
        raise ValueError('payload block must be after the header and fit the padded payload in the firmware slot')

    # magic, product, chip, version, payload block, length, load, entry, payload CRC, flags
    header = struct.pack('<4sHH7I', b'PRD1', product, 0x4b01, version, block, size, LOAD, LOAD, zlib.crc32(payload), 1)
    header += struct.pack('<I', zlib.crc32(header))
    return header.ljust(offset, b'\xff') + bytes(payload).ljust(padded, b'\0')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('input', type=Path, help='raw firmware linked at 0x10000000')
    parser.add_argument('output', type=Path, help='PRD1 slot image')
    parser.add_argument('--version', type=lambda s: int(s, 0), default=1, help='unsigned firmware version (default 1)')
    parser.add_argument('--product', type=lambda s: int(s, 0), default=0x42, help='product code (sample accepts 0x42)')
    parser.add_argument('--block', type=lambda s: int(s, 0), default=2, help='first payload block, 512 bytes each (default 2)')
    args = parser.parse_args()
    try:
        if args.output.exists() and args.input.samefile(args.output):
            parser.error('input and output must be different files')
        with args.input.open('rb') as src:
            payload = src.read(CODE_RAM_SIZE + 1)
        image = pack(payload, version=args.version, product=args.product, block=args.block)
        args.output.write_bytes(image)
    except (OSError, ValueError) as exc:
        parser.error(str(exc))


if __name__ == '__main__':
    main()
