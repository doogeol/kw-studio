#!/usr/bin/env python3
"""kw-rom: turns the raw image of the linker into rom.bin.

usage: romfix.py IN.bin OUT.bin --size 0x4000

Checks that IN has exactly the size of the ROM and ends with the end record of subsys/boot/rom_main.c, writes the CRC into the
record and the result to OUT. The end record is the last 16 bytes, four little-endian words: magic 0x4D4F524B, chip id
<< 16 | ROM version, ROM size, CRC-32 (as zlib) of all bytes before the CRC word. It serves the verification of a mask
and the production test; the ROM itself never reads it. Exit code 1 and no OUT when something does not fit."""
import argparse
import struct
import sys
import zlib

MAGIC = 0x4D4F524B


def fix(data, size):
    """The finished image as bytes; ValueError says what does not fit."""
    if len(data) != size:
        raise ValueError('the image has %d bytes, the ROM %d' % (len(data), size))
    magic, chip, rec_size, crc = struct.unpack('<4I', data[-16:])
    if magic != MAGIC:
        raise ValueError('no end record in the last 16 bytes')
    if rec_size != size:
        raise ValueError('the end record says %d bytes, the ROM has %d' % (rec_size, size))
    if chip >> 16 in (0, 0xFFFF) or not chip & 0xFFFF:
        raise ValueError('chip id 0x%04X, ROM version %d in the end record: not allowed' % (chip >> 16, chip & 0xFFFF))
    if crc:
        raise ValueError('the CRC word is not 0: was this image finished before?')
    return data[:-4] + struct.pack('<I', zlib.crc32(data[:-4]))


def main():
    p = argparse.ArgumentParser(description='Checks the size of a ROM image and writes the CRC of its end record.')
    p.add_argument('infile')
    p.add_argument('outfile')
    p.add_argument('--size', type=lambda s: int(s, 0), required=True, help='size of the ROM in bytes')
    a = p.parse_args()
    with open(a.infile, 'rb') as f:
        data = f.read()
    try:
        data = fix(data, a.size)
    except ValueError as e:
        sys.exit('romfix.py: %s: %s' % (a.infile, e))
    with open(a.outfile, 'wb') as f:
        f.write(data)


if __name__ == '__main__':
    main()
