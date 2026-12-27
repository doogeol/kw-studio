#!/usr/bin/env python3
"""kw-rom: every core runs the RAM guard of the chip before the ROM touches data RAM (machine code on the simulator). On a
chip with ECC or parity a start code without that call would fault at its first read.

usage: test_guard.py rom_guard.elf numbers.txt image.bin

rom_guard.elf is the ROM under test with the guard of guard/kw_soc_asm.inc, which writes the number of its core to a register."""
from bench import HOW_CONFIRMED, arrived, expect, main

MARKS = 0x40050000


class Marks:
    def __init__(self, rig):
        self.rig, self.cores = rig, []

    def power_on_reset(self):
        self.cores = []

    def read(self, addr, size, core):
        self.rig.broken('read of the mark register')

    def write(self, addr, size, value, core):
        c, m = self.rig.chip, self.rig.m
        expect('core number in the guard', (value, (addr - MARKS) // 4), (core, core))
        if not core:                                    # the one core that will write RAM: nothing is written yet
                                                        # RAM에 쓸 유일한 코어다. 아직 아무것도 쓰지 않았다.
            ram = m.read_bytes(c.KW_DT_DATA_RAM_BASE, c.KW_DT_DATA_RAM_SIZE)
            expect('data RAM before the guard of core 0', ram.count(0xA5), len(ram))
        self.cores.append(core)


def guard(b):
    """S11: each core runs the guard once, core 0 before the first write to data RAM, and the start goes on."""
    c = b.chip
    rig = b.rig(ncores=c.KW_DT_NUM_CPUS)
    marks = rig.map(MARKS, 0x100, Marks(rig))
    firmware = b.make.firmware(1, confirmed=True)
    rig.install(b.medium, 3, firmware)
    rig.boot()
    arrived(rig, firmware, medium=b.medium, fw_slot=3, fw_how=HOW_CONFIRMED)
    expect('cores that ran the guard', sorted(marks.cores), list(range(c.KW_DT_NUM_CPUS)))
    return 'guard run once by each of %d cores' % c.KW_DT_NUM_CPUS


if __name__ == '__main__':
    main(__doc__, guard)
