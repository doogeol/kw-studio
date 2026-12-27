#!/usr/bin/env python3
"""kw-rom: exceptions on a CPU without a vector base register go through the ROM to the image (contract 5.5; machine code
on the simulator).

usage: test_relay.py rom.elf numbers.txt image.bin"""
import struct

from bench import HOW_CONFIRMED, arrived, expect, main
from mkimg import RELAY

SVCALL, EXC_RETURN = 11, 0xFFFFFFF9                 # back to Thread mode, main stack
                                                    # 메인 스택을 사용하는 Thread 모드로 복귀


def relay(b):
    """S3: an interrupt line and an SVC reach the image; with the relay word at 0 the ROM answers with a reset."""
    c = b.chip
    expect('KW_DT_VECTOR_RELAY: the CPU of this emulator, a Cortex-M0, has no vector base register', c.KW_DT_VECTOR_RELAY, 1)
    lines = (0, 5, 31)
    for line in lines:
        rig = b.rig()
        entry = rig.elf.symbol('rom_relay')
        expect('vectors 2 to 47', set(struct.unpack('<46I', rig.m.read_bytes(8, 184))), {entry | 1})
        firmware = b.make.firmware(1, confirmed=True, action=RELAY, arg=line)
        rig.install(b.medium, 3, firmware)
        rig.boot()
        arrived(rig, firmware, medium=b.medium, fw_slot=3, fw_how=HOW_CONFIRMED)
        why = rig.m.run(100_000)
        result = struct.unpack('<16I', rig.m.read_bytes(c.KW_DT_DATA_RAM_BASE + 0x100, 64))
        expect('mark of a wrong table entry', result[13], 0)
        expect('exceptions and LR in the handlers', result[:4], (16 + line, EXC_RETURN, SVCALL, EXC_RETURN))
        expect('difference in the interrupted registers', result[14], 0)
        expect('mark before the last SVC', result[15], 1)
        expect('answer of the ROM to an exception with relay word 0', why, 'sysresetreq')
        expect('exception that asked for it', rig.m.cores[0].ipsr, SVCALL)
    return 'lines %s and SVC, LR and registers untouched; relay word 0: reset' % ', '.join(map(str, lines))


if __name__ == '__main__':
    main(__doc__, relay)
