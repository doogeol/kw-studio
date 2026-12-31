#!/usr/bin/env python3
"""Firmware-only ROM. Install valid BL1 images in both slots and send another by UART."""
from bench import FLAG_REQUEST, HOW_CONFIRMED, HOW_STREAM, arrived, expect, main
from devices import NOR, STREAM
import test_product
from test_stream import Files


def product(b):
    """S12: PRD1 wins even when the spare BL1 slot is populated."""
    return test_product.product(b)


def fallback(b):
    """S13: rejected PRD1 must use factory firmware even if a valid BL1 exists."""
    return test_product.fallback(b)


def direct(b):
    """S16: neither a request nor the standard KIMG fallback may select a BL1."""
    fw = b.make.firmware(7, size=1301, confirmed=True)
    for requested in (0, 1, 2):
        for prd in (False, True):
            rig = b.rig()
            rig.install(NOR, 1, b.make.bl1(98, confirmed=True))
            rig.install(NOR, 2, b.make.bl1(99, confirmed=True))
            rig.install(NOR, 4, test_product.pack(fw.payload) if prd else fw)
            if requested:
                rig.request(requested)
            rig.boot()
            arrived(rig, fw, medium=NOR, fw_slot=4, fw_how=HOW_CONFIRMED,
                    flags=FLAG_REQUEST if requested else 0, reject=(0, 0, 0 if prd else 0x11, 1))
            expect('stray writes', rig.stray_writes(fw), [])
    return 'direct PRD1 and KIMG with BL1 slots 1 and 2 populated, including warm requests'


def recovery(b):
    """S17: reject a valid UART BL1 before accepting firmware."""
    fw = b.make.firmware(8, size=1153)
    line = Files(b.make.bl1(7).file, fw.file)
    rig = b.rig(sender=line)
    rig.request(0x10)
    rig.boot(8)
    arrived(rig, fw, medium=STREAM, fw_slot=0, fw_how=HOW_STREAM, flags=FLAG_REQUEST, reject=(0,) * 4)
    expect('rejected BL1 type', line.refused, [0x14])
    expect('no NOR access', rig.nor.codes, [])
    return 'UART rejected BL1 and then ran firmware'


if __name__ == '__main__':
    main(__doc__, product, fallback, direct, recovery)
