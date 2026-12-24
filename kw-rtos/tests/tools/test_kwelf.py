import os
import shutil
import struct
import subprocess
import unittest

from elfbuild import build
from tooltest import ToolTest
from kwelf import Elf, ElfError


class ElfFile(ToolTest):
    def load(self, data):
        return Elf(self.write('x.elf', data))

    def test_load_addresses(self):
        e = self.load(build([('.text', 1, 6, 0x100, 0x100, bytes(16)), ('.data', 1, 3, 0x20000000, 0x110, bytes(8)),
                             ('.bss', 8, 3, 0x20000008, 0x118, 64)], [('main', 0x101, 4, 0x12, '.text'), ('gone', 0, 0, 0x20, None)]))
        self.assertEqual([(s.name, s.addr, s.lma, s.stored) for s in e.sections[1:4]],
                         [('.text', 0x100, 0x100, True), ('.data', 0x20000000, 0x110, True), ('.bss', 0x20000008, 0x20000008, False)])
        self.assertEqual(e.load_range(), (0x100, 0x118))
        self.assertEqual((e.symbol('main'), e.symbol('gone')), (0x101, None))

    def test_overlap(self):
        e = self.load(build([('.a', 1, 2, 0x100, 0x100, bytes(16)), ('.b', 1, 2, 0x200, 0x108, bytes(8))]))
        self.assertRaisesRegex(ElfError, 'load addresses of .a and .b overlap', e.load_range)

    def test_refused(self):
        good = build([('.text', 1, 6, 0, 0, bytes(4))])
        for data in (b'', good[:40], good[:-20], b'MZ' + good[2:], build([], elfclass=2), build([], data=2)):
            self.assertRaises(ElfError, self.load, data)

    def test_damaged(self):
        part = b'aeabi\0' + b'\1' + struct.pack('<I', 7) + bytes((6, 10))
        whole = b'A' + struct.pack('<I', 4 + len(part)) + part
        load = lambda d: self.load(build([('.text', 1, 6, 0, 0, bytes(4)), ('.ARM.attributes', 0x70000003, 0, 0, 0, d)]))
        self.assertEqual(load(whole).attributes(), {6: 10})
        for at, value in ((1, 0), (1, 4), (1, 200), (12, 0), (12, 4), (12, 9), (12, 200)):      # lengths of part and scope
            damaged = bytearray(whole)
            struct.pack_into('<I', damaged, at, value)
            self.assertRaisesRegex(ElfError, 'damaged ELF file', load(bytes(damaged)).attributes)
        self.assertRaisesRegex(ElfError, 'damaged ELF file', load(whole[:-1] + b'\x86').attributes)
        good = bytearray(build([('.text', 1, 6, 0, 0, bytes(4))], [('f', 1, 4, 0x12, '.text')]))
        struct.pack_into('<H', good, 50, 99)                # index of the section names
        self.assertRaisesRegex(ElfError, 'damaged ELF file', self.load, bytes(good))

    def test_against_binutils(self):
        if not shutil.which('arm-none-eabi-gcc'):
            self.skipTest('no arm-none-eabi-gcc')
        self.write('a.c', 'const int t[9] = {1}; int d[5] = {1}; int b[7]; int f(int i); int f(int i) { return t[i] + d[i] + b[i]; }\n')
        for cpu, attrs in (('-mcpu=cortex-m0', {6: 12, 9: 1}), ('-mcpu=cortex-m3', {6: 10, 9: 2}),
                           ('-mcpu=cortex-m4 -mfloat-abi=hard -mfpu=fpv4-sp-d16', {6: 13, 10: 6})):
            subprocess.run(['arm-none-eabi-gcc', *cpu.split(), '-mthumb', '-Os', '-c', self.path('a.c'), '-o', self.path('a.o')], check=True)
            e = Elf(self.path('a.o'))
            size = subprocess.run(['arm-none-eabi-size', self.path('a.o')], capture_output=True, text=True, check=True).stdout.split('\n')[1].split()
            total = [sum(s.size for s in e.sections if s.flags & 2 and pick(s)) for pick in (
                lambda s: s.type != 8 and not s.flags & 1, lambda s: s.type != 8 and s.flags & 1, lambda s: s.type == 8)]
            self.assertEqual(total, [int(x) for x in size[:3]])
            self.assertEqual({k: e.attributes().get(k) for k in attrs}, attrs)


if __name__ == '__main__':
    unittest.main()
