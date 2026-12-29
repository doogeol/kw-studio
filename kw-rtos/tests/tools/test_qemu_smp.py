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

    def test_display_registers_and_wiring(self):
        image = self.image
        image.facts.update(KW_DT_IPI_IRQ_COUNT=16, KW_DT_IPI_IRQ=224, KW_DT_VSYNC_IRQ=3,
                           KW_DT_VSYNC_REG_BASE=0x40010000, KW_DT_VSYNC_REG_SIZE=64,
                           KW_DT_CAPTURE_REG_BASE=0x40010040, KW_DT_CAPTURE_REG_SIZE=64, KW_DT_CAPTURE_IRQ=11,
                           KW_DT_DATA_RAM_SIZE=65536, KW_DT_CODE_RAM_SIZE=131072)
        image.options['CPU_HZ'] = 150000000
        runner.check_wiring(image)
        self.assertNotIn('vblank=', runner.command('qemu', image, 'stub', {}, 0)[2])
        self.assertIn('cpu-hz=150000000,', runner.command('qemu', image, 'stub', {}, 0)[2])
        image.facts.update(KW_DT_VBLANK_REG_BASE=0x40010080, KW_DT_VBLANK_REG_SIZE=128)
        runner.check_wiring(image)
        self.assertIn('frame-irq=on,vblank=on', runner.command('qemu', image, 'stub', {}, 0)[2])
        for field in ('VBLANK_REG_BASE', 'VBLANK_REG_SIZE', 'CAPTURE_IRQ', 'VSYNC_IRQ'):
            key = 'KW_DT_' + field
            image.facts[key] += 1
            with self.assertRaisesRegex(ValueError, field.split('_')[0]):
                runner.check_wiring(image)
            image.facts[key] -= 1
        del image.facts['KW_DT_VSYNC_IRQ'], image.facts['KW_DT_CAPTURE_IRQ']
        with self.assertRaisesRegex(ValueError, 'VSYNC'):
            runner.check_wiring(image)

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
