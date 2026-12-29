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
import check_smp_vectors as vectors  # noqa: E402
import planted_smp  # noqa: E402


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

    def test_packet_vectors(self):
        self.image.facts.update(KW_DT_IRQ_LINES=240, KW_DT_IPI_IRQ=224, KW_DT_IPI_IRQ_COUNT=16)
        for cpu in range(1, 16):
            self.image.facts[f'KW_DT_IPI_IRQ_{cpu}'] = 224 + cpu
        syms = {'kw_vectors': 0x400, 'kw_arm_irq_entry': 0x1800, 'kw_arm_ipi_isr': 0x1A01}
        self.image.elf = SimpleNamespace(symbol=syms.get, sizes={'kw_vectors': 1024})
        data = bytes(64) + struct.pack('<240I', *([0x1801] * 224 + [0x1A01] * 16))
        self.assertEqual(vectors.check(self.image, data), ('packet', 240))
        for line in (0, 223, 224, 239):
            broken = bytearray(data)
            broken[64 + line * 4] ^= 1
            with self.assertRaisesRegex(ValueError, f'IRQ {line} '):
                vectors.check(self.image, broken)
        with self.assertRaisesRegex(ValueError, 'short'):
            vectors.check(self.image, data[:-1])
        syms['kw_vectors'] += 256
        with self.assertRaisesRegex(ValueError, 'alignment'):
            vectors.check(self.image, data)
        syms['kw_vectors'] = 0x400
        self.image.facts['KW_DT_IPI_IRQ_15'] = 238
        with self.assertRaisesRegex(ValueError, 'CPU 15'):
            vectors.check(self.image, data)

    def test_legacy_and_single_vectors(self):
        self.image.facts.update(KW_DT_IRQ_LINES=32, KW_DT_IPI_IRQ=31, KW_DT_NUM_IRQS=0)
        syms = {'kw_vectors': 0x100, 'kw_arm_irq_entry': 0x1800, 'kw_arm_ipi_isr': 0x1A00}
        self.image.elf = SimpleNamespace(symbol=syms.get, sizes={'kw_vectors': 192})
        raw = bytes(64) + struct.pack('<32I', *([0x1801] * 31 + [0x1A01]))
        self.assertEqual(vectors.check(self.image, raw), ('legacy', 32))
        with self.assertRaisesRegex(ValueError, 'IRQ 31 '):
            vectors.check(self.image, raw[:-4] + raw[-8:-4])
        self.image.options['NUM_CORES'] = 1
        self.image.elf.sizes['kw_vectors'] = 64
        with self.assertRaisesRegex(ValueError, 'single'):
            vectors.check(self.image, bytes(64))
        del syms['kw_arm_ipi_isr'], syms['kw_arm_irq_entry']
        self.assertEqual(vectors.check(self.image, bytes(64)), ('single', 0))

    def test_lock_witness(self):
        # CPU 3 saw CPU 15 already inside the lock. Owner zero means the lock was free.
        # 3번 코어가 진입할 때 소유자는 15번 코어였다. 소유자 값 0은 빈 잠금이다.
        self.image.elf.sizes['observed_owner'] = 64
        words = [0] * 16
        words[3] = 0x110
        ram = struct.pack('<16I', *words)
        check = planted_smp.lock_witness
        self.assertIn('CPU 3', check(self.image, 0xF061, ram))
        words[3] = 0x200
        self.assertIn('CPU 3', check(self.image, 0xF062, struct.pack('<16I', *words)))
        self.assertIsNone(check(self.image, 0, bytes(64)))
        for why, raw in [('no end within 20 s', ram), ('QEMU: error', ram), (0xF005, ram),
                         (0xF061, b''), (0xF061, bytes(64)), (0xF062, ram), (0, ram)]:
            with self.subTest(why=why, size=len(raw)), self.assertRaises(ValueError):
                check(self.image, why, raw)
        for why, bad in [(0xF061, 0x100), (0xF061, 0x104), (0xF061, 0x111), (0xF062, 0x204)]:
            words[3] = bad
            with self.subTest(code=bad), self.assertRaises(ValueError):
                check(self.image, why, struct.pack('<16I', *words))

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
