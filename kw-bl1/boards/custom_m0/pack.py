#!/usr/bin/env python3
"""Produce a PRD1 firmware slot for the custom_m0 loader, leaving live loader RAM intact."""
import argparse
from pathlib import Path
import struct
import zlib

ROOM = 0x1c000
BASE = 0x10000000
SLOT = 0x70000


def pack(payload, *, version=1, product=0x42, block=2):
    """Wrap a raw Cortex-M0 binary with vectors at BASE. The slot starts at offset zero."""
    size = len(payload)
    if not 8 <= size <= ROOM:
        raise ValueError('payload must fit below the loader (8..114688 bytes)')
    if not 0 <= product <= 0xffff or not 0 <= version <= 0xffffffff:
        raise ValueError('product must be uint16 and version must be uint32')
    padded = (size + 511) & ~511
    if not 1 <= block <= (SLOT - padded) // 512:
        raise ValueError('payload block outside firmware slot')
    header = struct.pack('<4sHH7I', b'PRD1', product, 0x4b01, version, block, size, BASE, BASE,
                         zlib.crc32(payload), 1)
    header += struct.pack('<I', zlib.crc32(header))
    return header.ljust(block * 512, b'\xff') + bytes(payload).ljust(padded, b'\0')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('input', type=Path)
    parser.add_argument('output', type=Path)
    for option, default in (('version', 1), ('product', 0x42), ('block', 2)):
        parser.add_argument('--' + option, type=lambda value: int(value, 0), default=default)
    args = parser.parse_args()
    try:
        if args.output.exists() and args.input.samefile(args.output):
            parser.error('output would overwrite the firmware input')
        with args.input.open('rb') as f:
            image = pack(f.read(ROOM + 1), version=args.version, product=args.product, block=args.block)
        args.output.write_bytes(image)
    except (ValueError, OSError) as exc:
        parser.error(str(exc))


if __name__ == '__main__':
    main()
