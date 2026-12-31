"""The checks of the build themselves: each one accepts what is right and fails on a planted violation.

usage: test_checks.py [CMAKE]       CMAKE = the cmake program, for the tests of cmake/kw_chain.cmake
"""
import fnmatch
import os
import shutil
import struct
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
sys.path[:0] = [HERE, os.path.join(ROOT, 'scripts')]
import check_insn                                               # noqa: E402
import check_names                                              # noqa: E402
import check_size                                               # noqa: E402
from bl1img import ImageError                                   # noqa: E402
from command import run                                         # noqa: E402
from elfmake import make_elf                                    # noqa: E402

CMAKE = shutil.which('cmake')
TOPS = ('arch', 'boards', 'cmake', 'drivers', 'dts', 'include', 'lib', 'soc', 'subsys')       # what check_names.py reads
    # check_names.py가 읽는 내용


class Size(unittest.TestCase):
    MAP = '''Memory Configuration

Name             Origin             Length             Attributes
LOAD             0x1001c000         0x00004000         xrw
DATA             0x2000f000         0x00001000         rw

Linker script and memory map

.text           0x1001c000       0x54
                0x1001c000                        __bl1_start = .
 *(.vectors)
 .vectors       0x1001c000       0x40 CMakeFiles/bl1.dir/arch/arm/kw_arm_start.S.obj
 .text.a_function_with_a_long_name
                0x1001c040        0x6 CMakeFiles/bl1.dir/drivers/flash/spi_nor.c.obj
 *fill*         0x1001c046        0x2 
 .text.unused   0x1001c048        0x0 CMakeFiles/bl1.dir/drivers/flash/spi_nor.c.obj
 .rodata.x      0x1001c048        0xc CMakeFiles/bl1.dir/soc/some_chip/clock.c.obj
                0x1001c054                        . = ALIGN (0x4)
                0x1001c054                        __bl1_end = .

.bss            0x2000f000        0x8
                0x2000f000                        __bss_start = .
 .bss.x         0x2000f000        0x8 CMakeFiles/bl1.dir/drivers/flash/spi_nor.c.obj
                0x2000f008                        __bss_end = .
'''
    BUDGET = 'entry 64 arch/*/*_start.S  # comment\nnor 6 drivers/flash/spi_nor.c\nhooks 12 soc/*/*.c boards/*/*.c\n'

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
        one('belongs to no part', budget=self.BUDGET.replace('spi_nor.c', 'nand.c'))
        one('belongs to nor and hooks', budget=self.BUDGET.replace('soc/*', 'drivers/flash/* soc/*'))
        one('the map lists', map_text=self.MAP.replace(' *fill* ', ' (fill) '))

    def test_budget_of_the_project(self):
        with open(os.path.join(ROOT, 'scripts', 'budget.txt')) as f:
            budget = check_size.read_budget(f.read())
        self.assertLessEqual(sum(b for _, b, _ in budget), 8192)
        found = 0
        for top in ('arch', 'drivers', 'lib', 'soc', 'boards', 'subsys'):
            for folder, _, names in os.walk(os.path.join(ROOT, top)):
                for name in names:
                    if name.endswith(('.c', '.S')):
                        path = os.path.relpath(os.path.join(folder, name), ROOT).replace(os.sep, '/')
                        self.assertEqual(sum(any(fnmatch.fnmatch(path, p) for p in patterns) for _, _, patterns in budget), 1, path)
                        found += 1
        self.assertGreater(found, 14)


class Instructions(unittest.TestCase):
    def errors(self, arch, *halfwords, symbols=()):
        code = struct.pack('<%dH' % len(halfwords), *halfwords)
        machine, mark = (243, '$x') if arch == 'rv32' else (40, '$t')
        return check_insn.check(make_elf([('.text', 0x1000, code, 6)], [(mark, 0x1000, 0)] + list(symbols), machine), arch)[1]

    def test_right(self):
        self.assertEqual(self.errors('v6m', 0x4770, 0xF000, 0xF801, 0xF380, 0x8808, 0xF3EF, 0x8010, 0xF3BF, 0x8F4F,
                                     0xF3BF, 0x8F5F, 0xF3BF, 0x8F6F, 0xB672), [])                   # cpsid i
                                         # cpsid i 명령
        self.assertEqual(self.errors('v7m', 0xE92D, 0x4FF0, 0xF8D3, 0x2000, 0xFBB0, 0xF0F1), [])    # push.w, ldr.w, udiv
            # push.w, ldr.w, udiv 명령
        self.assertEqual(self.errors('rv32', 0x2573, 0x3050, 0x8082), [])                           # csrr a0, mtvec; ret
            # csrr a0, mtvec 뒤에 ret 실행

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
                # b.w도 포함한다.
        for code in ((0xEE00, 0x0A10), (0xED2D, 0x8B02)):                                           # vmov, vpush
            # vmov, vpush 명령
            self.assertIn('FPU', self.errors('v7m', *code)[0])

    def test_riscv(self):
        for word in (0x00000073, 0x00100073, 0x10500073, 0x30200073, 0x30046073, 0x30429073):       # ... csrsi mstatus; csrw mie
            # 앞선 명령 뒤에 csrsi mstatus와 csrw mie를 실행한다.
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
            for top in TOPS:
                shutil.copytree(os.path.join(ROOT, top), os.path.join(d, top))
            shutil.copy(os.path.join(ROOT, 'CMakeLists.txt'), d)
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

    def test_layer_boundaries(self):
        for path, name in [('subsys/boot/bl1_main.c', 'drivers/serial.h'), ('subsys/stream/stream.c', 'storage.h'),
                           ('drivers/flash/spi_nor.c', 'storage.h'), ('include/kw/drivers/mmc.h', 'bl1.h'),
                           ('subsys/emmc/mmc_core.c', 'storage.h'), ('subsys/storage/bl1_medium.c', 'bl1.h'),
                           ('include/kw/driver.h', 'emmc.h'), ('subsys/boot/bl1_image.c', 'typed.h')]:
            with self.subTest(path=path, header=name):
                errors = self.errors(path, '#include', '#include <kw/%s>\n#include' % name)
                self.assertTrue(any('layer violation' in line for line in errors), errors)

    def test_checked_forwarders(self):
        for api, cls, problem in [('kw_flash_program', 'flash', 'outside of medium_mark'),
                                  ('kw_mmc_write', 'mmc', 'outside of medium_mark'),
                                  ('kw_mmc_host_write512', 'mmc', 'outside of kw_mmc_write'),
                                  ('kw_mmc_host_cmd', 'mmc', 'eMMC command outside'),
                                  ('kw_spi_xfer', 'spi', 'SPI transfer outside'),
                                  ('kw_spi_cs', 'spi', 'SPI transfer outside')]:
            with self.subTest(api=api):
                line = '#define %s(d, ...) %s(KW_HANDLE_ARG(%s, d), __VA_ARGS__)' % (api, api, cls)
                for bad in [line.replace('d), __VA_ARGS__', 'd), 0'), line.replace('ARG(' + cls, 'ARG(serial')]:
                    errors = self.errors('include/kw/typed.h', line, bad)
                    self.assertTrue(any(problem in e for e in errors), errors)

    def test_violations(self):
        inc = '#include <kw/bl1.h>\n'
        drv = '#include <kw/driver.h>\n'
        cases = (
            ('of a chip or board', 'drivers/flash/spi_nor.c', drv, '/* as on kwref_arm */\n' + drv),
            ('of a chip or board', 'arch/arm/bl1.ld.in', 'MEMORY', '/* REF_M0_N */ MEMORY'),
            ('of a chip or board', 'CMakeLists.txt', 'enable_language(C)', 'if(KW_SOC STREQUAL "kwref_arm_s")\nendif()\nenable_language(C)'),
            ('of a chip or board', 'cmake/kw_dts.cmake', 'function(kw_dts', '# ref_m0\nfunction(kw_dts'),
            ('compares a chip', 'subsys/boot/bl1_main.c', 'hz = kw_clock_init();', 'hz = bl1_chip == 5 ? 1 : 0;'),
            ('compares a chip', 'subsys/boot/bl1_main.c', inc, inc + '#if KW_DT_CHIP_ID\n#endif\n'),
            ('compares a chip', 'subsys/storage/bl1_medium.c', drv, drv + '#if 1 && \\\n    KW_DT_BOARD_ID\n#endif\n'),
            ('compares a chip', 'subsys/storage/bl1_medium.c', 'medium_is[0] = m;', 'if (board_id() == 1) m = 3;'),
            ('compares a chip', 'subsys/boot/bl1_image.c', '    c->rank = 0;', '    if (c->h.ids[0].board) return 0;'),
            ('compares a chip', 'drivers/clock/clkc.c', '    wr32(c->base + CONTROL, 1);', '    if (KW_DT_CHIP_ID > 3) wr32(c->base + CONTROL, 1);'),
            ('write <devicetree_facts.h>', 'drivers/clock/clkc.c', drv, '#include "devicetree_facts.h"\n' + drv),
            ('write <kw_soc.h>', 'soc/kwref_arm/fixups.c', inc, '#include "../kwref_arm/kw_soc.h"\n' + inc),
            ('write <kw_board.h>', 'include/kw/driver.h', '#include <kw_board.h>', '# include "kw_board.h"'),
            ('write <kw_soc.h>', 'boards/ref_m0/kw_board.h', '#define KW_BOARD_REF_M0_H', '#define KW_BOARD_REF_M0_H\n#include "kw_soc.h"'),
            ('include guard', 'soc/kwref_rv32/kw_soc.h', 'KW_SOC_KWREF_RV32_H\n#define KW_SOC_KWREF_RV32_H',
             'KW_SOC_KWREF_ARM_H\n#define KW_SOC_KWREF_ARM_H'),
            ('include guard', 'boards/ref_m0/kw_board.h', '#ifndef KW_BOARD_REF_M0_H', ''),
            ('its base is kwref_arm', 'soc/kwref_arm_s/soc.dtsi', '#include <kwref_arm/soc.dtsi>', ''),
            ('KW_DT_SPI0_BASE is a number of one device', 'drivers/spi/xspi.c', 'c->base + CTRL, CTRL_EN);', 'KW_DT_SPI0_BASE, CTRL_EN);'),
            ('KW_DT_EMMC0_POWER_MS is a number of one device', 'subsys/emmc/mmc_core.c', 'c->power_ms', 'KW_DT_EMMC0_POWER_MS'),
            ('KW_DT_SYS_BASE is a number of one device', 'subsys/boot/bl1_main.c', inc, inc + 'const int x = KW_DT_SYS_BASE;\n'),
            ('past the functions of its class', 'subsys/storage/bl1_medium.c', '    medium_is[0] = m;', '    KW_API(d, struct kw_mmc_ops)->cmd(d, 38, 0, 0);'),
            ('past the functions of its class', 'subsys/emmc/mmc_core.c', '    mmc_state[1] = mmc_state[0];', '    ((const struct kw_mmc_ops *)dev->api)->cmd(dev, 38, 0, 0);'),
            ('its base is kwref_arm', 'soc/kwref_arm_s/soc.dtsi', '#include <kwref_arm/soc.dtsi>', '#include <kwref_arm_v/soc.dtsi>'),
            ('its base is kwref_arm', 'soc/kwref_rv32/kw_soc.h', '#include <kwref_arm/kw_soc.h>', ''),
            ('its base is ref_m0', 'boards/ref_m0_n/board.dts', '#include <ref_m0/board.dts>', '#include <ref_m0_rec/board.dts>'),
            ('its base is none', 'soc/kwref_arm/soc.dtsi', '#include <armv6-m.dtsi>', '#include <kwref_arm_s/soc.dtsi>'),
            ('no use for CMD35', 'drivers/mmc/dw_mshc.h', '#define HC_CMD17', '#define HC_CMD35     (35u | 0x2140u)\n#define HC_CMD17'),
            ('no use for CMD38', 'drivers/mmc/dwcmshc.h', '#define HC_CMD17', '#define HC_CMD38 HC(38, 0x1B, 0)\n#define HC_CMD17'),
            ('begin with the index 13', 'drivers/mmc/dw_mshc.h', '(13u |', '(38u |'),
            ('begin with the index 7', 'drivers/mmc/dwcmshc.h', 'HC(7,', 'HC(36,'),
            ('write command outside', 'subsys/storage/bl1_medium.c', drv, drv + 'const int x = HC_CMD24;\n'),
            ('write command outside', 'subsys/storage/bl1_medium.c', drv, drv + 'const int x = KW_MMC_CMD23;\n'),
            ('write command outside', 'drivers/mmc/dw_mshc.c', 'if (word & CMD_DATA)', 'if (word == HC_CMD25)'),
            ('has to be HC_CMD13', 'drivers/mmc/dw_mshc.c', '[KW_MMC_CMD13] = HC_CMD13', '[KW_MMC_CMD13] = HC_CMD6'),
            ('has to be HC_CMD7', 'drivers/mmc/dwcmshc.c', '[KW_MMC_CMD7] = HC_CMD7', '[KW_MMC_CMD7] = HC_CMD7 | 1'),
            ('not one word for each', 'drivers/mmc/dwcmshc.c', '        [KW_MMC_CMD0_INIT] = HC_CMD0_INIT,\n', ''),
            ('is no name KW_MMC_CMD*', 'subsys/emmc/mmc_core.c', 'kw_mmc_host_cmd(dev, KW_MMC_CMD0, 0, 0)', 'kw_mmc_host_cmd(dev, 9, 0, 0)'),
            ('is no name KW_MMC_CMD*', 'subsys/emmc/mmc_core.c', 'kw_mmc_host_cmd(dev, KW_MMC_CMD6, arg', 'kw_mmc_host_cmd(dev, cmd, arg'),
            ('is no name KW_MMC_CMD*', 'subsys/emmc/mmc_core.c', 'cmd = KW_MMC_CMD25;', 'cmd = KW_MMC_CMD25 + 1;'),
            ('is no name KW_MMC_CMD*', 'subsys/emmc/mmc_core.c', 'cmd = KW_MMC_CMD25;', 'cmd++;'),
            ('eMMC command outside', 'subsys/storage/bl1_medium.c', '    medium_is[0] = m;', '    kw_mmc_host_cmd(0, KW_MMC_CMD3, 0, 0);'),
            ('eMMC command outside', 'drivers/mmc/dw_mshc.c', '    soc_emmc_clock_on();', '    dw_mshc_cmd(dev, 38u, 0, 0);'),
            ('SPI transfer outside', 'subsys/storage/bl1_medium.c', '    medium_is[0] = m;', '    kw_spi_xfer(0, 0x06);'),
            ('SPI transfer outside', 'drivers/spi/xspi.c', '    wr32(c->base + CTRL, CTRL_EN);', '    xspi_xfer(dev, 0x06);'),
            ('opcode 0x20', 'drivers/flash/spi_nor.c', 'bus, 0x99)', 'bus, 0x20)'),
            ('opcode 0xD8', 'drivers/flash/spi_nor.c', 'bus, 0x03);', 'bus, 0xD8);'),
            ('opcode 0x52', 'drivers/flash/spi_nor.c', 'bus, 0x05);', 'bus, 0x52);'),
            ('opcode 199', 'drivers/flash/spi_nor.c', 'bus, 0x66)', 'bus, 199)'),
            ('opcode len', 'drivers/flash/spi_nor.c', 'bus, 0x06)', 'bus, len)'),
            ('not followed by the opcode', 'drivers/flash/spi_nor.c', '    r = kw_spi_xfer(bus, 0x02);', '    len += 0;\n    r = kw_spi_xfer(bus, 0x02);'),
            ('not followed by the opcode', 'drivers/flash/spi_nor.c', '    r = kw_spi_xfer(bus, 0x02);', '    r = kw_spi_xfer(other, 0x02);'),
            ('not followed by the opcode', 'drivers/flash/spi_nor.c', 'kw_spi_cs(bus, 1);\n    r = kw_spi_xfer(bus, 0x02);', 'kw_spi_cs(bus, len);\n    r = kw_spi_xfer(bus, 0x02);'),
            ('kw_flash_program() outside of medium_mark()', 'subsys/storage/bl1_medium.c', '    medium_is[0] = m;', '    kw_flash_program(KW_DEV_BOOT_FLASH, 0x20220, bl1_blk, 4);'),
            ('kw_mmc_write() outside of medium_mark()', 'subsys/boot/bl1_main.c', '    bl1_share = s;', '    bl1_share = s; kw_mmc_write(KW_DEV_BOOT_MMC, 1, 129, bl1_blk, 32);'),
            ('kw_mmc_write() outside of medium_mark()', 'subsys/boot/bl1_main.c', '    bl1_share = s;', '    bl1_share = s; other = kw_mmc_write;'),
            ('medium_mark() outside of mark()', 'subsys/boot/bl1_image.c', '    c->rank = 0;', '    c->rank = 0; medium_mark(slot, 32);'),
            ('write opcode outside of spi_nor_program()', 'drivers/flash/spi_nor.c', '    kw_spi_init(bus);', '    kw_spi_init(bus); op(bus, 0x06);'),
            ('is not the bus', 'drivers/flash/spi_nor.c', 'op(bus, 0x99)', 'op(other, 0x99)'),
        )
        for text, path, old, new in cases:
            errors = self.errors(path, old, new)
            self.assertTrue(errors and all(text in e for e in errors), (path, new, errors))

    def test_tables(self):
        """Every function of the class is in the table of a driver, under the name the tests look for."""
        for text, path, old, new in (
                ('no function .cs', 'drivers/spi/xspi.c', '    .cs = xspi_cs,\n', ''),
                ('no function .init', 'drivers/clock/clkc.c', '    .init = clkc_init,\n', ''),
                ('no function .write512', 'drivers/mmc/dwcmshc.c', '    .write512 = dwcmshc_write512,\n', ''),
                ('no function .getc', 'drivers/serial/xuart.c', '    .getc = xuart_getc,\n', '    /* .getc = xuart_getc, */\n'),
                ('has to be called xspi_xfer, not exchange', 'drivers/spi/xspi.c', '.xfer = xspi_xfer', '.xfer = exchange'),
                ('has to be called dw_mshc_cmd, not 0', 'drivers/mmc/dw_mshc.c', '.cmd = dw_mshc_cmd', '.cmd = 0'),
                ('has to be called xspi_api', 'drivers/spi/xspi.c', 'kw_spi_ops xspi_api', 'kw_spi_ops spi_api')):
            errors = self.errors(path, old, new)
            self.assertTrue(len(errors) == 1 and text in errors[0], (path, new, errors))
        errors = self.errors('drivers/spi/myspi.c', None, 'const struct kw_spi_ops myspi_api = { .cs = select_it, .xfer = exchange };\n')
        self.assertEqual(len(errors), 3, errors)

    def test_names_of_a_new_board(self):
        """A name counts as a word and as a part of an identifier, not inside another word."""
        board = 'set(KW_BOARD_BASE ref_m0)\n'
        for name in ('d_base', 'pro', 'car', 'mini'):
            self.assertEqual(self.errors('boards/%s/board.cmake' % name, None, board), [], name)
        errors = self.errors('boards/core/board.cmake', None, board)                    # as in mmc_core.c
            # mmc_core.c와 같다.
        self.assertTrue(errors and all('name "core" of a chip or board, a directory of soc/ or boards/' in e for e in errors), errors)
        for text in ('kwref_arm_early_init();', 'BOARD_REF_M0_H', 'x-ref_m0.dts'):
            errors = self.errors('subsys/storage/bl1_medium.c', '#include <kw/driver.h>\n', '#include <kw/driver.h>\n/* %s */\n' % text)
            self.assertEqual(len(errors), 1, text)

    def test_new_files_are_seen(self):
        self.assertTrue(self.errors('soc/kwref_arm/extra/other.c', None, '#include "kw_soc.h"\n'))

    def test_empty_folder(self):
        with tempfile.TemporaryDirectory() as d:
            for top in TOPS:
                os.mkdir(os.path.join(d, top))
            self.assertTrue(check_names.check(d)[1])


class Chain(unittest.TestCase):
    """cmake/kw_chain.cmake with small trees of SoCs and boards."""

    def config(self, socs, boards, board='x', soc='', board_files=()):
        """(exit status, output) of kw_chain(); socs and boards: {name: lines of its cmake file}"""
        with tempfile.TemporaryDirectory() as d:
            for folder, kind, tree in (('soc', 'soc', socs), ('boards', 'board', boards)):
                for name, lines in tree.items():
                    os.makedirs(os.path.join(d, folder, name))
                    with open(os.path.join(d, folder, name, kind + '.cmake'), 'w') as f:
                        f.write(lines)
            for rel in board_files:
                path = os.path.join(d, 'boards', *rel.split('/'))
                os.makedirs(os.path.dirname(path), exist_ok=True)
                with open(path, 'w'):
                    pass
            os.makedirs(os.path.join(d, 'include', 'kw'))
            with open(os.path.join(d, 'include', 'kw', 'kw_config.h'), 'w') as f:
                f.write('/* KW_CFG_D */\n' + ''.join('#ifndef KW_CFG_%s\n#define KW_CFG_%s  0\n#endif\n' % (x, x) for x in 'ABC'))
            script = os.path.join(d, 'run.cmake')
            with open(script, 'w') as f:
                f.write('cmake_minimum_required(VERSION 3.21)\nset(KW_CHAIN_ROOT "%s")\ninclude("%s/cmake/kw_chain.cmake")\nkw_chain(T "%s" %s)\n'
                        'foreach(v INCLUDES SOURCES CPU ARCH BOARD SOC CONFIG FILES BOARD_MAIN)\n  message("${v}=${T_${v}}")\nendforeach()\n'
                        % (d.replace('\\', '/'), ROOT.replace('\\', '/'), board, soc))
            status, text = run([CMAKE, '-P', script])
            return status, text.replace(d.replace('\\', '/') + '/', '')

    ROOT_SOC = 'set(KW_ARCH arm)\nset(KW_CPU c0)\nset(KW_SOC_SOURCES f.c)\n'

    def test_derived_before_base(self):
        status, text = self.config({'a': 'set(KW_SOC_BASE b)\nset(KW_CPU c3)', 'b': 'set(KW_SOC_BASE c)\nset(KW_SOC_SOURCES g.c)',
                                    'c': self.ROOT_SOC},
                                   {'x': 'set(KW_BOARD_BASE y)\nset(KW_BOARD_SOURCES h.c)', 'y': 'set(KW_SOC a)\nset(KW_BOARD_SOURCES i.c)'})
        self.assertEqual((status, text.split('\n')[:8]),
                         (0, ['INCLUDES=soc/a;soc/b;soc/c;soc;boards/x;boards/y;boards;arch/arm/include;include',
                              'SOURCES=soc/c/f.c;soc/b/g.c;boards/y/i.c;boards/x/h.c', 'CPU=c3', 'ARCH=arm', 'BOARD=x', 'SOC=a', 'CONFIG=',
                              'FILES=boards/x/board.cmake;boards/y/board.cmake;soc/a/soc.cmake;soc/b/soc.cmake;soc/c/soc.cmake']))

    def test_nearest_board_main(self):
        base = 'set(KW_SOC a)\nset(KW_BOARD_SOURCES boot.c)\nset(KW_BOARD_MAIN main.c)\n'
        for entry, chosen in (('', 'y/main.c'), ('set(KW_BOARD_MAIN user.c)', 'x/user.c')):
            boards = {'x': 'set(KW_BOARD_BASE y)\n' + entry, 'y': base}
            status, text = self.config({'a': self.ROOT_SOC}, boards, board_files=('x/user.c', 'y/main.c'))
            self.assertEqual(status, 0, text)
            self.assertIn('BOARD_MAIN=boards/' + chosen, text.splitlines())
            self.assertIn('SOURCES=soc/a/f.c;boards/y/boot.c;boards/' + chosen, text.splitlines())
            self.assertIn('CONFIG=KW_BOARD_HAS_MAIN=1', text.splitlines())

    def test_bad_board_main(self):
        files = ('x/main.c', 'x/folder.c/readme', 'x/other.c', 'y/base.c')
        for entry in ('missing.c', '../y/base.c', 'folder.c', 'board.cmake', 'main.c other.c', 'other.c'):
            with self.subTest(entry=entry):
                board = 'set(KW_SOC a)\nset(KW_BOARD_SOURCES other.c)\nset(KW_BOARD_MAIN %s)' % entry
                status, text = self.config({'a': self.ROOT_SOC}, {'x': board}, board_files=files)
                self.assertNotEqual(status, 0, text)
                self.assertIn('KW_BOARD_MAIN', text)

    def test_the_soc_of_a_board(self):
        """The level nearest to the board names it; a third argument replaces it."""
        socs = {'a': self.ROOT_SOC, 'b': 'set(KW_SOC_BASE a)', 'c': 'set(KW_SOC_BASE b)'}
        boards = {'x': 'set(KW_BOARD_BASE y)\nset(KW_SOC b)', 'y': 'set(KW_SOC a)'}
        for soc, want in (('', 'b'), ('c', 'c')):
            status, text = self.config(socs, boards, soc=soc)
            self.assertEqual((status, text.split('\n')[5]), (0, 'SOC=' + want))

    def test_options(self):
        """One value for each name: that of the level nearest to the board."""
        status, text = self.config({'a': self.ROOT_SOC}, {
            'x': 'set(KW_BOARD_BASE y)\nset(KW_BOARD_CONFIG KW_CFG_A=1 KW_CFG_B=2)', 'y': 'set(KW_SOC a)\nset(KW_BOARD_CONFIG KW_CFG_C=3 KW_CFG_A=4)'})
        self.assertEqual((status, text.split('\n')[6]), (0, 'CONFIG=KW_CFG_A=1;KW_CFG_B=2;KW_CFG_C=3'))

    def test_violations(self):
        base, board = {'a': self.ROOT_SOC}, 'set(KW_SOC a)\n'
        for text, socs, boards, more in (
                ('unknown soc "nope"', base, {'x': 'set(KW_SOC nope)'}, {}),
                ('unknown soc "nope"', base, {'x': board}, {'soc': 'nope'}),
                ('unknown board "nope"', base, {'x': board}, {'board': 'nope'}),
                ('no board is named', base, {'x': board}, {'board': ''}),
                ('unknown soc "gone"', {'a': 'set(KW_SOC_BASE gone)'}, {'x': board}, {}),
                ('unknown board "../x"', base, {'x': board}, {'board': '../x'}),
                ('derived from itself', {'a': 'set(KW_SOC_BASE b)', 'b': 'set(KW_SOC_BASE a)'}, {'x': board}, {}),
                ('derived from itself', base, {'x': 'set(KW_BOARD_BASE x)'}, {}),
                ('at most three levels', {'a': 'set(KW_SOC_BASE b)', 'b': 'set(KW_SOC_BASE c)', 'c': 'set(KW_SOC_BASE d)',
                                          'd': self.ROOT_SOC}, {'x': board}, {}),
                ('sets KW_CPU', {'a': 'set(KW_ARCH arm)'}, {'x': board}, {}),
                ('sets KW_ARCH', {'a': 'set(KW_CPU c0)'}, {'x': board}, {}),
                ('sets KW_SOC', base, {'x': ''}, {}),
                ('sets KW_EMMC_HOST', {'a': self.ROOT_SOC + 'set(KW_EMMC_HOST dw)'}, {'x': board}, {}),
                ('sets KW_CPU', base, {'x': board + 'set(KW_CPU c3)'}, {}),
                ('sets KW_CHAIN_ROOT', base, {'x': board + 'set(KW_CHAIN_ROOT /)'}, {}),
                ('sets KW_CFG_D: include/kw/kw_config.h has no such option', base,
                 {'x': board + 'set(KW_BOARD_CONFIG KW_CFG_A=1 KW_CFG_D=2)'}, {}),
                ('sets KW_CFG_AB: include/kw', base, {'x': board + 'set(KW_BOARD_CONFIG KW_CFG_AB=1)'}, {}),
                ('sets KW_CFG_A twice', base, {'x': board + 'set(KW_BOARD_CONFIG KW_CFG_A=1 KW_CFG_A=2)'}, {}),
                ('not KW_CFG_<NAME>=<VALUE>', base, {'x': board + 'set(KW_BOARD_CONFIG TRIALS=2)'}, {}),
                ('not KW_CFG_<NAME>=<VALUE>', base, {'x': board + 'set(KW_BOARD_CONFIG KW_CFG_A)'}, {})):
            status, out = self.config(socs, boards, **more)
            self.assertNotEqual(status, 0, text)
            self.assertIn(text, ' '.join(out.split()))


if __name__ == '__main__':
    if len(sys.argv) > 1:
        CMAKE = sys.argv.pop(1)
    unittest.main()
