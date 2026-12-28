#!/usr/bin/env python3
"""kwbuild: configure and build the trees of several boards, one after another, and print one table.

  kwbuild.py [--boards A,B|all] [--root DIR]... [--generator NAME] [--target T]... [--keep-going] [--require-all]
             [-j N] [-D NAME=VALUE]... [--source DIR]

--source: an application outside the tree (cmake/KwRtosConfig.cmake); its boards count, too.  Default: the tree itself.
Tree of a board: <source>/build/<board>, or build/<board>-make with Unix Makefiles; its log is kwbuild.log in there.
Every command is printed as "kwbuild: $ <command>" before it runs.  An option,
a CPU kind or a C flag that an earlier configure run left in its cache and that no -D of this call names is an error:
the result would not be that of the board.
all: every directory of boards/ except sim, derived boards included; --root adds those of DIR/boards/
(KW_EXTRA_ROOTS).  A board whose board.cmake, or that of its base, sets KW_BOARD_NOT_IN_ALL to a reason is built only
when it is named.  Default: every board, Ninja when it is in PATH, target all, and as many jobs as the environment
variable CMAKE_BUILD_PARALLEL_LEVEL says, else one per CPU.
States: PASS, FAIL (with the first CMake error or the last error line), NOT BUILT (no toolchain), FRONT END ONLY
(RISC-V sources parsed by the host clang), SKIPPED (an earlier board failed and --keep-going is not given).
Writes <source>/build/summary.json.  Exit status 0 ok, 1 on any FAIL, or on NOT BUILT / FRONT END ONLY with --require-all,
2 bad usage.
"""
import argparse
import fcntl
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
UNSET = ('CMAKE_TOOLCHAIN_FILE', 'CMAKE_GENERATOR', 'CFLAGS', 'ASMFLAGS', 'LDFLAGS')
ERROR = re.compile(r'\berror\b|\bError\b|Assertion|undefined reference|FAILED')
KEEP = ('.kwbuild.lock', 'kwbuild.log')         # open while a tree is emptied
                                                # 트리를 비우는 동안 열어 둔다.
# Entries of CMakeCache.txt that change what is built; an empty value means "not set"
# 빌드 결과를 바꾸는 CMakeCache.txt 항목이다. 빈 값은 미설정이다.
CHOICE = re.compile(r'^((?:\w+_)?KW_CFG_\w+|KW_CPU|CMAKE_(?:C|ASM)_FLAGS):\w+=(.+)$', re.M)
# Programs that run the build and leave no trace in the result: another one is no reason to start from scratch.
# The targets of the host tree name them, a call by hand does not, and both share the trees.
# 빌드만 실행하고 결과에 흔적을 남기지 않는 프로그램이다. 프로그램이 바뀌어도 처음부터 다시 빌드할 이유가 없다. 호스트 트리의
# 타깃은 프로그램을 지정하지만 직접 호출할 때는 지정하지 않으며 둘은 트리를 공유한다.
PROGRAMS = ('KW_PYTHON', 'CMAKE_MAKE_PROGRAM')
RV32 = ['--target=riscv32-unknown-elf', '-march=rv32imc_zicsr_zifencei', '-mabi=ilp32', '-fsyntax-only']


class Failed(Exception):
    pass


class NotBuilt(Exception):
    pass


class OtherTree(Failed):
    """The tree was made for another compiler (cmake/fixed_setting.cmake)."""


def run(cmd, log):
    """Runs a command, shows and keeps its output; raises Failed with the first error line."""
    log.write('$ ' + shlex.join(cmd) + '\n')
    print('kwbuild: $ ' + shlex.join(cmd), flush=True)
    env = {k: v for k, v in os.environ.items() if k not in UNSET}
    try:
        child = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors='replace', env=env)
    except OSError as e:
        raise Failed(f'cannot run {cmd[0]}: {e.strerror}') from None
    lines = []
    for line in child.stdout:
        lines.append(line.rstrip('\n'))
        log.write(line)
        print('  ' + line, end='', flush=True)
    if child.wait():
        reason = [line for line in lines if 'KW_NOT_BUILT:' in line]
        if reason:
            raise NotBuilt(reason[0].split('KW_NOT_BUILT:')[1].strip())
        # CMake breaks a message over lines: join from "CMake Error" to the next empty line pair
        # CMake가 메시지를 여러 줄로 나누므로 "CMake Error"부터 다음 빈 줄 두 개까지 합친다.
        for i, line in enumerate(lines):
            if line.startswith('CMake Error'):
                text = ' '.join(part.strip() for part in lines[i + 1:i + 12] if part.strip())
                kind = OtherTree if any('KW_OTHER_TREE:' in line for line in lines) else Failed
                raise kind(re.sub(r' (Call Stack|-- Configuring incomplete).*', '', text)[:200] or line)
        errors = [line for line in lines if ERROR.search(line) and not re.match(r'g?make', line)]
        raise Failed((errors or lines or ['no output'])[-1].strip()[:200])


def host_clang_parses_riscv():
    clang = shutil.which('clang')
    return bool(clang) and not subprocess.run([clang, *RV32, '-x', 'c', os.devnull], capture_output=True).returncode


def parse_only(tree, log):
    """Every C source of compile_commands.json through the front end; returns how many."""
    path, done = os.path.join(tree, 'compile_commands.json'), 0
    try:
        with open(path, encoding='utf-8') as f:
            commands = [(e['file'], shlex.split(e['command']), e['directory']) for e in json.load(f)]
    except (OSError, ValueError, KeyError, TypeError) as e:
        raise Failed(f'{path}: no usable list of compile commands ({e}): remove the tree and build again') from None
    for file, words, folder in commands:
        if not file.endswith('.c') or not os.path.exists(file):             # not: a source that the build makes
            # 빌드가 만드는 소스는 제외한다.
            continue
        words = [w for w in words if w != '-c' and not w.startswith(('-fno-tree-loop', '-flto'))]
        if '-o' in words:
            del words[words.index('-o'):words.index('-o') + 2]
        r = subprocess.run([*words, '-fsyntax-only'], cwd=folder, capture_output=True, text=True, errors='replace')
        log.write(r.stderr)
        if r.returncode:
            print(r.stderr, end='')
            errors = [line for line in r.stderr.split('\n') if ' error: ' in line]
            raise Failed((errors or [file])[0][:200])
        done += 1
    return done


def empty(tree):
    for name in os.listdir(tree):
        if name not in KEEP:
            path = os.path.join(tree, name)
            shutil.rmtree(path) if os.path.isdir(path) and not os.path.islink(path) else os.unlink(path)


def configure(board, tree, a, log, extra=()):
    """A tree that kwbuild configured with other arguments starts from scratch: an existing build tree would
    keep its compiler.  A tree that somebody else configured is only configured again."""
    args = ['-S', a.source, '-B', tree, '-G', a.generator, f'-DKW_BOARD={board}', *(f'-D{d}' for d in a.define), *extra]
    if a.source != ROOT:
        args.append('-DKwRtos_DIR=' + os.path.join(ROOT, 'cmake'))
    if a.root:
        args.append('-DKW_EXTRA_ROOTS=' + ';'.join(a.root))
    record, cache = os.path.join(tree, '.kwbuild.args'), os.path.join(tree, 'CMakeCache.txt')
    text = '\n'.join(d for d in args if re.split('[:=]', d[2:])[0] not in PROGRAMS) + '\n'
    if os.path.exists(record):
        with open(record, encoding='utf-8') as f:
            same = f.read() == text
        if not same:
            empty(tree)
    mine = os.path.exists(record) or not os.path.exists(cache)
    if mine:
        with open(record, 'w', encoding='utf-8') as f:
            f.write(text)
    if os.path.exists(cache):
        given = {re.split('[:=]', d)[0] for d in a.define}
        with open(cache, encoding='utf-8', errors='replace') as f:
            left = [(name, value) for name, value in CHOICE.findall(f.read()) if name not in given]
        if left:
            raise Failed(f'this tree holds {" ".join("=".join(x) for x in left)} of an earlier configure run: give it with '
                         f'-D, or clear it: cmake {" ".join(f"-U{name}" for name, _ in left)} {tree}')
    try:
        run(['cmake', *args], log)
    except OtherTree:
        if not mine:
            raise
        empty(tree)                                 # board.cmake chooses another compiler now
                                                    # 이제 board.cmake가 다른 컴파일러를 선택한다.
        with open(record, 'w', encoding='utf-8') as f:
            f.write(text)
        run(['cmake', *args], log)


def build(board, a):
    tree = os.path.join(a.source, 'build', board + ('-make' if a.generator == 'Unix Makefiles' else ''))
    os.makedirs(tree, exist_ok=True)
    row = {'board': board, 'tree': tree, 'state': 'PASS', 'detail': '', 'seconds': 0.0}
    start = time.monotonic()
    with open(os.path.join(tree, '.kwbuild.lock'), 'a') as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            row.update(state='FAIL', detail=f'{tree} is in use by another kwbuild.py')
            return row
        with open(os.path.join(tree, 'kwbuild.log'), 'w', encoding='utf-8') as log:
            print(f'kwbuild: {board}: {tree}', flush=True)
            try:
                try:
                    configure(board, tree, a, log)
                except NotBuilt as e:
                    if 'RISC-V' not in str(e) or not host_clang_parses_riscv():
                        raise
                    configure(board, tree, a, log, ('-DKW_FRONT_END_ONLY=ON',))
                    row.update(state='FRONT END ONLY', detail=f'{parse_only(tree, log)} sources parsed; {e}')
                    return row
                for target in a.target or ['all']:
                    run(['cmake', '--build', tree, '--target', target, '-j', str(a.jobs)], log)
            except NotBuilt as e:
                row.update(state='NOT BUILT', detail=str(e))
            except Failed as e:
                row.update(state='FAIL', detail=str(e))
            finally:
                row['seconds'] = round(time.monotonic() - start, 1)
    return row


def board_setting(board, folders, setting):
    """A literal setting of a board or its closest base."""
    seen = set()
    while board and board not in seen:
        seen.add(board)
        path = next((p for p in (os.path.join(f, board, 'board.cmake') for f in folders) if os.path.exists(p)), None)
        if not path:
            break                                   # cmake reports the missing base
                                                    # 누락된 기반은 cmake가 보고한다.
        with open(path, encoding='utf-8') as f:
            text = f.read()
        found = {name: value.strip().strip('"') for name, value in
                 re.findall(rf'^[ \t]*set\(({setting}|KW_BOARD_BASE)\b([^)]*)\)', text, re.M)}
        if setting in found:
            return found[setting]
        board = found.get('KW_BOARD_BASE')
    return ''


def not_in_all(board, folders):
    return board_setting(board, folders, 'KW_BOARD_NOT_IN_ALL')


def positive(text):
    if int(text) < 1:
        raise ValueError(text)
    return int(text)


def main():
    p = argparse.ArgumentParser(prog='kwbuild.py', description=__doc__.split('\n')[0])
    p.add_argument('--boards', default='all')
    p.add_argument('--root', action='append', default=[], type=os.path.abspath)
    p.add_argument('--source', default=ROOT, type=os.path.abspath, metavar='DIR')
    p.add_argument('--generator', default='Ninja' if shutil.which('ninja') else 'Unix Makefiles',
                   choices=('Ninja', 'Unix Makefiles'))
    p.add_argument('--target', action='append')
    p.add_argument('--keep-going', action='store_true')
    p.add_argument('--require-all', action='store_true')
    p.add_argument('-j', dest='jobs', type=positive, default=os.environ.get('CMAKE_BUILD_PARALLEL_LEVEL') or os.cpu_count())
    p.add_argument('-D', dest='define', action='append', default=[], metavar='NAME=VALUE')
    a = p.parse_args()
    for d in a.define:
        if not re.match(r'\w+(:\w+)?=', d):
            p.error(f'-D {d}: expected NAME=VALUE')
    for root in a.root:
        if not os.path.isdir(root):
            p.error(f'--root {root}: no such directory')
    if os.path.realpath(a.source) == os.path.realpath(ROOT):
        a.source = ROOT
    elif not os.path.isfile(os.path.join(a.source, 'CMakeLists.txt')):
        p.error(f'--source {a.source}: no CMakeLists.txt there')
    folders = [os.path.join(root, 'boards') for root in dict.fromkeys([ROOT, *a.root, a.source])]
    known = sorted(d for folder in folders if os.path.isdir(folder) for d in os.listdir(folder)
                   if os.path.exists(os.path.join(folder, d, 'board.cmake')))
    left_out = {}
    if a.boards == 'all':
        left_out = {b: why for b in known if (why := not_in_all(b, folders))}
        boards = [b for b in known if b != 'sim' and b not in left_out]
    else:
        boards = list(dict.fromkeys(a.boards.split(',')))
    for b in boards:                                # the name becomes a directory that configure() may clear
                                                    # 이름은 configure()가 비울 수 있는 디렉터리가 된다.
        if not re.fullmatch(r'[A-Za-z0-9_-]+', b) or b not in known:
            p.error(f'no board "{b}" (boards/{b}/board.cmake); boards: {" ".join(known)}')
    if {'check-qemu', 'check-qemu-quick'}.intersection(a.target or ()) and any(
            board_setting(b, folders, 'KW_RUNNER_RUN').startswith('qemu-system-arm ') for b in boards):
        # The single-core tests find qemu-system-arm at configure time and run it by name.
        # 단일 코어 테스트는 구성할 때 qemu-system-arm을 찾고 실행할 때 이름으로 부른다.
        import kwqemu_build
        executable = kwqemu_build.resolve(smp=False)
        os.environ['PATH'] = os.path.dirname(executable) + os.pathsep + os.environ.get('PATH', '')
    rows, stop = [], False
    for b in boards:
        if stop:
            rows.append({'board': b, 'tree': '', 'state': 'SKIPPED', 'detail': '', 'seconds': 0.0})
            continue
        rows.append(build(b, a))
        stop = rows[-1]['state'] == 'FAIL' and not a.keep_going
    os.makedirs(os.path.join(a.source, 'build'), exist_ok=True)
    path = os.path.join(a.source, 'build', 'summary.json')
    with open(path + '.tmp', 'w', encoding='utf-8') as f:
        json.dump({'format': 1, 'generator': a.generator, 'targets': a.target or ['all'], 'boards': rows}, f, indent=1)
    os.replace(path + '.tmp', path)
    print(f'kwbuild: {a.generator}, targets {" ".join(a.target or ["all"])}')
    for r in rows:
        print(f'kwbuild: {r["board"]:<10} {r["state"]:<15} {r["seconds"]:6.1f} s  {r["detail"]}'.rstrip())
    for b, why in left_out.items():
        print(f'kwbuild: {b}: not part of "all": {why}')
    states = {r['state'] for r in rows}
    return 1 if 'FAIL' in states or (a.require_all and states & {'NOT BUILT', 'FRONT END ONLY'}) else 0


if __name__ == '__main__':
    try:
        sys.exit(main())
    except KeyboardInterrupt:                       # the build got the same signal from the terminal
                                                    # 빌드도 터미널에서 같은 신호를 받았다.
        print('kwbuild: interrupted', file=sys.stderr)
        sys.exit(130)
    except OSError as e:
        print(f'kwbuild: error: {e}: is build/ writable?', file=sys.stderr)
        sys.exit(2)
