"""kw matrix: the boards with several versions of the Arm compiler, and optionally their tests on the emulators. Each version
has trees of its own, <output>/<version>/<board> and <output>/<version>/host, so nothing here touches build/."""
import json
import os
import re
import subprocess
import time

from . import boards, build
from .run import Stop, capture, end_group, start

GCC = 'arm-none-eabi-gcc'
OUTPUT = 'build/matrix'
WARNING = re.compile(r'\b[Ww]arning: |^CMake (?:\w+ )?Warning\b')        # the assembler writes a capital letter, CMake no colon
    # 어셈블러는 대문자를 쓰고 CMake는 콜론을 쓰지 않는다.
KNOWN = re.compile(r"kwmod: warning: .*demo_new_feature")               # what samples/modules/twofile_drv.c shows on purpose
    # samples/modules/twofile_drv.c가 의도적으로 보여 주는 내용
# What every board with invented hardware says while CMake configures; CMake breaks the lines where it likes.
# 가상 하드웨어를 쓰는 모든 보드가 CMake 설정 중 출력하는 내용이다. 줄바꿈은 CMake가 정한다.
PLACEHOLDER = re.compile(r'^CMake Warning at \S+ \(message\):\n\s+Board\s+\S+\s+describes\s+TEMPORARY\s+placeholder\b', re.M)
BAD = re.compile(r' error: |: undefined reference|^CMake Error|\((?:Failed|Timeout|Not Run)\)|: over budget')
TARGETS = ('check-emu', 'test-modules', 'check-qemu')                    # of the tree of a board, where it has them
    # 보드 트리에 해당 항목이 있을 때


def compilers(folders):
    """{version: directory of the compiler}"""
    found = {}
    for folder in folders:
        folder = os.path.abspath(folder)
        bins = [d for d in (folder, os.path.join(folder, 'bin')) if os.path.isfile(os.path.join(d, GCC))]
        if not bins:
            raise Stop(f'{folder}: no {GCC} in there or in its bin/')
        status, text = capture([os.path.join(bins[0], GCC), '-dumpfullversion'])
        version = text.strip()
        if status or not re.fullmatch(r'\d+(\.\d+)+', version):
            raise Stop(f'{bins[0]}/{GCC} does not run: {version[:100]}', 1)
        if version in found:
            raise Stop(f'{found[version]} and {bins[0]} are both {version}')
        found[version] = bins[0]
    return found


def flaws(text):
    """(number of warnings, the first line that says what is wrong)"""
    warnings, first = 0, ''
    for line in PLACEHOLDER.sub('', text).split('\n'):
        warned = WARNING.search(line) and not KNOWN.search(line)
        warnings += bool(warned)
        if not first and (warned or BAD.search(line)):
            first = line.strip()[:200]
    return warnings, first


class Tree:
    """One board with one compiler, or 'host': the tests that compile for a chip by themselves."""

    def __init__(self, ctx, version, folder, name, a):
        self.ctx, self.name = ctx, name
        self.dir = os.path.join(os.path.abspath(a.output or os.path.join(ctx.root, OUTPUT)), version, name)
        self.log = os.path.join(self.dir, 'matrix.log')
        self.row = {'version': version, 'board': name, 'state': 'PASS', 'tests': None, 'failed': 0, 'warnings': 0, 'detail': '',
                    'log': self.log}
        # the tests look for their compiler in PATH; the tree of a board is given its own
        # 테스트는 PATH에서 컴파일러를 찾고 보드 트리에는 전용 컴파일러를 지정한다.
        self.env = {**os.environ, 'PATH': folder + os.pathsep + os.environ['PATH']}
        board, more = 'sim', []
        if name != 'host':
            board, more = name, ['-DKW_CROSS_COMPILE=' + os.path.join(folder, GCC.removesuffix('gcc'))]
        jobs = ['-j', str(a.jobs or os.environ.get('CMAKE_BUILD_PARALLEL_LEVEL') or os.cpu_count())]
        self.build = [['cmake', '-S', ctx.root, '-B', self.dir, '-G', ctx.generator(a.make), f'-DKW_BOARD={board}', *more],
                      ['cmake', '--build', self.dir, *jobs]]

    def step(self, cmd):
        """Runs a command; its output goes to the end of the log. Returns whether it was good, and the output."""
        self.ctx.show(cmd)
        if self.ctx.dry:
            return True, ''
        with open(self.log, 'a+', encoding='utf-8', errors='replace') as log:
            log.write('$ ' + ' '.join(cmd) + '\n')
            log.flush()
            begin = log.tell()
            child = start(cmd, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT, env=self.env, start_new_session=True)
            try:
                status = child.wait()
            except BaseException:
                end_group(child)
                raise
            log.seek(begin)
            text = log.read()
        warnings, first = flaws(text)
        self.row['warnings'] += warnings
        if status or warnings:
            self.row['state'] = 'FAIL'
            self.row['detail'] = self.row['detail'] or first or f'{cmd[0]} ended with status {status}'
        return not (status or warnings), text

    def run(self, test):
        begin = time.monotonic()
        if not self.ctx.dry:
            os.makedirs(self.dir, exist_ok=True)
            with open(self.log, 'w', encoding='utf-8'):
                pass
        if all(self.step(cmd)[0] for cmd in self.build) and test:
            self.test()
        self.row['seconds'] = round(time.monotonic() - begin, 1)
        return self.row

    def test(self):
        if self.name == 'host':
            steps = [['ctest', '--test-dir', self.dir, '-L', '^(emu|qemu|tool)$', '--no-tests=error', '--output-on-failure']]
        else:
            there = re.findall(r'[\w.-]+', capture(['cmake', '--build', self.dir, '--target', 'help'], 300)[1])
            steps = [['cmake', '--build', self.dir, '--target', t] for t in TARGETS if t in there]
        total = 0
        for cmd in steps:                                               # every one: the first that fails hides nothing
            # 모두 실행한다. 첫 실패가 나머지를 가리지 않는다.
            for failed, of in re.findall(r'tests passed, (\d+) tests? failed out of (\d+)', self.step(cmd)[1]):
                self.row['failed'] += int(failed)
                total += int(of)
        self.row['tests'] = total


def matrix(ctx, a):
    if ctx.app:
        raise Stop('matrix builds kw-rtos: leave out --app')
    found = compilers(a.dir)
    names = build.named(ctx, a.board) or [b.name for b in boards.load(ctx).values() if b.arch == 'arm' and not b.value('KW_BOARD_NOT_IN_ALL')]
    if a.host:
        names.append('host')
    rows = []
    for version, folder in found.items():
        for name in names:
            rows.append(Tree(ctx, version, folder, name, a).run(a.test or name == 'host'))
            if not ctx.dry:
                ctx.say(line(rows[-1]))
    if ctx.dry:
        return 0
    if a.json:
        print(json.dumps({'format': 1, 'rows': rows}, indent=1))
    else:
        print('\n'.join(map(line, rows)))
    return int(any(row['state'] == 'FAIL' for row in rows))


def line(row):
    tests = 'not run' if row['tests'] is None else f'{row["tests"] - row["failed"]} of {row["tests"]}'
    return f'{row["version"]:<8} {row["board"]:<12} {row["state"]:<5} tests: {tests:<10} {row["seconds"]:7.1f} s  {row["detail"]}'.rstrip()
