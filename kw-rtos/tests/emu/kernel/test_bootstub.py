#!/usr/bin/env python3
"""scripts/kwemu/bootstub.py against the byte vectors of the boot contract (tests/subsys/boot/vectors.h) and against
tests/target/kernel/stub.S, the program that does the same at address 0.

  test_bootstub.py STUB FIRMWARE"""
import os
import re
import sys
import unittest

from kwrun import HERE, Board, Image, bootstub

STUB, FIRMWARE = sys.argv[1:3] if len(sys.argv) >= 3 else (None, None)


def vectors():
    with open(os.path.join(HERE, '..', '..', 'subsys', 'boot', 'vectors.h'), encoding='utf-8') as f:
        return {n: bytes(int(x, 0) for x in re.findall(r'0x\w+', body))
                for n, body in re.findall(r'vector_(\w+)\[\d+\] = \{([^}]*)\}', f.read())}


class Block(unittest.TestCase):
    def setUp(self):
        self.board = Board(STUB, Image(FIRMWARE), direct=True)
        self.share = self.board.share

    def request(self, given, reason=bootstub.SOFTWARE):
        """(request, flags of the block) after a start that has found `given`."""
        self.board.write_bytes(self.share + bootstub.REQUEST, given)
        self.board.start(reason)
        return self.board.read_bytes(self.share + bootstub.REQUEST, 12), self.board.read8(self.share + 15)

    def test_information(self):
        """The writer gives the bytes of the contract, CRC included."""
        v = vectors()
        for name in ('i1', 'i2', 'i3'):
            fields = {n: int.from_bytes(v[name][at:at + size], 'little') for n, (at, size) in bootstub.FIELDS.items() if n != 'crc'}
            bootstub.write_info(self.board, self.share, **fields)
            self.assertEqual(self.board.read_bytes(self.share + 4, 32), v[name], name)

    def test_request(self):
        v = vectors()
        self.assertEqual(self.request(v['r1']), (v['r1_seen'], 1))
        self.assertEqual(self.request(v['r1_seen']), (v['r1_seen'], 0))         # nothing left for the ROM
            # ROM에 남은 것이 없다.
        self.assertEqual(self.request(v['r3']), (v['r3_seen'], 1))
        self.assertEqual(self.request(v['r2']), (bytes(4) + v['r2'][4:], 0))    # not valid
            # 유효하지 않다.
        self.assertEqual(self.request(v['r1'], bootstub.POWER_ON), (bytes(12), 0))

    def test_same_as_the_program(self):
        """Relay word, information block and registers of core 0 when the image begins."""
        stub = Board(STUB, Image(FIRMWARE))
        self.assertEqual(stub.run(100_000, until=stub.fw.symbol('kw_reset')), 'until')
        self.assertEqual(self.board.read_bytes(self.share, 36), stub.read_bytes(stub.share, 36))
        self.assertEqual(self.board.cores[0].regs[:2], stub.cores[0].regs[:2])
        self.assertEqual(self.board.cores[0].regs[1], bootstub.JUMP_MAGIC)

    def test_no_firmware(self):
        self.board.elfs.clear()
        with self.assertRaisesRegex(ValueError, '__kw_boot_share'):
            bootstub.prepare(self.board, 1, bootstub.POWER_ON)


if __name__ == '__main__':
    if FIRMWARE is None:
        sys.exit(__doc__)
    unittest.main(argv=sys.argv[:1])
