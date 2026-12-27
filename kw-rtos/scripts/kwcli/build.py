"""kw build, test, check, size, compdb and clean: command lines of kwbuild.py, cmake, ctest and kwsize.py."""
import fcntl
import glob
import json
import os
import re

from . import boards
from .run import Stop, capture


def named(ctx, names):
    """The names, each one a board for a chip."""
    for name in names:
        if boards.find(ctx, name).arch == 'sim':
            raise Stop(f'board {name} is this computer: its programs are the host tests, see "kw help test"')
    return list(dict.fromkeys(names))


def every_board(ctx):
    """All boards for a chip but those that "all" leaves out (KW_BOARD_NOT_IN_ALL)."""
    return [b.name for b in boards.load(ctx).values() if b.arch != 'sim' and not b.value('KW_BOARD_NOT_IN_ALL')]


def build(ctx, a):
    if bool(a.board) + a.all + bool(a.since) > 1:
        raise Stop('BOARD, --all and --since REV exclude each other')
    which = 'all'
    if a.since:
        built = every_board(ctx)
        names = [b for b in boards.select(ctx, boards.changed_files(ctx, a.since)) if b in built]
        if not names:
            ctx.say(f'nothing to build: no board that "all" contains is affected since {a.since}')
            return 0
        which = ','.join(names)
    elif a.board:
        which = ','.join(named(ctx, a.board))
    cmd = ctx.kwbuild('--boards', which)
    if a.make:
        cmd += ['--generator', 'Unix Makefiles']
    for target in a.target:
        cmd += ['--target', target]
    for define in a.define:
        cmd += ['-D', define]
    if a.jobs:
        cmd += ['-j', str(a.jobs)]
    if a.keep_going:
        cmd.append('--keep-going')
    return ctx.run(cmd)


def test(ctx, a):
    tree = ctx.configure('sim', a.make)
    choice = [word for label in a.label for word in ('-L', label)] + (['-R', a.regex] if a.regex else [])
    ctest = ['ctest', '--test-dir', ctx.path(tree), *choice, '--no-tests=error']
    if a.list:
        return min(ctx.run([*ctest, '-N']), 1)
    make = ['cmake', '--build', ctx.path(tree)]
    if choice and not ctx.dry:                      # only the programs that the chosen tests run
                                                    # 선택한 테스트가 실행하는 프로그램만
        status, text = capture([*ctest, '--show-only=json-v1'])
        try:
            commands = [t.get('command', []) for t in json.loads(text)['tests']]
        except (ValueError, KeyError):
            raise Stop(f'ctest does not list its tests (status {status}): {text.strip()[-300:]}', 1) from None
        if not commands:
            raise Stop('no test matches. "kw test --list" prints the names', 1)
        programs = sorted({os.path.basename(c[c.index('--exe') + 1]) for c in commands if '--exe' in c[:-1]})
        make = [*make, '--target', *programs] if programs else []
    elif choice:
        ctx.say('only the targets of the chosen tests are built; which ones is known after the configure step')
    if make:
        ctx.must(make)
    return min(ctx.run([*ctest, '--output-on-failure']), 1)


def check(ctx, a):
    if ctx.app:
        raise Stop('check runs the tests of kw-rtos: leave out --app')
    tree = ctx.configure('sim')
    return min(ctx.run(['cmake', '--build', ctx.path(tree), '--target', 'check' if a.quick else 'check-all']), 1)


def size(ctx, a):
    if a.board and a.all:
        raise Stop('BOARD and --all exclude each other')
    files = []
    for name in named(ctx, a.board) or every_board(ctx):
        images = os.path.join(glob.escape(ctx.tree(name)), 'images', '*')
        found = [f for pattern in ('size.json', 'modules/*.size.json') for f in sorted(glob.glob(os.path.join(images, pattern)))]
        files += map(ctx.path, found)
        if not found:
            ctx.say(f'{name}: nothing measured yet, build it first: kw build {name}')
    if not files:
        raise Stop('no image has been built')
    return ctx.run(ctx.python('kwsize.py', 'report', *(['--md'] if a.md else []),
                              *(['-o', a.output] if a.output else []), *files))


def compdb(ctx, a):
    boards.find(ctx, a.board)
    made = os.path.join(ctx.tree(a.board), 'compile_commands.json')
    if not os.path.exists(made):
        ctx.configure(a.board, extra=['-DCMAKE_EXPORT_COMPILE_COMMANDS=ON'])
    ctx.must(['cmake', '-E', 'copy', ctx.path(made), ctx.path(os.path.join(ctx.source, 'compile_commands.json'))])
    return 0


def is_ours(tree, source):
    """Did CMake or kwbuild.py configure this directory for exactly this source directory?"""
    for name, pattern in (('CMakeCache.txt', r'^CMAKE_HOME_DIRECTORY:INTERNAL=(.*)$'), ('.kwbuild.args', r'\A-S\n(.*)$')):
        try:
            with open(os.path.join(tree, name), encoding='utf-8', errors='replace') as f:
                m = re.search(pattern, f.read(), re.M)
        except OSError:
            continue
        return bool(m) and os.path.realpath(m.group(1)) == os.path.realpath(source)
    return False


def in_use(tree):
    """Does kwbuild.py work in the tree right now?"""
    try:
        with open(os.path.join(tree, '.kwbuild.lock'), 'rb') as lock:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except FileNotFoundError:
        return False
    except OSError:
        return True
    return False


def clean(ctx, a):
    if bool(a.board) == a.all:
        raise Stop('name the boards, or give --all')
    top = os.path.join(ctx.source, 'build')
    if a.all:
        names = sorted(os.listdir(top)) if os.path.isdir(top) else []
    else:
        for name in a.board:                        # the board itself may be gone, its tree not
                                                    # 보드 자체가 없어져도 트리는 남아 있을 수 있다.
            if not re.fullmatch(r'[A-Za-z0-9_-]+', name):
                raise Stop(f'"{name}" is not the name of a board')
        names = [n + suffix for b in a.board for n in ['host' if b == 'sim' else b] for suffix in ('', '-make')]
    status = 0
    for name in names:
        tree = os.path.join(top, name)
        if os.path.islink(tree) or not os.path.isdir(tree):
            continue
        if not is_ours(tree, ctx.source):
            ctx.say(f'{ctx.path(tree)} stays: it was not configured from {ctx.source}')
        elif in_use(tree):
            ctx.say(f'{ctx.path(tree)} stays: kwbuild.py works in it')
            status = 1
        else:
            ctx.must(['cmake', '-E', 'rm', '-rf', ctx.path(tree)])
            if not ctx.dry:
                print(f'removed {ctx.path(tree)}')
    return status
