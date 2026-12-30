#!/usr/bin/env python3
"""kw-rom: tests of scripts/kwdtgen.py: its output for the reference board, and one planted mistake for every error it knows.

usage: test_kwdtgen.py --cc COMPILER        (its preprocessor joins the files of the reference board)

dt/ref_m0/ holds the four files for board "ref_m0" as they must be, dt/good.dts a small tree in which the mistakes are planted."""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'scripts'))
import kwdtgen          # noqa: E402

CC = None
BINDINGS = os.path.join(ROOT, 'dts', 'bindings')

# error, text of good.dts, what replaces it, and the text in whose line the error must be found; None: in the changed line
# 오류, good.dts의 원문, 대체할 텍스트, 오류가 보고되어야 하는 줄의 텍스트 순이다. None이면 수정한 줄이다
MISTAKES = (
    ('E01', 'kw,rom-version = <7>;', 'kw,rom-version = <7>', '    kw,cpu-accept'),
    ('E01', 'kw,rom-version = <7>;', 'kw,rom-version = 7;', None),
    ('E01', 'model = "small tree"', 'model = "small", "tree"', None),
    ('E01', 'model = "small tree"', 'model = "small tree', None),
    ('E01', 'ranges;', '/bits/ 8;', None),
    ('E01', 'ranges;', 'label: ranges;', None),
    ('E01', 'ranges;', 'ranges = [00 01];', None),
    ('E01', '/dts-v1/;', '/include/ "other.dtsi"', None),
    ('E01', '&emmc0 { status = "okay";', '&{/soc} { status = "okay";', None),
    ('E01', '&cpus { /delete-property/ kw,loop-cycles; kw,loop-cycles = <(30 / 2 - 1)>; };', '&cpus { ranges;', '&cpus {'),
    ('E01', 'kw,board-id = <0x12>;', 'kw,board-id = <(1 + 2>;', None),
    ('E01', '/delete-node/ &cpu2;', 'soc2: &soc { };', None),
    ('E02', '&emmc0 { status', '&emmc9 { status', None),
    ('E02', 'kw,boot-mmc = &emmc0', 'kw,boot-mmc = &emmc9', None),
    ('E02', 'kw,board-id = <0x12>', 'kw,board-id = <&board>', None),
    ('E03', 'uart1: serial@40038000', 'uart0: serial@40038000', None),
    ('E04', 'kw,board-id = <0x12>', 'kw,board-id = <0x1G>', None),
    ('E04', 'kw,board-id = <0x12>', 'kw,board-id = <0x100000000>', None),
    ('E04', 'kw,board-id = <0x12>', 'kw,board-id = <(3 - 4)>', None),
    ('E04', 'kw,board-id = <0x12>', 'kw,board-id = <(1 / 0)>', None),
    ('E04', 'kw,board-id = <0x12>', 'kw,board-id = <KB(4)>', None),
    ('E04', 'kw,board-id = <0x12>', 'kw,board-id = <((1 - 8) / 2 + 100)>', None),       # C and Python round it differently
        # C와 Python의 반올림 방식이 다르다
    ('E04', 'kw,board-id = <0x12>', 'kw,board-id = <(100 - 7 / (1 - 3))>', None),
    ('E04', 'kw,board-id = <0x12>', 'kw,board-id = <((5)(6))>', None),
    ('E04', 'kw,board-id = <0x12>', 'kw,board-id = <(7 // 2)>', None),
    ('E04', 'kw,board-id = <0x12>', 'kw,board-id = <(010 + 2)>', None),                 # 8 in C
        # C에서는 8이다
    ('E04', 'kw,board-id = <0x12>', 'kw,board-id = <(1 << (0 - 1))>', None),
    ('E04', 'kw,board-id = <0x12>', 'kw,board-id = <()>', None),
    ('E05', '"kw,placeholder-uart"', '"kw,placeholder-uarts"', None),
    ('E05', 'compatible = "kw,placeholder-uart"; ', '', None),
    ('E06', 'kw,div-id = <10>;', 'kw,div-id = <10>; kw,div-idx = <10>;', None),
    ('E06', 'kw,div-id = <11>;', 'kw,fifo-offset = <0x100>;', None),                    # on a disabled device as well
        # 비활성 장치에서도 확인한다
    ('E06', 'kw,board-id = <0x12>', 'kw,board-id = <0x12>; kw,clock-hz = <1>', None),
    ('E06', 'kw,vector-relay;', 'kw,vector-table;', None),
    ('E06', 'reg = <0x40060000 0x1000>;', 'reg = <0x40060000 0x1000>; status = "okay";', None),
    ('E06', 'chosen {', 'chosen { more { };', 'chosen {'),
    ('E07', 'kw,divider = <69>;', '', None),
    ('E07', 'kw,divider = <0>;', '', 'spi0:'),
    ('E07', 'kw,chip-id = <0x4B7E>;', '', ''),
    ('E07', 'ranges;', 'serial@0 { compatible = "kw,placeholder-uart"; reg = <0 4>; kw,divider = <1>; };', None),     # no label
        # 레이블 없음
    ('E07', 'kw,boot-media = <3 1>;', '', 'chosen {'),
    ('E08', 'kw,divider = <69>', 'kw,divider = <0>', None),                             # min
        # 최솟값
    ('E08', 'kw,divider = <69>', 'kw,divider = <0x100000>', None),                      # max
        # 최댓값
    ('E08', 'kw,divider = <0>', 'kw,divider = <0x10000>', None),                        # u16
        # u16 형식
    ('E08', 'kw,divider = <69>', 'kw,divider = <69 1>', None),
    ('E08', 'kw,divider = <69>', 'kw,divider = "69"', None),
    ('E08', 'kw,fifo-offset = <0x200>', 'kw,fifo-offset = <0x180>', None),              # enum
        # enum 형식
    ('E08', 'kw,erratum-reset-twice;', 'kw,erratum-reset-twice = <1>;', None),
    ('E08', 'status = "okay"', 'status = "ok"', None),
    ('E08', 'kw,div-id = <11>', 'kw,div-id = <256>', None),
    ('E08', 'kw,chip-id = <0x4B7E>', 'kw,chip-id = <0>', None),
    ('E08', 'reg = <0>; };\n        };', 'reg = <1>; };\n        };', None),              # the driver has one chip select
        # 이 드라이버에는 칩 선택 신호가 하나 있다
    ('E08', 'reg = <0x40020000 0x1000>', 'reg = <0x40020000>', None),
    ('E09', 'kw,rom = &rom;', '', 'chosen {'),
    ('E09', 'kw,rom = &rom;', 'kw,rom = &cpus;', None),
    ('E10', 'kw,recovery-uart = &uart0', 'kw,recovery-uart = &uart1', None),
    ('E10', 'kw,recovery-uart = &uart0', 'kw,recovery-uart = &spi0', None),
    ('E11', 'sys: syscon', 'uart2: serial@0 { compatible = "kw,placeholder-uart"; reg = <0 4>; kw,divider = <1>; }; sys: syscon',
     None),
    ('E12', 'kw,recovery-uart = &uart0;', '', 'uart0:'),
    ('E13', 'compatible = "kw,placeholder-spi";', 'compatible = "kw,placeholder-spi"; status = "disabled";', 'nor0:'),
    ('E13', 'uart0: serial@40030000 {', 'nor1: flash@1 { compatible = "jedec,spi-nor"; reg = <0 0>; };\n        uart0: x {',
     'nor1:'),
    ('E13', 'nor0: flash@0 {', 'mmc@1 { compatible = "snps,dw-mshc"; reg = <1>; status = "disabled"; };\n            nor0: flash@0 {',
     None),                                                                             # a bus of the CPU is meant
         # CPU의 버스를 가리킨다
    ('E13', 'nor0: flash@0 {', 'sys2: syscon@1 { compatible = "kw,placeholder-sys"; reg = <1>; };\n            nor0: flash@0 {', None),
    ('E14', 'kw,boot-media = <3 1>', 'kw,boot-media = <3 1 3>', None),
    ('E14', 'kw,boot-media = <3 1>', 'kw,boot-media = <3 1 2>', None),
    ('E14', 'kw,boot-media = <3 1>', 'kw,boot-media = <3 1 4>', None),
    ('E14', 'kw,boot-media = <3 1>', 'kw,boot-media = <3>', None),                      # the board names an eMMC host
        # 보드가 eMMC 호스트를 지정한다
    ('E14', 'kw,boot-mmc = &emmc0;', '', 'kw,boot-media'),
    ('E15', 'reg = <0x20000000 0x8000>', 'reg = <0x20000000 0>', None),
    ('E15', 'reg = <0x20000000 0x8000>', 'reg = <0x20000000 0x8002>', None),
    ('E15', 'reg = <0x20000000 0x8000>', 'reg = <0x10010000 0x8000>', None),
    ('E15', 'rom: rom@0 {', 'rom: rom@100 {', None),                                    # the name of a node is its address
        # 노드 이름이 곧 주소다
    ('E15', 'cpu1: cpu@1 {', 'cpu1: cpu@10 {', None),
    ('E15', 'nor0: flash@0 {', 'nor0: flash@1 {', None),
    ('E15', 'uart0: serial@40030000 {', 'uart0: serial {', None),
    ('E15', 'reg = <0x40030000 0x1000>', 'reg = <0x40050000 0x1000>', None),
    ('E15', 'reg = <0x40018000 0x1000>', 'reg = <0x40019000 0x1000>', None),            # on a disabled device as well
        # 비활성 장치에서도 확인한다
    ('E15', 'serial@40030000 { compatible = "kw,placeholder-uart"; reg = <0x40030000 0x1000>',      # the address of spi0
        # spi0의 주소
     'serial@40020000 { compatible = "kw,placeholder-uart"; reg = <0x40020000 0x1000>', None),
    ('E15', 'serial@40030000 { compatible = "kw,placeholder-uart"; reg = <0x40030000 0x1000>',      # reaches into sys
        # sys 영역까지 침범한다
     'serial@4005f800 { compatible = "kw,placeholder-uart"; reg = <0x4005F800 0x1000>', 'sys: syscon'),
    ('E15', 'serial@40030000 { compatible = "kw,placeholder-uart"; reg = <0x40030000 0x1000>',      # in data RAM
        # 데이터 RAM 안에 있다
     'serial@20000000 { compatible = "kw,placeholder-uart"; reg = <0x20000000 0x1000>', None),
    ('E15', 'rom: rom@0 {', 'other: memory@40030800 { reg = <0x40030800 0x10>; };\n    rom: rom@0 {', 'uart0:'),   # any memory node
        # 임의의 메모리 노드
    ('E15', 'reg = <0x40030000 0x1000>', 'reg = <0x40030000 0>', None),
    ('E15', 'reg = <0x40030000 0x1000>', 'reg = <0x40030000 0x1002>', None),
    ('E15', 'serial@40030000 { compatible = "kw,placeholder-uart"; reg = <0x40030000 0x1000>',
     'serial@40030001 { compatible = "kw,placeholder-uart"; reg = <0x40030001 0x1000>', None),
    ('E15', 'serial@40030000 { compatible = "kw,placeholder-uart"; reg = <0x40030000 0x1000>',      # beyond 32 bits
        # 32비트 범위를 벗어난다
     'serial@fffff000 { compatible = "kw,placeholder-uart"; reg = <0xFFFFF000 0x2000>', None),
    ('E16', 'kw,vector-relay;', '', 'cpus: cpus'),                                      # no exception would reach an image
        # 어떤 예외도 이미지에 전달되지 않는다
    ('E16', 'kw,cpu-accept = <(1 << 1 | 4)>', 'kw,cpu-accept = <8>', None),             # images for a Cortex-M3 alone
        # Cortex-M3 전용 이미지
    ('E16', 'kw,cpu-accept = <(1 << 1 | 4)>', 'kw,cpu-accept = <(1 << 1 | 8)>', None),  # and in addition
        # 여기에 더해
    ('E16', 'cpu1: cpu@1 { compatible = "arm,cortex-m0"; reg = <1>', 'cpu1: cpu@1 { compatible = "arm,cortex-m0"; reg = <3>', None),
    ('E16', 'cpu1: cpu@1 { compatible = "arm,cortex-m0"', 'cpu1: cpu@1 { compatible = "arm,cortex-m3"', None),
    ('E16', '/delete-node/ &cpu2;', '/delete-node/ &cpu2; /delete-node/ &cpu1; /delete-node/ &cpu0;', 'cpus: cpus'),
    ('E17', '/delete-node/ &cpu2;', '/delete-node/ &cpu3;', None),
    ('E17', '/delete-property/ kw,loop-cycles;', '/delete-property/ kw,loops;', None),
    ('E17', '/delete-property/ kw,loop-cycles;', '/delete-node/ cpu@7;', None),
)

# file below dts/bindings/, text, what replaces it; all are E18
# dts/bindings/ 아래 파일, 원문, 대체할 텍스트 순이다. 모두 E18이다
WRONG_BINDINGS = (
    ('serial/xuart.json', '"driver":', '"drivers":'),
    ('spi/xspi.json', '"type": "u16"', '"type": "u12"'),
    ('serial/xuart.json', '"min": 1', '"least": 1'),
    ('serial/xuart.json', '"min": 1', '"min": 1, "default": 0'),
    ('serial/xuart.json', '"prop": "kw,divider", ', ''),
    ('serial/xuart.json', '"kw,placeholder-uart"', '"kw,placeholder-spi"'),
    ('serial/xuart.json', '"driver": "xuart"', '"driver": "xspi"'),
    ('serial/xuart.json', '"class": "serial"', '"class": "uart"'),
    ('serial/xuart.json', '"name": "div"', '"name": "base"'),                           # two numbers of one name
        # 한 이름에 숫자 두 개
    ('serial/xuart.json', '"cfg": [', '"cfg": [['),
    ('flash/spi_nor.json', '"parent": "spi"', '"parent": "i2c"'),
    ('classes.json', '"header": "kw/drivers/spi.h", ', ''),
)


def read(path):
    with open(path, encoding='utf-8') as f:
        return f.read()


def write(path, text):
    with open(path, 'w', encoding='utf-8') as f:
        f.write(text)


class Generator(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory(prefix='kwdtgen-')
        self.addCleanup(folder.cleanup)
        self.tmp = os.path.realpath(folder.name)
        text = read(os.path.join(HERE, 'dt', 'good.dts'))       # this text does not go through the preprocessor
                                                                # 이 텍스트는 전처기를 거치지 않는다
        self.good = re.sub(r'/\*.*?\*/', lambda m: re.sub(r'[^\n]', ' ', m[0]), text, flags=re.S)

    def small(self, text, bindings=BINDINGS):
        path = os.path.join(self.tmp, 'good.dts')
        write(path, text)
        return kwdtgen.generate(self.tmp, path, [bindings], 'cortex-m0')

    def facts(self, text):
        return dict(re.findall(r'^#define KW_DT_(\w+) (\S+)$', self.small(text)['devicetree_facts.h'], flags=re.M))

    def board(self, soc, *levels):
        """The preprocessed tree of a board; `levels`: its directory and those of its bases."""
        path = os.path.join(self.tmp, 'tree.pp')
        write(path + '.in', '#include <board.dts>\n')
        path_of = [os.path.join(ROOT, d) for d in
                   ['soc/' + soc, 'soc', *('boards/' + n for n in levels), 'boards', 'dts/common']]
        subprocess.run([CC, '-E', '-x', 'assembler-with-cpp', '-undef', '-nostdinc', *('-I' + d for d in path_of), path + '.in',
                        '-o', path], check=True, timeout=600)
        return path

    def refused(self, call, *arguments):
        with self.assertRaises(kwdtgen.Error) as caught:
            call(*arguments)
        return str(caught.exception)

    def test_reference_board(self):
        """All four files, made by the program itself, with two orders of Python's sets."""
        path = self.board('kwref_arm', 'ref_m0')
        for seed in ('0', '1'):
            out = os.path.join(self.tmp, seed)
            subprocess.run([sys.executable, '-B', os.path.join(ROOT, 'scripts', 'kwdtgen.py'), '--root', ROOT, '--in', path, '-b',
                            BINDINGS, '--cpu', 'cortex-m0', '--out', out], check=True, timeout=600,
                           env={**os.environ, 'PYTHONHASHSEED': seed})
            golden = os.path.join(HERE, 'dt', 'ref_m0')
            self.assertEqual(sorted(os.listdir(out)), sorted(os.listdir(golden)))
            for name in os.listdir(golden):
                with self.subTest(file=name, seed=seed):
                    self.assertEqual(read(os.path.join(out, name)), read(os.path.join(golden, name)))

    def test_unchanged_file_is_not_written(self):
        path, out = self.board('kwref_arm', 'ref_m0'), os.path.join(self.tmp, 'out')
        command = [sys.executable, '-B', os.path.join(ROOT, 'scripts', 'kwdtgen.py'), '--root', ROOT, '--in', path, '-b', BINDINGS,
                   '--cpu', 'cortex-m0', '--out', out]
        subprocess.run(command, check=True, timeout=600)
        facts = os.path.join(out, 'devicetree_facts.h')
        os.utime(facts, (1, 1))
        write(os.path.join(out, 'devicetree_generated.h'), 'old')
        subprocess.run(command, check=True, timeout=600)
        self.assertEqual(os.stat(facts).st_mtime, 1)
        self.assertNotEqual(read(os.path.join(out, 'devicetree_generated.h')), 'old')

    def test_program_reports(self):
        """An error ends the program with one line and exit code 1, and writes nothing."""
        write(os.path.join(self.tmp, 'bad.dts'), '/ { };')
        out = os.path.join(self.tmp, 'none')
        done = subprocess.run([sys.executable, '-B', os.path.join(ROOT, 'scripts', 'kwdtgen.py'), '--root', self.tmp, '--in',
                               os.path.join(self.tmp, 'bad.dts'), '-b', BINDINGS, '--cpu', 'cortex-m0', '--out', out],
                              capture_output=True, text=True, timeout=600)
        self.assertEqual(done.returncode, 1)
        self.assertRegex(done.stderr, r'^bad\.dts:1: error: E07: [^\n]*\n$')
        self.assertFalse(os.path.exists(out) and os.listdir(out))

    def test_absent_device(self):
        """A device that the board does not enable leaves no object and no source."""
        texts = kwdtgen.generate(ROOT, self.board('kwref_arm', 'ref_m0_n', 'ref_m0'), [BINDINGS], 'cortex-m0')
        self.assertNotIn('emmc0', texts['devicetree_generated.c'] + texts['devicetree_generated.h'])
        self.assertNotIn('kw_mmc', texts['devicetree_generated.c'] + texts['devicetree_generated.h'])
        self.assertNotIn('drivers/mmc/', texts['devicetree_generated.cmake'])
        self.assertIn('set(KW_DT_CLASS_SOURCES "")\n', texts['devicetree_generated.cmake'])
        self.assertIn('#define KW_DEV_BOOT_MMC (&kw_dev_absent)\n', texts['devicetree_generated.h'])

    def test_device_handles(self):
        h = self.small(self.good)['devicetree_generated.h']
        self.assertIn('#define KW_DT_HANDLE_BOOT_FLASH KW_DT_HANDLE_NOR0', h)
        self.assertIn('#define KW_DT_HANDLE_WATCHDOG KW_MAKE_HANDLE(watchdog, 0)', h)
        self.assertIn('_visit(2, SPI, kw_dev_spi0) _visit(3, FLASH, kw_dev_nor0)', h)
        for label in ('absent', 'boot_flash', 'BOOT_FLASH', 'RECOVERY_UART', 'watchdog'):
            with self.subTest(label=label):
                self.assertIn('E18', self.refused(self.small, self.good.replace('nor0', label)))

    def test_notation(self):
        """The small tree without a mistake: expressions, defaults, deletions, later text, a disabled device."""
        f = self.facts(self.good)
        for name, value in {'CHIP_ID': '0x00004B7E', 'CPU_ACCEPT': '0x00000006', 'BOARD_ID': '0x00000012', 'NUM_CPUS': '2',
                            'CODE_RAM_SIZE': '0x00020000', 'VECTOR_RELAY': '1', 'LOOP_CYCLES': '14', 'BOOT_MEDIA': '0x00000103',
                            'EMMC0_FIFO': '512', 'EMMC0_POWER_MS': '1', 'EMMC1_DIV_ID': '11', 'EMMC1_BASE': '0x40018000',
                            'DW_MSHC_ERRATUM_RESET_TWICE': '1', 'SYS_BASE': '0x40060000', 'BOOT_STREAM': '1'}.items():
            self.assertEqual(f.get(name), value, name)
        for name in ('COREID_REG', 'EMMC1_DIV_XFER', 'HAS_DWCMSHC', 'UART1_BASE'):
            self.assertNotIn(name, f)
        user = self.facts(self.good.replace('<3 1>', '<2 3>'))
        self.assertEqual((user['BOOT_EMMC'], user['BOOT_MEDIA']), ('2', '0x00000302'))

    def test_place_of_an_error(self):
        """Line markers of the preprocessor name the file that a person edits."""
        text = '# 1 "wrapper"\n# 5 "%s/soc.dtsi" 1\n/ { };\n/ {\n!' % self.tmp
        self.assertRegex(self.refused(self.small, text), r'^soc\.dtsi:7: error: E01: ')

    def test_mistakes(self):
        self.assertEqual({m[0] for m in MISTAKES}, {'E%02d' % n for n in range(1, 18)})
        for code, old, new, place in MISTAKES:
            with self.subTest(code=code, old=old, new=new):
                self.assertEqual(self.good.count(old), 1)
                text = self.good.replace(old, new)
                at = text.index(place) if place is not None else self.good.index(old)
                self.assertRegex(self.refused(self.small, text), r'^good\.dts:%d: error: %s: \S' % (text.count('\n', 0, at) + 1, code))

    def test_wrong_cpu(self):
        path = os.path.join(self.tmp, 'good.dts')
        write(path, self.good)
        for cpu in ('cortex-m3', 'rv32imc'):
            self.assertIn(': E16: ', self.refused(kwdtgen.generate, self.tmp, path, [BINDINGS], cpu))

    def test_cpu_kinds(self):
        """kw,cpu-accept names the CPU of the chip, and only what it executes; a CPU that can move its vectors needs no relay."""
        path = os.path.join(self.tmp, 'good.dts')
        for cpu, right, wrong in (('cortex-m0', (2, 6), (4, 8)), ('cortex-m0plus', (2, 4, 6), (8,)), ('cortex-m3', (8, 14), (2, 16)),
                                  ('cortex-m4', (16, 32, 48), (8, 64)), ('cortex-m7', (64, 448), (32, 512)),
                                  ('rv32imc', (0x10000,), (2, 0x10002)), ('cortex-m33', (), (2, 8, 512))):
            text = self.good.replace('arm,cortex-m0', 'riscv' if cpu[:2] == 'rv' else 'arm,' + cpu)
            text = text if cpu == 'cortex-m0' else text.replace('kw,vector-relay;', '')
            for accept in right + wrong:
                with self.subTest(cpu=cpu, accept=accept):
                    write(path, text.replace('<(1 << 1 | 4)>', '<%d>' % accept))
                    if accept in right:
                        kwdtgen.generate(self.tmp, path, [BINDINGS], cpu)
                    else:
                        self.assertIn(': E16: ', self.refused(kwdtgen.generate, self.tmp, path, [BINDINGS], cpu))

    def test_wrong_bindings(self):
        for name, old, new in WRONG_BINDINGS:
            with self.subTest(file=name, new=new):
                copy = os.path.join(self.tmp, 'bindings')
                shutil.copytree(BINDINGS, copy)
                text = read(os.path.join(copy, name))
                self.assertIn(old, text)
                write(os.path.join(copy, name), text.replace(old, new, 1))
                self.assertRegex(self.refused(self.small, self.good, copy), r'^\S+:\d+: error: E18: ')
                shutil.rmtree(copy)

    def test_second_directory_of_bindings(self):
        """It may bring drivers alone; the classes are those of the first."""
        more = os.path.join(self.tmp, 'more')
        os.mkdir(more)
        write(os.path.join(more, 'x.json'), '{"compatible": "other,uart", "driver": "x", "class": "serial", "source": "x.c", '
              '"cfg": [{"name": "base", "type": "u32", "reg": 0}], "defines": [{"prop": "kw,depth", "default": 4}]}')
        path = os.path.join(self.tmp, 'good.dts')
        write(path, self.good.replace('interrupts-are = "not looked at"; status = "disabled";', 'reg = <0x40038000 0x1000>;')
              .replace('recovery-uart = &uart0', 'recovery-uart = &uart1').replace('kw,divider = <69>;', 'status = "disabled";'))
        texts = kwdtgen.generate(self.tmp, path, [BINDINGS, more], 'cortex-m0')
        self.assertIn('#define KW_DT_HAS_X 1\n#define KW_DT_X_DEPTH 4\n', texts['devicetree_facts.h'])
        self.assertIn('&x_api', texts['devicetree_generated.c'])


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('--cc', required=True)
    a, rest = p.parse_known_args()
    CC = a.cc
    unittest.main(argv=[sys.argv[0]] + rest, verbosity=0)
