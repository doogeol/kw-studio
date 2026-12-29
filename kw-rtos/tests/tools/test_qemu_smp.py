#!/usr/bin/env python3
"""The QEMU SMP runner must reject stale firmware settings and incomplete latency samples."""
import os
import struct
import sys
from types import SimpleNamespace
import unittest

from tooltest import ROOT, ToolTest

sys.path.insert(0, os.path.join(ROOT, 'tests', 'emu', 'qemu'))
import run_qemu_smp as runner  # noqa: E402


class SmpRunner(ToolTest):
    def setUp(self):
        super().setUp()
        self.image = SimpleNamespace(name='sample', load=self.path('sample.bin'),
                                     facts={'KW_DT_IPI_REG_BASE': 0x40001000, 'KW_DT_DATA_RAM_BASE': 0x20000000},
                                     options={'NUM_CORES': 16, 'IRQ_AFFINITY': 1},
                                     elf=SimpleNamespace(symbol=lambda _: 0x20000000, sizes={'times': 32}))

    def test_stale_headers(self):
        runner.check_wiring(self.image)
        self.image.facts['KW_DT_IPI_REG_BASE'] = 0x4000a000
        with self.assertRaisesRegex(ValueError, 'sample.*0x40001000.*0x4000a000'):
            runner.check_wiring(self.image)
        self.image.facts['KW_DT_IPI_REG_BASE'] = 0x40001000
        self.write('gen/devicetree_generated.h', '#define KW_DT_EMU_CONSOLE_IRQ 1\n')
        with self.assertRaisesRegex(ValueError, 'IRQ 0 on CPU 0.*IRQ 1 on CPU 1'):
            runner.check_wiring(self.image)
        self.write('gen/devicetree_generated.h', '#define KW_DT_EMU_CONSOLE_IRQ 0\n')
        self.image.options.update(IRQ_AFFINITY=0, IRQ_CORE=1)
        with self.assertRaisesRegex(ValueError, 'IRQ 0 on CPU 1'):
            runner.check_wiring(self.image)

    def test_groups_and_budget(self):
        ram = struct.pack('<8I', 1, 8, 4, 5, 6, 7, 2, 3)
        wrong, seen = runner.judge(self.image, {'abba': 'times:sem:ipi:8'}, 0, '', ram)
        self.assertFalse(wrong)
        self.assertIn('sem n=4 median=2.5 p95=8 p99=8', seen)
        self.assertIn('ipi n=4 median=5.5 p95=7 p99=7', seen)
        wrong, _ = runner.judge(self.image, {'abba': 'times:sem:ipi:7'}, 0, '', ram)
        self.assertEqual(len(wrong), 1)
        self.assertIn('sem', wrong[0])
        wrong, _ = runner.judge(self.image, {'abba': 'times:sem:ipi'}, 0, '', ram[:-1])
        self.assertTrue(wrong)


if __name__ == '__main__':
    unittest.main()
