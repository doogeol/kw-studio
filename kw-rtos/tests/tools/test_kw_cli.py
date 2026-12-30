#!/usr/bin/env python3
"""scripts/kw: the table of commands against its parser and its document, what each command runs, how programs are run
and ended, the runners of a board, and every command for real on a small copy of the tree."""
import argparse
import contextlib
import io
import os
import re
import select
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import unittest
from unittest import mock

from kwtree import SmallTree, environment, kw
from tooltest import ROOT, SCRIPTS, ToolTest
from kwcli import commands, run, tables                     # noqa: E402

# Every command there has to be, with a call that is correct.
# 필수 명령과 각 명령의 올바른 호출 예다.
CALLS = {
    'doctor': ['--require', 'sim'], 'list boards': ['--tree'], 'list socs': [], 'list samples': [], 'list options': ['LOCK'],
    'list tests': [], 'show board': ['ref_m3'], 'diff board': ['ref_m3', 'ref_m4f'], 'affected': ['doc/BUILD.md'],
    'build': ['ref_m3'], 'test': ['-L', 'x'], 'check': [], 'matrix': ['gcc-10', '--test'], 'run': ['ref_m3', 'app', '--timeout', '3'], 'size': ['ref_m3'],
    'config': ['ref_m3', 'KW_CFG_TICK_HZ'], 'compdb': ['ref_m3'], 'clean': ['ref_m3'], 'flash': ['ref_m3', '--port', 'p'],
    'debug': ['ref_m3'], 'console': ['ref_m3', '--baud', '9600'],
    'new board': ['b', '--from', 'ref_m3', '--same-identity'], 'new soc': ['s', '--chip-id', '0x4B70'],
    'new driver': ['d', '--class', 'serial'], 'new arch': ['a'], 'new app': ['a', '--dir', 'x'],
    'new module': ['m', '--kind', 'driver'], 'port check': ['ref_m3', '--strict'], 'port report': ['a.log'], 'port doc': ['--check'],
    'version': ['x.elf'], 'release': ['ref_m3', '--image-version', '7'], 'send': ['--port', 'p', 'f', '--', 'put', 'x'],
    'update': ['--cmd', 'c', 'x.img', '--trial', '60'], 'log': ['--file', 'f', '--elf', 'a', '--elf', 'b'],
    'status': ['--emu', 'b', '--watch', '2'], 'crash': ['--area', 'f'], 'doc': ['--check'], 'help': ['build'],
}
WRONG = (
    [], ['nothing'], ['list'], ['list', 'nothing'], ['build', '--al'], ['build', '-j', '0'], ['config'], ['affected'],
    ['affected', '--since', 'x', 'f'], ['build', 'ref_m3', '--all'], ['build', 'ref_m3', '--since', 'x'], ['clean'],
    ['clean', 'ref_m3', '--all'], ['size', 'ref_m3', '--all'], ['build', 'nothing'], ['build', 'sim'], ['release', '--image-version', '1'],
    ['release', 'ref_m3'], ['release', 'a', '--family', 'b', '--image-version', '1'], ['send', '--port', 'p', 'f'], ['send', 'f', '--', 'put'],
    ['status', '--port', 'p', '--emu', 'b'], ['run', 'ref_m3', '--timeout', '-1'], ['help', 'nothing'], ['new', 'driver', 'x'],
    ['-C', '/nonexistent', 'list', 'boards'], ['--app', '/nonexistent', 'list', 'boards'], ['--root', '/nonexistent', 'list', 'boards'],
)


def parsers(top):
    """{command: its parser}"""
    def below(p):
        return next((a.choices for a in p._actions if isinstance(a, argparse._SubParsersAction)), None)
    found = {}
    for word, p in below(top).items():
        found.update({f'{word} {second}': q for second, q in below(p).items()} if below(p) else {word: p})
    return found


class Table(ToolTest):
    def test_every_command_is_there(self):
        self.assertEqual([c.name for c in commands.COMMANDS], list(CALLS))

    def test_parser_against_table(self):
        top = commands.make_parser()
        found = parsers(top)
        self.assertEqual(sorted(found), sorted(CALLS))
        for c in commands.COMMANDS:
            actions = [a for a in found[c.name]._actions if not isinstance(a, argparse._HelpAction)]
            self.assertEqual([a.dest for a in actions], [a.dest for a in c.args], c.name)
            for arg, action in zip(c.args, actions):
                self.assertEqual(action.option_strings, arg.names if arg.option else [], (c.name, arg.names))
                if arg.option:
                    self.assertEqual(action.required, arg.required, (c.name, arg.names))
                else:
                    self.assertEqual(action.nargs, arg.count or None, (c.name, arg.names))
                self.assertEqual(action.metavar, arg.meta, (c.name, arg.names))
            for group in c.one_of:
                self.assertLessEqual(set(group), {a.dest for a in c.args}, c.name)

    def test_document_against_table(self):
        with open(os.path.join(ROOT, 'doc', 'COMMANDS.md'), encoding='utf-8') as f:
            text = f.read()
        self.assertEqual(text, commands.markdown(), 'write it anew: scripts/kw doc')
        for c in commands.COMMANDS:
            part = text.split(f'\n## kw {c.name}\n')[1].split('\n## ')[0]
            for arg in c.args:
                self.assertIn(arg.names[-1] if arg.option else arg.meta, part, c.name)
            self.assertIn(c.usage(), part)
            self.assertIn(c.usage(), commands.help_text(c))

    def test_correct_calls_are_understood(self):
        for name, args in CALLS.items():
            a = commands.parse([*name.split(), *args])
            self.assertEqual(a.chosen.name, name)
        self.assertEqual(commands.parse(['send', '--port', 'p', 'f', '--', 'put', '--', 'x']).rest, ['put', '--', 'x'])
        a = commands.parse(['run', 'b', '--', '-x', 'y'])
        self.assertEqual((a.image, a.rest), (None, ['-x', 'y']))
        self.assertEqual(commands.parse(['affected', '--', '-file']).file, ['-file'])
        self.assertEqual(commands.parse(['new', 'soc', 's', '--from', 'b']).from_, 'b')
        self.assertEqual((commands.parse(['show', 'board']).name, commands.parse(['compdb']).board), ('ref_m3', 'ref_m3'))

    def test_wrong_calls(self):
        for args in WRONG:
            r = kw('-n', *args)
            self.assertEqual(r.returncode, 2, (args, r.stdout, r.stderr))
            self.assertRegex(r.stderr, r'(?m)^kw( [\w ]+)?: error: ', args)
            self.assertNotIn('Traceback', r.stderr)

    def test_help(self):
        r = kw('help')
        self.expect(r, 0)
        for name in CALLS:
            self.assertRegex(r.stdout, rf'(?m)^  {name}  ')
        self.assertEqual(kw('build', '--help').stdout, kw('help', 'build').stdout)
        self.assertIn('kw port report', kw('help', 'port').stdout)
        self.expect(kw('help', 'biuld'), 2, 'did you mean "build"')

    def test_command_that_is_not_in_the_tree_yet(self):
        for c in commands.COMMANDS:
            try:
                self.assertTrue(callable(commands.handler_of(c)))
            except run.Stop as e:
                self.expect(kw(*c.name.split(), *CALLS[c.name]), 2, rf'{c.name}: not built yet: this tree has no ')
                self.assertNotIn('package', str(e))             # a word for those who plan the work, not for a user
                                                                # 사용자용이 아니라 작업을 계획할 때 쓰는 말이다.
            for text in (commands.overview(), commands.markdown()):          # who reads about a command learns it, too
                # 명령 설명을 읽으면 이 내용도 알 수 있다.
                row = next(line for line in text.split('\n') if re.match(rf'(  |\| \[`){c.name}(  |`)', line))
                self.assertEqual('(not built yet)' in row, c.function() is None, row)
            self.assertEqual('(not built yet)' in commands.help_text(c), c.function() is None)
        with mock.patch.object(commands.importlib.util, 'find_spec', return_value=None), self.assertRaisesRegex(run.Stop, 'not built yet'):
            commands.handler_of(commands.COMMANDS[0])

    def test_closed_pipe(self):
        r = subprocess.run(['sh', '-c', f'"{sys.executable}" -B "{SCRIPTS}/kw" list options | head -1'], capture_output=True, text=True)
        self.assertEqual((r.stdout.count('\n'), r.stderr), (1, ''))


class Tables(ToolTest):
    def test_result_codes(self):
        found = tables.read(ROOT, 'result')
        self.assertEqual(found[0][0], 'OK')
        self.assertEqual(found[-3], ('EINVAL', 'bad argument'))
        with open(os.path.join(ROOT, 'include/kw/kw_err.h'), encoding='utf-8') as f:
            self.assertEqual(len(found), len(re.findall(r'(?m)^#define KW_\w+ +\S', f.read())))

    def test_enumerations_and_states(self):
        self.assertEqual({n: name for n, (name, _) in tables.read(ROOT, 'reset').items()},
                         dict(enumerate(('UNKNOWN', 'POWER', 'PIN', 'WATCHDOG', 'SOFTWARE', 'LOCKUP', 'BROWNOUT'))))
        self.assertEqual(min(tables.read(ROOT, 'medium')), 1)
        self.assertEqual([name for name, _ in tables.read(ROOT, 'device').values()],
                         ['UNBOUND', 'STARTING', 'READY', 'STOPPING', 'SUSPENDED', 'FAILED'])
        self.assertEqual(tables.read(ROOT, 'reject')[0x17][1], 'image for another chip or board')

    def test_header(self):
        found = tables.names('#define KW_X_A 0x10u /* a */\n#define KW_X_B (-2)\n#define KW_X_C KW_X_A\n#define KW_Y 3\n'
                             'enum { KW_X_D = 7, /* d */ KW_X_E };\n', r'KW_X_(\w+)')
        self.assertEqual(found, {16: ('A', 'a'), -2: ('B', ''), 7: ('D', ''), 8: ('E', '')})
        self.write('include/kw/kw_err.h', '#define NOTHING 1\n')
        with self.assertRaisesRegex(run.Stop, 'no name of the form'):
            tables.read(self.dir.name, 'result')
        with self.assertRaisesRegex(run.Stop, 'no include/kw/device.h yet'):
            tables.read(self.dir.name, 'device')


def alive(pid):
    try:
        os.kill(pid, 0)
    except ProcessLookupError:
        return False
    return True


def ends(pid):
    for _ in range(100):
        if not alive(pid):
            return True
        time.sleep(0.05)
    return False


# A program with a child of its own that takes no notice of SIGTERM; it writes the number of the child.
# SIGTERM을 무시하는 자식 프로세스를 둔 프로그램이다. 자식의 번호를 출력한다.
FAMILY = ('import subprocess, sys, time\n'
          'c = subprocess.Popen([sys.executable, "-c", "import signal, time; signal.signal(15, 1); print(1, flush=True); time.sleep(60)"],'
          ' stdout=subprocess.PIPE)\n'
          'c.stdout.readline()\nopen(sys.argv[1], "w").write(str(c.pid) + "\\n")\ntime.sleep(60)\n')


class Programs(ToolTest):
    def setUp(self):
        super().setUp()
        self.ctx = run.Context(ROOT)

    def quietly(self, *args, **more):
        self.err = io.StringIO()
        with contextlib.redirect_stderr(self.err):
            return self.ctx.run(*args, **more)

    def child_of_family(self):
        with open(self.path('pid')) as f:
            return int(f.read())

    def test_status(self):
        self.assertEqual(self.quietly([sys.executable, '-c', 'raise SystemExit(7)']), 7)
        self.assertEqual(self.quietly([sys.executable, '-c', 'import os; os.kill(os.getpid(), 9)']), 128 + 9)
        with self.assertRaises(run.Stop) as e:
            self.quietly(['kw-no-such-program'])
        self.assertEqual(e.exception.status, 2)

    def test_printed_first_and_no_shell(self):
        out = self.path('a b')
        self.quietly([sys.executable, '-c', 'import sys; open(sys.argv[1], "w").write(sys.argv[2])', out, '$HOME; `id`'])
        with open(out) as f:
            self.assertEqual(f.read(), '$HOME; `id`')
        self.assertRegex(self.err.getvalue(), r"^kw: \$ .*'\$HOME; `id`'\n$")
        self.ctx.quiet = True
        self.quietly([sys.executable, '-c', ''])
        self.assertEqual(self.err.getvalue(), '')

    def test_hidden_output_appears_after_a_failure(self):
        for status in (0, 3):
            self.assertEqual(self.quietly([sys.executable, '-c', f'print("why"); raise SystemExit({status})'], hide=True), status)
            self.assertEqual('why\n' in self.err.getvalue(), status != 0)

    def test_time_limit_ends_the_whole_group(self):
        start = time.monotonic()
        self.assertEqual(self.quietly([sys.executable, '-c', FAMILY, self.path('pid')], limit=2, terminal=True), 124)
        self.assertLess(time.monotonic() - start, 30)
        self.assertTrue(ends(self.child_of_family()))

    def test_capture_has_a_limit(self):
        status, text = run.capture([sys.executable, '-c', FAMILY, self.path('pid')], 2)
        self.assertIsNone(status)
        self.assertIn('no answer', text)
        self.assertTrue(ends(self.child_of_family()))

    def test_signal_to_kw_ends_what_it_started(self):
        code = ('import sys; sys.path.insert(0, sys.argv[1])\nfrom kwcli import commands, run\nimport signal\n'
                'signal.signal(signal.SIGTERM, commands.on_signal)\n'
                f'run.Context("/").run([sys.executable, "-c", {FAMILY!r}, sys.argv[2]])')
        with subprocess.Popen([sys.executable, '-B', '-c', code, SCRIPTS, self.path('pid')], stderr=subprocess.DEVNULL) as child:
            for _ in range(400):
                if os.path.exists(self.path('pid')) and os.path.getsize(self.path('pid')):
                    break
                time.sleep(0.05)
            child.send_signal(signal.SIGTERM)
            self.assertEqual(child.wait(30), 128 + 15)
        self.assertTrue(ends(self.child_of_family()))


class Lines(SmallTree):
    """What the commands run, line by line, with a tree of its own."""

    def test_build(self):
        build = 'python3 -B scripts/kwbuild.py --boards '
        for args, line in (([], 'all'), (['--all'], 'all'), (['base', 'child', 'base'], 'base,child'),
                           (['base', '-t', 'app', '-t', 'b', '-D', 'KW_CFG_X=1', '-j', '2', '--make', '--keep-going'],
                            "base --generator 'Unix Makefiles' --target app --target b -D KW_CFG_X=1 -j 2 --keep-going")):
            [found] = self.lines(self.kw('-n', 'build', *args))
            self.assertEqual(re.sub(r'^\S+ ', 'python3 ', found), build + line)

    def test_generator_chooses_the_tree(self):
        with mock.patch.dict(os.environ, {'PATH': '/usr/bin:/bin'}):
            made = self.lines(self.kw('-n', 'check', '--quick'))
            self.assertEqual(made, ["cmake -S . -B build/host-make -G 'Unix Makefiles' -DKW_BOARD=sim",
                                    'cmake --build build/host-make --target check'])
            self.program('ninja', '')
            self.assertEqual(self.lines(self.kw('-n', 'check')), ['cmake -S . -B build/host -G Ninja -DKW_BOARD=sim',
                                                                  'cmake --build build/host --target check-all'])
            self.assertIn('build/host-make', self.lines(self.kw('-n', 'test', '--make'))[0])
            self.write('build/base-make/CMakeCache.txt', '')            # only this tree is there: it is used
                # 이 트리만 있으므로 사용한다.
            self.assertIn("-B build/base-make -G 'Unix Makefiles'", self.lines(self.kw('-n', 'show', 'board', 'base'))[0])
            self.write('build/base/CMakeCache.txt', '')
            self.assertIn('-B build/base -G Ninja', self.lines(self.kw('-n', 'show', 'board', 'base'))[0])

    def test_test(self):
        lines = self.lines(self.kw('-n', 'test', '-L', 'a b', '-R', 'c'))
        self.assertEqual(lines[-1], f"ctest --test-dir {lines[0].split()[4]} -L 'a b' -R c --no-tests=error --output-on-failure")
        self.assertTrue(self.lines(self.kw('-n', 'test', '--list'))[-1].endswith(' -N'))

    def test_roots_and_application(self):
        self.write('more/boards/far/board.cmake', 'set(KW_BOARD_BASE base)\n')
        root = os.path.join(self.tree, 'more')
        line = self.lines(self.kw('--root', 'more', '-n', 'build', 'far'))[0]
        self.assertTrue(line.endswith('kwbuild.py --root more --boards far'), line)
        self.assertIn(f'-DKW_EXTRA_ROOTS={root}', self.lines(self.kw('--root', 'more', '-n', 'show', 'board', 'far'))[0])
        self.expect(self.kw('build', 'far'), 2, 'no board "far"')
        self.write('app/CMakeLists.txt', '')
        self.expect(self.kw('--app', 'app', '-n', 'build', 'base'), 2, '--app: not built yet')
        self.write('cmake/KwRtosConfig.cmake', '')
        line = self.lines(self.kw('--app', 'app', '-n', 'build', 'base'))[0]
        self.assertTrue(line.endswith('kwbuild.py --source app --boards base'), line)
        line = self.lines(self.kw('--app', 'app', '-n', 'config', 'base'))[0]
        self.assertRegex(line, rf'^cmake -S app -B app/build/base(-make)? -G .* -DKW_BOARD=base -DKwRtos_DIR={self.tree}/cmake$')
        env = environment(KW_APP=os.path.join(self.tree, 'app'))
        self.assertIn('--source app', kw('-n', '-C', self.tree, 'build', 'base', cwd=self.tree, env=env).stdout)
        self.expect(self.kw('--app', 'app', '-n', 'check'), 2, 'leave out --app')

    def test_size(self):
        self.expect(self.kw('size', '--all'), 2, 'no image has been built')
        self.write('build/base-make/CMakeCache.txt', '')
        self.write('build/base-make/images/app/size.json', '{}')
        r = self.kw('-n', 'size', '--md', '-o', 'x.md')
        self.assertRegex(self.lines(r)[0], r'kwsize.py report --md -o x.md build/base-make/images/app/size.json$')
        self.write('build/base-make/images/app/modules/drv.size.json', '{}')    # the module of an image behind it
            # 그 뒤에 있는 이미지의 모듈
        self.assertRegex(self.lines(self.kw('-n', 'size'))[0], r'images/app/size.json build/base-make/images/app/modules/drv.size.json$')
        self.assertIn('other: nothing measured yet', r.stderr)
        self.assertNotIn('riscy', r.stderr)                             # "all" leaves it out
            # "all"에서는 제외한다.

    def test_clean(self):
        for name, home in (('base-make', self.tree), ('child', self.tree), ('foreign', '/elsewhere')):
            self.write(f'build/{name}/CMakeCache.txt', f'CMAKE_HOME_DIRECTORY:INTERNAL={home}\n')
        self.write('build/other-make/.kwbuild.args', f'-S\n{self.tree}\n-B\n')          # a configure step that failed early
            # 초기에 실패한 구성 단계
        self.write('build/mine/notes.txt', '')
        self.write('out/CMakeCache.txt', f'CMAKE_HOME_DIRECTORY:INTERNAL={self.tree}\n')
        os.symlink(self.path('out'), self.path('build/link'))
        before = sorted(os.listdir(self.path('build')))
        self.assertEqual(self.lines(self.kw('-n', 'clean', 'base')), ['cmake -E rm -rf build/base-make'])
        self.assertEqual(sorted(os.listdir(self.path('build'))), before)
        self.expect(self.kw('clean', 'base'), 0, 'removed build/base-make')
        self.expect(self.kw('clean', '../out'), 2)
        with open(self.write('build/child/.kwbuild.lock', ''), 'a') as lock:
            import fcntl
            fcntl.flock(lock, fcntl.LOCK_EX)
            self.expect(self.kw('clean', '--all'), 1, 'child stays: kwbuild.py works in it')
        self.assertEqual(sorted(os.listdir(self.path('build'))), ['child', 'foreign', 'link', 'mine'])
        self.expect(self.kw('clean', '--all'), 0)
        self.assertEqual(sorted(os.listdir(self.path('build'))), ['foreign', 'link', 'mine'])
        self.assertTrue(os.path.exists(self.path('out/CMakeCache.txt')))

    def test_failures_have_status_1_and_missing_tools_2(self):
        self.program('cmake', 'import sys\nprint("broken")\nsys.exit(9)')
        self.expect(self.kw('config', 'base'), 1, 'broken .*configure step failed')
        self.program('cmake', 'import sys\nprint("-- KW_NOT_BUILT: no xx-gcc")\nsys.exit(1)')
        self.expect(self.kw('config', 'base'), 2, 'base: no xx-gcc')
        self.program('cmake', '')
        self.program('ctest', 'import sys\nsys.exit(8)')
        self.expect(self.kw('test'), 1)
        self.program('cmake', 'import sys\nsys.exit(2 if "--build" in sys.argv else 0)')
        self.expect(self.kw('check'), 1)


# A runner that writes its arguments, one per line.
# 인수를 한 줄에 하나씩 쓰는 실행기다.
SHOW = 'import sys\nprint("\\n".join(sys.argv[1:]))\n'


class Runners(SmallTree):
    def setUp(self):
        super().setUp()
        self.program('probe', SHOW)

    def runner(self, board, kind, text):
        with open(self.path(f'boards/{board}/board.cmake'), 'a') as f:
            f.write(f'set(KW_RUNNER_{kind} {text})\n')

    def test_placeholders(self):
        folder = self.image('base', files=('elf', 'bin', 'img', 'map'))
        self.runner('base', 'FLASH', r'''"probe -c 'write {img}; go' \"x y\" {elf} {bin} {map} {dt} {image} {board} {build} {root} {port} {baud} {python}"''')
        r = self.kw('flash', 'base', '--port', '/dev/a b')
        self.expect(r, 0)
        self.assertEqual(r.stdout.split('\n')[:-1], [
            '-c', f'write {folder}/app.img; go', 'x y', f'{folder}/app.elf', f'{folder}/app.bin', f'{folder}/app.map',
            f'{folder}/gen/devicetree_generated.json', 'app', 'base', f'{self.tree}/build/base-make', self.tree, '/dev/a b', '115200',
            sys.executable])
        self.assertIn('9600', self.kw('flash', 'base', 'app', '--port', 'p', '--baud', '9600').stdout)
        self.expect(self.kw('flash', 'base'), 2, 'needs --port')
        [line] = self.lines(self.kw('-n', 'flash', 'base', '--port', '$(id)'))
        self.assertIn("'$(id)'", line)

    def test_what_is_wrong_with_a_template(self):
        self.image('base')
        for text, status, message in (('"probe {nothing}"', 1, r'uses \{nothing\}'), ('"probe {img}"', 2, 'app.img is missing'),
                                      ('probe {elf}', 1, 'one string in quotes'), ('"probe ${X}"', 1, 'one string in quotes'),
                                      ('''"probe 'x"''', 1, 'cannot be split'), ('"no-such-probe"', 2, 'cannot run no-such-probe')):
            self.runner('base', 'DEBUG', text)
            self.expect(self.kw('debug', 'base'), status, message)

    def test_inherited_value_by_value(self):
        self.image('child')
        self.runner('base', 'DEBUG', '"probe base"')
        self.runner('base', 'CONSOLE', '"probe base"')
        self.runner('child', 'CONSOLE', '"probe child"')
        self.assertEqual(self.kw('debug', 'child').stdout, 'base\n')
        self.assertEqual(self.kw('console', 'child').stdout, 'child\n')
        self.runner('child', 'DEBUG', '""')
        self.expect(self.kw('debug', 'child'), 2, 'has no runner .* KW_RUNNER_DEBUG')

    def test_which_image(self):
        self.runner('base', 'FLASH', '"probe {image}"')
        self.expect(self.kw('flash', 'base'), 2, 'build it first: kw build base')
        self.image('base')
        self.image('base', 'more')
        self.expect(self.kw('flash', 'base'), 2, 'has several. There are: app more')
        self.expect(self.kw('flash', 'base', 'nothing'), 2, 'no image "nothing"')
        self.assertEqual(self.kw('flash', 'base', 'more').stdout, 'more\n')

    def test_log(self):
        self.image('base')
        self.runner('base', 'CONSOLE', '"probe hello"')
        r = self.kw('console', 'base', '--log', 'log.txt')
        self.expect(r, 0)
        with open(self.path('log.txt')) as f:
            self.assertEqual((f.read(), r.stdout), ('hello\n', 'hello\n'))

    def test_run(self):
        self.image('base')
        self.expect(self.kw('run', 'base'), 2, 'has no runner')
        self.expect(self.kw('run', 'sim'), 2, 'host tests')
        self.program('prog', 'import sys, time\nprint(sys.argv[1:], flush=True)\nif "slow" in sys.argv: time.sleep(60)\nsys.exit(len(sys.argv))')
        self.runner('base', 'RUN', '"prog {image}"')
        r = self.kw('run', 'base', '--', '--timeout', 'x')
        self.expect(r, 4)
        self.assertEqual(r.stdout, "['app', '--timeout', 'x']\n")
        self.expect(self.kw('run', 'base', '--timeout', '2', '--', 'slow'), 124, 'limit of 2 s')

    def test_qemu_modules(self):
        import kwqemu_build
        from kwcli import runner

        folder = self.image('base')
        self.runner('base', 'RUN', '"qemu-system-arm -kernel {elf}"')
        self.program('machine', 'from pathlib import Path\nassert Path("driver.kwm").read_bytes() == b"ok"\n'
                                'assert not Path("other.kwm").exists()\n')
        self.write('build/base-make/test inputs/driver.kwm', 'ok')
        self.write('build/base-make/test inputs/other.kwm', 'unrelated')
        self.write('build/base-make/test inputs/other.bin', 'wrong type')
        self.write('build/other.kwm', 'outside the board tree')
        manifest = os.path.join(folder, 'qemu-modules.txt')
        args = argparse.Namespace(board='base', image='app', rest=[], timeout=30)
        ctx = run.Context(self.tree, quiet=True)
        with mock.patch.object(kwqemu_build, 'resolve', return_value=self.path('bin/machine')):
            with open(manifest, 'w') as f:
                f.write('../../test inputs/driver.kwm\n')
            self.assertEqual(runner.run(ctx, args), 0)
            for name in ('../../test inputs/missing.kwm', '../../../other.kwm', '../../test inputs/other.bin',
                         self.path('build/base-make/test inputs/driver.kwm'),
                         '../../test inputs/driver.kwm\n../../test inputs/driver.kwm'):
                with open(manifest, 'w') as f:
                    f.write(name + '\n')
                with self.assertRaisesRegex(run.Stop, 'kwm|other.bin'):
                    runner.run(ctx, args)

    def test_built_in_runner(self):
        folder = self.image('base')
        self.runner('base', 'RUN', 'kwemu')
        self.expect(self.kw('run', 'base'), 2, 'not built yet: this tree has no scripts/kwemu/__main__.py')
        self.write('scripts/kwemu/__main__.py', SHOW)
        r = self.kw('run', 'base', '--', '--cores', '2')
        self.expect(r, 0)
        self.assertEqual(r.stdout.split('\n')[:-1], [f'{folder}/app.elf', '--dt', f'{folder}/gen/devicetree_generated.json', '--cores', '2'])
        self.runner('base', 'DEBUG', 'kwemu')                           # built in for "run" only
            # "run"에만 내장한다.
        self.expect(self.kw('debug', 'base'), 2, 'cannot run kwemu')

    def test_program_reads_the_keyboard(self):
        """Without a time limit the program has the terminal of kw, and Ctrl-C is for the program."""
        import pty
        self.image('base')
        # The program blocks SIGINT before it says that it is ready: a signal that comes before it waits is kept for it.
        # 준비됐다고 알리기 전에 SIGINT를 차단한다. 기다리기 전에 신호가 와도 보류된다.
        self.program('prog', 'import signal\nsignal.pthread_sigmask(signal.SIG_BLOCK, [signal.SIGINT])\n'
                             'print("ready " + input(), flush=True)\nsignal.sigwait([signal.SIGINT])\n'
                             'print("caught", flush=True)\nraise SystemExit(5)')
        self.runner('base', 'RUN', '"prog"')
        env = environment(PATH=self.path('bin') + os.pathsep + os.environ['PATH'])
        pid, tty = pty.fork()
        if not pid:
            os.chdir(self.tree)
            os.execve(sys.executable, [sys.executable, '-B', os.path.join(SCRIPTS, 'kw'), '-C', self.tree, 'run', 'base'], env)
        limit = time.monotonic() + 60

        def until(word):
            """What the terminal shows up to `word`, its end or the time limit; no read without data."""
            text = b''
            with contextlib.suppress(OSError):                          # end of the terminal
                # 터미널의 끝
                while word not in text and select.select([tty], [], [], max(limit - time.monotonic(), 0))[0]:
                    data = os.read(tty, 1000)
                    if not data:
                        break
                    text += data
            return text

        status = None
        try:
            os.write(tty, b'hello\n')
            self.assertIn(b'ready hello', until(b'ready hello'))
            os.write(tty, b'\x03')
            self.assertIn(b'caught', until(b'caught'))
            until(b'\0')                                                # the rest: kw can end only when it is read
                # 나머지 출력도 읽어야 kw가 끝날 수 있다.
            while status is None and time.monotonic() < limit:
                done, code = os.waitpid(pid, os.WNOHANG)
                status = code if done else time.sleep(0.05)
        finally:
            os.close(tty)                                               # first: output that nobody reads delays an exit
                # 먼저 처리한다. 아무도 읽지 않는 출력이 종료를 늦춘다.
            if status is None:                                          # kw and the program are a session of their own
                # kw와 프로그램은 별도 세션을 이룬다.
                with contextlib.suppress(ProcessLookupError):
                    os.killpg(pid, signal.SIGKILL)
                os.waitpid(pid, 0)
        self.assertIsNotNone(status, 'kw did not end')
        self.assertEqual(os.waitstatus_to_exitcode(status), 5)


@unittest.skipUnless(shutil.which('cmake') and shutil.which('arm-none-eabi-gcc'), 'needs cmake and arm-none-eabi-gcc')
class ForReal(ToolTest):
    """Every command that this tree can carry out, on a copy without build trees that has few host tests."""

    @classmethod
    def setUpClass(cls):
        scratch = tempfile.TemporaryDirectory(prefix='kw-cli-')
        cls.addClassCleanup(scratch.cleanup)
        cls.src = os.path.join(os.path.realpath(scratch.name), 'src')
        tests = os.path.join(ROOT, 'tests')
        kept = {tests: ('CMakeLists.txt', 'lib', 'build', 'target', 'harness', 'models', 'subsys'),
                os.path.join(tests, 'subsys'): ('boot',), os.path.join(tests, 'subsys', 'boot'): ('vectors.h',)}      # of tests/lib/boot_share
                    # tests/lib/boot_share의 항목
        shutil.copytree(ROOT, cls.src, ignore=lambda folder, names: [
            n for n in names if n in ('__pycache__', '.git') or (n == 'build' and folder == ROOT) or n not in kept.get(folder, names)])
        os.makedirs(os.path.join(cls.src, 'tests', 'doc'))                 # the top-level list names it; its examples need more of tests/
            # 최상위 목록이 지정한 대상이다. 예제에는 tests/의 다른 부분도 필요하다.
        with open(os.path.join(cls.src, 'tests', 'doc', 'CMakeLists.txt'), 'w', encoding='utf-8'):
            pass
        cls.env = environment(CMAKE_BUILD_PARALLEL_LEVEL='2')

    def go(self, *args, status=0):
        r = kw(*args, cwd=self.src, env=self.env)
        self.assertEqual(r.returncode, status, (args, r.stdout[-2000:], r.stderr[-2000:]))
        self.assertNotIn('Traceback', r.stderr)
        return r.stdout

    def paste(self, *args):
        """The commands of kw -n, typed into a shell."""
        lines = [line.removeprefix('kw: $ ') for line in self.go('-n', *args).split('\n') if line.startswith('kw: $ ')]
        self.assertTrue(lines, args)
        for line in lines:
            r = subprocess.run(['sh', '-c', line], cwd=self.src, env=self.env, capture_output=True, text=True, timeout=400)
            self.assertEqual(r.returncode, 0, (line, r.stdout[-2000:], r.stderr[-2000:]))
        return lines

    def has(self, *names):
        return [n for n in names if not os.path.exists(os.path.join(self.src, n))] == []

    def test_1_commands_without_a_tree(self):
        self.go('doctor', '--require', 'emu_m0_s,sim')
        self.assertIn('emu_m0_s', self.go('list', 'boards').split())
        self.assertIn('smp_demo', self.go('list', 'samples').split())
        self.assertIn('kwref_arm', self.go('list', 'socs').split())
        self.assertIn('crc', self.go('list', 'tests').split())
        self.assertIn('KW_CFG_TICK_HZ  int', self.go('list', 'options', 'tick_hz'))
        self.go('list', 'options', 'NOTHING', status=1)
        self.assertEqual(self.go('affected', 'boards/emu_m0_s/board.cmake'), 'emu_m0_s\n')
        self.go('doc', '--check')
        self.assertFalse(self.has('build'))

    def test_2_host_tests(self):
        self.assertRegex(self.go('test', '-L', '^area-crc$'), '100% tests passed')
        self.assertIn('crc.c01', self.go('test', '--list'))
        self.go('test', '-R', '^nothing$', status=1)
        self.assertRegex(self.go('check', '--quick'), '100% tests passed')
        self.paste('test', '-R', '^crc[.]')
        self.paste('check', '--quick')

    def test_3_build_and_look(self):
        self.assertRegex(self.go('build', 'emu_m0_s', '-t', 'smp_demo'), r'emu_m0_s +PASS')
        tree = 'build/emu_m0_s' if shutil.which('ninja') else 'build/emu_m0_s-make'
        self.assertTrue(self.has(f'{tree}/images/smp_demo/smp_demo.bin', 'build/summary.json'))
        self.paste('build', 'emu_m0_s', '-t', 'smp_demo')
        self.assertRegex(self.go('size', 'emu_m0_s'), 'smp_demo')
        self.go('size', '--all', '--md', '-o', 'sizes.md')
        self.assertTrue(self.has('sizes.md'))
        self.paste('size', 'emu_m0_s')
        self.assertIn('board      emu_m0_s <- emu_m0', self.go('show', 'board', 'emu_m0_s'))
        self.paste('show', 'board', 'emu_m0_s')
        self.assertRegex(self.go('config', 'emu_m0_s', 'KW_CFG_NUM_CORES'), r'KW_CFG_NUM_CORES=1 .*boards/emu_m0_s/board.cmake')
        self.go('config', 'emu_m0_s', 'KW_CFG_NUM_CORE', status=1)
        self.go('compdb', 'emu_m0_s')
        self.assertTrue(self.has('compile_commands.json'))
        self.paste('compdb', 'emu_m0_s')
        self.go('flash', 'emu_m0_s', status=2)
        self.assertRegex(self.go('build', 'emu_m0_s', '-t', 'nothing', status=1), r'emu_m0_s +FAIL')
        self.go('doc')
        self.paste('clean', 'emu_m0_s')
        self.assertFalse(self.has(tree))
        self.go('clean', '--all')
        self.assertEqual(os.listdir(os.path.join(self.src, 'build')), ['summary.json'])


if __name__ == '__main__':
    unittest.main()
