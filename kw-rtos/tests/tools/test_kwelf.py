import os
import shutil
import struct
import subprocess
import unittest

from elfbuild import build
from tooltest import ToolTest
from kwelf import SHN_UNDEF, Elf, ElfError, read_archive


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
            # 부분과 범위의 길이
            damaged = bytearray(whole)
            struct.pack_into('<I', damaged, at, value)
            self.assertRaisesRegex(ElfError, 'damaged ELF file', load(bytes(damaged)).attributes)
        self.assertRaisesRegex(ElfError, 'damaged ELF file', load(whole[:-1] + b'\x86').attributes)
        good = bytearray(build([('.text', 1, 6, 0, 0, bytes(4))], [('f', 1, 4, 0x12, '.text')]))
        struct.pack_into('<H', good, 50, 99)                # index of the section names
                                                            # 섹션 이름의 인덱스
        self.assertRaisesRegex(ElfError, 'damaged ELF file', self.load, bytes(good))

    def member(self, name, body):
        return f'{name:<16}{0:<12}{0:<6}{0:<6}{644:<8}{len(body):<10}`\n'.encode() + body + b'\n' * (len(body) & 1)

    def test_data_instead_of_the_file(self):
        data = build([('.text', 1, 6, 0x100, 0x100, bytes(16))], [('main', 0x101, 4, 0x12, '.text')])
        self.assertEqual(Elf('no/such/file', data).symbol('main'), 0x101)
        self.assertRaisesRegex(ElfError, r'lib.a\(x.o\): not an ELF file', Elf, 'lib.a(x.o)', b'')

    def test_relocations(self):
        symbols = [('f', 1, 4, 0x12, '.text'), ('g', 0, 0, 0x10, None)]
        rel, rela = struct.pack('<4I', 0, 1 << 8 | 2, 8, 2 << 8 | 10), struct.pack('<IIi', 4, 2 << 8 | 49, -8)

        def load(rel=rel, rela=rela):
            data = bytearray(build([('.text', 1, 6, 0, 0, bytes(12)), ('.rel.text', 9, 0, 0, 0, rel), ('.rela.text', 4, 0, 0, 0, rela)], symbols))
            table = struct.unpack_from('<I', data, 32)[0]
            for i in range(struct.unpack_from('<H', data, 48)[0]):          # sh_info: the section to change
                # sh_info는 변경할 섹션이다.
                if struct.unpack_from('<I', data, table + 40 * i + 4)[0] in (4, 9):
                    struct.pack_into('<I', data, table + 40 * i + 28, 1)
            return Elf('x.o', bytes(data))
        got = [(s.name, offset, kind, y.name, y.shndx != SHN_UNDEF, addend) for s, offset, kind, y, addend in load().relocations()]
        self.assertEqual(got, [('.text', 0, 2, 'f', True, None), ('.text', 8, 10, 'g', False, None), ('.text', 4, 49, 'g', False, -8)])
        self.assertEqual(Elf('x', build([('.text', 1, 6, 0, 0, bytes(4))])).relocations(), [])
        for damaged in (load(rel=rel[:-4]), load(rela=rela + bytes(4)), load(rel=struct.pack('<II', 0, 99 << 8 | 2))):
            self.assertRaisesRegex(ElfError, 'x.o: damaged ELF file', damaged.relocations)

    def test_archive(self):
        a, b = (build([('.text', 1, 6, 0, 0, bytes(4))], [(name, 1, 4, 0x12, '.text')]) for name in ('one', 'two'))
        long = 'a_name_of_more_than_16_characters.o'
        head = b'!<arch>\n' + self.member('/', b'index') + self.member('//', f'other.o/\n{long}/\n'.encode())
        good = head + self.member('a.o/', a) + self.member('readme/', b'text') + self.member('/9', b)
        got = read_archive(self.write('lib.a', good))
        self.assertEqual([(name, [s for s in ('one', 'two') if e.symbol(s) == 1]) for name, e in got], [('a.o', ['one']), (long, ['two'])])
        self.assertEqual(read_archive(self.write('lib.a', good[:8])), [])
        size = len(head) + 48
        for data, text in ((b'', 'not an archive'), (a, 'not an archive'), (good[:-3], 'damaged archive'), (good + b'x', 'damaged archive'),
                           (good[:size] + b'-60       ' + good[size + 10:], 'damaged archive'),         # would never end
                               # 끝나지 않게 된다.
                           (good[:size] + b'x         ' + good[size + 10:], 'damaged archive'),
                           (head + self.member('a.o/', a[:60]), r'lib.a\(a.o\): truncated')):
            with self.subTest(text):
                self.assertRaisesRegex(ElfError, text, read_archive, self.write('lib.a', data))

    def test_archive_and_relocations_against_binutils(self):
        if not shutil.which('arm-none-eabi-gcc'):
            self.skipTest('no arm-none-eabi-gcc')
        names = ['a.o', 'a_name_of_more_than_16_characters.o']
        self.write('a.c', 'extern int d; int f(int i); int f(int i) { return d + f(i - 1) + 1; }\n')
        for name in names:
            subprocess.run(['arm-none-eabi-gcc', '-mcpu=cortex-m3', '-mthumb', '-Os', '-c', self.path('a.c'), '-o', self.path(name)], check=True)
        subprocess.run(['arm-none-eabi-ar', 'rcs', self.path('lib.a'), *map(self.path, names)], check=True)
        members = read_archive(self.path('lib.a'))
        self.assertEqual([name for name, _ in members], names)
        listed = subprocess.run(['arm-none-eabi-readelf', '-rW', self.path('a.o')], capture_output=True, text=True, check=True).stdout
        want = [(int(x[0], 16), int(x[1], 16) & 0xFF) for x in map(str.split, listed.split('\n')) if len(x) >= 5 and x[2].startswith('R_ARM')]
        self.assertGreater(len(want), 1)
        for _, e in members:
            self.assertEqual([(offset, kind) for _, offset, kind, _, _ in e.relocations()], want)
            self.assertIn('d', [y.name for *_, y, _ in e.relocations()])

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
