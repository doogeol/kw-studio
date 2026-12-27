#!/usr/bin/env python3
"""kw-rom: gives an image file to a chip whose ROM waits for one on its recovery stream (contract 3.3).

usage: send_image.py PORT IMAGE [--baud N] [--timeout SECONDS]

PORT is the serial port, for example /dev/ttyUSB0. The ROM asks for every block of 512 bytes with '?' and this program
answers with exactly that block, so neither side needs flow control. At the end the ROM sends 'K' and starts the image,
or 'E' and a reject code. The program may be started before or after the chip: until the first block is sent it ignores
the complaints of a ROM that nobody has answered.

The image runs from RAM; the ROM never writes it to storage. Exit code 0 only after 'K'. Needs a system with termios
(Linux, macOS, BSD)."""
import argparse
import os
import select
import sys
import time

BLOCK = 512
LARGEST = 0x70000                       # a firmware slot: contract 3
                                        # 펌웨어 slot은 규약 3을 따른다
REASONS = {                             # contract 2.3
                                        # 규약 2.3 참고
    0x10: 'a byte did not arrive in time', 0x11: 'no image: wrong magic', 0x12: 'unknown header version',
    0x13: 'header CRC', 0x14: 'neither a BL1 nor a firmware', 0x15: 'needs a feature that this ROM does not have',
    0x16: 'compiled for another CPU', 0x17: 'made for another chip or board',
    0x18: 'does not fit into the RAM of this chip, or entry address outside', 0x19: 'needs a newer ROM',
    0x1A: 'this firmware must be started by a BL1', 0x1B: 'too old: anti-rollback', 0x20: 'the file ended too early',
    0x21: 'payload CRC', 0x22: 'signature refused'}


class Sender:
    """The protocol without a port: feed() takes one byte from the ROM and returns what to send. .result is None until
    the ROM has decided, then 0 for 'K' or the reject code; .asked counts the blocks."""

    def __init__(self, image):
        self.image = image + bytes(-len(image) % BLOCK)
        self.asked, self.result, self.error = 0, None, False

    @property
    def blocks(self):
        return len(self.image) // BLOCK

    def feed(self, byte):
        if self.result is not None:
            return b''
        if self.error:                              # the byte behind 'E'
                                                    # 'E' 다음 바이트
            self.error = False
            if self.asked:                          # else: nobody had answered an earlier '?', the ROM asks again
                                                    # 앞의 '?'에 응답이 없었다면 ROM이 다시 요청한다
                self.result = byte
        elif byte == ord('E'):
            self.error = True
        elif byte == ord('K') and self.asked:
            self.result = 0
        elif byte == ord('?'):
            block = self.image[self.asked * BLOCK:(self.asked + 1) * BLOCK]
            self.asked += bool(block)               # past the end: silence, the ROM answers with 'E' 0x20
                                                    # 끝을 지나면 아무것도 보내지 않는다. ROM은 'E' 0x20으로 응답한다.
            return block
        return b''


def open_port(path, baud):
    import termios
    speed = getattr(termios, 'B%d' % baud, None)
    if speed is None:
        raise ValueError('this system has no speed of %d baud' % baud)
    fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        attributes = termios.tcgetattr(fd)
        attributes[0] = attributes[1] = attributes[3] = 0               # raw: no translation, no echo, no flow control
            # 원시 모드에서는 변환, 에코와 흐름 제어를 사용하지 않는다
        attributes[2] = termios.CS8 | termios.CREAD | termios.CLOCAL    # 8 data bits, no parity, 1 stop bit
            # 데이터 8비트, 패리티 없음, 정지 비트 1개
        attributes[4] = attributes[5] = speed
        termios.tcsetattr(fd, termios.TCSANOW, attributes)
        termios.tcflush(fd, termios.TCIOFLUSH)                          # an old '?' is not a question any more
            # 이전의 '?'는 더 이상 요청이 아니다
    except BaseException:
        os.close(fd)
        raise
    return fd


def write_all(fd, data, deadline):
    while data:
        if not select.select([], [fd], [], max(0, deadline - time.monotonic()))[1]:
            raise TimeoutError('the port does not take data')
        data = data[os.write(fd, data):]


def transfer(fd, sender, timeout, say=lambda text: None):
    """Serves the ROM until it has decided; TimeoutError when it is silent for `timeout` seconds."""
    while sender.result is None:
        deadline = time.monotonic() + timeout
        if not select.select([fd], [], [], timeout)[0]:
            raise TimeoutError('no byte from the ROM for %g s (%d of %d blocks sent)' % (
                timeout, sender.asked, sender.blocks))
        received = os.read(fd, 64)
        if not received:
            raise OSError('the port was closed')
        for byte in received:
            answer = sender.feed(byte)
            if answer:
                write_all(fd, answer, deadline)
                say('\r%d of %d blocks' % (sender.asked, sender.blocks))
    return sender.result


def main():
    p = argparse.ArgumentParser(description='Sends an image to the recovery stream of the ROM.')
    p.add_argument('port')
    p.add_argument('image')
    p.add_argument('--baud', type=int, default=115200, help='line speed of the chip (default 115200); always 8N1')
    p.add_argument('--timeout', type=float, default=30, help='seconds of silence after which to give up (default 30)')
    a = p.parse_args()
    try:
        with open(a.image, 'rb') as f:
            image = f.read(LARGEST + 1)
        if not image or len(image) > LARGEST:
            sys.exit('send_image.py: %s: an image file has 1 to %d bytes' % (a.image, LARGEST))
        fd = open_port(a.port, a.baud)
        try:
            result = transfer(fd, Sender(image), a.timeout, lambda text: print(text, end='', file=sys.stderr, flush=True))
        finally:
            os.close(fd)
            print(file=sys.stderr)
    except (OSError, ValueError, ImportError) as error:         # TimeoutError is an OSError
                                                                # TimeoutError는 OSError의 일종이다
        sys.exit('send_image.py: %s' % error)
    if result:
        print('E 0x%02X: %s' % (result, REASONS.get(result, 'unknown reject code')))
        sys.exit(1)
    print('K: the image was accepted and starts')


if __name__ == '__main__':
    main()
