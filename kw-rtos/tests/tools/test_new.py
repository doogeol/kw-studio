#!/usr/bin/env python3
"""kw new board, soc, driver, arch, app, module: what they write, what they refuse, and that all of it builds and passes its test
at once. Works on a copy of the tree and on directories outside of it; exit status 77 without cmake or arm-none-eabi-gcc."""
import json
import os
import re
import subprocess
import unittest

import litetree
from tooltest import ROOT

import kwport
from kwcli import new, run

litetree.need('cmake', 'arm-none-eabi-gcc')
CLASSES = [c for c, row in new.classes(run.Context(ROOT)).items()
           if c == 'none' or os.path.exists(os.path.join(ROOT, 'include', 'kw', 'drivers', c + '.h'))]


def files(folder):
    """{name below folder: contents}, build trees left out."""
    found = {}
    for top, below, names in os.walk(folder):
        below[:] = [d for d in below if d not in ('build', '__pycache__')]
        for name in names:
            path = os.path.join(top, name)
            with open(path, 'rb') as f:
                found[os.path.relpath(path, folder)] = f.read()
    return found


class Files(litetree.LiteTest):
    def new(self, *args, status=0, text='', root=None):
        return self.kw('--root', root or self.at('root'), 'new', *args, status=status, text=text)

    def setUp(self):
        super().setUp()
        os.makedirs(self.at('root'))

    def test_nothing_is_overwritten(self):
        for args in (('soc', 'chip', '--cpu', 'cortex-m3'), ('board', 'mine', '--soc', 'chip', '--cpu', 'cortex-m3'),
                     ('driver', 'gadget', '--class', 'spi'), ('app', 'hello', '--dir', self.at('root/hello')),
                     ('module', 'plug', '--dir', self.at('root/plug'))):
            with self.subTest(args):
                before = files(self.at('root'))
                self.new(*args, '--dry')
                self.assertEqual(files(self.at('root')), before)
                r = self.new(*args)
                after = files(self.at('root'))
                self.assertEqual(len(after) - len(before), len(r.stdout.split()))       # it names every file that it has written
                    # 작성한 모든 파일의 이름을 표시한다.
                self.new(*args, status=1, text='exists|belongs to .*gadget')
                self.assertEqual(files(self.at('root')), after)

    def test_ignored_by_git(self):
        """The build directory of an application or a module is no source; a repository that has a .gitignore keeps it."""
        for kind in 'app', 'module':
            self.new(kind, 'one', '--dir', self.at(f'root/{kind}'))
            self.assertEqual(files(self.at('root'))[f'{kind}/.gitignore'], b'build/\n')
            self.write(f'root/own_{kind}/.gitignore', 'out/\n')
            self.new(kind, 'one', '--dir', self.at(f'root/own_{kind}'))
            self.assertEqual(files(self.at('root'))[f'own_{kind}/.gitignore'], b'out/\n')

    def test_one_file_in_the_way(self):
        """All files or none."""
        self.write('root/dts/bindings/spi/gadget.json', '{}')
        before = files(self.at('root'))
        self.new('driver', 'gadget', '--class', 'spi', status=1, text='gadget.json exists: nothing was written')
        self.assertEqual(files(self.at('root')), before)

    def test_derived(self):
        """Only the base and the numbers."""
        self.new('soc', 'chip2', '--from', 'kwref_arm')
        self.new('soc', 'chip_r2', '--from', 'kwref_arm_m3', '--same-identity')
        self.new('board', 'mine', '--from', 'ref_m3', '--soc', 'chip2')
        self.new('board', 'mine_r2', '--from', 'ref_m3', '--soc', 'chip_r2', '--same-identity')
        self.assertEqual(set(files(self.at('root'))), {'soc/chip2/soc.cmake', 'soc/chip_r2/soc.cmake', 'boards/mine/board.cmake',
                                                       'boards/mine_r2/board.cmake'})
        ports = kwport.ports(run.Context(ROOT, roots=[self.at('root')]))
        self.assertEqual((ports['mine'].chain, ports['mine'].soc_chain), (['ref_m3', 'mine'], ['kwref_arm', 'chip2']))
        self.assertEqual(ports['mine_r2'].identity(), ports['ref_m3'].identity())
        self.assertNotEqual(ports['mine'].identity()[0], ports['ref_m3'].identity()[0])
        for name in ('mine', 'mine_r2'):
            self.assertEqual(kwport.rule_identity_unique(ports[name])[0], kwport.DONE)
            self.assertEqual(kwport.rule_derive_identity(ports[name])[0], kwport.DONE)

    def test_numbers(self):
        self.new('soc', 'chip', '--cpu', 'cortex-m3', '--chip-id', '0x4B70', status=1, text='0x4b70 belongs to kwref_arm')
        self.new('soc', 'chip', '--from', 'kwref_arm', '--chip-id', '0', status=2)
        self.new('soc', 'chip', '--cpu', 'cortex-m3', '--chip-id', '0x1234')
        self.new('board', 'one', '--soc', 'chip', '--cpu', 'cortex-m3', '--board-id', '7')
        self.new('board', 'two', '--soc', 'chip', '--board-id', '7', status=1, text='0x0007 is taken')
        self.new('board', 'two', '--soc', 'chip', '--board-id', '0', status=1, text='0 stands for every board')
        self.new('board', 'two', '--soc', 'chip')                           # the CPU kind of the other board of the chip
            # 같은 칩을 쓰는 다른 보드의 CPU 종류
        self.new('board', 'three', '--soc', 'chip')
        ports = kwport.ports(run.Context(ROOT, roots=[self.at('root')]))
        self.assertEqual([ports[b].identity() for b in ('one', 'two', 'three')], [(0x1234, 7), (0x1234, 1), (0x1234, 2)])
        self.assertEqual(ports['two'].cpu, 'cortex-m3')

    def test_test_numbers_run_out(self):
        free = [n for n in new.TEST_CHIPS if n not in {c for c, _ in new.chips(run.Context(ROOT)).values()}]
        for i, n in enumerate(free):
            self.new('soc', f'chip{i}', '--from', 'kwref_arm')
            with open(self.at(f'root/soc/chip{i}/soc.cmake'), encoding='utf-8') as f:
                self.assertIn(f'KW_BOARD_BOOT_CHIP_ID 0x{n:04X})', f.read())
        self.new('soc', 'last', '--from', 'kwref_arm', status=1, text='--chip-id')

    def test_refused(self):
        for status, text, *args in (
                (2, 'C identifier', 'board', 'My-Board', '--from', 'ref_m3'), (1, 'board ref_m3 exists', 'board', 'ref_m3', '--from', 'ref_m0'),
                (1, 'did you mean ref_m3', 'board', 'x', '--from', 'ref_m33'), (1, 'did you mean kwref_arm', 'board', 'x', '--soc', 'kwref_arn'),
                (2, 'needs --soc', 'board', 'x'), (2, 'needs --cpu', 'soc', 'x'), (2, 'did you mean cortex-m3', 'soc', 'x', '--cpu', 'cortexm3'),
                (1, 'no board "sim" to derive', 'board', 'x', '--from', 'sim'), (2, 'another CPU kind', 'board', 'x', '--from', 'ref_m3', '--cpu', 'cortex-m0'),
                (2, 'needs --from', 'board', 'x', '--soc', 'kwref_arm', '--same-identity'),
                (1, 'no silicon revision', 'board', 'x', '--from', 'ref_m4f', '--soc', 'kwref_arm_s', '--same-identity'),
                (1, 'neither is derived', 'board', 'x', '--from', 'ref_m3', '--soc', 'kwref_arm_s', '--same-identity'),
                (1, 'no revision of', 'board', 'x', '--from', 'ref_m3', '--soc', 'emu_m3', '--same-identity'),
                (2, 'did you mean watchdog', 'driver', 'x', '--class', 'watchdogs'), (2, 'no class "test"', 'driver', 'x', '--class', 'test'),
                (2, 'the class hwlock is not written', 'driver', 'x', '--class', 'hwlock'),
                (1, 'belongs to .*pl080.json', 'driver', 'x', '--class', 'dma', '--compatible', 'arm,pl080'),
                (2, 'maker,name', 'driver', 'x', '--class', 'dma', '--compatible', 'pl080'), (2, '15 characters', 'module', 'a_name_that_is_long')):
            with self.subTest(args):
                self.new(*args, status=status, text=text)
        self.assertEqual(files(self.at('root')), {})

    def test_drivers_have_the_form_of_today(self):
        """Direct calls through dev->api: no file callbacks, no ioctl, no name of a device. The tool that checks the driver rules
        finds nothing."""
        for c in CLASSES:
            self.new('driver', 'my_' + c, '--class', c)
        for name, text in files(self.at('root')).items():
            self.assertNotRegex(text.decode(), r'@[A-Z_]+@|ioctl|kw_file|posix|/dev/', name)
        with open(os.path.join(ROOT, 'dts', 'bindings', 'classes.json'), encoding='utf-8') as f:
            table = json.load(f)
        for c in CLASSES:
            with open(self.at('root', 'drivers', c, f'my_{c}.c'), encoding='utf-8') as f:
                api = re.search(r'_api = \{(.*?)\n\};', f.read(), re.S)
            self.assertGreaterEqual(len(re.findall(r'\.\w+ = ', api.group(1))) if api else 0, table[c].get('mandatory-ops', 0), c)
        tree = litetree.copy(self.at('tree'))
        for c in CLASSES:
            self.kw('-C', tree, 'new', 'driver', 'my_' + c, '--class', c, status=0)
        r = self.run_tool('kwdtgen.py', 'lint', '-b', tree + '/dts/bindings', '--source-dir', tree, tree + '/drivers')
        self.expect(r, 0)


class Builds(litetree.LiteTest):
    def run_cmd(self, *cmd, status=0, env=None):
        r = subprocess.run(cmd, capture_output=True, text=True, stdin=subprocess.DEVNULL, start_new_session=True, timeout=3600, cwd=self.top,
                           env=litetree.environment(CMAKE_BUILD_PARALLEL_LEVEL=litetree.JOBS, **(env or {})))
        self.assertEqual(r.returncode, status, r.stdout[-3000:] + r.stderr[-3000:])
        return r

    def test_every_driver_passes_its_test(self):
        """Every second class in the tree, the others in a root outside."""
        tree, root = litetree.copy(self.at('tree')), self.at('root')
        os.makedirs(root)
        for i, c in enumerate(CLASSES):
            self.kw('-C', tree, *(['--root', root] if i % 2 else []), 'new', 'driver', 'my_' + c, '--class', c, status=0)
        r = self.kw('-C', tree, '--root', root, 'test', '-R', '^drivers_my_', status=0)
        for c in CLASSES:
            for variant in ('c01', 'c02'):
                self.assertRegex(r.stdout, rf'drivers_my_{c}\.{variant} \.+ +Passed')
        # negative control: the test of a driver whose block reads where it should write
        # 음성 대조군으로 써야 할 곳에서 읽는 블록을 가진 드라이버를 테스트한다.
        path = self.at('tree/drivers', CLASSES[0], f'my_{CLASSES[0]}.h')
        with open(path, encoding='utf-8') as f:
            text = f.read()
        up = f'MY_{CLASSES[0].upper()}'
        with open(path, 'w', encoding='utf-8') as f:
            f.write(re.sub(rf'(#define {up}_CMD_WRITE +)2u', r'\g<1>3u', text))
        self.kw('-C', tree, '--root', root, 'test', '-R', f'^drivers_my_{CLASSES[0]}[.]c01', status=1, text='Failed')

    def test_firmware(self):
        """Application, chips, boards and every driver for a target; the module against the SDK of the application."""
        root, app = self.at('root'), self.at('hello')
        os.makedirs(root)
        for args in (('soc', 'chip', '--cpu', 'cortex-m3'), ('soc', 'chip0', '--cpu', 'cortex-m0'), ('soc', 'chip2', '--from', 'chip'),
                     ('soc', 'chip_r2', '--from', 'chip', '--same-identity'), ('board', 'plain', '--soc', 'chip', '--cpu', 'cortex-m3'),
                     ('board', 'plain0', '--soc', 'chip0', '--cpu', 'cortex-m0'), ('board', 'derived', '--from', 'plain', '--soc', 'chip2'),
                     ('board', 'plain_r2', '--from', 'plain', '--soc', 'chip_r2', '--same-identity'),
                     ('board', 'known', '--soc', 'kwref_arm', '--cpu', 'cortex-m3'), ('app', 'hello', '--dir', app),
                     ('module', 'plug', '--dir', self.at('plug')), ('module', 'tool', '--kind', 'app', '--dir', self.at('tool')),
                     *(('driver', 'my_' + c, '--class', c) for c in CLASSES)):
            self.kw('--root', root, 'new', *args, status=0)
        boards = ('plain', 'plain0', 'derived', 'plain_r2', 'known')
        self.kw('--app', app, '--root', root, 'build', *boards, status=0)

        empty = self.app()
        for board in boards:                                                # a new board has no console yet; else nothing is missing
            # 새 보드에는 아직 콘솔이 없다. 그 외에 빠진 것은 없다.
            r = self.kw('--app', empty, '--root', root, 'port', 'check', board, status=1)
            self.assertEqual(re.findall(r'^MISSING +(\S+)', r.stdout, re.M), ['board.console'], board)
            self.assertRegex(r.stdout, r'PLACEHOLDER +rule\.dt\.placeholder')
            if board != 'known':
                self.assertRegex(r.stdout, r'PLACEHOLDER +soc\.early_init')
        self.assertIn('identity shared with plain', r.stdout + self.kw('--app', empty, '--root', root, 'port', 'check', 'plain_r2').stdout)

        nodes = ''
        for i, c in enumerate(CLASSES):
            with open(self.at('root/tests/drivers', c, f'my_{c}.overlay.dts'), encoding='utf-8') as f:
                node = re.search(r'&bus \{\n(.*?)^\};', f.read(), re.S | re.M).group(1)
            nodes += node.replace('4000', f'{0x50000000 + 0x1000 * i:x}', 1).replace('0x4000', f'{0x50000000 + 0x1000 * i:#x}').replace('<7 1>', f'<{i + 1} 1>')
        self.write('drivers/all.overlay.dts', '&{/soc} {\n' + nodes + '};\n')
        self.write('drivers/CMakeLists.txt', litetree.APP + 'kw_add_image(every COMPONENTS ${KW_FIRMWARE_COMPONENTS} '
                   'SOURCES ' + app + '/main.c DT_OVERLAYS ${CMAKE_SOURCE_DIR}/all.overlay.dts CONFIG KW_CFG_EMMC=1)\n'
                   'kw_add_image(host COMPONENTS ${KW_FIRMWARE_COMPONENTS} SOURCES ' + app + '/main.c CONFIG KW_CFG_MODULES=1 EXPORTS ALL)\n')
        self.kw('--app', self.at('drivers'), '--root', root, 'build', 'plain', 'plain0', status=0)

        sdk = run.Context(ROOT, app=self.at('drivers')).tree('plain') + '/images/host/sdk'
        for name in ('plug', 'tool'):
            self.run_cmd('cmake', '-S', self.at(name), '-B', self.at(name, 'build'), '-G', 'Unix Makefiles', '-DKW_SDK=' + sdk)
            self.run_cmd('cmake', '--build', self.at(name, 'build'))
            self.assertTrue(os.path.getsize(self.at(name, 'build', name + '.kwm')))

    def test_second_core(self):
        """The step of doc/porting/GUIDE.md: with the lock of one core the configure step says so; with another one the check names what the
        chip lacks."""
        root, app = self.at('root'), self.app()
        os.makedirs(root)
        for args in (('soc', 'chip', '--cpu', 'cortex-m3'), ('board', 'mine', '--soc', 'chip', '--cpu', 'cortex-m3')):
            self.kw('--root', root, 'new', *args, status=0)

        def change(name, *pairs):
            with open(self.at('root', name), encoding='utf-8') as f:
                text = f.read()
            for old, new_ in pairs:
                self.assertIn(old, text)
                text = text.replace(old, new_)
            self.write('root/' + name, text)

        with open(self.at('root/soc/chip/soc.dtsi'), encoding='utf-8') as f:
            cpu = re.search(r'^\t+cpu0: cpu@0 .*\n', f.read(), re.M).group(0)
        change('soc/chip/soc.dtsi', (cpu, cpu + cpu.replace('cpu0: cpu@0', 'cpu1: cpu@1').replace('reg = <0>', 'reg = <1>')))
        change('boards/mine/board.cmake', ('KW_CFG_NUM_CORES=1 KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP', 'KW_CFG_NUM_CORES=2'))
        self.kw('--app', app, '--root', root, 'port', 'check', 'mine', status=1, text='MISSING +build .*KW_ATOMIC_UP is only correct on one core')
        change('soc/chip/soc.cmake', ('=KW_ATOMIC_UP)', '=KW_ATOMIC_SWLOCK)'))
        r = self.kw('--app', app, '--root', root, 'port', 'check', 'mine', status=1, text=r'MISSING +soc\.dt\.ipi ')
        self.assertNotRegex(r.stdout, r'MISSING +build ')

    def test_architecture(self):
        """The stubs are C, with one core and with two; nothing of the contract is left out."""
        tree = litetree.copy(self.at('tree'))
        r = self.kw('-C', tree, 'new', 'arch', 'foo', status=0)
        self.assertIn('cmake/kw_cpu.cmake', r.stderr)
        self.write('empty/kw_soc.h', '')
        text = ''
        for name in ('kw_foo_boot.c', 'kw_foo_port.c', 'include/kw_arch_cpu.h'):
            with open(os.path.join(tree, 'arch/foo', name), encoding='utf-8') as f:
                text += f.read()
            for cores, backend in ((1, 2), (2, 3)) if name.endswith('.c') else ():
                self.run_cmd('arm-none-eabi-gcc', '-mcpu=cortex-m3', '-mthumb', '-ffreestanding', '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wshadow',
                             '-Wstrict-prototypes', '-Wundef', '-fsyntax-only', '-DKW_CFG_BOOT=0', '-DKW_CFG_TICKLESS=1', '-DKW_DT_NUM_IRQS=8',
                             '-DKW_DT_IRQ_PRIO_BITS=3', f'-DKW_CFG_NUM_CORES={cores}', f'-DKW_CFG_ATOMIC_BACKEND={backend}', '-I' + tree + '/include',
                             '-I' + tree + '/arch/foo/include', '-I' + self.at('empty'), os.path.join(tree, 'arch/foo', name))
        for i in kwport.load_contract()[0].values():
            if i['layer'] == 'arch' and not i.get('optional') and i['id'] not in ('arch.start_secondaries', 'arch.atomic_selftest'):
                self.assertIn(f'KW_PORT_TODO("{i["id"]}")', text)


if __name__ == '__main__':
    unittest.main()
