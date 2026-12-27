import json
import os
import shlex
import shutil
import stat
import subprocess
import sys
import unittest

from tooltest import ROOT, SCRIPTS, ToolTest
import kwbuild                                              # noqa: E402

# A stand-in for cmake: what it prints and returns is chosen by board and step.
# cmake 대역이다. 보드와 단계에 따라 출력과 반환값을 고른다.
CMAKE = r'''#!%s
import json, os, sys
plan = json.load(open(os.environ["FAKE_PLAN"]))
args = sys.argv[1:]
board = next((a.split("=")[1] for a in args if a.startswith("-DKW_BOARD=")), None)
if board:
    tree = args[args.index("-B") + 1]
    step = "configure"
    if os.path.exists(os.path.join(tree, "CMakeCache.txt")) and board + " configure again" in plan:
        step = "configure again"
    open(os.path.join(tree, "CMakeCache.txt"), "w").write(board)
else:
    tree, step = args[args.index("--build") + 1], "build"
    board = open(os.path.join(tree, "CMakeCache.txt")).read()
for name in ("CFLAGS", "LDFLAGS", "CMAKE_TOOLCHAIN_FILE"):
    assert name not in os.environ, name
if "-DKW_FRONT_END_ONLY=ON" in args:
    open(os.path.join(tree, "compile_commands.json"), "w").write(plan["commands"])
    step = "front end"
text, status = plan.get(board + " " + step, ["", 0])
print(text)
sys.exit(status)
''' % sys.executable


class Driver(ToolTest):
    def setUp(self):
        super().setUp()
        for board in ('sim', 'b1', 'b2', 'b3'):
            self.write(f'boards/{board}/board.cmake', '')
        self.write('boards/b2/board.cmake', 'set(KW_BOARD_BASE b1)\n')        # a derived board counts like any other
            # 파생 보드도 다른 보드와 똑같이 센다.
        os.makedirs(self.path('scripts'))
        shutil.copy(os.path.join(SCRIPTS, 'kwbuild.py'), self.path('scripts/kwbuild.py'))
        path = self.write('bin/cmake', CMAKE)
        os.chmod(path, os.stat(path).st_mode | stat.S_IXUSR)

    def go(self, plan, *args):
        self.write('plan.json', json.dumps(plan))
        env = {**os.environ, 'PATH': self.path('bin') + os.pathsep + os.environ['PATH'], 'FAKE_PLAN': self.path('plan.json'),
               'CFLAGS': '-DEVIL', 'LDFLAGS': '-levil', 'CMAKE_TOOLCHAIN_FILE': '/nonexistent'}
        r = subprocess.run([sys.executable, '-B', self.path('scripts/kwbuild.py'), '--generator', 'Unix Makefiles', *args],
                           capture_output=True, text=True, env=env)
        with open(self.path('build/summary.json')) as f:
            return r, {b['board']: b['state'] for b in json.load(f)['boards']}

    def test_states(self):
        r, states = self.go({})
        self.expect(r, 0)
        self.assertEqual(states, {'b1': 'PASS', 'b2': 'PASS', 'b3': 'PASS'})
        plan = {'b1 build': ['a.c:3:1: error: no such thing\nmake: *** [x] Error 1', 2]}
        r, states = self.go(plan)
        self.expect(r, 1, 'b1 FAIL .* a.c:3:1: error: no such thing')
        self.assertEqual(states, {'b1': 'FAIL', 'b2': 'SKIPPED', 'b3': 'SKIPPED'})
        r, states = self.go(plan, '--keep-going')
        self.expect(r, 1)
        self.assertEqual(states, {'b1': 'FAIL', 'b2': 'PASS', 'b3': 'PASS'})
        plan = {'b2 configure': ['-- KW_NOT_BUILT: no xx-gcc\nCMake Error at x.cmake:3 (message):\n  xx-gcc not found', 1]}
        r, states = self.go(plan)
        self.expect(r, 0, 'b2 NOT BUILT .* no xx-gcc')
        self.assertEqual(states, {'b1': 'PASS', 'b2': 'NOT BUILT', 'b3': 'PASS'})
        self.expect(self.go(plan, '--require-all')[0], 1)

    def test_front_end_only(self):
        """No RISC-V GCC: the host clang parses the sources, if it can."""
        path = self.write('bin/clang', '#!/bin/sh\ncase "$*" in *bad.c*) echo "bad.c:1:1: error: no" >&2; exit 1;; esac\n')
        os.chmod(path, 0o755)
        self.write('good.c', '')
        self.write('bad.c', '')
        plan = {'b1 configure': ['-- KW_NOT_BUILT: no RISC-V GCC', 1], 'b1 front end': ['', 0]}
        entry = {'directory': self.dir.name, 'command': f'{path} -flto -o x.o -c ', 'file': ''}
        for files, state, detail in ((('good.c', 'start.S', 'made_later.c'), 'FRONT END ONLY', '1 sources parsed; no RISC-V GCC'),
                                     (('good.c', 'bad.c'), 'FAIL', 'bad.c:1:1: error: no'), (None, 'FAIL', 'no usable list of compile commands')):
            text = 'no list' if files is None else json.dumps(
                [{**entry, 'command': entry['command'] + f, 'file': self.path(f)} for f in files])
            r, states = self.go({**plan, 'commands': text}, '--boards', 'b1')
            self.expect(r, 1 if state == 'FAIL' else 0, f'b1 {state} .* {detail}')
            self.assertEqual(states, {'b1': state})
        self.expect(self.go({**plan, 'commands': '[]'}, '--boards', 'b1', '--require-all')[0], 1)

    def test_no_cmake(self):
        os.unlink(self.path('bin/cmake'))
        r = subprocess.run([sys.executable, '-B', self.path('scripts/kwbuild.py'), '--boards', 'b1', '--generator', 'Ninja'],
                           capture_output=True, text=True, env={'PATH': self.path('bin')})
        self.expect(r, 1, 'b1 FAIL .* cannot run cmake: No such file')

    def test_wrapped_message(self):
        r, _ = self.go({'b1 configure': ['CMake Error at x.cmake:3 (message):\n  the first part of the\n  message\n\n\n-- Configuring incomplete, errors occurred!', 1]}, '--boards', 'b1')
        self.expect(r, 1, 'FAIL .* the first part of the message$')

    def test_other_arguments_start_from_scratch(self):
        self.go({}, '--boards', 'b1')
        keep = self.write('build/b1-make/old.o', '')
        self.go({}, '--boards', 'b1')
        self.assertTrue(os.path.exists(keep))
        self.go({}, '--boards', 'b1', '-D', 'KW_CROSS_COMPILE=yy-')
        self.assertFalse(os.path.exists(keep))
        with open(self.path('build/b1-make/kwbuild.log')) as f:              # open while the tree is emptied
            # 트리를 비우는 동안 열린 상태다.
            self.assertIn('KW_CROSS_COMPILE=yy-', f.read())
        mine = self.write('build/b2-make/CMakeCache.txt', 'b2')              # a tree that a preset made
            # 프리셋으로 만든 트리
        other = self.write('build/b2-make/other.o', '')
        self.go({}, '--boards', 'b2', '-D', 'X=1')
        self.go({}, '--boards', 'b2', '-D', 'X=2')
        self.assertTrue(os.path.exists(mine) and os.path.exists(other))

    def test_programs_do_not_make_another_tree(self):
        """The targets of the host tree name the Python and the make program, a call by hand does not."""
        self.go({}, '--boards', 'b1')
        keep = self.write('build/b1-make/old.o', '')
        for args in (('-D', 'KW_PYTHON=/x/python3', '-D', 'CMAKE_MAKE_PROGRAM=/x/make'), (), ('-D', 'KW_PYTHON:FILEPATH=/y/python3')):
            self.expect(self.go({}, '--boards', 'b1', *args)[0], 0)
            self.assertTrue(os.path.exists(keep), args)

    def test_options_left_in_the_cache(self):
        """PASS must mean: the configuration of the board and of this call, nothing else."""
        self.go({}, '--boards', 'b1')                                        # one tree of kwbuild.py, one of a preset
            # kwbuild.py로 만든 트리 하나와 프리셋으로 만든 트리 하나
        cache = 'CMAKE_C_FLAGS:STRING=\nKW_CFG_EMPTY:STRING=\nKW_CPU:STRING=\nKW_CPU_FIXED:INTERNAL=cortex-m3\n%s\n'
        for board in ('b1', 'b2'):
            for name, value in (('KW_CFG_LOCK_STATS', '1'), ('smp_demo_KW_CFG_NUM_CORES', '2'), ('KW_CPU', 'cortex-m4'), ('CMAKE_C_FLAGS', '-O3')):
                line = f'{name}:STRING={value}'
                text = cache.replace(f'{name}:STRING=\n', '') % line
                self.write(f'build/{board}-make/CMakeCache.txt', text)
                r, states = self.go({}, '--boards', board, '--target', 'all')
                self.expect(r, 1, f'{board} FAIL .* holds {name}={value} of an earlier configure run: .*cmake -U{name} .*/build/{board}-make')
                self.assertEqual(states, {board: 'FAIL'})
                with open(self.path(f'build/{board}-make/CMakeCache.txt')) as f:
                    self.assertEqual(f.read(), text)                         # nothing was configured
                        # 구성한 것이 없다.
            self.write('build/b3-make/CMakeCache.txt', cache % 'KW_CFG_LOCK_STATS:STRING=1')
            self.expect(self.go({}, '--boards', 'b3', '-D', 'KW_CFG_LOCK_STATS=0')[0], 0)       # given in this call
                # 이번 호출에서 지정했다.
            self.write('build/b3-make/CMakeCache.txt', cache % '')
            self.expect(self.go({}, '--boards', 'b3')[0], 0)

    def test_board_that_chooses_another_cpu(self):
        text = ('-- KW_OTHER_TREE: KW_CPU\nCMake Error at x.cmake:3 (message):\n  This build tree was configured with\n  KW_CPU=a, which cannot '
                'change any more.\n\n\n-- Configuring incomplete, errors occurred!')
        plan = {'b1 configure again': [text, 1], 'b2 configure again': [text, 1]}
        self.go({}, '--boards', 'b1')
        old = self.write('build/b1-make/old.o', '')
        self.expect(self.go(plan, '--boards', 'b1')[0], 0, 'b1 PASS')        # its own tree starts from scratch
            # 자체 트리는 처음부터 다시 만든다.
        self.assertFalse(os.path.exists(old))
        self.write('build/b2-make/CMakeCache.txt', 'b2')                     # a tree that a preset made stays
            # 프리셋으로 만든 트리는 남는다.
        old = self.write('build/b2-make/old.o', '')
        for _ in range(2):
            self.expect(self.go(plan, '--boards', 'b2')[0], 1, 'b2 FAIL .* cannot change any more')
        self.assertTrue(os.path.exists(old))

    def test_boards_outside_the_tree(self):
        self.write('far/boards/mine/board.cmake', 'set(KW_BOARD_BASE b2)\n')
        r, states = self.go({}, '--boards', 'all', '--root', self.path('far'))
        self.expect(r, 0)
        self.assertEqual(states, {'b1': 'PASS', 'b2': 'PASS', 'b3': 'PASS', 'mine': 'PASS'})
        with open(self.path('build/mine-make/kwbuild.log')) as f:
            self.assertIn('-DKW_EXTRA_ROOTS=' + os.path.realpath(self.path('far')), f.read().replace(self.path('far'), os.path.realpath(self.path('far'))))

    def test_application_outside_the_tree(self):
        """--source: its directory is configured, its boards count, its build/ gets the trees and the summary."""
        app = os.path.realpath(self.dir.name) + '/my app'
        self.write('my app/boards/own/board.cmake', 'set(KW_BOARD_BASE b1)\n')
        self.go({}, '--boards', 'b1')
        self.expect(self.go({}, '--boards', 'b1', '--source', app)[0], 2, 'no CMakeLists.txt there')
        self.write('my app/CMakeLists.txt', '')
        self.expect(self.go({}, '--boards', 'own')[0], 2, 'no board "own"')
        r, _ = self.go({}, '--boards', 'own,b1', '--source', app, '--target', 'hello')
        self.expect(r, 0, 'own PASS .*b1 PASS')
        self.assertEqual(sorted(os.listdir(app + '/build')), ['b1-make', 'own-make', 'summary.json'])
        root = self.dir.name
        lines = [shlex.split(line[len('kwbuild: $ '):]) for line in r.stdout.split('\n') if line.startswith('kwbuild: $ ')]
        self.assertEqual(lines[0][:5], ['cmake', '-S', app, '-B', app + '/build/own-make'])
        self.assertEqual([os.path.realpath(w[len('-DKwRtos_DIR='):]) for w in lines[0] if w.startswith('-DKwRtos_DIR=')], [os.path.realpath(root) + '/cmake'])
        self.assertEqual(lines[1][:5], ['cmake', '--build', app + '/build/own-make', '--target', 'hello'])
        self.assertEqual(len(lines), 4)                                     # every command is shown, ready to be pasted
            # 모든 명령을 바로 붙여 넣을 수 있는 형태로 보여 준다.
        r, _ = self.go({}, '--boards', 'b1', '--source', self.dir.name)     # the tree itself is no application
            # 트리 자체는 앱이 아니다.
        self.expect(r, 0)
        self.assertNotIn('KwRtos_DIR', r.stdout)

    def test_board_that_is_built_only_by_name(self):
        """KW_BOARD_NOT_IN_ALL: a derived board inherits it and may take it back with an empty value."""
        self.write('boards/b3/board.cmake', 'set(KW_BOARD_NOT_IN_ALL "never run")\n')
        self.write('boards/b4/board.cmake', 'set(KW_BOARD_BASE b3)\n')
        self.write('boards/b5/board.cmake', 'set(KW_BOARD_BASE b4)\nset(KW_BOARD_NOT_IN_ALL "")\n')
        r, states = self.go({})
        self.expect(r, 0, 'b3: not part of "all": never run .*b4: not part of "all": never run')
        self.assertEqual(states, {'b1': 'PASS', 'b2': 'PASS', 'b5': 'PASS'})
        r, states = self.go({}, '--boards', 'b3,b4')
        self.expect(r, 0)
        self.assertNotIn('not part of', r.stdout)
        self.assertEqual(states, {'b3': 'PASS', 'b4': 'PASS'})
        folders = [os.path.join(ROOT, 'boards')]
        for board in os.listdir(folders[0]):            # the port that nobody has assembled is no board of the default set
                                                        # 아무도 조립하지 않은 포트는 기본 보드 집합에 속하지 않는다.
            self.assertEqual(bool(kwbuild.not_in_all(board, folders)), board == 'ref_rv32', board)

    def test_names(self):
        for name in ('../b1', 'b9', ''):
            r = subprocess.run([sys.executable, '-B', self.path('scripts/kwbuild.py'), '--boards', name], capture_output=True, text=True)
            self.expect(r, 2, 'no board')
        self.assertFalse(os.path.exists(self.path('build')))
        for args, text in ((('-j', '0'), 'argument -j'), (('-D', 'X'), '-D X: expected NAME=VALUE'),
                           (('--root', self.path('nowhere')), 'nowhere: no such directory')):
            r = subprocess.run([sys.executable, '-B', self.path('scripts/kwbuild.py'), *args], capture_output=True, text=True)
            self.expect(r, 2, text)


if __name__ == '__main__':
    unittest.main()
