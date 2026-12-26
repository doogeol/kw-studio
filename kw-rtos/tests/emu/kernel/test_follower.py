#!/usr/bin/env python3
"""The Follower of run_stack.py on made-up traces: which stack belongs to which exception."""
import os
import sys
import unittest
from types import SimpleNamespace

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from run_stack import FRAME, Follower                                           # noqa: E402

TOP, LINE, PENDSV = 0x20001000, 25, 14


def follow(*steps):
    """steps: (exception, pc, bytes below the top)"""
    core = SimpleNamespace(ipsr=0, msp=TOP)
    f = Follower(SimpleNamespace(cores=[core], fw=SimpleNamespace(symbol=lambda name: 0), trace=None), TOP)
    for number, pc, depth in steps:
        core.ipsr, core.msp = number, TOP - depth
        f.step(0, pc, '')
    return f


class Test(unittest.TestCase):
    def test_own_stack(self):
        f = follow((LINE, 0x100, 0), (LINE, 0x102, 168), (LINE, 0x104, 0), (0, 0x10, 0))
        self.assertEqual(f.deepest, {LINE: 168})

    def test_nested(self):
        f = follow((PENDSV, 0x200, 0), (PENDSV, 0x202, 40), (LINE, 0x100, 40 + FRAME), (LINE, 0x102, 40 + FRAME + 168),
                   (LINE, 0x104, 40 + FRAME), (PENDSV, 0x204, 48))
        self.assertEqual(f.deepest, {PENDSV: 48, LINE: 168})

    def test_again_over_the_frame_of_another(self):
        """The line comes again before the first instruction of PendSV: 32 bytes are the frame of that one."""
        f = follow((LINE, 0x100, 0), (LINE, 0x102, 100), (LINE, 0x104, 0), (LINE, 0x100, FRAME), (LINE, 0x102, FRAME + 168),
                   (LINE, 0x104, FRAME), (PENDSV, 0x200, 0), (PENDSV, 0x202, 24))
        self.assertEqual(f.deepest, {LINE: 168, PENDSV: 24})
        self.assertEqual(TOP - f.lowest, FRAME + 168)

    def test_a_handler_that_goes_deeper_is_seen(self):
        f = follow((LINE, 0x100, 0), (LINE, 0x102, 100), (LINE, 0x104, 32), (LINE, 0x106, 200))
        self.assertEqual(f.deepest, {LINE: 200})


if __name__ == '__main__':
    unittest.main()
