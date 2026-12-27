#!/usr/bin/env python3
"""scripts/kw list, show, diff, affected and config: the families against CMake's own reading of the files, every
origin against the line it names, and the boards that a changed file selects."""
import json
import os
import re
import shutil
import subprocess
import tempfile
import unittest

from kwtree import SmallTree, environment, kw
from tooltest import ROOT, ToolTest
from kwcli import boards, run                               # noqa: E402

# Reads every board as the top-level CMakeLists.txt does and prints what a tool may want to know of it.
# 최상위 CMakeLists.txt와 같은 방식으로 모든 보드를 읽고 도구가 필요로 할 만한 정보를 출력한다.
CMAKE = '''cmake_minimum_required(VERSION 3.21)
set(KW_ROOT "%s")
include(${KW_ROOT}/cmake/profile/small.cmake)
include(${KW_ROOT}/cmake/profile/test.cmake)
include(${KW_ROOT}/cmake/kw_chain.cmake)
include(${KW_ROOT}/cmake/kw_cpu.cmake)
file(GLOB files ${KW_ROOT}/boards/*/board.cmake)
foreach(file ${files})
  get_filename_component(name ${file} DIRECTORY)
  get_filename_component(name ${name} NAME)
  foreach(var ${KW_BOARD_VARIABLES})
    unset(${var})
  endforeach()
  kw_read_chain(board BOARD "${name}")
  set(all "${KW_BOARD_CHAIN}")
  kw_read_chain(soc SOC "${KW_SOC}")
  kw_cpu_select(${KW_CPU_DEFAULT})
  message("${name}|${all}|${KW_SOC_CHAIN}|${KW_CPU_DEFAULT}|${KW_ARCH}|${KW_RUNNER_RUN}|${KW_RUNNER_DEBUG}|${KW_BOARD_NOT_IN_ALL}")
endforeach()
'''


class Families(SmallTree):
    def compare(self, root):
        r = subprocess.run(['cmake', '-P', self.write('read.cmake', CMAKE % root)], capture_output=True, text=True, timeout=60)
        self.assertEqual(r.returncode, 0, r.stderr)
        want = sorted(line for line in r.stderr.split('\n') if '|' in line)
        found = ['|'.join((b.name, ';'.join(b.chain), ';'.join(b.soc_chain), b.cpu, b.arch, b.value('KW_RUNNER_RUN'),
                           b.value('KW_RUNNER_DEBUG'), b.value('KW_BOARD_NOT_IN_ALL'))) for b in boards.load(run.Context(root)).values()]
        self.assertEqual(sorted(found), want)

    @unittest.skipUnless(shutil.which('cmake'), 'needs cmake')
    def test_against_cmake(self):
        self.compare(ROOT)

    @unittest.skipUnless(shutil.which('cmake'), 'needs cmake')
    def test_every_way_to_write_a_value(self):
        for name in ('cmake/kw_chain.cmake', 'cmake/profile/small.cmake', 'cmake/profile/test.cmake'):
            os.makedirs(os.path.dirname(self.path(name)), exist_ok=True)
            shutil.copy(os.path.join(ROOT, name), self.path(name))
        self.board('base', '''# set(KW_SOC wrong)
set ( KW_SOC
      one )   # set(KW_SOC two)
set(KW_CPU_DEFAULT "cortex-m0")
set(KW_RUNNER_RUN "a # b" c)
set(KW_RUNNER_DEBUG "x \\"y z\\" (\\\\) ; \\$1")
''')
        self.board('child', 'set(KW_BOARD_BASE base)\nset(KW_RUNNER_RUN)\nset(KW_RUNNER_DEBUG "")\n')
        self.compare(self.tree)

    def test_tree(self):
        r = self.kw('list', 'boards', '--tree')
        self.expect(r, 0)
        self.assertRegex(r.stdout, r'(?m)^base +one +cortex-m0\n  child +two <- one +cortex-m0\nother +one +cortex-m3\n')
        found = {b['name']: b for b in json.loads(self.kw('list', 'boards', '--json').stdout)}
        self.assertEqual(found['child'], {'name': 'child', 'base': 'base', 'soc': 'two', 'cpu': 'cortex-m0', 'arch': 'arm'})
        self.assertEqual(self.kw('list', 'boards').stdout.split(), ['base', 'child', 'other', 'riscy', 'sim'])

    def test_image_that_stands_for_the_board(self):
        def image(name, dts, own):
            folder = f'build/x/images/{name}/'
            self.write(folder + 'kw_autoconf.cmake', '')
            self.write(folder + 'objects.txt', '')
            self.write(folder + 'kw_autoconf.h', '#define A 1 /* board b in f */\n' + '#define B 1 /* image i in f */\n' * own)
            if dts:
                self.write(folder + 'gen/board.dts.in', ''.join(f'#include "/x/{f}.dts"\n' for f in dts))
        ctx = run.Context(self.tree)

        def chosen(name=None):
            return os.path.basename(boards.object_set(ctx, self.path('build/x'), name))
        image('a_nodevices', (), 0)
        image('b_overlay', ('board', 'more'), 0)
        self.assertEqual(chosen(), 'a_nodevices')                   # nothing better
            # 더 나은 값이 없다.
        image('c_much', ('board',), 3)
        image('d_little', ('board',), 1)
        self.assertEqual(chosen(), 'd_little')                      # the devices of the board, then the fewest values
            # 보드의 장치를 먼저 보고 그다음 값이 가장 적은 것을 고른다.
        self.assertEqual(chosen('b_overlay'), 'b_overlay')

    def test_mistakes(self):
        for text, message in (('set(KW_BOARD_BASE bass)', 'KW_BOARD_BASE in .*/bad/board.cmake: no board "bass"'),
                              ('set(KW_BOARD_BASE bad)', 'bad is derived from itself'),
                              ('set(KW_SOC onne)', r'KW_SOC of board bad: no soc "onne" \(did you mean one\?\)')):
            self.board('bad', text + '\n')
            self.expect(self.kw('list', 'boards'), 1, message)
        self.board('bad', 'set(KW_SOC one)\nset(KW_CPU_DEFAULT cortex-m0)\n')
        self.write('more/boards/base/board.cmake', '')
        self.expect(self.kw('--root', 'more', 'list', 'boards'), 1, 'base exists more than once')


class Affected(SmallTree):
    ALL = ['base', 'child', 'other', 'riscy', 'sim']

    def setUp(self):
        super().setUp()
        for name in ('boards/base/board.dts', 'soc/one/x.h', 'soc/two/x.h', 'soc/unused/soc.cmake', 'arch/arm/a.c', 'arch/sim/a.c',
                     'arch/common/a.c', 'kernel/a.c', 'doc/a.md', 'ci/a', 'tests/tools/a.py', 'tests/a.c', 'README.md'):
            self.write(name, '')

    def boards_of(self, *args):
        r = self.kw('affected', *args)
        self.expect(r, 0)
        return r.stdout.split()

    def test_files(self):
        for name, want in (('boards/base/board.dts', ['base', 'child']), ('boards/child/new.h', ['child']), ('soc/one/x.h', ['base', 'child', 'other']),
                           ('soc/two/x.h', ['child']), ('soc/unused/soc.cmake', []), ('arch/arm/a.c', ['base', 'child', 'other']),
                           ('arch/sim/a.c', ['sim']), ('arch/common/a.c', self.ALL), ('kernel/a.c', self.ALL), ('README.md', self.ALL),
                           ('tests/a.c', self.ALL), ('boards/gone/board.cmake', self.ALL), ('doc/a.md', []), ('ci/a', []),
                           ('tests/tools/a.py', []), ('/elsewhere/a', self.ALL)):
            self.assertEqual(self.boards_of(name), want, name)
            self.assertEqual(self.boards_of(self.path(name) if name[0] != '/' else name), want, name)
        self.assertEqual(self.boards_of('soc/two/x.h', 'arch/sim/a.c', 'doc/a.md'), ['child', 'sim'])

    def test_extra_root(self):
        self.write('more/soc/far/soc.cmake', 'set(KW_SOC_BASE one)\n')
        self.write('more/boards/far/board.cmake', 'set(KW_BOARD_BASE child)\nset(KW_SOC far)\n')
        r = self.kw('--root', 'more', 'affected', 'more/soc/far/soc.cmake')
        self.assertEqual(r.stdout, 'far\n')
        self.assertEqual(self.kw('--root', 'more', 'affected', 'boards/child/x').stdout.split(), ['child', 'far'])

    @unittest.skipUnless(shutil.which('git'), 'needs git')
    def test_since(self):
        def git(*args):
            subprocess.run(['git', '-C', self.tree, '-c', 'user.name=t', '-c', 'user.email=t@example.invalid', *args], check=True,
                           capture_output=True, timeout=60)
        r = self.kw('affected', '--since', 'HEAD')
        self.expect(r, 2)                                               # no repository
            # 저장소가 없다.
        git('init')
        self.write('.gitignore', 'build/\n')
        git('add', '-A')
        git('commit', '-m', 'one')
        self.assertEqual(self.boards_of('--since', 'HEAD'), [])
        self.write('build/x', '')
        self.write('soc/two/x.h', 'changed')
        self.assertEqual(self.boards_of('--since', 'HEAD'), ['child'])
        self.assertEqual(self.lines(self.kw('-n', 'build', '--since', 'HEAD'))[0].split()[-2:], ['--boards', 'child'])
        git('commit', '-am', 'two')
        self.assertEqual(self.boards_of('--since', 'HEAD~1'), ['child'])
        self.write('arch/sim/new file.c', '')                           # not known to git yet
            # 아직 git에 등록되지 않았다.
        self.assertEqual(self.boards_of('--since', 'HEAD'), ['sim'])
        self.assertIn('nothing to build', self.kw('build', '--since', 'HEAD').stderr)
        os.unlink(self.path('boards/base/board.dts'))
        self.assertEqual(self.boards_of('--since', 'HEAD'), ['base', 'child', 'sim'])
        self.expect(self.kw('affected', '--since', 'nothing'), 2, 'git -C')
        self.expect(self.kw('affected', '--since=--output=x'), 2, 'not a git revision')


@unittest.skipUnless(shutil.which('cmake') and shutil.which('arm-none-eabi-gcc'), 'needs cmake and arm-none-eabi-gcc')
class Show(ToolTest):
    @classmethod
    def setUpClass(cls):
        scratch = tempfile.TemporaryDirectory(prefix='kw-boards-')
        cls.addClassCleanup(scratch.cleanup)
        cls.src = os.path.join(os.path.realpath(scratch.name), 'src')
        shutil.copytree(ROOT, cls.src, ignore=lambda folder, names: [
            n for n in names if n in ('__pycache__', '.git') or (n == 'build' and folder == ROOT)])
        with open(os.path.join(cls.src, 'boards/ref_m3_s/board.cmake'), 'a') as f:
            f.write('set(KW_RUNNER_FLASH "probe {img}")\nset(KW_BOARD_SAME_IDENTITY ref_m3)\n')

    def go(self, *args, status=0):
        r = kw(*args, cwd=self.src)
        self.assertEqual(r.returncode, status, r.stdout[-2000:] + r.stderr[-2000:])
        return r.stdout

    def line(self, where):
        path, _, number = where.rpartition(':')
        with open(os.path.join(self.src, path), encoding='utf-8') as f:
            return f.read().split('\n')[int(number) - 1]

    def test_show(self):
        d = json.loads(self.go('show', 'board', 'ref_m3_s', '--json'))
        self.assertEqual((d['chain'], d['soc_chain']), (['ref_m3', 'ref_m3_s'], ['kwref_arm', 'kwref_arm_s']))
        # every option of the table, and each origin holds what it is said to hold
        # 테이블의 모든 옵션이 있고 각 출처에는 명시된 값이 들어 있다.
        with open(os.path.join(self.src, 'include/kw/kw_config.h'), encoding='utf-8') as f:
            self.assertEqual(sorted(d['options']), sorted(re.findall(r'(?m)^/\* @kwopt (\w+)', f.read())))
        layers = set()
        for name, o in d['options'].items():
            layers.add(o['layer'].split()[0])
            if o['layer'] == 'default':
                self.assertIn(f'@kwopt {name} ', self.line(o['file']))
            else:
                with open(os.path.join(self.src, o['file']), encoding='utf-8') as f:
                    text = f.read()
                self.assertTrue(name in text or 'KW_PROFILE_SMALL' in text, (name, o))
        self.assertLessEqual({'default', 'board', 'soc'}, layers)
        self.assertEqual(d['options']['KW_CFG_NUM_CORES'], {'value': '2', 'layer': 'board ref_m3_s', 'file': 'boards/ref_m3_s/board.cmake'})
        self.assertIn('reg', self.line(d['facts']['KW_DT_DATA_RAM_SIZE']['file']))
        self.assertTrue(d['facts']['KW_DT_DATA_RAM_SIZE']['file'].startswith('soc/kwref_arm_s/'))
        self.assertIn('kw,loader-ram-size', self.line(d['facts']['KW_DT_LOADER_RAM_SIZE']['file']))
        self.assertIn('kw,placeholder', self.line(d['facts']['KW_DT_PLACEHOLDER']['file']))
        self.assertIn('interrupts', self.line(d['facts']['KW_DT_IPI_IRQ']['file']))
        self.assertTrue(d['devices'])
        for name, r in d['devices'].items():
            for key, word in (('reg', 'reg'), ('irq', 'interrupts')):
                if r['files'][key]:
                    self.assertRegex(self.line(r['files'][key]), rf'\b{word}\b', name)
                else:
                    self.assertEqual(r[key], '', name)
            self.assertIn(r['compatible'], self.line(r['file']))
        self.assertIn('ram=', self.line(d['budget']['ram']['file']))
        self.assertEqual(d['runner'], {'KW_RUNNER_FLASH': {'value': 'probe {img}', 'file': 'boards/ref_m3_s/board.cmake'}})
        self.assertEqual({name: r['file'] for name, r in d['identity'].items()},
                         {'KW_BOARD_BOOT_CHIP_ID': 'soc/kwref_arm_s/soc.cmake', 'KW_BOARD_BOOT_BOARD_ID': 'boards/ref_m3_s/board.cmake',
                          'KW_BOARD_SAME_IDENTITY': 'boards/ref_m3_s/board.cmake'})
        text = self.go('show', 'board', 'ref_m3_s')
        for name in (*d['options'], *d['facts'], *d['devices']):
            self.assertRegex(text, rf'(?m)^  {name} ')
        self.assertIn('smp_demo_lto', self.go('show', 'board', 'ref_m3_s', '--image', 'smp_demo_lto'))
        self.go('show', 'board', 'ref_m3_s', '--image', 'nothing', status=2)

    def test_value_of_the_command_line(self):
        tree = 'build/ref_m3_s' if shutil.which('ninja') else 'build/ref_m3_s-make'
        self.go('show', 'board', 'ref_m3_s')
        subprocess.run(['cmake', '-DKW_CFG_TICK_HZ=500', tree], cwd=self.src, check=True, capture_output=True, timeout=300)
        self.assertEqual(self.go('config', 'ref_m3_s', 'KW_CFG_TICK_HZ'), f'KW_CFG_TICK_HZ=500  (int 1..100000)  cache, {tree}/CMakeCache.txt\n')
        subprocess.run(['cmake', '-UKW_CFG_TICK_HZ', tree], cwd=self.src, check=True, capture_output=True, timeout=300)
        self.assertIn('=1000 ', self.go('config', 'ref_m3_s', 'KW_CFG_TICK_HZ'))

    def test_diff(self):
        self.assertEqual(self.go('diff', 'board', 'ref_m3_s', 'ref_m3_s'), '')
        rows = {r['name']: r for r in json.loads(self.go('diff', 'board', 'ref_m3_s', 'ref_m3', '--json', status=1))}
        self.assertEqual((rows['KW_CFG_CPU_HZ']['ref_m3_s'], rows['KW_CFG_CPU_HZ']['ref_m3']), ('100000000', '8000000'))
        self.assertNotIn('KW_CFG_NUM_CORES', rows)                      # said by both, and the same
            # 양쪽에서 같은 값을 지정했다.
        self.assertTrue(rows['device i2c0 reg']['ref_m3_s file'].startswith('soc/kwref_arm_s/'))
        self.assertEqual(rows['device dma0']['ref_m3_s'], '-')
        self.assertNotIn('device dma0 reg', rows)                       # one line for a device that one board does not have
            # 한 보드에 없는 장치에 해당하는 줄 하나
        self.assertNotIn('KW_CFG_TICK_HZ', rows)
        text = self.go('diff', 'board', 'ref_m3_s', 'ref_m3', status=1)
        self.assertEqual(len(text.rstrip('\n').split('\n')), len(rows))
        self.assertRegex(text, r'KW_CFG_CPU_HZ: 100000000 \(include/kw/kw_config\.h:\d+\) \| 8000000 \(soc/kwref_arm_m3/soc\.cmake\)')


if __name__ == '__main__':
    unittest.main()
