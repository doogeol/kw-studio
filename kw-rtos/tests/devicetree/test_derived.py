#!/usr/bin/env python3
"""Derived chips and boards, seen by the generator: what a derivative writes, what it gets from its base, and a root
outside the tree with a chip, a board, a binding and a driver of its own. Needs any C compiler (as the preprocessor);
without one the exit status is 77 (skipped)."""
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dt_run
from dt_run import ROOT

TREE = ('scripts', 'dts', 'soc', 'boards', 'drivers', 'include', 'subsys/emmc')         # classes.json names files of the last one
    # classes.json에 마지막 항목의 파일 이름이 있다.
ARM = 'arm-none-eabi-gcc'


def in_tree(*names):
    return os.path.join(ROOT, *names)


def read(*names):
    with open(os.path.join(*names), 'rb') as f:
        return f.read()


def text_of(*names):
    return read(*names).decode()


def defines(folder, name):
    return dict(re.findall(r'#define (\w+) +(\S+)', text_of(folder, name)))


def content(root):
    """{file: (contents, time stamp)} of the parts of the tree that the generator reads."""
    out = {}
    for part in TREE:
        for folder, dirs, files in os.walk(os.path.join(root, part)):
            dirs[:] = [d for d in dirs if d != '__pycache__']
            for name in files:
                path = os.path.join(folder, name)
                out[os.path.relpath(path, root)] = (read(path), os.stat(path).st_mtime_ns)
    return out


class Derived(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory(prefix='kwdt-')
        self.addCleanup(scratch.cleanup)
        self.dir = os.path.realpath(scratch.name)

    def path(self, *names):
        return os.path.join(self.dir, *names)

    def put(self, name, text):
        os.makedirs(os.path.dirname(self.path(name)), exist_ok=True)
        with open(self.path(name), 'w', encoding='utf-8') as f:
            f.write(text)
        return self.path(name)

    def make(self, name, board, socs, *args, boards=('ref_m3',), more=(), bindings=()):
        """(facts as a dictionary, the parsed .json, text of the .c file) of an image."""
        found = dt_run.generate(self.path(name), [board], dt_run.search_path(socs, boards, more=more), *args, bindings=bindings)
        return defines(self.path(name), 'devicetree_facts.h'), found, text_of(self.path(name, 'devicetree_generated.c'))

    def compile(self, name, bindings=(), drivers=()):
        include = dt_run.headers(self.path(name, 'include'), bindings)
        for cc, flags in ((dt_run.compiler(), []), (ARM, ['-mcpu=cortex-m3', '-mthumb'])):
            if cc and shutil.which(cc):
                dt_run.compile_generated(self.path(name), include, cc, flags, drivers)
        return include

    def cmake_list(self, name, variable):
        return re.search(r'(?m)^set\(%s ?(.*)\)$' % variable, text_of(self.path(name, 'devicetree_generated.cmake'))).group(1).split()

    def test_derived_chip_and_board(self):
        base_facts, base, _ = self.make('base', in_tree('boards/ref_m3/board.dts'), ['kwref_arm'], '--modules', 'xspmi')
        facts, found, c = self.make('small', in_tree('boards/ref_m3_s/board.dts'), ['kwref_arm_s', 'kwref_arm'], '--modules', 'xspmi')
        changed = {k: (base_facts.get(k), facts.get(k)) for k in base_facts.keys() | facts.keys() if base_facts.get(k) != facts.get(k)}
        self.assertEqual(changed, {'KW_DT_NUM_CPUS': ('4', '2'), 'KW_DT_DATA_RAM_SIZE': ('0x00010000', '0x00008000')})
        devices = {d['name']: d for d in found['devices']}
        self.assertEqual([d['name'] for d in found['devices']],
                         ['clkc', 'uart0', 'spi0', 'nor0', 'emmc_sdhci', 'timer0', 'i2c0', 'pmic', 'spmi0'])   # i2c0: written again, later
                             # i2c0은 나중에 다시 쓴다.
        self.assertEqual(devices['i2c0']['reg'], [[0x40010000, 0x1000]])
        self.assertEqual((devices['pmic']['needs'], devices['i2c0']['aliases'], devices['emmc_sdhci']['aliases']), (['i2c0'], ['i2c0'], ['mmc0']))
        sources = self.cmake_list('small', 'KW_DT_DRIVER_SOURCES')
        self.assertIn('mmc/dwcmshc.c', sources)
        self.assertFalse({'mmc/dw_mshc.c', 'dma/pl080.c', 'watchdog/xwdt.c'} & set(sources))
        self.assertNotIn('wdt0', c)
        numbers = lambda j: {p['label']: p['index'] for p in j['partitions']}
        self.assertEqual(numbers(found), numbers(base))         # "fs" is on another device and keeps its number
                                                                # "fs"는 다른 장치에 있어 번호가 그대로다.
        self.assertEqual({p['label']: p['storage'] for p in found['partitions']}['fs'], 'emmc_sdhci')
        self.compile('small')

    def test_larger_ram_and_the_context_memory_of_a_dma_controller(self):
        """The memory in which a DMA-250 keeps its channels lies behind the data RAM of the base chip. A derived chip with more RAM has to
        move it: the generator refuses the overlap, and the driver gets the new address from the devicetree."""
        ram = '#include <ref_m0/board.dts>\n&data_ram {\n\treg = <0x20000000 0x18000>;\n};\n&dma0 {\n\tstatus = "okay";\n%s};\n'
        search = dt_run.search_path(['kwref_arm'], ['ref_m0'])
        pre = dt_run.preprocess(self.path('large'), [self.put('large.dts', ram % '')], search)
        status, text = dt_run.run([*dt_run.TOOL, 'check', pre, '-b', in_tree('dts/bindings'), '--source-dir', ROOT])
        self.assertEqual(status, 1, text)
        self.assertRegex(text, r'register range 0x20010000\.\.0x200101ff of /soc/dma-controller@40010000 lies in the memory /memory@20000000 ')
        moved = self.put('moved.dts', ram % '\treg = <0x40010000 0x4000>, <0x20018000 0x200>;\n')
        facts, _, c = self.make('moved', moved, ['kwref_arm'], boards=('ref_m0',))
        self.assertEqual(facts['KW_DT_DATA_RAM_SIZE'], '0x00018000')
        self.assertRegex(c, r'\.ctx_base = 0x20018000u')
        self.compile('moved')

    def test_silicon_revision_with_an_erratum(self):
        texts = {}
        for name, socs in (('old', ['kwref_arm']), ('r1', ['kwref_arm_r1', 'kwref_arm'])):
            texts[name] = self.make(name, in_tree('boards/ref_m3/board.dts'), socs)[2].split('\n')
        differ = [(a, b) for a, b in zip(*texts.values()) if a != b]
        self.assertEqual(differ, [('    .flags = 0u,', '    .flags = XUART_F_ERR_TX_STALL,')])
        self.compile('r1')

    def test_own_files_win_over_those_of_the_base(self):
        """A header and a fragment that the files of the base read: the derivative that has one of that name is served it."""
        clocks = text_of(in_tree('soc/kwref_arm/kwref_clocks.h'))
        self.assertRegex(clocks, r'#define KWREF_CLK_UART0 +\d+')
        self.put('chip/kwref_clocks.h', re.sub(r'(#define KWREF_CLK_UART0 +)\d+', r'\g<1>42', clocks))
        self.put('chip/soc.dtsi', '#include <kwref_arm/soc.dtsi>\n/delete-node/ &{/soc/clock-controller@40000000/clock@1};\n'
                 '&clkc {\n\tclock@2a {\n\t\treg = <KWREF_CLK_UART0>;\n\t\tkw,parent = <KWREF_CLK_BUS>;\n\t};\n};\n')
        self.put('gadget/emmc_partitions.dtsi', 'partitions {\n\tcompatible = "fixed-partitions";\n\t#address-cells = <1>;\n\t#size-cells = <1>;\n\n'
                 '\tpartition@0 {\n\t\tlabel = "mine";\n\t\tkw,index = <200>;\n\t\treg = <0 0x1000>;\n\t};\n};\n')
        _, found, c = self.make('own', in_tree('boards/ref_m3/board.dts'), [self.path('chip'), 'kwref_arm'], boards=[self.path('gadget'), 'ref_m3'])
        self.assertIn('.clk = { &kw_dev_clkc, 42u }', c)
        self.assertIn(('mine', 200), [(p['label'], p['index']) for p in found['partitions']])

    def test_another_dma_controller_and_none(self):
        """The flash of ref_m3 on a chip with a DMA-330, on a board without DMA for it, and on a second controller: the drivers get
        other facts, and nothing else changes."""
        def members(c, name):
            text = c[c.index('_cfg %s_cfg = {' % name):]
            return dict(re.findall(r'\.(dma\w*|bus|part) = ([^,\n]+),', text[:text.index('\n};')]))

        def any_dma(name, driver):
            text = text_of(self.path(name, 'kw/dtcfg/%s.h' % driver))
            return re.findall(r'#define %s_ANY_DMA (\d)' % driver.upper(), text)
        board, chip = in_tree('boards/ref_m3/board.dts'), ['kwref_arm']
        found, c = self.make('base', board, chip)[1:]
        names = [d['name'] for d in found['devices']]
        self.assertEqual(members(c, 'spi0'), {'dma': '&kw_dev_dma0', 'dma_min': '128u', 'dma_rx_chan': '2u', 'dma_rx_req': '4u', 'dma_tx_chan': '3u', 'dma_tx_req': '5u'})
        # another IP under the same label
        # 같은 레이블에 다른 IP를 둔다.
        found, c = self.make('b', board, ['kwref_arm_b', 'kwref_arm'])[1:]
        self.assertEqual(sorted(d['name'] for d in found['devices']), sorted(names))
        self.assertEqual(members(c, 'spi0'), {'dma': '&kw_dev_dma0', 'dma_min': '128u', 'dma_rx_chan': '2u', 'dma_rx_req': '7u', 'dma_tx_chan': '3u', 'dma_tx_req': '8u'})
        self.assertRegex(c, r'\nconst struct kw_device kw_dev_dma0 = { &pl330_api, ')
        sources = self.cmake_list('b', 'KW_DT_DRIVER_SOURCES')
        self.assertEqual(('dma/pl330.c' in sources, 'dma/pl080.c' in sources), (True, False))
        self.compile('b')
        # no DMA for the flash
        # 플래시에는 DMA를 쓰지 않는다.
        found, c = self.make('pio', in_tree('boards/ref_m3_pio/board.dts'), chip)[1:]
        self.assertEqual(sorted(d['name'] for d in found['devices']), sorted(names))
        self.assertEqual((members(c, 'spi0')['dma'], any_dma('base', 'xspi'), any_dma('pio', 'xspi')), ('NULL', ['1'], ['0']))
        self.compile('pio')
        # two controllers with a chip on each
        # 컨트롤러 두 개에 각각 칩이 하나씩 있다.
        found, c = self.make('q', in_tree('boards/ref_m3_q/board.dts'), chip)[1:]
        self.assertEqual({d['name'] for d in found['devices']} - set(names), {'qspi0', 'nor1'})
        self.assertEqual(members(c, 'qspi0'), {'dma': '&kw_dev_dma0', 'dma_min': '128u', 'dma_chan': '4u', 'dma_req': '6u'})
        self.assertEqual((members(c, 'nor0')['bus'], members(c, 'nor1')['bus']), ('&kw_dev_qspi0', '&kw_dev_spi0'))
        self.assertEqual({p['label']: (p['index'], p['storage']) for p in found['partitions']}['nor-data'], (9, 'nor0'))
        self.compile('q')

    def test_bytes_do_not_depend_on_the_way_of_writing(self):
        """A derived board gives the tables that it would give written out in full."""
        self.make('derived', in_tree('boards/ref_m3_s/board.dts'), ['kwref_arm_s', 'kwref_arm'])
        flat = self.put('flat.dts', re.sub(r'(?m)^#.*$', '', text_of(self.path('derived/board.dts.pre'))))
        self.make('flat', flat, [])
        without_places = lambda name: re.sub(r'\(\S+:\d+\)|from \S+', '', text_of(self.path(name, 'devicetree_generated.c')))
        self.assertEqual(without_places('derived'), without_places('flat'))
        self.assertEqual(defines(self.path('derived'), 'devicetree_facts.h'), defines(self.path('flat'), 'devicetree_facts.h'))

    def outside(self):
        """A root with chip "acme1", derived from kwref_arm, board "gadget", driver "acme_uart"."""
        self.put('acme/soc/acme1/soc.cmake', 'set(KW_SOC_BASE kwref_arm)\n')
        self.put('acme/soc/acme1/soc.dtsi', '#include <kwref_arm/soc.dtsi>\n\n&{/soc} {\n\tcom0: serial@40020000 {\n\t\tcompatible = "acme,uart-2", '
                 '"acme,uart";\n\t\treg = <0x40020000 0x100>;\n\t\tinterrupts = <20 2>;\n\t\tclocks = <&clkc KWREF_CLK_UART0>;\n'
                 '\t\tstatus = "disabled";\n\t};\n};\n')
        self.put('acme/boards/gadget/board.cmake', 'set(KW_BOARD_BASE ref_m3)\nset(KW_SOC acme1)\n')
        board = self.put('acme/boards/gadget/board.dts', '#include <ref_m3/board.dts>\n\n&com0 {\n\tstatus = "okay";\n\tacme,fifo = <64>;\n};\n\n'
                         '/ {\n\taliases {\n\t\tcom0 = &com0;\n\t};\n\n\tchosen {\n\t\tstdout-path = &com0;\n\t};\n};\n')
        self.put('acme/dts/bindings/serial/acme_uart.json', json.dumps({
            'compatible': ['acme,uart', 'acme,uart-2'], 'driver': 'acme_uart', 'class': 'serial', 'sources': ['serial/acme_uart.c'],
            'header': 'serial/acme_uart.h', 'data': 'struct acme_uart_data', 'isr': True, 'fields': [
                {'name': 'res', 'type': 'res'}, {'name': 'fifo', 'type': 'u16', 'prop': 'acme,fifo', 'default': 16},
                {'name': 'version', 'type': 'u8', 'by-compatible': {'acme,uart': 1, 'acme,uart-2': 2}}]}))
        self.put('acme/drivers/serial/acme_uart.h', '#ifndef ACME_UART_H\n#define ACME_UART_H\n#include <kw/drivers/serial.h>\n'
                 'struct acme_uart_data {\n    struct kw_serial_port port;\n};\n#endif\n')
        self.put('acme/drivers/serial/acme_uart.c', text_of(in_tree('tests/devicetree/acme_uart.c')))
        return board

    def test_root_outside_the_tree(self):
        before = content(ROOT)
        board, bindings, far = self.outside(), [self.path('acme/dts/bindings')], [self.path('acme')]
        facts, found, c = self.make('out', board, [self.path('acme/soc/acme1'), 'kwref_arm'], more=far, bindings=bindings)
        self.assertEqual(facts['KW_DT_NUM_IRQS'], '21')
        device = next(d for d in found['devices'] if d['name'] == 'com0')
        self.assertEqual((device['driver'], device['early'], device['index'], found['chosen']), ('acme_uart', True, 2, {'console': 'com0'}))     # behind clkc and the watchdog
            # clkc와 워치독 뒤
        self.assertIn('    .version = 2u,', c)
        self.assertIn('    .fifo = 64u,', c)
        # two drivers of one class: every port carries the table of its own
        # 같은 클래스의 드라이버 두 개다. 포트마다 자체 테이블을 둔다.
        self.assertRegex(c, r'\nconst struct kw_device kw_dev_com0 = { &acme_uart_api, [^\n]*, &kw_drv_acme_uart };')
        self.assertRegex(c, r'\nconst struct kw_device kw_dev_uart0 = { &xuart_api, [^\n]*, &kw_drv_xuart };')
        sources = self.cmake_list('out', 'KW_DT_DRIVER_SOURCES')
        self.assertEqual([s for s in sources if os.path.isabs(s)], [self.path('acme/drivers/serial/acme_uart.c')])
        self.assertIn('serial/xuart.c', sources)
        self.assertEqual(self.cmake_list('out', 'KW_DT_DRIVER_DIRS'), [self.path('acme/drivers')])
        include = self.compile('out', bindings, [self.path('acme/drivers')])
        dt_run.must([dt_run.compiler(), *dt_run.WARN, '-I' + include, '-I' + in_tree('include'), '-I' + in_tree('arch/sim/include'), '-I' + in_tree('soc/sim'),
                     '-I' + self.path('acme/drivers'),
                     '-include', 'kw/kw_config.h', '-DKW_CFG_NUM_CORES=1', '-DKW_CFG_LOCK_STATS=1',
                     '-c', self.path('acme/drivers/serial/acme_uart.c'), '-o', self.path('driver.o')])
        self.assertEqual(content(ROOT), before)

    def refused(self, board, socs, pattern):
        pre = dt_run.preprocess(self.path('bad'), [board], dt_run.search_path(socs, ['ref_m3'], more=[self.path('acme')]))
        status, text = dt_run.run([*dt_run.TOOL, 'check', pre, '-b', in_tree('dts/bindings'), '-b', self.path('acme/dts/bindings'),
                                   '--source-dir', ROOT])
        self.assertEqual(status, 1, text)
        self.assertRegex(text, pattern)
        self.assertEqual(text.count('\n'), 1, text)

    def test_one_driver_or_compatible_in_two_roots(self):
        board, socs = self.outside(), [self.path('acme/soc/acme1'), 'kwref_arm']
        name = self.path('acme/dts/bindings/serial/acme_uart.json')
        text = text_of(name)
        self.put('acme/dts/bindings/serial/acme_uart.json', text.replace('"acme,uart"', '"kw,placeholder-uart"'))
        self.refused(board, socs, r'compatible "kw,placeholder-uart" has two bindings: dts/bindings/serial/xuart\.json and /\S*/acme/dts/bindings/serial/acme_uart\.json')
        os.remove(name)
        self.put('acme/dts/bindings/serial/xuart.json', text.replace('"acme_uart"', '"xuart"'))
        self.refused(board, socs, r'driver "xuart" is defined by /\S*/acme/dts/bindings/serial/xuart\.json and by dts/bindings/serial/xuart\.json')
        os.remove(self.path('acme/dts/bindings/serial/xuart.json'))
        self.put('acme/dts/bindings/serial/acme_uart.json', text.replace('serial/acme_uart.c', 'serial/none.c'))
        self.refused(board, socs, r'acme_uart\.json: file serial/none\.c does not exist below the drivers directory')
        self.put('acme/dts/bindings/classes.json', '{"none": {"id": 0}}')
        self.refused(board, socs, r'expected exactly one classes\.json in .*, found 2')

    def test_order_of_deleting_and_referring(self):
        """A reference counts when everything has been read: a base may name what the derivative takes away."""
        for name, more, pattern in (
                ('gone', '/delete-node/ &wdt0;\n/ { aliases { /delete-property/ wdt0; }; };\n', None),
                ('gone2', '/ { aliases { /delete-property/ wdt0; }; };\n/delete-node/ &wdt0;\n', None),
                ('left', '/delete-node/ &wdt0;\n', r"boards/ref_m3/board\.dts:\d+: error: label 'wdt0' is not defined")):
            with self.subTest(name):
                board = self.put(name + '.dts', '#include <ref_m3/board.dts>\n' + more)
                if pattern is None:
                    self.assertNotIn('wdt0', [d['name'] for d in self.make(name, board, ['kwref_arm'])[1]['devices']])
                else:
                    os.makedirs(self.path('acme/dts/bindings'), exist_ok=True)
                    self.refused(board, ['kwref_arm'], pattern)

    def test_same_bytes_in_every_directory(self):
        """Two runs, and a run on a copy of the tree in another place with another working directory."""
        copy = self.path('some where', 'else')
        for part in TREE:
            shutil.copytree(in_tree(part), os.path.join(copy, part), ignore=shutil.ignore_patterns('__pycache__'))
        outs = []
        for i, root in enumerate((ROOT, ROOT, copy)):
            out = self.path('run%d' % i)
            pre = dt_run.preprocess(out, [os.path.join(root, 'boards/ref_m3/board.dts')], dt_run.search_path(['kwref_arm'], ['ref_m3'], root))
            made = os.path.join(out, 'files')
            r = subprocess.run([sys.executable, '-B', os.path.join(root, 'scripts/kwdtgen.py'), 'board', pre, '-b', os.path.join(root, 'dts/bindings'),
                                '--source-dir', root, '--name', os.path.join(root, 'boards/ref_m3/board.dts'), '--modules', 'xspmi', '-o', made],
                               cwd=self.dir if i else ROOT, env={**os.environ, 'PYTHONHASHSEED': str(i)}, capture_output=True, text=True, timeout=60)
            self.assertEqual((r.returncode, r.stderr), (0, ''))
            outs.append({os.path.relpath(os.path.join(d, name), made): read(d, name) for d, _, names in os.walk(made) for name in names})
        # Six are of kw/dtcfg: clk_reg.h with the longest table, xspi.h and xqspi.h with <DRIVER>_ANY_DMA, the DMA controllers with _ANY_CLOSED.
        # 여섯 개는 kw/dtcfg에서 온다. 가장 긴 테이블이 있는 clk_reg.h, <DRIVER>_ANY_DMA가 있는 xspi.h와 xqspi.h, _ANY_CLOSED가
        # 있는 DMA 컨트롤러다.
        self.assertEqual(len(outs[0]), 12)
        self.assertEqual(outs[0], outs[1])
        self.assertEqual(outs[0], outs[2])


if __name__ == '__main__':
    if dt_run.compiler() is None:
        print('skipped: no C compiler')
        sys.exit(77)
    unittest.main()
