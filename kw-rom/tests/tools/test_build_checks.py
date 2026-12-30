#!/usr/bin/env python3
"""kw-rom: tests of the build checks (scripts/romfix.py, check_size.py, check_insn.py, check_names.py) and of the
assertions in the linker script.

usage: test_build_checks.py --build DIR --cc COMPILER --objdump PROGRAM

DIR is the build directory of a finished ROM: every check must pass on it and must fail on each planted violation.
Violations are planted in copies in a temporary directory; machine code is made with the cross compiler."""
import argparse
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'scripts'))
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
        self.budget = read(os.path.join(ROOT, 'scripts', 'budget.txt'))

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
        budget = self.budget.replace('subsys/boot/rom_image.c', 'subsys/boot/other.c')     # a file that every ROM contains
            # 모든 ROM에 들어 있는 파일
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

    def function(self, name):
        """The instructions of one function of the ROM, from its symbol to the next one."""
        out = subprocess.run([ARGS.objdump, '-d', '--no-show-raw-insn', os.path.join(ARGS.build, 'rom.elf')], check=True,
                             capture_output=True, text=True).stdout
        found = re.search(r'<%s>:\n(.*?)(?:\n\n|\Z)' % name, out, re.S)
        return [' '.join(line.split(None, 1)[1].split()) for line in found[1].splitlines()] if found else None

    def test_barriers(self):
        """What the emulator cannot show, because it has neither a write buffer nor a prefetch unit."""
        fault = [i.split()[0].split('.')[0] for i in self.function('rom_fault')]
        self.assertIn('dsb', fault)                 # the failure signal reaches its device before the reset request ends all
                                                    # 리셋 요청으로 모든 동작이 끝나기 전에 실패 신호가 해당 장치에 도달한다
        self.assertLess(fault.index('dsb'), len(fault) - 1 - fault[::-1].index('str'))
        park = self.function('rom_park')
        if park is not None:                        # ARMv7-M A3.7.3: code written by another core needs both before it runs
                                                    # ARMv7-M A3.7.3에 따르면 다른 코어가 쓴 코드를 실행하기 전에 둘 다 필요하다
            self.assertRegex(' ; '.join(park), r'bne\S* [^;]*; dsb[^;]*; isb[^;]*; ldr r2, \[r1, #8\] ; bx r2')

    def test_allowed(self):
        self.assertEqual(self.code('cpsid i\ndsb\nisb\ndmb\nmsr msp, r2\nmrs r0, ipsr\nbl f\nldr r0, =0xBE00DF00\nbx lr'), [])

    def test_forbidden_everywhere(self):
        for insn in ('svc 0', 'bkpt 0', 'udf #0', 'wfi', 'cpsie i'):
            for cpu, arch in (('cortex-m0', 'v6m'), ('cortex-m3', 'v7m')):
                with self.subTest(insn=insn, arch=arch):
                    self.assertEqual(len(self.code(insn, cpu, arch)), 1)

    def test_not_on_v6m(self):
        self.assertEqual(len(self.code('msr basepri, r0')), 1)      # the assembler takes this for a Cortex-M0
            # 어셈블러는 Cortex-M0용으로 이 코드를 허용한다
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


class Linkage(unittest.TestCase):
    """Object files of the drivers: nobody can call a driver past its function table."""

    def test_drivers(self):
        folder, found = os.path.join(ARGS.build, 'CMakeFiles', 'rom.dir', 'drivers'), 0
        for d, _, names in os.walk(folder):
            for name in names:
                if not name.endswith('.obj') and not name.endswith('.o'):
                    continue
                source = name.split('.')[0]
                out = subprocess.run([ARGS.objdump, '-t', os.path.join(d, name)], check=True, capture_output=True, text=True).stdout
                symbols = [line.split()[-1] for line in out.splitlines() if ' g ' in line]
                found += len(symbols)
                for symbol in symbols:
                    self.assertTrue(symbol == source + '_api',
                                    '%s has the global name %s' % (source, symbol))
        self.assertGreater(found, 0)


class Numbers(unittest.TestCase):
    """The range checks of an image, compiled for a chip with its code RAM elsewhere."""

    def test_code_ram_up_to_2_gib(self):
        """The generated numbers are signed below 2 GiB: the sum of base and size may not be formed."""
        gen = os.path.join(ARGS.build, 'gen')
        facts, count = re.subn(r'(KW_DT_CODE_RAM_BASE) \S+', r'\1 0x7FFE0000', read(os.path.join(gen, 'devicetree_facts.h')))
        facts, size = re.subn(r'(KW_DT_CODE_RAM_SIZE) \S+', r'\1 0x00020000', facts)
        self.assertEqual((count, size), (1, 1))
        with tempfile.TemporaryDirectory() as tmp:
            for name, text in (('devicetree_facts.h', facts), ('kw_soc.h', ''), ('kw_board.h', '')):
                with open(os.path.join(tmp, name), 'w') as f:
                    f.write(text)
            done = subprocess.run([ARGS.cc, '-mcpu=cortex-m0', '-mthumb', '-std=c11', '-Wall', '-Wextra', '-Werror', '-Os',
                                   '-I' + tmp, '-I' + gen, '-I' + os.path.join(ROOT, 'include'),
                                   '-I' + os.path.join(ROOT, 'arch', 'arm', 'include'), '-c',
                                   os.path.join(ROOT, 'subsys', 'boot', 'rom_image.c'), '-o', os.path.join(tmp, 'x.o')],
                                  capture_output=True, text=True)
        self.assertEqual(done.returncode, 0, done.stderr)


class LinkerScript(unittest.TestCase):
    """The objects of this ROM, linked with the script of a chip with another size of data RAM."""

    def link(self, size):
        """Output of the linker; '' = no complaint."""
        facts = read(os.path.join(ARGS.build, 'gen', 'devicetree_facts.h'))
        facts, count = re.subn(r'(KW_DT_DATA_RAM_SIZE) \S+', r'\1 0x%08X' % size, facts)
        self.assertEqual(count, 1)
        objects = [os.path.join(d, name) for d, _, names in os.walk(os.path.join(ARGS.build, 'CMakeFiles', 'rom.dir'))
                   for name in sorted(names) if name.endswith(('.o', '.obj'))]
        with tempfile.TemporaryDirectory() as tmp:
            with open(os.path.join(tmp, 'devicetree_facts.h'), 'w') as f:
                f.write(facts)
            script = os.path.join(tmp, 'rom.ld')
            subprocess.run([ARGS.cc, '-E', '-P', '-x', 'assembler-with-cpp', '-I' + tmp,
                            os.path.join(ROOT, 'arch', 'arm', 'rom.ld.in'), '-o', script], check=True)
            linker = subprocess.run([ARGS.cc, '-print-prog-name=ld'], check=True, capture_output=True, text=True).stdout.strip()
            done = subprocess.run([linker, '--gc-sections', '-T', script, *objects, '-o', os.path.join(tmp, 'rom.elf')],
                                  capture_output=True, text=True)
            self.assertEqual(bool(done.returncode), bool(done.stderr), done.stderr)
            return done.stderr

    def test_small_data_ram(self):
        """.bss and stack of the ROM must not reach below the end of the shared block, whatever a soc.dtsi says."""
        cores = int(re.search(r'KW_DT_NUM_CPUS (\d+)', read(os.path.join(ARGS.build, 'gen', 'devicetree_facts.h')))[1])
        least = 4096 + (48 + 12 * (cores - 1) + 7) // 8 * 8
        self.assertEqual(self.link(least), '')
        for size in (least - 4, 4096, 0x800):
            with self.subTest(size=size):
                self.assertIn('data RAM is too small', self.link(size))


class Tree(unittest.TestCase):
    """Sources: one change in a copy of the sources and the build files."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = self.tmp.name
        for d in ('arch', 'boards', 'cmake', 'drivers', 'dts', 'include', 'lib', 'soc', 'subsys'):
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
        return '\n'.join(check_insn.check_sources(self.root))


class Names(Tree):
    def test_clean(self):
        self.assertEqual(self.names(), '')

    def test_name(self):
        self.change('drivers/flash/spi_nor.c', '#include <kw/driver.h>', '#include <kw/driver.h>\n/* only on kwref_arm */')
        self.assertIn('contains the name "kwref_arm"', self.names())

    def test_name_in_build(self):
        self.change('CMakeLists.txt', 'enable_testing()', 'enable_testing()\nif(KW_SOC STREQUAL "kwref_arm_s")\nendif()')
        self.assertIn('contains the name "kwref_arm_s"', self.names())

    def test_identity(self):
        for code in ('if (KW_DT_CHIP_ID == 0x4B01) kw_spi_init(bus);', 'if (board_id() >\n        1u) kw_spi_init(bus);',
                     'if (SHARE->rom != 1u) kw_spi_init(bus);', 'switch (KW_DT_ROM_VERSION) { default: break; }'):
            with self.subTest(code=code):
                self.tearDown()
                self.setUp()
                self.change('drivers/flash/spi_nor.c', '    kw_spi_init(bus);', '    ' + code)
                self.assertIn('drivers/flash/spi_nor.c:', self.names())

    def test_identity_preprocessor(self):
        self.change('drivers/flash/spi_nor.c', '#include <kw/driver.h>', '#include <kw/driver.h>\n#if KW_DT_CHIP_ID > 5\n#endif')
        self.assertIn('compares an identity', self.names())

    def test_layers(self):
        for path, header in (('drivers/spi/xspi.c', 'kw/rom.h'),
                             ('drivers/serial/xuart.c', 'kw/storage.h'),
                             ('drivers/mmc/dw_mshc.c', 'kw/block.h'),
                             ('subsys/storage/rom_medium.c', 'kw/rom.h'),
                             ('subsys/emmc/mmc_core.c', 'kw/rom.h'),
                             ('subsys/stream/stream.c', 'kw/rom.h'),
                             ('subsys/stream/stream.c', 'kw/storage.h'),
                             ('include/kw/typed.h', 'kw/rom.h'),
                             ('subsys/boot/rom_main.c', 'kw/drivers/serial.h')):
            with self.subTest(path=path, header=header):
                injected = '#include <' + header + '>\n#include'
                self.change(path, '#include', injected)
                self.assertIn(path + ': layer', self.names())
                self.change(path, injected, '#include')

    def test_quoted_include(self):
        self.change('include/kw/driver.h', '#include <kw_soc.h>', '#include "kw_soc.h"')
        self.assertIn('angle brackets', self.names())

    def test_quoted_facts(self):
        self.change('arch/arm/kw_arm_start.S', '#include <devicetree_facts.h>', '#include "devicetree_facts.h"')
        self.assertIn('angle brackets', self.names())

    def test_quoted_include_in_a_base(self):
        self.change('soc/kwref_arm/kw_soc.h', '#define KW_SOC_KWREF_ARM_H', '#define KW_SOC_KWREF_ARM_H\n#include "kw_board.h"')
        self.assertIn('angle brackets', self.names())

    def test_other_base(self):
        self.change('soc/kwref_arm_m4/soc.dtsi', '<kwref_arm_m3/soc.dtsi>', '<kwref_arm/soc.dtsi>')
        self.assertIn('the base has kwref_arm_m3/soc.dtsi', self.names())

    def test_forgotten_base(self):
        """Every file of a level that its base has too: without the line everything the base says would be lost."""
        for path, line in (('soc/kwref_arm_r1/soc.dtsi', '#include <kwref_arm/soc.dtsi>'),
                           ('soc/kwref_arm_t/kw_soc.h', '#include <kwref_arm/kw_soc.h>'),
                           ('boards/ref_m0_t/kw_board.h', '#include <ref_m0/kw_board.h>'),
                           ('boards/ref_m0_n/board.dts', '#include <ref_m0/board.dts>')):
            with self.subTest(file=path):
                self.change(path, line, '')
                self.assertIn('%s: includes no file of a base' % path, self.names())

    def test_base_of_a_reference(self):
        self.change('boards/ref_m0/board.dts', '#include <soc.dtsi>', '#include <kwref_arm/soc.dtsi>\n#include <x/board.dts>')
        self.assertIn('boards/ref_m0/board.dts: includes x/board.dts, but the base has none', self.names())

    def test_number_of_a_device(self):
        """The label may be written anywhere in a tree, the member in any binding; the numbers of a driver stay allowed."""
        self.assertEqual(check_names.device_labels([
            '/ { ram: memory@0 { reg = <0 4>; }; soc: soc { a: x@0 { b: y@0 { }; }; }; };', '&b { c: z { }; };\n&ram { d: z { }; };',
            '&soc { e: v@1 { kw,f = <1>; }; }; &g { h: w { }; };']), {'a', 'b', 'c', 'e'})
        for path, text in (('subsys/emmc/mmc_core.c', 'KW_DT_EMMC0_POWER_MS'), ('subsys/boot/rom_main.c', 'KW_DT_UART0_BASE'),
                           ('include/kw/reg.h', 'KW_DT_SPI0_BASE'), ('lib/libc/string.c', 'KW_DT_EMMC0_PWR'),
                           ('arch/arm/kw_arm_start.S', 'KW_DT_STRAP_BASE')):
            with self.subTest(file=path):
                self.change(path, '#include <', '#define X %s\n#include <' % text)
                self.assertRegex(self.names(), r'%s:\d+: %s is a number of one device' % (path, text))

    def test_empty_slot(self):
        """Every member of every class, left out of a driver's table or set to 0; the shipped tables are what test_clean sees."""
        self.assertEqual({c: sorted(m) for c, m in check_names.members_of_classes(self.root).items()}, {
            'mmc': ['cmd', 'init', 'read512', 'set_clock', 'word'], 'spi': ['cs', 'init', 'xfer'], 'flash': ['init', 'read'],
            'uart': ['flush', 'getc', 'init', 'putc'], 'wdt': ['arm', 'feed']})
        for path, old, new, name in (('drivers/spi/xspi.c', '.cs = xspi_cs, ', '', 'cs'),
                                     ('drivers/spi/xspi.c', '.cs = xspi_cs, ', '.cs = 0, ', 'cs'),
                                     ('drivers/serial/xuart.c', ', .flush = xuart_flush', '', 'flush'),
                                     ('drivers/flash/spi_nor.c', '.init = spi_nor_init, ', '.init = NULL, ', 'init'),
                                     ('drivers/mmc/dw_mshc.c', '.read512 = dw_mshc_read512,', '', 'read512'),
                                     ('drivers/mmc/dwcmshc.c', '.word = {', '.words = {', 'word')):
            with self.subTest(file=path, new=new):
                self.tearDown()
                self.setUp()
                self.change(path, old, new)
                self.assertRegex(self.names(), r'%s:\d+: \w+_api has no \.%s: ' % (path, name))
        path = os.path.join(self.root, 'drivers', 'spi', 'wdt.c')       # the class that no shipped driver has
            # 배포하는 드라이버 중 어디에도 없는 클래스
        for table, text in (('const struct kw_wdt_ops x_api = { .feed = x_feed };', 'x_api has no .arm'),
                            ('const struct kw_wdt_ops x_api = { x_feed, x_arm };', 'x_api has no .feed'),
                            ('const struct kw_other_ops x_api = { .a = x_a };', 'has the members of struct kw_other_ops')):
            with self.subTest(table=table):
                with open(path, 'w') as f:
                    f.write(table + '\n')
                self.assertIn(text, self.names())

    def test_guard(self):
        for f in ('soc/kwref_arm_t/kw_soc.h', 'boards/ref_m0_t/kw_board.h', 'soc/kwref_arm_m3/kw_soc.h'):
            with self.subTest(file=f):
                self.change(f, '#ifndef KW_', '#ifndef KW_X_')
                self.assertIn('%s: the include guard' % f, self.names())

    def test_date(self):
        self.change('subsys/boot/rom_main.c', 'uint32_t rom_req;', 'const char built[] = __DATE__;\nuint32_t rom_req;')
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
        for f, line in (('drivers/mmc/dw_mshc.h', '#define HC_CMD27 (27u | 0x2740u)'),
                        ('drivers/mmc/dwcmshc.h', '#define HC_CMD25 HC(25, 0x3A, 0)')):
            with self.subTest(file=f):
                self.change(f, '#define HC_CMD17', line + '\n#define HC_CMD17')
                self.assertIn('not one of the commands', self.media())

    def test_emmc_hidden(self):
        self.change('subsys/emmc/mmc_core.c', 'KW_MMC_CMD0, 0, 0)', '24u, 0, 0)')
        self.assertIn('not a command of the class', self.media())

    def test_emmc_index(self):
        """A word whose name says another command than its bits."""
        self.change('drivers/mmc/dwcmshc.h', 'HC_CMD13     HC(13,', 'HC_CMD13     HC(6,')
        self.assertIn('HC_CMD13 is CMD6', self.media())

    def test_emmc_table(self):
        for host in ('dw_mshc', 'dwcmshc'):
            for old, new, text in (('[KW_MMC_CMD13] = HC_CMD13', '[KW_MMC_CMD13] = HC_CMD6', 'not [KW_MMC_CMDn] = HC_CMDn'),
                                   ('[KW_MMC_CMD13] = HC_CMD13', '[KW_MMC_CMD13] = HC_CMD13 | 1u', 'not [KW_MMC_CMDn]'),
                                   ('        [KW_MMC_CMD2] = HC_CMD2,\n', '', 'must name every command')):
                with self.subTest(host=host, new=new):
                    self.tearDown()
                    self.setUp()
                    self.change('drivers/mmc/%s.c' % host, old, new)
                    self.assertIn('drivers/mmc/%s.c: .word' % host, self.media())
                    self.assertIn(text, self.media())

    def test_new_host_without_words(self):
        path = os.path.join(self.root, 'drivers', 'mmc', 'other.c')
        with open(path, 'w') as f:
            f.write('const struct kw_mmc_ops other_api = { .init = other_init };\n')
        self.assertIn('drivers/mmc/other.h: no HC_CMD* word found', self.media())
        self.assertIn('drivers/mmc/other.c: .word must name every command', self.media())

    def test_table_used_directly(self):
        for code in ('KW_API(dev, struct kw_mmc_ops)->cmd(dev, 0x2758u, 0, 0);',
                     '((const struct kw_mmc_ops *)dev->api)->cmd(dev, 0x2758u, 0, 0);'):
            with self.subTest(code=code):
                self.tearDown()
                self.setUp()
                self.change('subsys/emmc/mmc_core.c', '    kw_mmc_host_cmd(dev, KW_MMC_CMD0, 0, 0);', '    ' + code)
                self.assertIn('through the functions of its class header', self.media())

    def test_command_past_the_class(self):
        """A command word or a byte that no call of a class function shows: through the name of a table, through its type, or by a
        call inside the driver."""
        def add(path, code):
            with open(os.path.join(self.root, path), 'a') as f:
                f.write(code + '\n')
        for path, code, text in (
                ('subsys/storage/rom_medium.c', 'int evil(void) { return dw_mshc_api.cmd(KW_DEV_BOOT_MMC, 24u | 0x2740u, 0, 0); }',
                 '"dw_mshc_api"'),
                ('drivers/flash/spi_nor.c', 'void evil(void) { xspi_api.cs(b, 1); xspi_api.xfer(b, 0x06); xspi_api.cs(b, 0); }',
                 '"xspi_api"'),
                ('lib/utils/kw_crc.c', 'extern const struct kw_mmc_ops dw_mshc_api;', '"struct kw_mmc_ops"'),
                ('subsys/emmc/mmc_core.c', 'int evil(const struct kw_mmc_ops *o) { return o->cmd(dev, 24u, 0, 0); }',
                 '"struct kw_mmc_ops"'),
                ('subsys/emmc/mmc_core.c', 'const void *evil(void) { return kw_dev_emmc0 . api; }', '". api"'),
                ('drivers/mmc/dw_mshc.h', '#define EVIL(dev) KW_API(dev, struct kw_mmc_ops)', '"KW_API"'),
                ('drivers/mmc/dw_mshc.c', 'int evil(void) { return dw_mshc_cmd(dev, 24u | 0x2740u, 0, 0); }', 'dw_mshc_cmd() takes any'),
                ('drivers/mmc/dwcmshc.c', 'int evil(void) { return (dwcmshc_cmd)(dev, 0x183A0000u, 0, 0); }', 'dwcmshc_cmd() takes any'),
                ('drivers/spi/xspi.c', 'void evil(void) { xspi_xfer(dev, 0x06); }', 'xspi_xfer() takes any')):
            with self.subTest(code=code):
                self.tearDown()
                self.setUp()
                add(path, code)
                self.assertIn('%s: %s' % (path, text), self.media())

    def test_nor_op(self):
        self.change('drivers/flash/spi_nor.c', 'op(bus, 0x99);', 'op(bus, 0x99);\n    op(bus, 0x06);')
        self.assertIn('opcode 0x06', self.media())

    def test_nor_opcodes(self):
        for opcode in range(256):
            with self.subTest(opcode=opcode):
                errors, _ = check_insn.check_nor('nor.c', 'op(c->bus, 0x%02X);' % opcode)
                self.assertEqual(len(errors), int(opcode not in (0x03, 0x05, 0x66, 0x99, 0xAB)))

    def test_nor_first_byte(self):
        self.change('drivers/flash/spi_nor.c', 'kw_spi_xfer(bus, 0x03)', 'kw_spi_xfer(bus, 0x20)')
        self.assertIn('opcode 0x20', self.media())

    def test_nor_hidden(self):
        self.change('drivers/flash/spi_nor.c', 'kw_spi_xfer(bus, 0x03)', 'kw_spi_xfer(bus, n)')
        self.assertIn('no plain number', self.media())

    def test_nor_other_bus(self):
        """An opcode that is sent to something else does not count as the one behind the chip select."""
        for old, new in (('kw_spi_xfer(bus, 0x03)', 'kw_spi_xfer(other, 0x03)'), ('op(bus, 0x99);', 'op(other, 0x99);')):
            with self.subTest(new=new):
                self.tearDown()
                self.setUp()
                self.change('drivers/flash/spi_nor.c', old, new)
                self.assertIn('does not go to the bus', self.media())

    def test_nor_elsewhere(self):
        """Not only the driver of the flash is looked at."""
        self.change('subsys/storage/rom_medium.c', '    return -1;\n', '    kw_spi_cs(bus, 1);\n    kw_spi_xfer(bus, 0x06);\n'
                                                                    '    kw_spi_cs(bus, 0);\n    return -1;\n')
        self.assertIn('subsys/storage/rom_medium.c: opcode 0x06', self.media())

    def test_nor_select(self):
        self.change('drivers/flash/spi_nor.c', '    kw_spi_cs(bus, 0);\n    return result', '    return result')
        self.assertIn('for each, a plain 0', self.media())


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('--build', required=True)
    p.add_argument('--cc', required=True)
    p.add_argument('--objdump', required=True)
    ARGS, rest = p.parse_known_args()
    unittest.main(argv=[sys.argv[0]] + rest)
