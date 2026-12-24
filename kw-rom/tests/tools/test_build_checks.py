#!/usr/bin/env python3
"""kw-rom: tests of the build checks (tools/romfix.py, check_size.py, check_insn.py, check_names.py).

usage: test_build_checks.py --build DIR --cc COMPILER --objdump PROGRAM

DIR is the build directory of a finished ROM: every check must pass on it and must fail on each planted violation.
Violations are planted in copies in a temporary directory; machine code is made with the cross compiler."""
import argparse
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import check_insn       # noqa: E402
import check_names      # noqa: E402
import check_size       # noqa: E402
import romfix           # noqa: E402

ARGS = None


def read(path, mode='r'):
    with open(path, mode) as f:
        return f.read()


class Romfix(unittest.TestCase):
    def setUp(self):
        self.raw = read(os.path.join(ARGS.build, 'rom.raw'), 'rb')

    def refuse(self, data, size, text):
        with self.assertRaisesRegex(ValueError, text):
            romfix.fix(data, size)

    def test_result(self):
        size = len(self.raw)
        out = romfix.fix(self.raw, size)
        self.assertEqual(out, read(os.path.join(ARGS.build, 'rom.bin'), 'rb'))
        self.assertEqual(out[:-4], self.raw[:-4])
        self.assertEqual(struct.unpack('<I', out[-4:])[0], zlib.crc32(out[:-4]))
        self.assertEqual(struct.unpack('<I', out[-16:-12])[0], 0x4D4F524B)

    def test_refused(self):
        size = len(self.raw)
        self.refuse(self.raw[1:], size, 'the ROM')
        self.refuse(self.raw + b'\xff', size, 'the ROM')
        self.refuse(self.raw[:-16] + b'\xff' * 16, size, 'no end record')
        self.refuse(self.raw[16:], size - 16, 'end record says')
        self.refuse(romfix.fix(self.raw, size), size, 'CRC word')


class Size(unittest.TestCase):
    def setUp(self):
        self.map = read(os.path.join(ARGS.build, 'rom.map'))
        self.budget = read(os.path.join(ROOT, 'tools', 'budget.txt'))

    def errors(self, budget=None, limit=16368, gate=None):
        return '\n'.join(check_size.check(self.map, budget or self.budget, limit, gate)[1])

    def test_clean(self):
        self.assertEqual(self.errors(gate=8192), '')

    def test_part(self):
        line = '1024  image '
        self.assertIn(line, self.budget)
        self.assertIn('part "image"', self.errors(self.budget.replace(line, '100   image ')))

    def test_limits(self):
        self.assertIn('the gate is 1000', self.errors(gate=1000))
        self.assertIn('room for 1000', self.errors(limit=1000))

    def test_unclaimed(self):
        budget = self.budget.replace('src/rom_image.c', 'src/other.c')     # a file that every ROM contains
        self.assertIn('belong to no part', self.errors(budget))

    def test_incomplete_map(self):
        lines = self.map.splitlines()
        at = next(i for i, s in enumerate(lines) if s.startswith(' .text.rom_main') and i > lines.index(
            'Linker script and memory map'))
        del lines[at:at + 2]
        with self.assertRaisesRegex(ValueError, 'add up'):
            check_size.check('\n'.join(lines), self.budget, 16368, None)


class Code(unittest.TestCase):
    """Machine code: short pieces of assembly, disassembled as the build does it."""

    def objdump(self, source, cpu, *args):
        with tempfile.TemporaryDirectory() as d:
            src, obj = os.path.join(d, 'x.S'), os.path.join(d, 'x.o')
            with open(src, 'w') as f:
                f.write('.syntax unified\n.thumb\n.text\n.global f\n.thumb_func\nf:\n%s\n' % source)
            subprocess.run([ARGS.cc, '-mcpu=' + cpu, '-mthumb', '-c', src, '-o', obj], check=True)
            return subprocess.run([ARGS.objdump, *args, obj], check=True, capture_output=True, text=True).stdout

    def code(self, source, cpu='cortex-m0', arch='v6m'):
        return check_insn.check_code(self.objdump(source, cpu, '-d'), arch)

    def test_rom(self):
        for args in (('-d',), ('-h', '-t')):
            out = subprocess.run([ARGS.objdump, *args, os.path.join(ARGS.build, 'rom.elf')], check=True,
                                 capture_output=True, text=True).stdout
            if args == ('-d',):
                self.assertEqual(check_insn.check_code(out, 'v7m'), [])
            else:
                self.assertEqual(check_insn.check_symbols(out), [])

    def test_allowed(self):
        self.assertEqual(self.code('cpsid i\ndsb\nisb\ndmb\nmsr msp, r2\nmrs r0, ipsr\nbl f\nldr r0, =0xBE00DF00\nbx lr'), [])

    def test_forbidden_everywhere(self):
        for insn in ('svc 0', 'bkpt 0', 'udf #0', 'wfi', 'cpsie i'):
            for cpu, arch in (('cortex-m0', 'v6m'), ('cortex-m3', 'v7m')):
                with self.subTest(insn=insn, arch=arch):
                    self.assertEqual(len(self.code(insn, cpu, arch)), 1)

    def test_not_on_v6m(self):
        self.assertEqual(len(self.code('msr basepri, r0')), 1)      # the assembler takes this for a Cortex-M0
        for insn in ('movw r0, #1234', 'udiv r0, r0, r1', 'cbz r0, f1\nnop\nf1:', 'it eq\nmoveq r0, r1',
                     'mrs r0, faultmask', 'ldr.w r0, [r1]'):
            with self.subTest(insn=insn):
                self.assertTrue(self.code(insn, 'cortex-m3', 'v6m'))
                self.assertEqual(self.code(insn, 'cortex-m3', 'v7m'), [])

    def test_no_code(self):
        self.assertEqual(check_insn.check_code('', 'v6m'), ['no instruction found'])

    def test_symbols(self):
        out = self.objdump('bx lr\n.global __aeabi_uidiv\n__aeabi_uidiv: bx lr\n.data\n.word 1', 'cortex-m0', '-h', '-t')
        self.assertEqual(len(check_insn.check_symbols(out)), 2)


class Tree(unittest.TestCase):
    """Sources: one change in a copy of src/, chips/, boards/ and the build files."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = self.tmp.name
        for d in ('src', 'chips', 'boards', 'cmake'):
            shutil.copytree(os.path.join(ROOT, d), os.path.join(self.root, d))
        shutil.copy(os.path.join(ROOT, 'CMakeLists.txt'), self.root)

    def tearDown(self):
        self.tmp.cleanup()

    def change(self, path, old, new):
        path = os.path.join(self.root, path)
        text = read(path)
        self.assertIn(old, text)
        with open(path, 'w') as f:
            f.write(text.replace(old, new, 1))

    def names(self):
        return '\n'.join(check_names.check(self.root))

    def media(self):
        return '\n'.join(check_insn.check_sources(os.path.join(self.root, 'src')))


class Names(Tree):
    def test_clean(self):
        self.assertEqual(self.names(), '')

    def test_name(self):
        self.change('src/nor.c', '#include "rom.h"', '#include "rom.h"\n/* only on kwc1 */')
        self.assertIn('contains the name "kwc1"', self.names())

    def test_name_in_build(self):
        self.change('CMakeLists.txt', 'enable_testing()', 'enable_testing()\nif(KW_CHIP STREQUAL "kwc1s")\nendif()')
        self.assertIn('contains the name "kwc1s"', self.names())

    def test_identity(self):
        for code in ('if (KW_CHIP_ID == 0x4B01) spi_init();', 'if (board_id() >\n        1u) spi_init();',
                     'if (SHARE->rom != 1u) spi_init();', 'switch (KW_ROM_VERSION) { default: break; }'):
            with self.subTest(code=code):
                self.tearDown()
                self.setUp()
                self.change('src/nor.c', '    spi_init();', '    ' + code)
                self.assertIn('src/nor.c:', self.names())

    def test_identity_preprocessor(self):
        self.change('src/nor.c', '#include "rom.h"', '#include "rom.h"\n#if KW_CHIP_ID > 5\n#endif')
        self.assertIn('compares an identity', self.names())

    def test_quoted_include(self):
        self.change('src/rom.h', '#include <chip.h>', '#include "chip.h"')
        self.assertIn('angle brackets', self.names())

    def test_quoted_include_in_a_base(self):
        self.change('chips/kwc1/hooks.h', '#define KW_HOOKS_KWC1_H', '#define KW_HOOKS_KWC1_H\n#include "chip.h"')
        self.assertIn('angle brackets', self.names())

    def test_other_base(self):
        self.change('chips/kwc4/chip.h', '"../kwc3/chip.h"', '"../kwc1/chip.h"')
        self.assertIn('chip.cmake names "kwc3"', self.names())

    def test_guard(self):
        for f in ('chips/kwc1s/chip.h', 'boards/kwb1n/board.h', 'chips/kwc3/hooks.h'):
            with self.subTest(file=f):
                self.change(f, '#ifndef KW_', '#ifndef KW_X_')
                self.assertIn('%s: the include guard' % f, self.names())

    def test_date(self):
        self.change('src/rom_main.c', 'uint32_t rom_req;', 'const char built[] = __DATE__;\nuint32_t rom_req;')
        self.assertIn('__DATE__', self.names())


class Media(Tree):
    def test_clean(self):
        self.assertEqual(self.media(), '')

    def test_emmc(self):
        header = '#define HC_CMDX (%du | 0x2740u)\n', '#define HC_CMDX HC(%d, 0x3A, 0)\n'
        for index in range(64):
            for text in header:
                with self.subTest(index=index, text=text):
                    errors, count = check_insn.check_emmc_words('x.h', text % index)
                    self.assertEqual((len(errors), count), (int(index not in (0, 1, 2, 3, 6, 7, 13, 17)), 1))
        for f, line in (('src/emmc_dw.h', '#define HC_CMD27 (27u | 0x2740u)'),
                        ('src/emmc_sdhci.h', '#define HC_CMD25 HC(25, 0x3A, 0)')):
            with self.subTest(file=f):
                self.change(f, '#define HC_CMD17', line + '\n#define HC_CMD17')
                self.assertIn('not one of the commands', self.media())

    def test_emmc_hidden(self):
        self.change('src/emmc_card.c', 'host_cmd(HC_CMD0, 0, 0)', 'host_cmd(24u | 0x2740u, 0, 0)')
        self.assertIn('not a command word', self.media())

    def test_nor_op(self):
        self.change('src/nor.c', 'op(0x99);', 'op(0x99);\n    op(0x06);')
        self.assertIn('opcode 0x06', self.media())

    def test_nor_opcodes(self):
        for opcode in range(256):
            with self.subTest(opcode=opcode):
                errors, _ = check_insn.check_nor('nor.c', 'op(0x%02X);' % opcode)
                self.assertEqual(len(errors), int(opcode not in (0x03, 0x05, 0x66, 0x99, 0xAB)))

    def test_nor_first_byte(self):
        self.change('src/nor.c', 'spi_xfer(0x03);', 'spi_xfer(0x20);')
        self.assertIn('opcode 0x20', self.media())

    def test_nor_hidden(self):
        self.change('src/nor.c', 'spi_xfer(0x03);', 'spi_xfer(len);')
        self.assertIn('no plain number', self.media())


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('--build', required=True)
    p.add_argument('--cc', required=True)
    p.add_argument('--objdump', required=True)
    ARGS, rest = p.parse_known_args()
    unittest.main(argv=[sys.argv[0]] + rest)
