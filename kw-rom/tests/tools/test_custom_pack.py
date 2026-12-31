#!/usr/bin/env python3
"""kw-rom: test the custom_m0 board's PRD1 image format independently of the ROM."""
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

BOARD = Path(__file__).resolve().parents[2] / 'boards' / 'custom_m0'
sys.path.insert(0, str(BOARD))
from pack import pack           # noqa: E402


class ProductImage(unittest.TestCase):
    def test_known_bytes(self):
        # IEEE CRC-32 of '123456789' is 0xCBF43926. Neither CRC covers padding.
        header = bytes.fromhex('50524431 4200014B 01000000 02000000 09000000 '
                               '00000010 00000010 2639F4CB 01000000 A10CF84A')
        self.assertEqual(pack(b'123456789'), header + b'\xff' * 984 + b'123456789' + bytes(503))

    def test_bounds(self):
        self.assertEqual(len(pack(bytes(8), block=1, version=0, product=0)), 1024)
        image = pack(bytes(0x20000), block=640, version=0xffffffff, product=0xffff)
        self.assertEqual(len(image), 0x70000)
        self.assertEqual(image[4:16], bytes.fromhex('FFFF014B FFFFFFFF 80020000'))
        self.assertEqual(len(pack(bytes(512), block=895)), 0x70000)

    def test_rejected(self):
        for size, args in [(7, {}), (0x20001, {}), (513, {'block': 895}), (8, {'block': 0}),
                           (8, {'block': -1}), (8, {'block': 0xffffffff}), (8, {'version': -1}),
                           (8, {'version': 1 << 32}), (8, {'product': -1}), (8, {'product': 65536})]:
            with self.subTest(size=size, args=args), self.assertRaises(ValueError):
                pack(bytes(size), **args)

    def test_command(self):
        with tempfile.TemporaryDirectory() as folder:
            source, out = Path(folder) / 'fw.bin', Path(folder) / 'fw.prd'
            raw = bytes(range(256)) * 3
            source.write_bytes(raw)

            def invoke(dest, *args):
                return subprocess.run([sys.executable, '-B', BOARD / 'pack.py', source, dest, *args],
                                      capture_output=True, text=True, timeout=30)

            result = invoke(out, '--block', '0x3', '--version', '0xf', '--product', '67')
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(out.read_bytes(), pack(raw, block=3, version=15, product=67))
            self.assertNotEqual(invoke(source).returncode, 0)
            alias = Path(folder) / 'alias.bin'
            alias.symlink_to(source)
            self.assertNotEqual(invoke(alias).returncode, 0)
            self.assertEqual(source.read_bytes(), raw)
            out.unlink()
            self.assertNotEqual(invoke(out, '--block', '895').returncode, 0)
            self.assertFalse(out.exists())


if __name__ == '__main__':
    unittest.main()
