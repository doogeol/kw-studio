"""scripts/kwdtgen.py: the complete output for the reference board, the notation, and every error it promises.

usage: test_kwdtgen.py CC           CC = a C compiler; only its preprocessor is used

The cases change the small tree of dt/base.dts: they replace text in it, or add a file "case.dts" behind it.
"""
import contextlib
import io
import json
import os
import re
import shutil
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
sys.path[:0] = [HERE, os.path.join(ROOT, 'scripts')]
import kwdtgen                                                  # noqa: E402
from command import run                                         # noqa: E402

BINDINGS = os.path.join(ROOT, 'dts', 'bindings')
FILES = ('devicetree_facts.h', 'devicetree_generated.h', 'devicetree_generated.c', 'devicetree_generated.cmake')
CC = 'cc'


def read(*path):
    with open(os.path.join(*path), encoding='utf-8') as f:
        return f.read()


class Generator(unittest.TestCase):
    maxDiff = None

    def setUp(self):
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        self.dir = d.name

    def generate(self, text, cpu='cortex-m0', bindings=(BINDINGS,), out='gen'):
        """(exit status, error text) for a preprocessed tree; the files are in self.dir/out then."""
        with open(os.path.join(self.dir, 'tree.pp'), 'w') as f:
            f.write(text)
        args = ['--root', ROOT, '--in', os.path.join(self.dir, 'tree.pp'), '--cpu', cpu, '--out', os.path.join(self.dir, out)]
        for folder in bindings:
            args += ['-b', folder]
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            status = kwdtgen.main(args)
        return status, err.getvalue()

    def tree(self, more='', edits=()):
        text = read(HERE, 'dt', 'base.dts')
        for old, new in edits:
            self.assertEqual(text.count(old), 1, old)
            text = text.replace(old, new)
        return '# 1 "base.dts"\n%s# 1 "case.dts"\n%s\n' % (text, more)

    def facts(self, more='', edits=(), **kw):
        status, err = self.generate(self.tree(more, edits), **kw)
        self.assertEqual((status, err), (0, ''))
        return dict(re.findall(r'^#define KW_DT_(\w+) (\w+)$', read(self.dir, 'gen', FILES[0]), re.M))

    def preprocessed(self, *folders, text='#include <board.dts>\n'):
        """A board of this project after the preprocessor; folders: its include path."""
        with open(os.path.join(self.dir, 'tree.pp.in'), 'w') as f:
            f.write(text)
        command = [CC, '-E', '-x', 'assembler-with-cpp', '-undef', '-nostdinc']
        command += ['-I' + os.path.join(ROOT, *f.split('/')) for f in folders + ('dts/common',)]
        status, text = run(command + [os.path.join(self.dir, 'tree.pp.in')])
        self.assertEqual(status, 0, text)
        return text


class Output(Generator):
    def test_handle_roles(self):
        self.assertEqual(self.generate(self.tree()), (0, ''))
        text = read(self.dir, 'gen', 'devicetree_generated.h')
        self.assertIn('#define KW_DT_HANDLE_BOOT_FLASH KW_DT_HANDLE_NOR0', text)
        self.assertIn('#define KW_DT_HANDLE_RECOVERY_UART KW_MAKE_HANDLE(serial, 0)', text)
        self.assertIn('extern const struct kw_flash_ops spi_nor_api;', text)
        self.assertIn('#define KW_DT_HANDLE_EMMC0 KW_MAKE_HANDLE(mmc, 1)', text)
        self.assertIn('#define KW_DT_HANDLE_SPI0 KW_MAKE_HANDLE(spi, 2)', text)
        self.assertIn('#define KW_DT_HANDLE_NOR0 KW_MAKE_HANDLE(flash, 3)', text)
        for alias in ('boot_flash', 'WATCHDOG', 'absent'):
            code, reason = self.generate(self.tree().replace('nor0', alias))
            self.assertEqual(code, 1)
            self.assertIn('E18', reason)

    def test_reference_board(self):
        """The complete output.  After a wanted change of the board or the generator compare and copy the four files."""
        self.assertEqual(self.generate(self.preprocessed('soc/kwref_arm', 'soc', 'boards/ref_m0', 'boards')), (0, ''))
        for name in FILES:
            self.assertEqual(read(self.dir, 'gen', name), read(HERE, 'dt', 'ref_m0', name), name)

    def test_the_order_of_a_hash_table_does_not_matter(self):
        text = self.tree('&uart0 { status = "okay"; };\n/ { chosen { kw,recovery-uart = &uart0; }; };')
        with open(os.path.join(self.dir, 'tree.pp'), 'w') as f:
            f.write(text)
        seen = []
        for seed in ('0', '1'):
            out = os.path.join(self.dir, 'seed' + seed)
            self.assertEqual(run([sys.executable, '-B', os.path.join(ROOT, 'scripts', 'kwdtgen.py'), '--root', ROOT, '--in',
                                  os.path.join(self.dir, 'tree.pp'), '-b', BINDINGS, '--cpu', 'cortex-m0', '--out', out],
                                 env=dict(os.environ, PYTHONHASHSEED=seed)), (0, ''))
            seen.append([read(out, name) for name in FILES])
        self.assertEqual(*seen)

    def test_absent_device(self):
        """A device the board does not use leaves nothing but the numbers of its node."""
        text = self.preprocessed('soc/kwref_arm', 'soc', 'boards/ref_m0_n', 'boards/ref_m0', 'boards')
        self.assertEqual(self.generate(text), (0, ''))
        for name in FILES[2:]:
            self.assertNotIn('mmc', read(self.dir, 'gen', name))
        header = read(self.dir, 'gen', FILES[1])
        self.assertIn('#define KW_DEV_BOOT_MMC (&kw_dev_absent)\n', header)
        self.assertNotIn('mshc', header)
        facts = read(self.dir, 'gen', FILES[0])
        self.assertIn('#define KW_DT_BOOT_EMMC 0\n', facts)
        self.assertIn('#define KW_DT_EMMC0_BASE 0x40010000\n', facts)
        self.assertNotIn('KW_DT_HAS_DW_MSHC', facts)

    def test_common_files(self):
        """dts/common/, one file for each architecture: what a chip without a relative begins with."""
        cpus = {'armv6-m.dtsi': ('cortex-m0', '1'), 'armv7-m.dtsi': ('cortex-m3', '0'), 'riscv.dtsi': ('rv32imc', '0')}
        self.assertEqual(sorted(os.listdir(os.path.join(ROOT, 'dts', 'common'))), sorted(cpus))
        for name, (cpu, relay) in cpus.items():
            text = '#include <%s>\n' % name + read(HERE, 'dt', 'base.dts')
            text = text.replace('"arm,cortex-m0"', '"riscv"' if cpu.startswith('rv') else '"arm,%s"' % cpu)
            self.assertEqual(self.generate(self.preprocessed(text=text), cpu=cpu), (0, ''), name)
            self.assertIn('#define KW_DT_VECTOR_RELAY %s\n' % relay, read(self.dir, 'gen', FILES[0]), name)

    def test_unchanged_files_are_not_written(self):
        self.facts()
        times = [os.stat(os.path.join(self.dir, 'gen', n)).st_mtime_ns for n in FILES]
        for name in FILES:
            os.utime(os.path.join(self.dir, 'gen', name), (1, 1))
        self.facts('/ { kw,board-id = <2>; };')
        after = [os.stat(os.path.join(self.dir, 'gen', n)).st_mtime for n in FILES]
        self.assertGreater(after[0], 1)
        self.assertEqual(after[1:], [1, 1, 1], times)

    def test_an_error_writes_nothing(self):
        self.assertEqual(self.generate(self.tree('&nobody { };'))[0], 1)
        self.assertFalse(os.path.exists(os.path.join(self.dir, 'gen')))


class Notation(Generator):
    def test_numbers(self):
        for cells, value in (('17', 17), ('0xfF', 255), ('(1 + 2 * 3)', 7), ('((1 + 2) * 3)', 9), ('(1 << 4 | 3)', 19),
                             ('(7 & ~2)', 5), ('(10 - 4 - 3)', 3), ('(64 / 4 / 2)', 8), ('(0x100 >> 4)', 16), ('(6 | 1 & 3)', 7), ('(~0)', 0xFFFFFFFF),
                             ('(1 << 2 + 1)', 8), ('( 4294967296 - 1 )', 0xFFFFFFFF)):
            self.assertEqual(int(self.facts('/ { kw,cpu-accept = <%s>; };' % cells)['CPU_ACCEPT'], 0), value, cells)

    def test_later_text_wins(self):
        facts = self.facts('&emmc0 { kw,div-id = <20>; };\n/ { soc { mmc@40010000 { kw,div-xfer = <1>; }; }; };\n'
                           '&emmc0 { kw,div-id = <30>; };')
        self.assertEqual((facts['EMMC0_DIV_ID'], facts['EMMC0_DIV_XFER'], facts['EMMC0_FIFO']), ('30', '1', '512'))

    def test_delete(self):
        self.assertEqual(self.facts('&cpus { kw,vector-relay; };\n&cpus { /delete-property/ kw,vector-relay; };')['VECTOR_RELAY'], '0')
        more = '&emmc0 { status = "disabled"; };\n/ { chosen { kw,boot-media = <3>; /delete-property/ kw,boot-mmc; }; };\n'
        self.assertIn('EMMC0_BASE', self.facts(more))
        for delete in ('/delete-node/ &emmc0;', '&soc { /delete-node/ mmc@40010000; };'):
            self.assertNotIn('EMMC0_BASE', self.facts(more + delete))

    def test_moved_node(self):
        """The label of a deleted node is free again."""
        facts = self.facts('/delete-node/ &emmc0;\n&soc { emmc0: mmc@50000000 { compatible = "snps,dwcmshc-sdhci"; reg = <0x50000000 4>;\n'
                           'kw,power-byte = <0x0F>; kw,div-id = <1>; kw,div-xfer = <2>; kw,power-ms = <3>; }; };')
        self.assertEqual((facts['EMMC0_BASE'], facts['EMMC0_PWR'], facts['EMMC0_POWER_MS']), ('0x50000000', '15', '3'))

    def test_accepted_and_ignored(self):
        self.facts('/ { model = "x"; #address-cells = <1>; #size-cells = <1>; };\n&soc { ranges; };\n&cpu0 { device_type = "cpu"; };')

    def test_disabled_device_may_lack_a_number(self):
        facts = self.facts('&uart0 { /delete-property/ kw,divider; };')
        self.assertIn('UART0_BASE', facts)
        self.assertNotIn('UART0_DIV', facts)

    def test_registers_of_a_hook(self):
        facts = self.facts('&soc { sys: syscon@40060000 { compatible = "kw,placeholder-sys"; reg = <0x40060000 0x100>; }; };')
        self.assertEqual(facts['SYS_BASE'], '0x40060000')

    def test_another_driver(self):
        """A chip names another driver for one controller; the drivers of the others stay."""
        folder = os.path.join(self.dir, 'more')
        for name, cls in (('fast_spi', 'spi'), ('own_uart', 'serial')):
            os.makedirs(os.path.join(folder, cls))
            with open(os.path.join(folder, cls, name + '.json'), 'w') as f:
                json.dump({'compatible': 'x,' + name, 'driver': name, 'class': cls, 'source': 'drivers/%s/%s.c' % (cls, name),
                           'cfg': [{'name': 'base', 'type': 'u32', 'reg': 0}]}, f)
        both = '&uart0 { status = "okay"; };\n/ { chosen { kw,recovery-uart = &uart0; }; };\n'
        mmc, spi, nor, uart = 'drivers/mmc/dw_mshc.c', 'drivers/spi/xspi.c', 'drivers/flash/spi_nor.c', 'drivers/serial/xuart.c'
        for more, drivers in (('', (mmc, spi, nor, uart)),
                              ('&spi0 { compatible = "x,fast_spi"; /delete-property/ kw,divider; };', (mmc, 'drivers/spi/fast_spi.c', nor, uart)),
                              ('&uart0 { compatible = "x,own_uart"; /delete-property/ kw,divider; };',
                               (mmc, spi, nor, 'drivers/serial/own_uart.c')),
                              ('&emmc0 { compatible = "snps,dwcmshc-sdhci"; /delete-property/ kw,fifo-offset; kw,power-byte = <1>; };',
                               ('drivers/mmc/dwcmshc.c', spi, nor, uart))):
            self.facts(both + more, bindings=(BINDINGS, folder))
            self.assertIn('set(KW_DT_DRIVER_SOURCES %s)\n' % ' '.join(drivers), read(self.dir, 'gen', FILES[3]), more)

    def test_more_bindings(self):
        """A second folder adds a driver without a change of the first; the watchdog is a role like the others."""
        folder = os.path.join(self.dir, 'more')
        os.makedirs(os.path.join(folder, 'watchdog'))
        with open(os.path.join(folder, 'watchdog', 'dog.json'), 'w') as f:
            json.dump({'compatible': 'x,dog', 'driver': 'dog', 'class': 'watchdog', 'source': 'drivers/watchdog/dog.c',
                       'cfg': [{'name': 'base', 'type': 'u32', 'reg': 0}], 'defines': ['kw,erratum-late']}, f)
        facts = self.facts('&soc { wdt0: watchdog@40050000 { compatible = "x,dog"; reg = <0x40050000 16>; kw,erratum-late; }; };\n'
                           '/ { chosen { kw,watchdog = &wdt0; }; };', bindings=(BINDINGS, folder))
        self.assertEqual((facts['HAS_WATCHDOG'], facts['HAS_DOG'], facts['DOG_ERRATUM_LATE']), ('1', '1', '1'))
        self.assertIn('#define KW_DEV_WATCHDOG (&kw_dev_wdt0)\n', read(self.dir, 'gen', FILES[1]))


class Errors(Generator):
    """At least one case for each error: code, line in case.dts (0 = the error is in base.dts), what comes behind the base."""
    def refused(self, code, line, more='', edits=(), **kw):
        status, err = self.generate(self.tree(more, edits), **kw)
        self.assertEqual(status, 1, (more, edits))
        m = re.fullmatch(r'(\S+):(\d+): error: (E\d\d): [^\n]+\n', err)
        self.assertTrue(m, err)
        self.assertEqual(m.group(3), code, (more, edits, err))
        if line:
            self.assertEqual((m.group(1), int(m.group(2))), ('case.dts', line), err)
        else:
            self.assertEqual(m.group(1), 'base.dts', err)
        return err

    UART_ON = '&uart0 { status = "okay"; };\n/ { chosen { kw,recovery-uart = &uart0; }; };\n'

    def test_e01_syntax(self):
        for line, more in ((1, '/ { a }'), (1, '/ { kw,board-id = <1> };'), (2, '/ {\nx: kw,board-id = <1>; };'),
                           (1, '/ { a = "b", "c"; };'), (1, '/ { a = [00 11]; };'), (1, '/include/ "x.dtsi"'), (1, '&{/soc} { };'),
                           (1, 'nonsense'), (1, '/ { a = <1>; }'), (2, '&soc {\n/bits/ 8; };'), (1, '/memreserve/ 1 2;'),
                           (1, '/ { a = "open; };'), (1, '/ { a = <(1 + 2>; };')):
            self.refused('E01', line, more)
        self.assertTrue(self.generate(self.tree('/ { chosen {'))[1].startswith('case.dts:1: error: E01: '))

    def test_e01_written_twice(self):
        """Later text wins over the text of a base, not over a line of the same pair of braces."""
        for line, more in ((2, '&emmc0 { kw,div-id = <10>;\nkw,div-id = <200>; };'), (1, '&cpus { kw,vector-relay; kw,vector-relay; };'),
                           (1, '/ { chosen { kw,boot-media = <1 3>; kw,boot-media = <1 3>; }; };'),
                           (3, '&soc { mmc@40010000 { };\nspi@40020000 { };\nmmc@40010000 { }; };')):
            self.assertIn('stands here twice', self.refused('E01', line, more))

    def test_e02_label_of_no_node(self):
        self.refused('E02', 1, '&nobody { };')
        self.refused('E02', 1, '/ { chosen { kw,watchdog = &nobody; }; };')
        self.refused('E02', 0, '/delete-node/ &emmc0;')

    def test_e03_label_twice(self):
        self.refused('E03', 1, '&soc { emmc0: mmc@50000000 { }; };')
        self.refused('E03', 1, '&soc { emmc1: mmc@40010000 { }; };')

    def test_e04_no_integer(self):
        for cell in ('0x100000000', '12u', 'KB', '010', '(1 - 2)', '(1 / 0)', '(1 << 32)', '1.5'):
            self.refused('E01' if cell == '1.5' else 'E04', 1, '/ { kw,board-id = <%s>; };' % cell)

    def test_e05_unknown_device(self):
        self.refused('E05', 0, edits=[('"snps,dw-mshc"', '"snps,dw-mhsc"')])
        self.refused('E05', 1, '&spi0 { compatible = "usb"; };')
        self.refused('E05', 0, '&spi0 { /delete-property/ compatible; };')
        self.refused('E05', 1, '&soc { x: thing@1 { reg = <1 1>; status = "disabled"; }; };')
        self.facts('&soc { x: thing@1 { compatible = "x,y"; reg = <1 1>; status = "disabled"; }; };')

    def test_e06_unknown_property(self):
        for line, more in ((1, '/ { kw,rom-version = <1>; };'), (1, '/ { chosen { kw,boot-uart = &uart0; }; };'),
                           (1, '&cpus { kw,reset-hz = <1>; };'), (1, '&emmc0 { kw,power-byte = <15>; };'), (1, '&uart0 { kw,div = <1>; };'), (1, '&code_ram { kw,x; };'),
                           (1, '&cpu0 { kw,x; };'), (1, '&soc { kw,x; };')):
            self.refused('E06', line, more)
        self.refused('E06', 1, '&soc { s: syscon@1 { compatible = "kw,placeholder-sys"; reg = <1 1>; status = "okay"; }; };')

    def test_e07_missing(self):
        for name in ('kw,div-id = <10>;', 'kw,chip-id = <0x4B7F>;', 'kw,loader-ram-size = <0x400>;', 'kw,poll-cycles = <9>;',
                     'reg = <0x40010000 0x1000>;', 'kw,divider = <0>;'):
            self.refused('E07', 0, edits=[(name, '')])
        self.refused('E07', 0, edits=[('nor0: flash', 'flash'), ('kw,boot-flash = &nor0;', '')])
        self.refused('E07', 0, '/ { chosen { /delete-property/ kw,boot-media; }; };')

    def test_e08_wrong_kind_or_range(self):
        for line, more in ((1, '&emmc0 { kw,div-id = <256>; };'), (1, '&emmc0 { kw,div-id = "10"; };'),
                           (1, '&emmc0 { kw,div-id = <1 2>; };'), (1, '&emmc0 { kw,fifo-offset = <0x180>; };'),
                           (1, '&uart0 { kw,divider = <0>; };'), (1, '&uart0 { kw,divider = <0x100000>; };'),
                           (1, '&spi0 { kw,divider = <0x10000>; };'), (1, '&cpus { kw,vector-relay = <1>; };'),
                           (1, '&emmc0 { status = "ok"; };'), (1, '&emmc0 { reg = <0x40010000>; };'), (1, '&nor0 { reg = <1>; };'),
                           (1, '/ { chosen { kw,boot-mmc = <&emmc0>; }; };'),
                           (1, '&soc { n: flash@9 { compatible = "jedec,spi-nor"; reg = <0>; }; };'),
                           (1, '&uart0 { n: flash@0 { compatible = "jedec,spi-nor"; reg = <0>; status = "disabled"; }; };'),
                           (1, '&spi0 { u: serial@1 { compatible = "kw,placeholder-uart"; status = "disabled"; }; };')):
            self.refused('E08', line, more)

    def test_e08_clock_and_cycles(self):
        """With less than 1000 Hz, or 0 cycles for a turn, a bounded wait would have no bound."""
        for name, bad, least in (('kw,clock-hz', (0, 1, 500, 999), 1000), ('kw,poll-cycles', (0,), 1), ('kw,loop-cycles', (0,), 1)):
            for value in bad:
                self.assertIn(name, self.refused('E08', 1, '&cpus { %s = <%d>; };' % (name, value)))
            self.facts('&cpus { %s = <%d>; };' % (name, least))

    def test_e08_register_outside_the_window(self):
        size = ('reg = <0x40010000 0x1000>;', 'reg = <0x40010000 %s>;')
        for window, fifo in (('0x100', '0x200'), ('0x200', '0x200'), ('0x100', '0x100')):
            self.assertIn('kw,fifo-offset', self.refused('E08', 1, '&emmc0 { kw,fifo-offset = <%s>; };' % fifo,
                                                         [(size[0], size[1] % window)]))
        self.facts('&emmc0 { kw,fifo-offset = <0x100>; };', [(size[0], size[1] % '0x104')])

    def test_e09_memory(self):
        self.refused('E09', 0, edits=[('kw,code-ram = &code_ram;', '')])
        self.refused('E09', 1, '/ { chosen { kw,data-ram = &emmc0; }; };')
        self.refused('E09', 0, '&data_ram { /delete-property/ reg; };')

    def test_e10_role(self):
        self.refused('E10', 1, '/ { chosen { kw,recovery-uart = &uart0; }; };')
        self.refused('E10', 1, '/ { chosen { kw,boot-mmc = &spi0; }; };')
        self.refused('E10', 1, '/ { chosen { kw,watchdog = &soc; }; };')

    def test_e11_two_devices_of_one_driver(self):
        self.refused('E11', 1, '&soc { u1: serial@40031000 { compatible = "kw,placeholder-uart"; reg = <0x40031000 16>; '
                     'kw,divider = <1>; }; };\n' + self.UART_ON)

    def test_e12_unused_device(self):
        self.refused('E12', 0, '&uart0 { status = "okay"; };')

    def test_e13_bus_disabled(self):
        self.refused('E13', 0, '&spi0 { status = "disabled"; };')

    def test_e14_media(self):
        for media in ('1 1', '1 2', '0', '4', '1 3 3', '1', '3'):
            self.refused('E14', 1, '/ { chosen { kw,boot-media = <%s>; }; };' % media)
        self.refused('E14', 0, '/ { chosen { /delete-property/ kw,boot-flash; }; };\n/delete-node/ &nor0;\n&spi0 { status = "disabled"; };')
        self.refused('E14', 1, '/ { chosen { kw,boot-media = <>; }; };')

    def test_e15_regions(self):
        for more in ('&code_ram { reg = <0x10000000 0>; };', '&code_ram { reg = <0x10000000 0x1001>; };',
                     '&code_ram { reg = <0x10000002 0x1000>; };', '&code_ram { reg = <0xFFFFF004 0x1000>; };',
                     '/ { chosen { kw,loader-ram-size = <0x1004>; }; };', '/ { chosen { kw,loader-ram-size = <0x3FE>; }; };'):
            self.refused('E15', 1, more)
        named = 'code_ram: memory@10000000 { reg = <0x10000000 0x1000>'      # the same with a node that is named as it should be
            # 올바른 이름의 노드로 같은 작업을 한다.
        for name, reg, text in (('10000002', '0x10000002 0x1000', 'no multiple of 4'), ('fffff004', '0xFFFFF004 0x1000', 'too long'),
                                ('1ffff004', '0x1FFFF004 0x1000', 'overlaps')):
            self.assertIn(text, self.refused('E15', 0, edits=[(named, 'code_ram: memory@%s { reg = <%s>' % (name, reg))]))

    def test_e15_memory_of_bl1(self):
        """The places of BL1: the end of code RAM, and the end of data RAM behind the shared block."""
        self.assertIn('same memory', self.refused('E15', 1, '/ { chosen { kw,code-ram = &data_ram; kw,data-ram = &data_ram; }; };'))
        self.assertIn('same memory', self.refused('E15', 0, '/ { chosen { kw,code-ram = &data_ram; }; };'))
        for size in ('0x800', '0x1000', '0x102C'):
            self.assertIn('no room', self.refused('E15', 1, '&data_ram { reg = <0x20000000 %s>; };' % size))
        self.facts('&data_ram { reg = <0x20000000 0x1030>; };')
        self.assertIn('part of code RAM', self.refused('E15', 1, '/ { chosen { kw,loader-ram-size = <0x1000>; }; };'))
        self.facts('/ { chosen { kw,loader-ram-size = <0xFFC>; }; };')

    def test_e15_name_and_address(self):
        for line, more in ((1, '&emmc0 { reg = <0x40018000 0x1000>; };'), (1, '&uart0 { reg = <0x40031000 0x1000>; };'),
                           (1, '&code_ram { reg = <0x18000000 0x1000>; };'), (1, '&spi0 { reg = <0x40010000 0x1000>; };'),
                           (1, '/ { more: memory { reg = <0x30000000 4>; }; };'), (1, '&soc { s: syscon { '
                            'compatible = "kw,placeholder-sys"; reg = <0x40050000 4>; }; };'),
                           (1, '&cpus { cpu@2 { compatible = "arm,cortex-m0"; reg = <1>; }; };')):
            self.assertIn('named after its address', self.refused('E15', line, more))
        self.assertIn('named after its address', self.refused('E15', 0, edits=[('flash@0', 'flash@1')]))
        self.facts('/ { rom: memory@00000000 { reg = <0 0x1000>; }; more: memory@3000000C { reg = <0x3000000c 4>; }; };')

    def test_e15_registers(self):
        """The registers of a device: a window of its own, outside of the memories."""
        device = '&soc { %s@%s { compatible = "kw,placeholder-sys"; reg = <0x%s %s>; }; };'
        for address, size, text in (('40050002', '0x100', 'no multiple of 4'), ('40050000', '0', 'is empty'),
                                    ('40050000', '6', 'no multiple of 4'), ('fffff000', '0x2000', 'too long'),
                                    ('40010000', '0x1000', 'overlaps mmc@40010000'), ('40010ffc', '8', 'overlaps mmc@40010000'),
                                    ('4000fffc', '8', 'overlaps mmc@40010000'), ('4001fffc', '0x2000', 'overlaps spi@40020000'),
                                    ('20001000', '0x100', 'overlaps memory@20000000'), ('10000ffc', '4', 'overlaps memory@10000000')):
            self.assertIn(text, self.refused('E15', 1, device % ('sys', address, address, size)))
        self.facts(device % ('sys', '40011000', '40011000', '0xF000'))                  # from one neighbour to the other
            # 한 이웃에서 다른 이웃으로
        self.facts(device % ('sys', '40030000', '40030000', '0x1000'))                  # uart0 lies there, but is disabled
            # uart0이 그곳에 있지만 비활성화되어 있다.
        self.refused('E15', 0, '&uart0 { status = "okay"; };\n/ { chosen { kw,recovery-uart = &uart0; }; };',
                     [('serial@40030000', 'serial@40020ffc'), ('<0x40030000 0x1000>', '<0x40020ffc 0x1000>')])
        self.refused('E15', 1, '&uart0 { reg = <0x40030000 0>; };')                      # a disabled device, too
            # 비활성화된 장치도 포함한다.

    def test_e16_cpu(self):
        self.refused('E16', 0, cpu='cortex-m3')
        self.refused('E16', 0, cpu='rv32imc')
        self.refused('E16', 0, '/delete-node/ &cpu0;')
        self.refused('E16', 0, '&cpu0 { reg = <1>; };')
        self.refused('E16', 1, '&cpus { cpu@1 { compatible = "arm,cortex-m4"; reg = <1>; }; };')
        self.facts('&cpu0 { compatible = "riscv"; };', cpu='rv32imc_zicsr')

    def test_e17_delete_what_is_not_there(self):
        for more in ('/delete-node/ &nobody;', '&soc { /delete-node/ mmc@1; };', '&cpus { /delete-property/ kw,vector-relay; };'):
            self.refused('E17', 1, more)

    def test_e18_bindings(self):
        def changed(path, change):
            folder = os.path.join(self.dir, 'bindings')
            shutil.rmtree(folder, True)
            shutil.copytree(BINDINGS, folder)
            data = json.loads(read(folder, path))
            change(data)
            with open(os.path.join(folder, path), 'w') as f:
                json.dump(data, f)
            status, err = self.generate(self.tree(self.UART_ON), bindings=(folder,))
            self.assertEqual(status, 1, path)
            self.assertRegex(err, r'^\S+:\d+: error: E18: [^\n]+\n$')
            return err
        uart = 'serial/xuart.json'
        for change in (lambda b: b.update(extra=1), lambda b: b.pop('driver'), lambda b: b['cfg'][0].update(type='u64'),
                       lambda b: b['cfg'][0].update(prop='kw,x'), lambda b: b.update({'class': 'usb'}), lambda b: b.update(cfg=[]),
                       lambda b: b.update(compatible='snps,dw-mshc'), lambda b: b.update(defines=[{'prop': 'kw,x'}]),
                       lambda b: b['cfg'][0].update(unit='Hz'), lambda b: b['cfg'][1].update(offset=4)):
            changed(uart, change)
        changed('flash/spi_nor.json', lambda b: b['cfg'][0].update({'class': 'usb'}))
        changed('classes.json', lambda b: b['spi'].update(colour='red'))
        for name in ('SPI', 'none', '1spi', 'my-spi'):
            changed('classes.json', lambda b: b.update({name: b['spi']}))
        self.assertIn('two facts', changed(uart, lambda b: b.update(driver='watchdog')))
        with open(os.path.join(self.dir, 'bindings', uart), 'w') as f:
            f.write('{\n"compatible": \n')
        self.assertIn('xuart.json:3: error: E18', self.generate(self.tree(), bindings=(os.path.join(self.dir, 'bindings'),))[1])


if __name__ == '__main__':
    if len(sys.argv) > 1:
        CC = sys.argv.pop(1)
    unittest.main()
