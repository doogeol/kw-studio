"""The checks of the build themselves: each one accepts what is right and fails on a planted violation.

usage: test_checks.py [CMAKE]       CMAKE = the cmake program, for the tests of cmake/chain.cmake
"""
import fnmatch
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
sys.path[:0] = [HERE, os.path.join(ROOT, 'tools')]
import check_insn                                               # noqa: E402
import check_names                                              # noqa: E402
import check_size                                               # noqa: E402
from bl1img import ImageError                                   # noqa: E402
from elfmake import make_elf                                    # noqa: E402

CMAKE = shutil.which('cmake')


class Size(unittest.TestCase):
    MAP = '''Memory Configuration

Name             Origin             Length             Attributes
LOAD             0x1001c000         0x00004000         xrw
DATA             0x2000f000         0x00001000         rw

Linker script and memory map

.text           0x1001c000       0x54
                0x1001c000                        __bl1_start = .
 *(.vectors)
 .vectors       0x1001c000       0x40 CMakeFiles/bl1.dir/src/arm/start.S.obj
 .text.a_function_with_a_long_name
                0x1001c040        0x6 CMakeFiles/bl1.dir/src/nor.c.obj
 *fill*         0x1001c046        0x2 
 .text.unused   0x1001c048        0x0 CMakeFiles/bl1.dir/src/nor.c.obj
 .rodata.x      0x1001c048        0xc CMakeFiles/bl1.dir/chips/some_chip/clock.c.obj
                0x1001c054                        . = ALIGN (0x4)
                0x1001c054                        __bl1_end = .

.bss            0x2000f000        0x8
                0x2000f000                        __bss_start = .
 .bss.x         0x2000f000        0x8 CMakeFiles/bl1.dir/src/nor.c.obj
                0x2000f008                        __bss_end = .
'''
    BUDGET = 'entry 64 src/*/start.S  # comment\nnor 6 src/nor.c\nchip-board 12 chips/* boards/*\n'

    def errors(self, map_text=MAP, budget=BUDGET, gate=0x54, limit=None):
        return check_size.check(map_text, budget, gate, limit)[1]

    def test_right(self):
        self.assertEqual(self.errors(), [])

    def test_violations(self):
        def one(text, **kw):
            errors = self.errors(**kw)
            self.assertEqual(len(errors), 1, errors)
            self.assertIn(text, errors[0])
        one('nor takes 6 bytes', budget=self.BUDGET.replace('nor 6', 'nor 5'))
        one('the gate is 83', gate=0x53)
        one('the loader area 80', limit=0x50)
        one('the loader area 80', map_text=self.MAP.replace('0x00004000', '0x00000050'))
        one('belongs to no part', budget=self.BUDGET.replace('src/nor.c', 'src/nand.c'))
        one('belongs to nor and chip-board', budget=self.BUDGET.replace('chips/*', 'chips/* src/nor.c'))
        one('the map lists', map_text=self.MAP.replace(' *fill* ', ' (fill) '))

    def test_budget_of_the_project(self):
        with open(os.path.join(ROOT, 'tools', 'budget.txt')) as f:
            budget = check_size.read_budget(f.read())
        self.assertLessEqual(sum(b for _, b, _ in budget), 8192)
        for folder in ('src', os.path.join('src', 'arm'), os.path.join('src', 'riscv')):
            for name in os.listdir(os.path.join(ROOT, folder)):
                if name.endswith(('.c', '.S')):
                    path = os.path.join(folder, name).replace(os.sep, '/')
                    self.assertEqual(sum(any(fnmatch.fnmatch(path, p) for p in patterns) for _, _, patterns in budget), 1, path)


class Instructions(unittest.TestCase):
    def errors(self, arch, *halfwords, symbols=()):
        code = struct.pack('<%dH' % len(halfwords), *halfwords)
        machine, mark = (243, '$x') if arch == 'rv32' else (40, '$t')
        return check_insn.check(make_elf([('.text', 0x1000, code, 6)], [(mark, 0x1000, 0)] + list(symbols), machine), arch)[1]

    def test_right(self):
        self.assertEqual(self.errors('v6m', 0x4770, 0xF000, 0xF801, 0xF380, 0x8808, 0xF3EF, 0x8010, 0xF3BF, 0x8F4F,
                                     0xF3BF, 0x8F5F, 0xF3BF, 0x8F6F, 0xB672), [])                   # cpsid i
        self.assertEqual(self.errors('v7m', 0xE92D, 0x4FF0, 0xF8D3, 0x2000, 0xFBB0, 0xF0F1), [])    # push.w, ldr.w, udiv
        self.assertEqual(self.errors('rv32', 0x2573, 0x3050, 0x8082), [])                           # csrr a0, mtvec; ret

    def test_forbidden_on_every_cortex_m(self):
        for arch in ('v6m', 'v7m'):
            for name, code in (('SVC', [0xDF00]), ('BKPT', [0xBEAB]), ('WFI', [0xBF30]), ('WFE', [0xBF20]), ('CPSIE', [0xB662]),
                               ('CPSIE', [0xB661]), ('MSR', [0xF380, 0x8810]), ('MSR', [0xF381, 0x8814]), ('WFI', [0xF3AF, 0x8003])):
                errors = self.errors(arch, 0x4770, *code)
                self.assertEqual(len(errors), 1, (arch, name))
                self.assertIn(name, errors[0])
                self.assertIn('0x00001002', errors[0])

    def test_missing_instructions(self):
        for code in ((0xF8D3, 0x2000), (0xFBB0, 0xF0F1), (0xE92D, 0x4FF0), (0xF44F, 0x7000), (0xF000, 0x8001)):
            self.assertIn('no ARMv6-M', self.errors('v6m', *code)[0])                               # b.w too
        for code in ((0xEE00, 0x0A10), (0xED2D, 0x8B02)):                                           # vmov, vpush
            self.assertIn('FPU', self.errors('v7m', *code)[0])

    def test_riscv(self):
        for word in (0x00000073, 0x00100073, 0x10500073, 0x30200073, 0x30046073, 0x30429073):       # ... csrsi mstatus; csrw mie
            self.assertEqual(len(self.errors('rv32', word & 0xFFFF, word >> 16)), 1, hex(word))
        self.assertEqual(len(self.errors('rv32', 0x9002)), 1)

    def test_library_function(self):
        self.assertIn('__aeabi_uidiv', self.errors('v6m', 0x4770, symbols=[('__aeabi_uidiv', 0x1001, 0)])[0])

    def test_data_is_not_code(self):
        self.assertEqual(self.errors('v6m', 0x4770, 0xDF00, symbols=[('$d', 0x1002, 0)]), [])
        self.assertEqual(len(self.errors('v6m', 0x4770, 0xDF00, 0xDF00, symbols=[('$d', 0x1002, 0), ('$t', 0x1004, 0)])), 1)

    def test_never_silent(self):
        for sections, symbols in (([('.text', 0, b'pG', 6)], []), ([('.text', 0, b'\0\xf0', 6)], [('$t', 0, 0)])):
            with self.assertRaises(ImageError):
                check_insn.check(make_elf(sections, symbols), 'v6m')
        self.assertTrue(check_insn.check(make_elf([('.data', 0, b'pG', 2)]), 'v6m')[1])
        with self.assertRaises(ImageError):
            check_insn.check(make_elf([('.text', 0, b'pG', 6)], [('$t', 0, 0)]), 'rv32')


class Names(unittest.TestCase):
    """Every violation is planted into a copy of the real sources."""

    def errors(self, path=None, old=None, new=None):
        with tempfile.TemporaryDirectory() as d:
            for top in ('src', 'chips', 'boards'):
                shutil.copytree(os.path.join(ROOT, top), os.path.join(d, top))
            if path:
                full = os.path.join(d, path)
                text = ''
                if old is not None:
                    with open(full) as f:
                        text = f.read()
                    self.assertIn(old, text)
                os.makedirs(os.path.dirname(full), exist_ok=True)
                with open(full, 'w') as f:
                    f.write(text.replace(old, new, 1) if old is not None else new)
            return check_names.check(d)[1]

    def test_right(self):
        self.assertEqual(self.errors(), [])

    def test_violations(self):
        inc = '#include "bl1.h"\n'
        cases = (
            ('of a chip or board', 'src/nor.c', inc, '/* as on kwc1 */\n' + inc),
            ('of a chip or board', 'src/arm/bl1.ld', 'MEMORY', '/* KWB1N */ MEMORY'),
            ('compares a chip', 'src/bl1_main.c', 'hz = chip_clock_init();', 'hz = bl1_chip == 5 ? 1 : 0;'),
            ('compares a chip', 'src/bl1_main.c', inc, inc + '#if KW_CHIP_ID\n#endif\n'),
            ('compares a chip', 'src/bl1_dev.c', inc, inc + '#if 1 && \\\n    KW_BOARD_ID\n#endif\n'),
            ('compares a chip', 'src/bl1_dev.c', 'dev_medium = (uint8_t)m;', 'if (board_id() == 1) m = 3;'),
            ('compares a chip', 'src/bl1_image.c', '    c->rank = 0;', '    if (c->h.ids[0].board) return 0;'),
            ('compares a chip', 'chips/kwc1/clock.c', '    CW(0, 1);', '    if (KW_CHIP_ID > 3) CW(0, 1);'),
            ('write <chip.h>', 'chips/kwc1/clock.c', '#include <bl1.h>', '#include "chip.h"\n#include <bl1.h>'),
            ('write <chip.h>', 'chips/kwc1/clock.c', '#include <bl1.h>', '#include "../kwc1/chip.h"\n#include <bl1.h>'),
            ('write <board.h>', 'src/bl1.h', '#include <board.h>', '# include "board.h"'),
            ('write <hooks.h>', 'chips/kwc1/chip.h', '#define KW_CHIP_KWC1_H', '#define KW_CHIP_KWC1_H\n#include "hooks.h"'),
            ('include guard', 'chips/kwc1s/chip.h', 'KW_CHIP_KWC1S_H\n#define KW_CHIP_KWC1S_H', 'KW_CHIP_KWC1_H\n#define KW_CHIP_KWC1_H'),
            ('include guard', 'boards/kwb1/board.h', '#ifndef KW_BOARD_KWB1_H', ''),
            ('no use for CMD35', 'src/emmc_dw.h', '#define HC_CMD17', '#define HC_CMD35     (35u | 0x2140u)\n#define HC_CMD17'),
            ('no use for CMD38', 'src/emmc_sdhci.h', '#define HC_CMD17', '#define HC_CMD38 HC(38, 0x1B, 0)\n#define HC_CMD17'),
            ('begin with the index 13', 'src/emmc_dw.h', '(13u |', '(38u |'),
            ('begin with the index 7', 'src/emmc_sdhci.h', 'HC(7,', 'HC(36,'),
            ('write command outside', 'src/bl1_dev.c', inc, inc + 'const int x = HC_CMD24;\n'),
            ('write command outside', 'src/emmc_dw.c', 'if (cmd & CMD_DATA)', 'if (cmd == HC_CMD25)'),
            ('eMMC command outside', 'src/bl1_dev.c', '    dev_medium = (uint8_t)m;', '    host_cmd(3, 0, 0);'),
            ('SPI transfer outside', 'src/bl1_dev.c', '    dev_medium = (uint8_t)m;', '    spi_xfer(0x06);'),
            ('opcode 0x20', 'src/nor.c', 'op(0x99)', 'op(0x20)'),
            ('opcode 0xD8', 'src/nor.c', 'spi_xfer(0x03);', 'spi_xfer(0xD8);'),
            ('opcode 0x52', 'src/nor.c', 'spi_xfer(0x05);', 'st = spi_xfer(0x52);'),
            ('opcode 199', 'src/nor.c', 'op(0x66)', 'op(199)'),
            ('opcode len', 'src/nor.c', 'op(0x06)', 'op(len)'),
            ('not followed by the opcode', 'src/nor.c', '    spi_xfer(0x02);', '    len += 0;\n    spi_xfer(0x02);'),
        )
        for text, path, old, new in cases:
            errors = self.errors(path, old, new)
            self.assertTrue(errors and all(text in e for e in errors), (path, new, errors))

    def test_new_files_are_seen(self):
        self.assertTrue(self.errors('chips/kwc1/extra/other.c', None, '#include "chip.h"\n'))

    def test_empty_folder(self):
        with tempfile.TemporaryDirectory() as d:
            for top in ('src', 'chips', 'boards'):
                os.mkdir(os.path.join(d, top))
            self.assertTrue(check_names.check(d)[1])


class Chain(unittest.TestCase):
    """cmake/chain.cmake with small trees of chips and boards."""

    def config(self, chips, boards, chip='a', board='x', drivers=('ph_spi', 'ph_uart')):
        """(exit status, output) of kw_config(); chips and boards: {name: lines of its cmake file}; drivers: files of src/"""
        with tempfile.TemporaryDirectory() as d:
            os.mkdir(os.path.join(d, 'src'))
            for name in drivers:
                open(os.path.join(d, 'src', name + '.c'), 'w').close()
            for kind, tree in (('chip', chips), ('board', boards)):
                for name, lines in tree.items():
                    folder = os.path.join(d, kind + 's', name)
                    os.makedirs(folder)
                    open(os.path.join(folder, kind + '.h'), 'w').close()
                    with open(os.path.join(folder, kind + '.cmake'), 'w') as f:
                        f.write(lines)
            script = os.path.join(d, 'run.cmake')
            with open(script, 'w') as f:
                f.write('cmake_minimum_required(VERSION 3.21)\nset(KW_CHAIN_ROOT "%s")\ninclude("%s/cmake/chain.cmake")\nkw_config(T %s %s)\n'
                        'foreach(v INCLUDES SOURCES CPU ARCH EMMC_HOST CHIPS DRIVERS)\n  message("${v}=${T_${v}}")\nendforeach()\n'
                        % (d.replace('\\', '/'), ROOT.replace('\\', '/'), chip, board))
            r = subprocess.run([CMAKE, '-P', script], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60)
            return r.returncode, r.stdout.decode().replace(d.replace('\\', '/') + '/', '')

    ROOT_CHIP = 'set(KW_ARCH arm)\nset(KW_CPU c0)\nset(KW_EMMC_HOST dw)\nset(KW_SPI ph)\nset(KW_UART ph)\nset(KW_CHIP_SOURCES f.c)\n'

    def test_derived_before_base(self):
        status, text = self.config({'a': 'set(KW_CHIP_BASE b)\nset(KW_EMMC_HOST sdhci)', 'b': 'set(KW_CHIP_BASE c)\nset(KW_CHIP_SOURCES g.c)',
                                    'c': self.ROOT_CHIP}, {'x': 'set(KW_BOARD_BASE y)', 'y': ''})
        self.assertEqual((status, text.split('\n')[:7]),
                         (0, ['INCLUDES=boards/x;boards/y;chips/a;chips/b;chips/c', 'SOURCES=chips/c/f.c;chips/b/g.c', 'CPU=c0',
                              'ARCH=arm', 'EMMC_HOST=sdhci', 'CHIPS=a;b;c',
                              'DRIVERS=src/emmc_sdhci.c;src/ph_spi.c;src/ph_uart.c']))

    def test_drivers(self):
        """A derived chip names another driver of the project, or brings its own; the other controllers stay inherited."""
        for line, drivers in (('set(KW_SPI fast)', 'src/emmc_dw.c;src/fast_spi.c;src/ph_uart.c'),
                              ('set(KW_SPI chip)', 'src/emmc_dw.c;src/ph_uart.c'),
                              ('set(KW_UART chip)', 'src/emmc_dw.c;src/ph_spi.c')):
            status, text = self.config({'a': 'set(KW_CHIP_BASE b)\n' + line, 'b': self.ROOT_CHIP}, {'x': ''},
                                       drivers=('ph_spi', 'ph_uart', 'fast_spi'))
            self.assertEqual((status, text.split('\n')[6]), (0, 'DRIVERS=' + drivers), line)

    def test_violations(self):
        base = {'a': self.ROOT_CHIP}
        for text, chips, boards, more in (
                ('unknown chip "nope"', base, {'x': ''}, {'chip': 'nope'}),
                ('unknown board "nope"', base, {'x': ''}, {'board': 'nope'}),
                ('unknown chip "gone"', {'a': 'set(KW_CHIP_BASE gone)'}, {'x': ''}, {}),
                ('unknown chip "../a"', base, {'x': ''}, {'chip': '../a'}),
                ('derived from itself', {'a': 'set(KW_CHIP_BASE b)', 'b': 'set(KW_CHIP_BASE a)'}, {'x': ''}, {}),
                ('derived from itself', base, {'x': 'set(KW_BOARD_BASE x)'}, {}),
                ('at most three levels', {'a': 'set(KW_CHIP_BASE b)', 'b': 'set(KW_CHIP_BASE c)', 'c': 'set(KW_CHIP_BASE d)',
                                          'd': self.ROOT_CHIP}, {'x': ''}, {}),
                ('sets KW_CPU', {'a': 'set(KW_ARCH arm)\nset(KW_EMMC_HOST dw)'}, {'x': ''}, {}),
                ('sets KW_SPI', {'a': self.ROOT_CHIP.replace('set(KW_SPI ph)', '')}, {'x': ''}, {}),
                ('KW_UART "usb" is neither', {'a': self.ROOT_CHIP.replace('UART ph', 'UART usb')}, {'x': ''}, {}),
                ('dw or sdhci', {'a': self.ROOT_CHIP.replace('dw', 'usb')}, {'x': ''}, {})):
            status, out = self.config(chips, boards, **more)
            self.assertNotEqual(status, 0, text)
            self.assertIn(text, ' '.join(out.split()))


if __name__ == '__main__':
    if len(sys.argv) > 1:
        CMAKE = sys.argv.pop(1)
    unittest.main()
