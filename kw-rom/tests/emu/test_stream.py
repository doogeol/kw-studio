#!/usr/bin/env python3
"""kw-rom: recovery over the UART with real byte timing and a receiver that holds one byte (contract 3.3; machine code on
the simulator). The other end of the line is the class Sender of scripts/send_image.py.

usage: test_stream.py rom.elf numbers.txt image.bin"""
from bench import FLAG_REQUEST, HOW_STREAM, NotHere, arrived, expect, main
from devices import STREAM
from send_image import Sender


DEAD_MEDIA_MS = 500                     # contract 4.1: then the stream. A silent eMMC costs its ramp and 50 tries
                                        # 규약 4.1에 따라 다음은 스트림이다. 응답 없는 eMMC에는 전원 상승 시간과 시도 50회가 든다.


class Files:
    """Sends one image file after the other: the next one when the ROM has refused the one before."""

    def __init__(self, *files):
        self.senders = [Sender(f) for f in files]
        self.now, self.refused = self.senders.pop(0), []

    def feed(self, byte):
        answer = self.now.feed(byte)
        if self.now.result and self.senders:
            self.refused.append(self.now.result)
            self.now = self.senders.pop(0)
        return answer


def stream(b):
    """S6: a recovery request: a damaged file is refused, the next one starts; then a device with nothing in storage, and one
    whose SPI controller has no clock and whose eMMC is missing."""
    if not b.chip.KW_DT_BOOT_STREAM:
        raise NotHere('this board has no recovery stream')
    good = b.make.bl1(77, size=1500)
    line = Files(good.damaged(24).file, good.file)
    rig = b.rig(sender=line)
    rig.install(b.medium, 1, b.make.bl1(1, confirmed=True))         # must not be touched: the request says stream
        # 요청에 스트림이 지정돼 있으므로 접근하면 안 된다
    rig.request(0x10)
    rig.boot(8)
    arrived(rig, good, medium=STREAM, bl1_slot=0, bl1_how=HOW_STREAM, flags=FLAG_REQUEST, reject=(0,) * 4)
    expect('commands to the eMMC', rig.emmc.log if rig.emmc else [], [])
    expect('commands to the NOR', rig.nor.codes if rig.nor else [], [])
    expect('refused files', line.refused, [0x13])
    expect('blocks asked for', line.now.asked, len(good.file) // 512)
    expect('what the ROM sent', bytes(rig.uart.output), b'?E\x13' + b'?' * line.now.asked + b'K')
    expect('stray writes', rig.stray_writes(good), [])
    seconds = rig.m.steps / b.chip.KW_DT_RESET_HZ

    firmware = b.make.firmware(78, size=600)
    second = b.rig(sender=Files(firmware.file))
    second.boot(8)
    arrived(second, firmware, medium=STREAM, fw_slot=0, fw_how=HOW_STREAM, reject=(0x11,) * 4)
    expect('bytes lost by the receiver', (rig.uart.lost, second.uart.lost), (0, 0))
    text = '%d blocks in %.2f s, no byte lost; refused file: E 0x13; empty storage: stream' % (line.now.asked, seconds)
    if not b.chip.KW_DT_BOOT_NOR:
        return text
    third = b.rig(sender=Files(firmware.file))
    third.nor.clocked = lambda: False                   # reads 0: "byte not finished", and in a status "not busy"
                                                        # 읽으면 0이다. 바이트는 미완료, 상태에서는 busy가 아님을 뜻한다.
    if third.emmc:
        third.emmc.absent = True
    third.boot(8)
    arrived(third, firmware, medium=STREAM, fw_slot=0, fw_how=HOW_STREAM, reject=(0,) * 4)
    ms = third.uart.first_use * 1000 / b.chip.KW_DT_RESET_HZ
    if ms > DEAD_MEDIA_MS:
        raise AssertionError('two dead media keep the stream waiting for %.0f ms' % ms)
    return text + '; dead media: stream after %.0f ms' % ms


if __name__ == '__main__':
    main(__doc__, stream)
