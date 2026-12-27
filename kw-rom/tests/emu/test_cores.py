#!/usr/bin/env python3
"""kw-rom: the ROM parks the secondary cores and lets the firmware release them (contract 5.4; machine code on the
simulator).

usage: test_cores.py rom.elf numbers.txt image.bin"""
import struct

from bench import HOW_CONFIRMED, NotHere, arrived, expect, main
from mkimg import RELEASE_CORES

RESULT, GATES, STOP = 0x100, 48, 0x53544F50


def released(rig, first=1):
    """After the program of image.S has run: every core the ROM knows arrived with its number in r0, interrupts masked."""
    c, m = rig.chip, rig.m
    expect('end of the run', m.run(200_000), 'max_steps')
    for n in range(first, c.KW_DT_NUM_CPUS):
        r0, primask = struct.unpack('<II', m.read_bytes(c.KW_DT_DATA_RAM_BASE + RESULT + 8 * n, 8))
        expect('r0 of core %d' % n, r0, n)
        expect('PRIMASK of core %d' % n, primask, 1)
        expect('sleep of core %d in the firmware' % n, m.cores[n].sleeping, 'wfi')


def gates(b):
    """S2: cores 1.. arrive in the firmware with r0 = their number; a core that the ROM does not know stays in the ROM."""
    c = b.chip
    if c.KW_DT_NUM_CPUS < 2:
        raise NotHere('this chip has one core and its ROM no parking code')
    firmware = b.make.firmware(1, confirmed=True, action=RELEASE_CORES)
    for late in (False, True):              # late: the chip holds the other cores in reset until the firmware runs
                                            # 지연 시작이다. 펌웨어가 실행될 때까지 칩이 다른 코어를 리셋 상태로 둔다.
        rig = b.rig(ncores=c.KW_DT_NUM_CPUS + 1)
        rig.install(b.medium, 3, firmware)
        for cpu in rig.m.cores[1:]:
            cpu.halted = late
        rig.boot()
        arrived(rig, firmware, medium=b.medium, fw_slot=3, fw_how=HOW_CONFIRMED)
        expect('stray writes', rig.stray_writes(firmware), [])      # the gates among them: a loader never writes one
            # 그중 게이트에는 로더가 절대 쓰지 않는다
        rig.m.write32(c.KW_DT_DATA_RAM_BASE, 0x12345678)              # a relay word: a late core must not clear it
            # 예외 전달 워드다. 늦게 시작한 코어가 지우면 안 된다.
        for cpu in rig.m.cores[1:]:
            cpu.halted = False
        released(rig)
        expect('relay word', rig.m.read32(c.KW_DT_DATA_RAM_BASE), 0x12345678)
        unknown = rig.m.cores[-1]
        expect('place of the unknown core', rig.m.symbolize(unknown.pc).split('+')[0], 'rom_park')
        gate = c.KW_DT_DATA_RAM_BASE + GATES + 12 * (c.KW_DT_NUM_CPUS - 1)     # where its gate would be
            # 해당 코어의 게이트가 있을 위치
        expect('RAM behind the last gate', rig.m.read_bytes(gate, 12), b'\xA5' * 12)
        rig.m.write32(gate, STOP)
        rig.m.run(1000)
        expect('answer of the unknown core', rig.m.read32(gate + 4), 0xA5A5A5A5)
    return '%d core released, before and after a late reset; core %d stays in the ROM' % (
        c.KW_DT_NUM_CPUS - 1, c.KW_DT_NUM_CPUS)


if __name__ == '__main__':
    main(__doc__, gates)
