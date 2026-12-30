#!/usr/bin/env python3
"""The build system as a whole: what it must refuse, what it must accept, what it rebuilds, derived chips and boards.

Works on copies of the tree in a temporary directory; the tree itself is only read.  Every class has a copy of its
own, and its cases share build trees: a case that needs another configuration starts from the CMakeCache.txt that
the first configure run left, which saves the compiler checks but leaves nothing of the case before.  Everything
runs once with every generator that this computer has.

Needs cmake and arm-none-eabi-gcc; without them the exit status is 77 (skipped)."""
import contextlib
import hashlib
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import unittest

from tooltest import ROOT

MAKE, NINJA = 'Unix Makefiles', 'Ninja'
GENERATORS = [g for g, tool in ((MAKE, 'make'), (NINJA, 'ninja')) if shutil.which(tool)]
JOBS = '2'
LIMIT = 600                             # seconds for one command; the longest needs about 15
                                        # 명령 하나의 제한 시간(초)이다. 가장 긴 명령은 약 15초 걸린다.
# Flags of the shell or of a surrounding make must not reach the builds of this test.
# 셸이나 상위 make의 플래그가 이 테스트의 빌드에 전달되면 안 된다.
DROP = ('MAKEFLAGS', 'MFLAGS', 'MAKELEVEL', 'GNUMAKEFLAGS', 'CFLAGS', 'ASMFLAGS', 'LDFLAGS', 'VERBOSE',
        'CMAKE_TOOLCHAIN_FILE', 'CMAKE_GENERATOR', 'CMAKE_BUILD_PARALLEL_LEVEL', 'CMAKE_EXPORT_COMPILE_COMMANDS')
LAYOUT, MAIN_C = 'tests/target/layout/CMakeLists.txt', 'tests/target/layout/main.c'


class Result:
    def __init__(self, status, text):
        self.status, self.text = status, text
        self.flat = ' '.join(text.split())          # CMake breaks its messages over lines
                                                    # CMake는 메시지를 여러 줄로 나눈다.

    def count(self, words):
        return self.text.count(words)


def run(cmd, env=None, cwd=None):
    """Runs a command in a process group of its own, which ends as a whole when the time is up."""
    full = {k: v for k, v in os.environ.items() if k not in DROP}
    full.update(env or {})
    with subprocess.Popen([str(c) for c in cmd], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                          errors='replace', env=full, cwd=cwd, start_new_session=True) as child:
        try:
            out, _ = child.communicate(timeout=LIMIT)
        except BaseException:
            with contextlib.suppress(ProcessLookupError):
                os.killpg(child.pid, signal.SIGKILL)
            raise
    return Result(child.returncode, out)


def tree_hash(root):
    """Names and contents of all files of a source tree but its build trees."""
    h = hashlib.sha256()
    for folder, dirs, files in os.walk(root):
        dirs[:] = sorted(d for d in dirs if not (folder == root and d == 'build'))
        for name in sorted(files):
            path = os.path.join(folder, name)
            h.update(os.path.relpath(path, root).encode() + b'\0')
            with open(path, 'rb') as f:
                h.update(f.read())
    return h.hexdigest()


class BuildSystem:
    """What the classes below share. They are combined with unittest.TestCase once per generator, at the end."""
    generator = MAKE
    boards = ()                                     # those with a shared tree
                                                    # 트리를 공유하는 경우
    builds = True                                   # False: the cases only configure, time stamps do not matter
                                                    # False이면 구성만 하므로 타임스탬프가 중요하지 않다.

    @classmethod
    def setUpClass(cls):
        cls.scratch = tempfile.TemporaryDirectory(prefix='kwbuild-')
        cls.addClassCleanup(cls.scratch.cleanup)
        cls.top = os.path.realpath(cls.scratch.name)
        cls.src = os.path.join(cls.top, 'src')
        # Without the image `paths`, whose limits do not hold for a changed option: the counts below are those of the others.
        # 옵션을 바꾸면 한도가 맞지 않는 paths 이미지를 뺀다. 아래 개수는 나머지 이미지 기준이다.
        shutil.copytree(ROOT, cls.src, ignore=lambda folder, names: [
            n for n in names if n in ('__pycache__', '.git') or (n == 'build' and folder == ROOT)
            or (n == 'paths' and folder == os.path.join(ROOT, 'tests', 'target'))])
        cls.fresh = 0
        cls.clean = {}                              # board -> CMakeCache.txt of the first configure run
                                                    # 보드별 최초 구성 때의 CMakeCache.txt
        for board in cls.boards:
            r = run(['cmake', '-S', cls.src, '-B', cls.at(board), '-G', cls.generator, f'-DKW_BOARD={board}'])
            if r.status:
                raise AssertionError(f'{board}: {r.text[-3000:]}')
            cls.clean[board] = cls.read(board, 'CMakeCache.txt')

    # ---- steps
    # ---- 단계

    @classmethod
    def at(cls, *names):
        return os.path.join(cls.top, *names)

    @classmethod
    def read(cls, *names):
        with open(cls.at(*names), encoding='utf-8') as f:
            return f.read()

    def cmake(self, tree, *args, env=None):
        return run(['cmake', '-S', self.src, '-B', tree, '-G', self.generator, *args], env)

    def new_tree(self):
        type(self).fresh += 1
        return self.at(f'new{self.fresh}')

    def configure(self, board, *args):
        """Configures the shared tree of the board as if it were new."""
        with open(self.at(board, 'CMakeCache.txt'), 'w', encoding='utf-8') as f:
            f.write(self.clean[board])
        return self.cmake(self.at(board), *args)

    def build(self, tree, *targets):
        cmd = ['cmake', '--build', tree, '-j', JOBS]
        for target in targets:
            cmd += ['--target', target]
        return run(cmd)

    def check_configured(self, tree):
        """The first step of every build, alone: CMake configures again if one of its inputs is newer. Nothing is compiled."""
        return self.build(tree, 'build.ninja' if self.generator == NINJA else 'cmake_check_build_system')

    @contextlib.contextmanager
    def edit(self, name, append='', swap=(), *, prepend=''):
        """A file of the copy with another text, inside the with block only."""
        path = os.path.join(self.src, name)
        with open(path, encoding='utf-8') as f:
            old = f.read()
        new = old
        for a, b in swap:
            self.assertTrue(a in new, f'{name} no longer contains "{a}": adapt this test')
            new = new.replace(a, b)
        self.put(path, prepend + new + append)
        try:
            yield
        finally:
            self.put(path, old)

    def edit_budget(self, name, text):
        """edit() of a budgets.conf where the new lines take the place of those for the same images: two in one file are refused."""
        with open(os.path.join(self.src, name), encoding='utf-8') as f:
            lines = f.read().splitlines(True)
        named = {line.split()[0] for line in text.splitlines()}
        return self.edit(name, text, [(line, '') for line in lines if line.split()[:1] and line.split()[0] in named])

    def put(self, path, text):
        """Writes a file so that its time stamp differs from everything built before: make 3.81 counts full seconds."""
        self.tick()
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'w', encoding='utf-8') as f:
            f.write(text)

    def tick(self):
        if self.builds and self.generator == MAKE:
            time.sleep(1.02 - time.time() % 1)

    # ---- checks
    # ---- 검사

    def expect(self, r, status, *patterns):
        """status 0, or 1 for any failure; every pattern in the output with its white space reduced to blanks."""
        self.assertEqual(min(r.status, 1) if r.status >= 0 else r.status, status, r.text[-3000:])
        for pattern in patterns:
            if not re.search(pattern, r.flat):
                self.fail(f'no "{pattern}" in:\n{r.text[-3000:]}')

    def refuse(self, pattern, board, *args):
        self.expect(self.configure(board, *args), 1, pattern)

    def compiled(self, tree, wanted=''):
        """How many C files a complete build compiles: of the whole tree, or of the sets whose name matches."""
        objects = re.findall(r' -o ([^ "]*[.]c[.]obj) ', self.read(tree, 'compile_commands.json'))
        return sum(bool(re.search(rf'(^|/){wanted}[^/]*[.](normal|tp)[.]dir/', name)) for name in objects)


class ConfigureRefused(BuildSystem):
    """Mistakes that must stop the configure step, with a message that names them."""
    boards, builds = ('emu_m0', 'ref_m3', 'sim'), False

    def test_option_of_one_image_is_used(self):
        """CMake must not call it unused: the reader would believe that it had no effect."""
        r = self.configure('ref_m3', '-DKW_CFG_LOCK_STATS=1', '-Dsmp_demo_KW_CFG_NUM_CORES=2')
        self.expect(r, 0)
        self.assertNotIn('not used by the project', r.flat)
        self.assertRegex(self.read('ref_m3', 'images/smp_demo/kw_autoconf.h'), r'KW_CFG_NUM_CORES 2 +/[*] image-cache')

    def test_options_on_the_command_line(self):
        for pattern, board, *args in (
                (r'no option KW_CFG_TICKLES \(did you mean KW_CFG_TICKLESS', 'ref_m3', '-DKW_CFG_TICKLES=1'),
                (r'no option KW_CFG_NUM_CORE ', 'ref_m3', '-Dmodhost_KW_CFG_NUM_CORE=1'),
                (r"no image or set 'nosuch'", 'ref_m3', '-Dnosuch_KW_CFG_NUM_CORES=1'),
                (r'KW_CFG_NUM_CORES=64 \(cache\): must be 1\.\.32', 'ref_m3', '-DKW_CFG_NUM_CORES=64'),
                (r'larger than the number of cpu nodes', 'emu_m0', '-DKW_CFG_NUM_CORES=3'),
                (r'KW_CFG_NUM_CORES is pinned to 1 in chk_o2_up, but set on the command line to 2',
                 'emu_m0', '-Dchk_o2_up_KW_CFG_NUM_CORES=2'),
                (r'needs BASEPRI, which this CPU does not have', 'emu_m0', '-DKW_CFG_KERNEL_IRQ_PRIO=64'),
                (r'KW_CFG_MPU_STACK_GUARD=1 needs an MPU: a Cortex-M0 has none', 'emu_m0', '-DKW_CFG_MPU_STACK_GUARD=1'),
                (r'needs exclusive-access instructions', 'emu_m0', '-DKW_CFG_ATOMIC_BACKEND=KW_ATOMIC_NATIVE'),
                (r'KW_ALLOW_PLACEHOLDER is OFF', 'ref_m3', '-DKW_ALLOW_PLACEHOLDER=OFF'),
                (r'CMAKE_C_FLAGS sets a KW_CFG_ option', 'ref_m3', '-DCMAKE_C_FLAGS=-DKW_CFG_TICK_HZ=100'),
                (r'CMAKE_C_FLAGS sets a KW_CFG_ option', 'sim', '-DCMAKE_C_FLAGS=-DKW_CFG_TICK_HZ=100'),
                (r'CMAKE_ASM_FLAGS is not used', 'ref_m3', '-DCMAKE_ASM_FLAGS=-DX=1')):
            with self.subTest(args):
                self.refuse(pattern, board, *args)
        self.expect(self.configure('emu_m0'), 0, 'board emu_m0')        # none of the refusals broke the tree
            # 거부된 경우에도 트리는 손상되지 않았다.

    def test_priority_that_the_chip_cannot_hold(self):
        self.refuse('implements only the upper', 'ref_m3', '-DKW_CFG_KERNEL_IRQ_PRIO=0x10')
        self.refuse('more urgent than the level the kernel masks', 'ref_m3', '-DKW_CFG_KERNEL_IRQ_PRIO=0x60')     # the board has lines of priority 2: 0x40
            # 보드에 우선순위 2인 라인이 있다. 값은 0x40이다.
        for good in ('0x20', '0x40'):
            self.expect(self.configure('ref_m3', '-DKW_CFG_KERNEL_IRQ_PRIO=' + good), 0)

    def test_code_ram_that_cannot_hold_a_vector_table(self):
        with self.edit('soc/emu_m0/soc.dtsi', swap=[('memory@10000000', 'memory@10000040'), ('<0x10000000 0x20000>', '<0x10000040 0x10000>')]):
            self.refuse('must be multiples of 1024', 'emu_m0')

    def test_board_cpu_and_tools(self):
        for pattern, *args in (
                (r"no board 'nosuch'.*ref_m3", '-DKW_BOARD=nosuch'),
                (r"not for 'cortex-m0'", '-DKW_BOARD=ref_m3', '-DKW_CPU=cortex-m0'),
                (r'KW_NOT_BUILT: no xx-gcc', '-DKW_BOARD=ref_m3', '-DKW_CROSS_COMPILE=xx-'),
                (r'KW_NOT_BUILT: no RISC-V GCC', '-DKW_BOARD=ref_rv32', '-DKW_CROSS_COMPILE=xx-'),
                (r'KW_PYTHON is neither', '-DKW_PYTHON=bin/python'),
                (r"KW_CROSS_BOARD: no board '\.\./x'", '-DKW_CROSS_BOARD=../x'),
                (r'KW_EXTRA_ROOTS: not the absolute path', '-DKW_BOARD=ref_m3', '-DKW_EXTRA_ROOTS=rel/path')):
            with self.subTest(args):
                self.expect(self.cmake(self.new_tree(), *args), 1, pattern)

    def test_version_of_the_compiler(self):
        """A compiler that says it is older than 10.3 is refused, with and without the toolchain file of the tree."""
        real = shutil.which('arm-none-eabi-gcc')
        self.put(self.at('own.cmake'), 'set(CMAKE_SYSTEM_NAME Generic)\nset(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)\n'
                                       f'set(CMAKE_C_COMPILER {self.at("gcc-10.2/arm-none-eabi-gcc")})\nset(CMAKE_ASM_COMPILER ${{CMAKE_C_COMPILER}})\n'
                                       f'set(KW_GCC_NM {real}-nm)\n')
        for major, minor, good in ((9, 5, False), (10, 2, False), (10, 3, True)):
            folder = self.at(f'gcc-{major}.{minor}')
            for tool in ('ar', 'ranlib', 'objcopy', 'gcc-nm', 'gcc'):
                path = os.path.join(folder, 'arm-none-eabi-' + tool)
                more = f' -U__GNUC__ -D__GNUC__={major} -U__GNUC_MINOR__ -D__GNUC_MINOR__={minor}' if tool == 'gcc' else ''
                self.put(path, f'#!/bin/sh\nexec {real[:-3]}{tool}{more} "$@"\n')
                os.chmod(path, 0o755)
            with self.subTest(folder):
                r = self.cmake(self.new_tree(), '-DKW_BOARD=ref_m3', f'-DKW_CROSS_COMPILE={folder}/arm-none-eabi-')
                if good:
                    self.expect(r, 0)
                else:
                    self.expect(r, 1, rf'is GCC {major}\.{minor}\.\d+, which is too old: kw-rtos needs arm-none-eabi-gcc 10\.3 or later')
        self.expect(self.cmake(self.new_tree(), '-DKW_BOARD=ref_m3', f'-DCMAKE_TOOLCHAIN_FILE={self.at("own.cmake")}'), 1, 'is GCC 10.2.*too old')

    def test_version_of_python(self):
        for version, pattern in (('3.9.6', r'is Python 3\.9\.6, but Python 3\.11 or later is needed'), ('3.10.14', r'is Python 3\.10\.14, but'),
                                 (None, r'does not run: 3')):
            with self.subTest(version):
                old = self.at(f'python-{version}')
                self.put(old, f'#!/bin/sh\necho {version}\n' if version else '#!/bin/sh\nexit 3\n')
                os.chmod(old, 0o755)
                self.expect(self.cmake(self.new_tree(), f'-DKW_PYTHON={old}'), 1, pattern)
        self.expect(self.cmake(self.new_tree(), '-DKW_PYTHON=no-such-python'), 1, r'KW_PYTHON=no-such-python does not run')

    def test_used_tree_keeps_board_and_cpu(self):
        tree = self.new_tree()
        self.expect(self.cmake(tree, '-DKW_BOARD=ref_m4f', '-DKW_CPU=cortex-m4'), 0, 'CPU cortex-m4 ')
        self.expect(self.cmake(tree, '-DKW_CPU=cortex-m4f'), 1,
                    'was configured with KW_CPU=cortex-m4, which cannot change')
        self.expect(self.cmake(tree, '-DKW_BOARD=ref_m3'), 1,
                    'was configured with KW_BOARD=ref_m4f, which cannot change')
        self.expect(self.cmake(tree), 0, 'board ref_m4f, .*CPU cortex-m4 ')

    def test_used_tree_when_the_default_cpu_changes(self):
        """The board chooses another CPU: refused in every later run. The old kind must not become a choice of the user."""
        far = tempfile.mkdtemp(prefix='far-', dir=self.top)
        self.put(os.path.join(far, 'boards/mine/board.cmake'), 'set(KW_BOARD_BASE ref_m4f)\n')
        turned = (('KW_CPU_DEFAULT  cortex-m4f', 'KW_CPU_DEFAULT  cortex-m4'), ('KW_CPU_CHOICES  cortex-m4)', 'KW_CPU_CHOICES  cortex-m4f)'))
        for board in ('ref_m4f', 'mine'):
            with self.subTest(board):
                tree = self.new_tree()
                self.expect(self.cmake(tree, f'-DKW_BOARD={board}', f'-DKW_EXTRA_ROOTS={far}'), 0, 'CPU cortex-m4f ')
                self.expect(self.cmake(tree, '-DKW_CPU=cortex-m4'), 1, 'KW_CPU=cortex-m4f, which cannot change')
                self.expect(self.cmake(tree), 0, 'CPU cortex-m4f ')             # that choice is forgotten
                    # 해당 선택을 잊는다.
                with self.edit('boards/ref_m4f/board.cmake', swap=turned):
                    for _ in range(3):
                        self.expect(self.cmake(tree), 1, 'KW_CPU=cortex-m4f, which cannot change any more. Use another '
                                                         'build directory for cortex-m4, or delete this one')
                        self.assertIn('\nKW_CPU:STRING=\n', self.read(tree, 'CMakeCache.txt'))
                self.expect(self.cmake(tree), 0, 'CPU cortex-m4f ')

    def test_compiler_that_does_not_fit_the_cpu(self):
        for old, new, pattern in (('MACROS __ARM_ARCH_7M__', 'MACROS __ARM_ARCH_8M_MAIN__', 'does not define __ARM_ARCH_8M_MAIN__'),
                                  ('MACROS __ARM_ARCH_7M__ __SOFTFP__', 'MACROS __ARM_ARCH_7M__ !__SOFTFP__', 'defines __SOFTFP__, which'),
                                  ('MULTILIB thumb/v7-m/nofp', 'MULTILIB thumb/v7-m/fp', "expects 'thumb/v7-m/fp'")):
            with self.subTest(pattern), self.edit('cmake/kw_cpu.cmake', swap=[(old, new)]):
                self.refuse(pattern, 'ref_m3')

    def test_tick_that_the_timer_cannot_count(self):
        for board, *args in (('ref_m3', '-DKW_CFG_CPU_HZ=100000000', '-DKW_CFG_TICK_HZ=5'), ('emu_m0', '-DKW_CFG_TICK_HZ=5'),
                             ('ref_m3', '-DKW_CFG_CPU_HZ=400000000', '-DKW_CFG_TICK_HZ=23'),
                             ('ref_m3', '-DKW_CFG_CPU_HZ=134217736', '-DKW_CFG_TICK_HZ=8'),
                             ('ref_m3', '-DKW_CFG_CPU_HZ=100000', '-DKW_CFG_TICK_HZ=100000')):
            with self.subTest(args):
                self.refuse(r'KW_CFG_CPU_HZ / KW_CFG_TICK_HZ must be 2\.\.16777216', board, *args)
        self.expect(self.configure('ref_m3', '-DKW_CFG_CPU_HZ=134217728', '-DKW_CFG_TICK_HZ=8'), 0)
        self.refuse('KW_CFG_FS_BLOCK_CYCLES must not be 0', 'ref_m3', '-DKW_CFG_FS_BLOCK_CYCLES=0')

    def test_declarations_of_images_and_components(self):
        image = 'kw_add_image(b %s SOURCES main.c)'
        for pattern, text in (
                (r'unknown argument: NOSUCH', image % 'NOSUCH x COMPONENTS libc'),
                (r'DTS none is for object sets', image % 'DTS none COMPONENTS libc'),
                (r"no component 'nosuch'", image % 'COMPONENTS nosuch'),
                (r'pinned to 1 in b, but set by CONFIG to 2',
                 image % 'PIN KW_CFG_NUM_CORES=1 CONFIG KW_CFG_NUM_CORES=2 COMPONENTS libc'),
                (r'string\.c is compiled twice', image % 'COMPONENTS libc libc'),
                (r'set b: component arch with KW_CFG_BOOT=1 needs the components boot and crc', image % 'COMPONENTS arch soc boot'),
                (r'set b: component arch with KW_CFG_BOOT=1 needs the components boot and crc',
                 image % 'COMPONENTS arch soc crc CONFIG KW_CFG_BOOT=1'),
                (r'nosuch\.c', 'kw_add_image(b COMPONENTS libc SOURCES main.c nosuch.c)'),
                (r"target 'oops' is a static library", 'add_library(oops STATIC main.c)'),
                (r'kw_component\(libc\): declared twice', 'kw_component(libc SOURCES main.c)'),
                (r'need DTS full',
                 'kw_add_objects(b DTS none DT_OVERLAYS x.dts COMPONENTS libc)'),
                (r'need DTS full', 'kw_add_objects(b DTS none DT_MODULES x COMPONENTS libc)'),
                (r'need DTS full', 'kw_add_objects(b DTS none DT_DEVICES early COMPONENTS libc)'),
                (r"DT_DEVICES is all or early, not 'some'", 'kw_add_objects(b DTS full DT_DEVICES some COMPONENTS libc)'),
                (r"DTS is full or none, not 'some'", 'kw_add_objects(b DTS some COMPONENTS libc)'),
                (r'an enum option needs the form', 'kw_component(cc SOURCES_IF KW_CFG_ATOMIC_BACKEND main.c)\n'
                                                   'kw_add_objects(b COMPONENTS cc)')):
            with self.subTest(text), self.edit(LAYOUT, text + '\n'):
                self.refuse(pattern, 'emu_m0')

    def test_start_without_the_component_boot(self):
        with self.edit(LAYOUT, 'kw_add_image(b COMPONENTS arch soc SOURCES main.c CONFIG KW_CFG_BOOT=0)\n'):
            self.expect(self.configure('emu_m0'), 0)

    def test_declarations_of_host_tests(self):
        # Invalid declarations can fail before CMake generates the hundreds of unrelated host object sets.
        # 잘못된 선언을 앞에 두면 관련 없는 호스트 오브젝트 세트 수백 개를 생성하기 전에 오류를 확인할 수 있다.
        for pattern, text in (
                (r"no variant 'c05'", 'x SOURCES kernel/test_ipc.c VARIANTS c05'),
                (r'an area name is lower case', 'x.y SOURCES kernel/test_ipc.c'),
                (r'CONFIG needs COMPONENTS', 'x SOURCES kernel/test_ipc.c CONFIG KW_CFG_FS=0'),
                (r"EXPECT is FAIL or TIMEOUT, not 'PASS'", 'x SOURCES kernel/test_ipc.c EXPECT PASS'),
                (r"EXPECT is FAIL or TIMEOUT, not ''", 'x SOURCES kernel/test_ipc.c EXPECT'),
                (r'DEFINES needs COMPONENTS: the shared sets are fixed', 'x SOURCES kernel/test_ipc.c DEFINES KW_SIM_NO_TOKEN'),
                (r'NO_HARNESS needs COMPONENTS: the shared sets are fixed', 'x SOURCES kernel/test_ipc.c NO_HARNESS')):
            with self.subTest(text), self.edit('tests/CMakeLists.txt', prepend=f'kw_add_host_test({text})\n'):
                self.refuse(pattern, 'sim')

    def test_expected_failures(self):
        lines = ''.join(f'kw_add_host_test(x_{e.lower()} SOURCES test_ipc.c VARIANTS c01 EXPECT {e})\n' for e in ('FAIL', 'TIMEOUT'))
        with self.edit('tests/kernel/CMakeLists.txt', lines):
            self.expect(self.configure('sim'), 0)
            tests = json.loads(subprocess.run(['ctest', '--test-dir', self.at('sim'), '--show-only=json-v1'],
                                              capture_output=True, text=True, check=True).stdout)['tests']
        commands = {t['name']: t.get('command', []) for t in tests}
        for name, mode in (('x_fail.c01', 'fail'), ('x_timeout.c01', 'timeout')):
            self.assertEqual(commands[name][commands[name].index('--expect') + 1], mode)
        # the negative controls of the tree itself are the areas <area>_control
        # 트리 자체의 음성 대조군은 <area>_control 영역이다.
        self.assertEqual([n for n, c in commands.items() if '--expect' in c and not n.split('.')[0].endswith('_control')],
                         ['x_fail.c01', 'x_timeout.c01'])
        self.assertTrue(all('--expect' in c for n, c in commands.items() if n.split('.')[0].endswith('_control')))

    def test_budgets(self):
        name = 'boards/emu_m0/budgets.conf'
        with self.edit(name, swap=[('image:*', '# image:*')]):
            self.refuse(r'no line for \w+ or image:\*', 'emu_m0')
        with self.edit(name, 'layouts load=100\n'):
            self.refuse(r"budgets\.conf:\d+: no image or module 'layouts'", 'emu_m0')
        with self.edit('boards/emu_m0/board.cmake', 'set(KW_BOARD_SKIP_IMAGES modhost)\n'), self.edit(name, 'modhost load=100\n'):
            self.expect(self.configure('emu_m0'), 0, 'image modhost is not built', 'module hello_drv is not built: board emu_m0 skips modhost')


class ConfigureAccepted(BuildSystem):
    """What must work, and what must be ignored."""
    boards, builds = ('emu_m0', 'ref_m3'), False

    def test_option_of_the_command_line_against_a_pin(self):
        for option, value, pinned in (('KW_CFG_NUM_CORES', 2, 1), ('KW_CFG_IRQ_CORE', 1, 0), ('KW_CFG_TICK_CORE', 1, 0)):
            with self.subTest(option):
                r = self.configure('emu_m0', f'-D{option}={value}')
                self.expect(r, 0, f'chk_o2_up: {option} pinned to {pinned}, command line value {value} not applied',
                            f'chk_min: {option} pinned to {pinned}')
        images = self.at('emu_m0', 'images')            # the second case: one notice for every one-core set
                                                        # 두 번째 사례에서는 단일 코어 구성마다 알림이 하나씩 나온다.
        one_core = [s for s in os.listdir(images)
                    if re.search(r'define KW_CFG_NUM_CORES 1 ', self.read(images, s, 'kw_autoconf.h'))]
        self.assertGreater(len(one_core), 2)
        self.assertEqual(r.count('KW_CFG_TICK_CORE pinned'), len(one_core))

    def test_pins_of_an_image_for_one_core(self):
        want = (('NUM_CORES', '1'), ('ATOMIC_BACKEND', 'KW_ATOMIC_UP'), ('TICK_CORE', '0'), ('IRQ_CORE', '0'))
        text = ''.join(f'kw_get_config(b KW_CFG_{name} x)\nmessage(STATUS "{name}=${{x}}.")\n' for name, _ in want)
        with self.edit(LAYOUT, 'kw_add_image(b COMPONENTS libc SOURCES main.c PIN ${KW_PINS_ONE_CORE})\n' + text):
            r = self.configure('emu_m0')
        self.expect(r, 0, *(rf'{name}={value}\.' for name, value in want))

    def test_boards_that_the_host_tree_runs(self):
        """A change in a base has to be tested on every board that is derived from it."""
        far = tempfile.mkdtemp(prefix='far-', dir=self.top)
        self.put(os.path.join(far, 'soc/tiny/soc.cmake'), 'set(KW_SOC_BASE emu_m0_s)\n')
        self.put(os.path.join(far, 'boards/tiny/board.cmake'), 'set(KW_BOARD_BASE emu_m0_s)\nset(KW_SOC tiny)\n')
        self.put(os.path.join(far, 'boards/other/board.cmake'), 'set(KW_BOARD_BASE ref_m3)\n')
        tree = self.new_tree()
        self.expect(self.cmake(tree, '-DKW_BOARD=sim', f'-DKW_EXTRA_ROOTS={far}'), 0)
        name = 'build.ninja' if self.generator == NINJA else 'CMakeFiles/check-emu.dir/build.make'
        lists = {frozenset(x.split(',')) for x in re.findall(r'--boards (\S+) --keep-going --target check-emu', self.read(tree, name))}
        self.assertEqual(lists, {frozenset(('emu_m0', 'emu_m0_s', 'emu_m0p', 'emu_m3', 'emu_m3_c16', 'emu_m3_s', 'tiny'))})
        self.assertIn(f'--root {far}', self.read(tree, name))

    def test_shell_environment_is_ignored(self):
        env = {'CFLAGS': '-DEVIL', 'ASMFLAGS': '-DEVIL', 'LDFLAGS': '-levil', 'CMAKE_TOOLCHAIN_FILE': '/nonexistent'}
        for board in ('sim', 'emu_m0'):
            tree = self.new_tree()
            self.expect(self.cmake(tree, f'-DKW_BOARD={board}', env=env), 0, f'board {board}')
            for folder, _, files in os.walk(tree):
                for name in files:
                    if name in ('flags.make', 'link.txt', 'build.ninja', 'cflags.txt'):
                        self.assertNotRegex(self.read(folder, name), 'EVIL|levil')

    def test_words_of_cmake_c_flags(self):
        for _ in range(2):                              # a second configure run must not add them again
                                                        # 두 번째 구성 때 다시 추가하면 안 된다.
            self.expect(self.configure('ref_m3', '-DCMAKE_C_FLAGS=-DEXTRA=1 -fstack-usage',
                                       '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON'), 0)
            self.expect(self.cmake(self.at('ref_m3')), 0)
            for name in ('probe_flags.txt', 'cflags.txt'):
                self.assertEqual(self.read('ref_m3/images/smp_demo', name).split('\n').count('-DEXTRA=1'), 1)
            lines = [e['command'] for e in json.loads(self.read('ref_m3/compile_commands.json'))]
            self.assertGreater(len(lines), 20)
            for line in lines:
                self.assertEqual(line.count('-DEXTRA=1'), 1, line)

    def test_sources_if_with_a_value(self):
        text = ('kw_component(cc SOURCES_IF KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK main.c'
                ' KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP ../kernel/stub.S)\nkw_add_objects(b COMPONENTS cc)\n'
                'get_property(x GLOBAL PROPERTY KW_SET_b_SOURCES)\nmessage(STATUS "chosen: ${x}.")\n')
        with self.edit(LAYOUT, text):
            self.expect(self.configure('emu_m0'), 0, r'chosen: [^;]*/main\.c;[^;]*/gen/devicetree_generated\.c'
                        r'(;[^;]*/drivers/core/kw_\w+\.c){4}\.')

    def test_presets(self):
        presets = json.loads(self.read('src/CMakePresets.json'))
        found = {p['name']: p for p in presets['configurePresets']}
        names = []
        for board in sorted(os.listdir(os.path.join(self.src, 'boards'))):
            if 'KW_BOARD_BASE' not in self.read('src/boards', board, 'board.cmake'):    # derived boards have none
                # 파생 보드에는 없다.
                name = 'host' if board == 'sim' else board
                names += [name, name + '-make']
                for twin, generator in ((name, NINJA), (name + '-make', MAKE)):
                    self.assertEqual(found[twin]['generator'], generator)
                    self.assertEqual(found[twin]['binaryDir'], '${sourceDir}/build/' + twin)
                    self.assertEqual(found[twin]['cacheVariables'], {'KW_BOARD': board})
        self.assertEqual(sorted(found), sorted(names))
        self.assertEqual(sorted(p['name'] for p in presets['buildPresets']), sorted(names + ['check', 'check-make']))
        preset = 'host-make' if self.generator == MAKE else 'host'
        r = run(['cmake', '--preset', preset], cwd=self.src)
        self.expect(r, 0, f'board sim.*src/build/{preset}')
        r = run(['ctest', '--preset', 'check-make' if self.generator == MAKE else 'check', '-N'], cwd=self.src)
        self.expect(r, 0, r'Test +#\d+: kernel\.c01 .*Total Tests: \d+')
        self.assertNotRegex(r.text, r'tool\.|emu\.')

    def test_build_directory_with_a_blank(self):
        tree = self.at('a blank')
        self.expect(self.cmake(tree, '-DKW_BOARD=ref_m3'), 0)
        self.expect(self.build(tree), 0)
        for name in ('images/smp_demo/smp_demo.bin', 'images/smp_demo_lto/smp_demo_lto.bin',
                     'images/modhost/modhost.bin', 'samples/modules/hello_drv.kwm', 'samples/modules/twofile_drv.kwm',
                     'samples/modules/counter_app.kwm', 'samples/modules/shellcmd_drv.kwm'):
            self.assertTrue(os.path.getsize(os.path.join(tree, name)), name)

    def test_boards_from_the_host_tree(self):
        tree = self.new_tree()
        self.expect(self.cmake(tree, '-DKW_BOARD=sim', '-DKW_CROSS_BOARD=emu_m0_s'), 0)
        r = run(['cmake', '--build', tree, '--target', 'arm'], {'CMAKE_BUILD_PARALLEL_LEVEL': JOBS})
        self.expect(r, 0, r'emu_m0_s \(placeholder\) \| cortex-m0 \| layout|emu_m0_s \(placeholder\) +cortex-m0 +layout',
                    r'kwbuild: emu_m0_s +PASS')

    def test_riscv_sources_are_parsed(self):
        r = run([sys.executable, '-B', os.path.join(self.src, 'scripts/kwbuild.py'), '--boards', 'ref_rv32',
                 '--generator', self.generator, '-j', JOBS])
        self.expect(r, 0, r'kwbuild: ref_rv32 +(PASS|FRONT END ONLY .* [1-9]\d+ sources parsed|NOT BUILT)')
        if 'NOT BUILT' not in r.text:
            self.assertIn('Experimental RISC-V port. The reference board has not been validated on hardware.',
                          ' '.join(r.text.split()))


class BuildRefused(BuildSystem):
    """Mistakes that the compiler, the linker or a gate must find. No load image may be left after any of them."""
    boards = ('emu_m0', 'emu_m0_s', 'emu_m0p', 'emu_m3', 'ref_m3')

    def attempt(self, status, *patterns, target='layout', tree='emu_m0'):
        r = self.build(self.at(tree), target)
        self.expect(r, status, *patterns)
        self.assertEqual(os.path.exists(self.at(tree, 'images', target, target + '.bin')), status == 0)

    def test_code_of_an_image(self):
        self.configure('emu_m0')
        self.attempt(0)
        call = [('int main(void);\n', 'int main(void); int probe(void);\n'),
                ('uint32_t bad = 0, i;', 'uint32_t bad = 0, i; int probed = probe();'),
                ('bad |= (initialised', '(void)probed;\n    bad |= (initialised')]
        for name, called, pattern, code in (
                ('msr basepri in inline assembly', True, r'MSR to special register 17',
                 'int probe(void) { __asm volatile("msr basepri, r0"); return 0; }'),
                ('literal of CFSR', True, r'0xe000ed28: CFSR does not exist',
                 'int probe(void) { return (int)*(volatile uint32_t *)0xE000ED28u; }'),
                ('undefined weak function', True, r'undefined weak symbol absent',
                 '__attribute__((weak)) int absent(void); int probe(void) { return absent(); }'),
                ('section that the template does not name', True, r'unplaced orphan section .\.mysection',
                 '__attribute__((section(".mysection"))) volatile int x = 1; int probe(void) { return x; }'),
                ('data RAM full', True, r'will not fit in region .DATA|DATA. overflowed',
                 'static char ram[70000]; int probe(void) { return ram[1]++; }'),
                ('load image in the area of the loader', True, r'the load image reaches the area of the loader',
                 'volatile const char big[120000] = {1}; int probe(void) { return big[1]; }'),
                ('initial value of a KW_NOINIT object', True, r'attempt to store non-zero value in section .\.kw_noinit',
                 'KW_NOINIT volatile int lost = 5; int probe(void) { return lost; }'),
                ('KW_RETAINED object that reaches the area of the loader', True, r'KW_RETAINED data reaches the last bytes of data RAM',
                 'static volatile char kept[61000] KW_RETAINED; int probe(void) { return kept[1]; }'),
                ('initial value of a KW_ARCH_SHARED_DATA object', True, r'attempt to store non-zero value in section .\.kw_shared',
                 'KW_ARCH_SHARED_DATA volatile int lost = 5; int probe(void) { return lost; }'),
                ('constructor', False, r'constructors and destructors are not supported',
                 'volatile int gx; __attribute__((constructor)) static void c(void) { gx = 1; }'),
                ('misspelt section that nobody refers to', False, r'section .kw_vectorz of .* was thrown away',
                 '__attribute__((section(".kw_vectorz"), used)) const int y = 1;'),
                ('KW_USED object that nobody refers to', False,
                 r'only_a_debugger is marked KW_USED, but the linker threw it away', 'KW_USED int only_a_debugger = 3;'),
                ('misspelt #if', False, r'KW_CFG_TICKLES.* is not defined', '#if KW_CFG_TICKLES\n#endif'),
                ('__DATE__', False, r'date-time|might prevent reproducible', 'const char *d = __DATE__;')):
            with self.subTest(name), self.edit(MAIN_C, code + '\n', call if called else ()):
                self.attempt(1, pattern)
        with self.subTest('misspelt #if in assembly'), \
                self.edit('arch/arm/kw_arm_reset.S', '#if KW_CFG_TICKLES\n#endif\n'):
            self.attempt(1, r'KW_CFG_TICKLES.* is not defined')
        with self.subTest('KW_NOINIT object in the area of the loader, which the running firmware may use'), \
                self.edit(MAIN_C, 'static volatile char big[61000] KW_NOINIT; int probe(void) { return big[1]; }\n', call):
            self.attempt(0)
        self.attempt(0)

    def test_load_over_budget(self):
        self.configure('emu_m0')
        over = r'load is \d+ bytes, budget 400 .*budgets\.conf:\d+\): \d+ bytes over'
        with self.edit('boards/emu_m0/budgets.conf', 'layout load=400\n'):
            self.attempt(1, over)
            self.attempt(1, over)                       # and again at the next build
                                                        # 다음 빌드 때 다시 처리한다.
        self.attempt(0)

    def test_mistakes_that_link_time_optimisation_could_hide(self):
        self.configure('emu_m0')
        self.attempt(0, target='layout_lto')
        with self.edit(MAIN_C, swap=[('untouched KW_NOINIT;', 'untouched KW_NOINIT = 5;')]):
            self.attempt(1, r'attempt to store non-zero value in section .\.kw_noinit', target='layout_lto')
        with self.edit(MAIN_C, swap=[('int main(void);\n', 'int main(void); __attribute__((weak)) int absent(void);\n'),
                                     ('uint32_t bad = 0, i;', 'uint32_t bad = 0, i; (void)absent();')]):
            self.attempt(1, r'undefined weak symbol absent', target='layout_lto')
        self.attempt(0, target='layout_lto')

    def test_build_attributes_of_another_cpu(self):
        with self.edit('cmake/kw_cpu.cmake', swap=[('ATTRS 6=12 ', 'ATTRS 6=11 ')]):
            self.expect(self.configure('emu_m0'), 0)
            self.attempt(1, r'build attribute 6 is 12, must be 11')

    def test_vector_table_of_the_architecture(self):
        """Each of these images is dead on reset or at the first interrupt; nothing else in the build tells."""
        name = 'arch/arm/kw_arm_vectors.S'
        self.configure('ref_m3')
        for swap, pattern in (((('.word PendSV_Handler\n', '.word SWAPPED\n'), ('.word SysTick_Handler\n', '.word PendSV_Handler\n'),
                                ('.word SWAPPED\n', '.word SysTick_Handler\n')),
                               r'vector 14 is 0x\w+: not PendSV_Handler.* vector 15 is 0x\w+: not SysTick_Handler'),
                              ((('    .word 0, 0, 0, 0\n', '    .word 0, 0, 0\n'),), r'vector 13 is 0x\w+: not|vector 14 is 0x\w+: not PendSV_Handler'),
                              ((('    .word kw_reset\n', '    .word kw_arm_irq_entry\n'),), r'vector 1 is 0x\w+: not kw_reset'),
                              ((('.word kw_arch_hstack + KW_CFG_HANDLER_STACK_SIZE ', '.word kw_arch_hstack '),), r'vector 0 is .*not the end of a handler stack'),
                              ((('.if line == KW_DT_IPI_IRQ\n', '.if line == KW_DT_IPI_IRQ - 1\n'),),
                               r'vector 46 \(interrupt line 30\) is 0x\w+: not kw_arm_irq_entry.* vector 47 .*not kw_arm_ipi_isr')):
            with self.subTest(pattern), self.edit(name, swap=swap):
                self.attempt(1, pattern, target='smp_demo', tree='ref_m3')
        self.attempt(0, target='smp_demo', tree='ref_m3')

    def test_start_code_of_the_architecture(self):
        """The start code runs on the simulator: a defect in it fails a test there."""
        reset, start = 'arch/arm/kw_arm_reset.S', 'arch/arm/kw_arm_start.S'
        vtor = '    str   r2, [r1, #0]\n    dsb\n'

        def one(board, image, test, status):
            self.expect(self.build(self.at(board), image), 0)
            r = run(['ctest', '--test-dir', self.at(board), '-R', rf'^emu\.{test}$', '--no-tests=error', '--output-on-failure'])
            self.expect(r, status, rf'emu\.{test} [ .]*\*\*\*Failed' if status else '0 tests failed out of 1')

        for board, image, test, defects in (
                ('emu_m0', 'layout', 'layout', (
                    (reset, '    ldr   r1, =KW_BOOT_SHARE_BASE       @ relay', '    ldr   r1, =__kw_data_free_start      @ relay'),
                    (reset, 'ldr   r1, =__kw_bss_end', 'ldr   r1, =__kw_bss_start'),
                    (reset, 'ldr   r1, =__kw_shared_end', 'ldr   r1, =__kw_shared_start'),
                    (reset, 'ldr   r1, =__kw_data_end', 'ldr   r1, =__kw_data_start'),
                    (reset, '    bne   kw_arch_park\n', ''),
                    (reset, '    bne   1b\n    ldr   r3, =KW_BOOT_GO', '    ldr   r3, =KW_BOOT_GO'))),        # answers although nobody asked
                        # 요청하지 않았는데도 응답한다.
                ('emu_m0p', 'layout', 'layout', ((reset, vtor, '    dsb\n'),)),
                ('emu_m0p', 'kern_app_2', 'kern_app_2_direct', (
                    (start, vtor, '    dsb\n'),
                    (start, '    adds  r2, r0, #1\n', '    movs  r2, #1\n'),                                 # every core on the stack of core 0
                        # 모든 코어가 코어 0의 스택을 쓴다.
                    (reset, '    ldr   r2, [r1, #8]\n', '    ldr   r2, [r1, #4]\n'))),
                ('emu_m3', 'kern_app_2', 'kern_app_2_direct', (
                    (start, vtor, '    dsb\n'),
                    ('arch/arm/kw_arm_v7m.S', '    stmdb r0!, {r4-r11}         @', '    stmdb r0!, {r4-r10, r12}    @'),
                    ('arch/arm/kw_arm_port.c', 'SCB_SHCSR |= 7u << 16;', ''),
                    ('arch/arm/kw_arm_port.c', 'SCB_CCR |= 1u << 9;', ''),
                    ('arch/arm/kw_arm_irq.c', ' || prio > KW_DT_IPI_IRQ_PRIO)', ')')))):
            self.configure(board)
            for name, old, new in defects:
                with self.subTest(old), self.edit(name, swap=[(old, new)]):
                    one(board, image, test, 1)
            one(board, image, test, 0)

    def test_linker_script_of_the_images(self):
        self.configure('emu_m0_s')
        for swap in (('__kw_code_free_start = ALIGN(__kw_image_end, 8);', '__kw_code_free_start = __kw_image_start;'),
                     ('#ifndef KW_DT_SHARED_RAM_BASE\n    __kw_data_free_start = .;\n#endif\n', '')):
            with self.subTest(swap[0]), self.edit('arch/common/image.ld.in', swap=[swap]):
                self.expect(self.build(self.at('emu_m0_s'), 'check-emu'), 1, r'emu\.layout [ .]*\*\*\*Failed')
        self.expect(self.build(self.at('emu_m0_s'), 'check-emu'), 0, r'\b0 tests failed out of \d+')

    def test_image_that_leaves_the_fpu_off(self):
        """KW_CFG_FPU=0 on a CPU with an FPU: one FPU instruction in the image is a fault at run time."""
        float_code = 'volatile float gx = 3;\nvoid scale(void);\nvoid scale(void) { gx = gx * 2.5f; }\n'
        tree = self.at('fpu')
        self.expect(self.cmake(tree, '-DKW_BOARD=ref_m4f', '-Dsmp_demo_KW_CFG_FPU=0'), 0)
        self.expect(self.build(tree, 'smp_demo'), 0)
        call = [('int main(void)\n{\n', 'void scale(void);\nint main(void)\n{\n    scale();\n')]
        with self.edit('samples/smp_demo/main.c', float_code, call):
            self.attempt(1, 'floating-point instruction in an image that never enables the FPU', target='smp_demo', tree='fpu')
            self.attempt(0, target='smp_demo_lto', tree='fpu')          # its KW_CFG_FPU is 1
                # 해당 KW_CFG_FPU 값은 1이다.


class Rebuilt(BuildSystem):
    """What is built again after a change: everything that depends on it and nothing else."""
    KEYS = {'C': 'Building C object', 'asm': 'Building ASM object', 'script': 'Linker script of', 'link': 'Linking C',
            'size': 'Size of', 'lint': 'Instructions of'}
    KEPT = {'samples': ('native', 'smp_demo'), 'tests/target': ('kernel', 'layout')}

    @classmethod
    def setUpClass(cls):
        """Only the images of KEPT, none of which takes modules: what the tree gets besides them changes no count."""
        super().setUpClass()
        for folder, kept in cls.KEPT.items():
            for entry in os.scandir(os.path.join(cls.src, folder)):
                if entry.is_dir() and entry.name not in kept:
                    shutil.rmtree(entry.path)
        os.remove(os.path.join(cls.src, 'tests/doc/exports.cmake'))         # these images take modules
            # 이 이미지들은 모듈을 받는다.

    def again(self, name, **want):
        with self.subTest(name):
            r = self.build(self.at('t'))
            self.expect(r, 0)
            self.assertEqual({k: r.count(text) for k, text in self.KEYS.items()}, {**dict.fromkeys(self.KEYS, 0), **want})

    def layout_runs(self):
        r = run(['ctest', '--test-dir', self.at('t'), '-L', '^emu$', '--no-tests=error', '--output-on-failure'])
        self.expect(r, 0, r'Test +#\d+: emu.layout \.', r'Test +#\d+: emu.layout_lto \.', 'tests passed, 0 tests failed')

    def configure_again(self, *args):
        self.tick()
        self.expect(run(['cmake', *args, self.at('t')]), 0)

    def swap(self, name, a, b):
        with open(os.path.join(self.src, name), encoding='utf-8') as f:
            text = f.read()
        self.assertTrue(a in text, f'{name} no longer contains "{a}": adapt this test')
        self.put(os.path.join(self.src, name), text.replace(a, b))

    def touch(self, name):
        self.tick()
        os.utime(os.path.join(self.src, name))

    def test_counts(self):
        self.expect(self.cmake(self.at('t'), '-DKW_BOARD=emu_m0_s', '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON'), 0)
        everything = self.compiled('t')
        images, one = self.compiled('t', '(?!chk_)'), self.compiled('t', 'layout(?!_)')     # chk_: compiled only (tests/build)
            # chk_는 컴파일만 한다(tests/build).
        string_c = sum(e['file'].endswith('lib/libc/string.c') for e in json.loads(self.read('t/compile_commands.json')))
        self.assertTrue(0 < one < images < everything)
        names = set(re.findall(r'/((?!chk_)[^/]+)[.]normal[.]dir/', self.read('t/compile_commands.json')))
        self.assertLessEqual({'layout', 'layout_lto', 'smp_demo', 'smp_demo_lto', 'kern_app_1', 'native'}, names)
        n = len(names)                              # images, each with the five assembly sources of arch/arm
                                                    # 각 이미지에 arch/arm의 어셈블리 소스 다섯 개가 있다.
        # The probe of the porting contract (tests/port), one C and one assembly file, is compiled for its image and once
        # more ahead of everything else. The first of the two is among the C files of `compiled`, the second is not.
        # 포팅 규약의 프로브(tests/port)는 C 파일 하나와 어셈블리 파일 하나다. 해당 이미지용으로 컴파일하고 전체 빌드에 앞서 한 번
        # 더 컴파일한다. 첫 번째 파일은 compiled의 C 파일에 포함되며 두 번째는 제외된다.
        self.assertIn('port_conf', names)
        asm = 5 * n + 2
        gates, every = {'size': 2, 'lint': 2}, {'script': n, 'link': n, 'size': n, 'lint': n}
        self.again('first build', C=everything + 1, asm=asm, **every)
        self.again('nothing changed')
        self.configure_again()
        self.again('configured again')
        # Assembly has one dependency list per file and directory, not per set: those of layout_lto, too, and so two links.
        # 어셈블리는 구성별이 아니라 파일과 디렉터리별로 의존성 목록을 둔다. layout_lto의 목록까지 있어 두 번 링크한다.
        self.configure_again('-Dlayout_KW_CFG_LOCK_STATS=1')
        self.again('one option of one image', C=one, asm=10, script=1, link=2, **gates)
        self.configure_again('-Dlayout_KW_CFG_HANDLER_STACK_SIZE=768')
        self.again('an option that the linker script reads', C=one, asm=10, script=1, link=2, **gates)
        self.layout_runs()
        self.swap('include/kw/kw_config.h', '#define KW_CFG_HANDLER_STACK_SIZE 1024', '#define KW_CFG_HANDLER_STACK_SIZE 1032')
        self.again('a default of the option table', C=everything + 1, asm=asm, **every)
        self.swap('soc/emu_m0_s/soc.dtsi', 'reg = <0x20000000 0xc000>;', 'reg = <0x20000000 0xD000>;')
        self.again('a fact of the board', C=images + 1, asm=asm, **every)
        self.layout_runs()
        self.swap('boards/emu_m0/budgets.conf', 'image:*', '# a comment\nimage:*')
        self.again('budgets.conf', size=n)
        self.swap('arch/common/image.ld.in', 'MEMORY\n{', '/* a comment */\nMEMORY\n{')
        self.again('the template of the linker script', **every)
        self.touch('scripts/kwlint.py')
        self.again('a tool', lint=n)
        self.touch('lib/libc/string.c')
        self.again('one source', C=string_c, **{**every, 'script': 0})
        self.touch('boards/emu_m0/board.cmake')
        self.again('board.cmake with the same content')


class Derived(BuildSystem):
    """Derived chips and boards, in the tree and outside of it."""

    def far(self, **files):
        """A root outside the tree with soc/<name>/ and boards/<name>/."""
        root = tempfile.mkdtemp(prefix='far-', dir=self.top)
        for name, text in files.items():
            kind, name = name.split('_', 1)
            kind, folder = ('board', 'boards') if kind == 'board' else ('soc', 'soc')
            path = os.path.join(root, folder, name, kind + '.cmake')
            os.makedirs(os.path.dirname(path))
            with open(path, 'w', encoding='utf-8') as f:
                f.write(text)
        return root

    def function(self, elf, name):
        r = run(['arm-none-eabi-objdump', '-d', f'--disassemble={name}', elf])
        self.assertIn(f'<{name}>:', r.text)
        return r.text

    def test_chip_and_board_outside_the_tree(self):
        far = self.far(soc_myc='set(KW_SOC_BASE kwref_arm)\n',
                       board_mine='set(KW_BOARD_BASE ref_m3_r2)\nset(KW_SOC myc)\nset(KW_BOARD_CONFIG KW_CFG_NUM_CORES=2)\n')
        self.put(os.path.join(far, 'soc/myc/kw_soc.h'),
                 '#ifndef KW_SOC_MYC_H\n#define KW_SOC_MYC_H\n#include <kwref_arm/kw_soc.h>\n#undef  KW_SOC_IPI_SET_ADDR\n'
                 '#define KW_SOC_IPI_SET_ADDR 0x40000104\n#endif\n')
        budgets = os.path.join(far, 'boards/mine/budgets.conf')
        self.put(budgets, 'smp_demo load=60000\n')
        before, tree = tree_hash(self.src), self.at('mine')
        self.expect(self.cmake(tree, '-DKW_BOARD=mine', f'-DKW_EXTRA_ROOTS={far}'), 0,
                    'board ref_m3 <- ref_m3_r2 <- mine, SoC kwref_arm <- myc')
        self.expect(self.build(tree), 0, r'kwsize: smp_demo \(cortex-m3, mine')
        self.assertTrue(os.path.exists(os.path.join(tree, 'samples/modules/hello_drv.kwm')))
        self.assertEqual(tree_hash(self.src), before, 'a build changed the source tree')

        config = ' '.join(self.read('mine/images/smp_demo/kw_autoconf.h').split())       # every value names its file
            # 각 값이 해당 파일을 가리킨다.
        self.assertRegex(config, r'NUM_CORES 2 /\* board mine in [^ ]*/boards/mine/board\.cmake \*/')
        self.assertRegex(config, r'PRIO_LEVELS 8 /\* board ref_m3 in boards/ref_m3/board\.cmake \*/')
        self.assertRegex(config, r'SWLOCK /\* soc kwref_arm in soc/kwref_arm/soc\.cmake')
        limits = {x['key']: x for x in json.loads(self.read('mine/images/smp_demo/size.json'))['limits']}
        self.assertEqual(limits['load']['limit'], 60000)
        self.assertRegex(limits['load']['where'], r'/boards/mine/budgets\.conf:1$')
        self.assertRegex(limits['ram']['where'], r'^boards/ref_m3/budgets\.conf:\d+$')
        # the architecture sees the header of the derivative (0x104 = 260)
        # 아키텍처에서 파생 대상의 헤더를 본다(0x104 = 260).
        self.assertIn('#260', self.function(os.path.join(tree, 'images/smp_demo/smp_demo.elf'), 'kw_arch_irq_disable'))

        # a change in the base reaches the derivative
        # 기반의 변경이 파생 대상에 반영된다.
        with self.edit('boards/ref_m3/board.cmake', swap=[('KW_CFG_NUM_CORES=2', 'KW_CFG_NUM_CORES=2 KW_CFG_SHELL_LINE=72')]):
            self.expect(self.build(tree, 'smp_demo'), 0, 'Building C')
            self.assertRegex(self.read('mine/images/smp_demo/kw_autoconf.h'), r'SHELL_LINE +72 +/\* board ref_m3 in')
            with self.edit_budget('boards/ref_m3/budgets.conf', 'smp_demo load=100\n'):
                self.expect(self.build(tree, 'smp_demo'), 0)                # the derivative has a line of its own
                    # 파생 대상은 자체 행이 있다.
                self.tick()
                os.remove(budgets)
                self.expect(self.build(tree, 'smp_demo'), 1, r'budget 100 .*src/boards/ref_m3/budgets\.conf')

    def test_what_the_derivative_replaces(self):
        """Per file name and per option the derivative wins, also when its base is outside the tree, too."""
        far = self.far(soc_c1='set(KW_SOC_BASE kwref_arm)\nset(KW_SOC_CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_NATIVE KW_CFG_TICK_HZ=100)\n',
                       soc_c2='set(KW_SOC_BASE c1)\nset(KW_SOC_CONFIG KW_CFG_TICK_HZ=200)\n',
                       board_b1='set(KW_BOARD_BASE ref_m3)\nset(KW_SOC c1)\n', board_b2='set(KW_BOARD_BASE b1)\nset(KW_SOC c2)\n')
        soc = self.read('src/soc/kwref_arm/soc_release.c') + 'const char *kw_where(void);\nconst char *kw_where(void) { return __FILE__; }\n'
        self.put(os.path.join(far, 'soc/c1/kw_soc.h'), '#ifndef C1_H\n#define C1_H\n#include <kwref_arm/kw_soc.h>\n#undef KW_SOC_IPI_SET_ADDR\n'
                                                       '#define KW_SOC_IPI_SET_ADDR 0x40000104\n#define KW_SOC_C1 1\n#define KW_SOC_HAS_GLOBAL_MONITOR 1\n#endif\n')
        self.put(os.path.join(far, 'soc/c2/kw_soc.h'), '#ifndef C2_H\n#define C2_H\n#include <c1/kw_soc.h>\n#undef KW_SOC_CORE_RUN_ADDR\n'
                                                       '#define KW_SOC_CORE_RUN_ADDR (0x40000200 + KW_SOC_C1)\n#endif\n')
        self.put(os.path.join(far, 'soc/c2/soc_release.c'), soc)
        self.put(os.path.join(far, 'boards/b1/pins.h'), '#define LED 0x51\n')
        board = '#include <stdint.h>\n#include <pins.h>\nuint32_t kw_led(void);\nuint32_t kw_led(void) { return LED; }\n'
        self.put(os.path.join(far, 'boards/b1/board.c'), board)
        call = [('    kw_mutex_init(&stats_lock);\n', '    kw_mutex_init(&stats_lock);\n    {\n        uint32_t kw_led(void);\n        const char *kw_where(void);\n'
                                                      '        work_done[0] = kw_led() + (uint32_t)kw_where()[0];\n    }\n')]
        tree, image = self.at('b2'), 'b2/images/smp_demo/'
        elf = self.at(image, 'smp_demo.elf')
        with self.edit('samples/smp_demo/main.c', swap=call):
            self.expect(self.cmake(tree, '-DKW_BOARD=b2', f'-DKW_EXTRA_ROOTS={far}', '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON'), 0,
                        'board ref_m3 <- b1 <- b2, SoC kwref_arm <- c1 <- c2')
            self.expect(self.build(tree, 'smp_demo'), 0)
            sources = self.read(image, 'sources.txt').split('\n')
            self.assertEqual([s for s in sources if s.endswith('/soc_release.c')], [os.path.join(far, 'soc/c2/soc_release.c')])
            self.assertEqual([s for s in sources if s.endswith('/board.c')], [os.path.join(far, 'boards/b1/board.c')])
            config = self.read(image, 'kw_autoconf.h')
            self.assertRegex(config, r'KW_CFG_TICK_HZ 200 /\* soc c2 in ')
            self.assertRegex(config, r'KW_CFG_ATOMIC_BACKEND KW_ATOMIC_NATIVE /\* soc c1 in ')
            self.assertRegex(config, r'uses pins\.h: [^ ]*/boards/b1/pins\.h')
            self.assertIn('#260', self.function(elf, 'kw_arch_irq_disable'))            # 0x104, from c1
                # c1에서 온 0x104
            self.assertIn('#81', self.function(elf, 'kw_led'))
            with open(self.at(image, 'smp_demo.bin'), 'rb') as f:
                binary = f.read()
            self.assertIn(b'extra1/soc/c2/soc_release.c', binary)
            self.assertNotIn(self.top.encode(), binary)                 # no directory of the build machine
                # 빌드 머신의 디렉터리가 없다.

            # a header that the derived board gets later
            # 나중에 파생 보드에 추가되는 헤더
            everything = self.compiled('b2', 'smp_demo(?=[.])')
            self.put(os.path.join(far, 'boards/b2/pins.h'), '#define LED 0x52\n')
            r = self.build(tree, 'smp_demo')
            self.expect(r, 0)
            self.assertEqual(r.count('Building C object'), everything)
            self.assertIn('#82', self.function(elf, 'kw_led'))

            # a header below the directory of the chip; files that nothing includes
            # 칩 디렉터리 아래의 헤더와 어디에서도 포함하지 않는 파일들
            self.put(os.path.join(far, 'soc/c1/clk/clk.h'), '#define CLK 0x11\n')
            self.put(os.path.join(far, 'soc/c2/soc_release.c'), '#include <clk/clk.h>\n' + soc.replace('= 1u << core;', '= CLK + 0u * core;'))
            self.put(os.path.join(far, 'boards/b2/board.c'), board)
            self.expect(self.build(tree, 'smp_demo'), 0)
            self.assertIn('#17', self.function(elf, 'kw_soc_core_release'))
            self.put(os.path.join(far, 'soc/c2/clk/clk.h'), '#define CLK 0x22\n')
            self.expect(self.build(tree, 'smp_demo'), 0)
            self.assertIn('#34', self.function(elf, 'kw_soc_core_release'))
            for name in ('soc/c2/.DS_Store', 'soc/c2/clk/._clk.h', 'soc/c2/kw_soc.h~', 'boards/b2/README.md', 'boards/b2/pins.h.orig'):
                self.put(os.path.join(far, name), 'x\n')
            r = self.build(tree, 'smp_demo')
            self.expect(r, 0)
            self.assertEqual(r.count('Building C object'), 0)

            # a quoted include is refused at the next build, without a configure run by hand
            # 따옴표로 감싼 include는 수동으로 다시 구성하지 않아도 다음 빌드에서 거부된다.
            self.put(os.path.join(far, 'boards/b1/board.c'), '#include "pins.h"\n')
            self.expect(self.build(tree, 'smp_demo'), 1, r'boards/b1/board\.c:1: write #include <pins\.h>: a quoted include finds')

    def test_mistakes_in_a_derived_file(self):
        """Each of them would silently build an image with the values of the base. scripts/kwcheck.py chain has the details."""
        far = self.far(soc_c1='set(KW_SOC_BASE kwref_arm)\n', board_ok='set(KW_BOARD_BASE ref_m3)\nset(KW_SOC c1)\n',
                       board_b1='set(KW_BOARD_BASE ref_m3)\nset(KW_BOARD_CONFGI KW_CFG_TICK_HZ=100)\n',
                       board_b2='set(KW_BOARD_BASE ref_m3)\nset(KW_SOC_CONFIG KW_CFG_TICK_HZ=100)\n',
                       board_b3='set(KW_BOARD_BSAE ref_m3)\n', board_b4='set(KW_CPU_DEFAULT cortex-m3)\n')
        header = os.path.join(far, 'soc/c1/kw_soc.h')
        for board, text, status, pattern in (
                ('b1', '', 1, r'b1/board\.cmake:2: board\.cmake sets no variable KW_BOARD_CONFGI \(did you mean KW_BOARD_CONFIG\?\)'),
                ('b2', '', 1, r'board\.cmake sets no variable KW_SOC_CONFIG'),
                ('b3', '', 1, r'sets no variable KW_BOARD_BSAE \(did you mean KW_BOARD_BASE\?\)'),
                ('b4', '', 1, r'no board\.cmake of b4 sets KW_SOC'),
                ('ok', '#include <kwref_arm/kw_soc.h>\n#undef KW_SOC_ERRATUM_IPI_CLAER\n#define KW_SOC_ERRATUM_IPI_CLAER 1\n', 1,
                 r'c1/kw_soc\.h:2: the oldest chip, soc/kwref_arm, does not define KW_SOC_ERRATUM_IPI_CLAER \(did you mean KW_SOC_ERRATUM_IPI_CLEAR\?\)'),
                ('ok', '#include <kwref_arm/kw_soc.h>\n#undef KW_SOC_ERRATUM_IPI_CLEAR\n#define KW_SOC_ERRATUM_IPI_CLEAR 1\n', 0, 'SoC kwref_arm <- c1')):
            with self.subTest(board + text):
                self.put(header, text or '#include <kwref_arm/kw_soc.h>\n')
                self.expect(self.cmake(self.new_tree(), f'-DKW_BOARD={board}', f'-DKW_EXTRA_ROOTS={far}'), status, pattern)

    def test_mistakes_in_a_chain(self):
        root = self.far(board_a='set(KW_BOARD_BASE b)\nset(KW_SOC emu_m0)\n', board_b='set(KW_BOARD_BASE a)\n',
                        board_self='set(KW_BOARD_BASE self)\n', board_nobase='set(KW_BOARD_BASE nosuch)\n',
                        board_sc='set(KW_BOARD_BASE ref_m0)\nset(KW_SOC s1)\n',
                        soc_s1='set(KW_SOC_BASE s2)\n', soc_s2='set(KW_SOC_BASE s1)\n',
                        board_d1='set(KW_BOARD_BASE ref_m3)\n', board_d2='set(KW_BOARD_BASE d1)\n',
                        board_d3='set(KW_BOARD_BASE d2)\n', board_d4='set(KW_BOARD_BASE d3)\n')
        twice = self.far(board_ref_m0='set(KW_SOC kwref_arm)\n')
        for board, where, status, pattern in (
                ('a', root, 1, r"KW_BOARD_BASE: 'a' is derived from itself: b;a"),
                ('self', root, 1, r"'self' is derived from itself"),
                ('nobase', root, 1, r"KW_BOARD_BASE in [^ ]*nobase/board\.cmake: no board 'nosuch'"),
                ('sc', root, 1, r"KW_SOC_BASE: 's1' is derived from itself"),
                ('ref_m0', twice, 1, r"the board 'ref_m0' exists more than once"),
                ('d3', root, 0, r'board ref_m3 <- d1 <- d2 <- d3'),
                ('d4', root, 1, r'is too long: at most four names')):
            with self.subTest(board):
                self.expect(self.cmake(self.new_tree(), f'-DKW_BOARD={board}', f'-DKW_EXTRA_ROOTS={where}'), status, pattern)

    def test_header_that_the_derivative_gets_later(self):
        header, tree, targets = os.path.join(self.src, 'soc/kwref_arm_r1/kw_soc.h'), self.at('r2'), ('smp_demo', 'modhost')
        elf = os.path.join(tree, 'images/smp_demo/smp_demo.elf')
        self.expect(self.cmake(tree, '-DKW_BOARD=ref_m3_r2', '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON'), 0)
        self.expect(self.build(tree, *targets), 0)
        everything = self.compiled('r2', '(smp_demo|modhost)(?=[.])') + 1       # and the export table of modhost
            # modhost의 내보내기 테이블도 포함한다.
        self.assertGreater(everything, 20)
        with_erratum = self.function(elf, 'kw_arm_ipi_isr')
        with open(header, encoding='utf-8') as f:
            old = f.read()

        self.tick()
        os.remove(header)
        r = self.build(tree, *targets)
        self.expect(r, 0)
        self.assertEqual(r.count('Building C object'), everything)
        self.assertIn('uses kw_soc.h: soc/kwref_arm/kw_soc.h', self.read('r2/images/smp_demo/kw_autoconf.h'))
        self.assertNotEqual(self.function(elf, 'kw_arm_ipi_isr'), with_erratum)

        self.put(header, re.sub(r'(?m)^#endif.*', '#undef  KW_SOC_IPI_SET_ADDR\n#define KW_SOC_IPI_SET_ADDR 0x40000104\n#endif', old))
        r = self.build(tree, *targets)
        self.expect(r, 0)
        self.assertEqual(r.count('Building C object'), everything)
        self.assertIn('#260', self.function(elf, 'kw_arch_irq_disable'))
        r = self.build(tree, *targets)
        self.expect(r, 0)
        self.assertEqual(r.count('Building'), 0)


for _generator in GENERATORS:
    for _base in (ConfigureRefused, ConfigureAccepted, BuildRefused, Rebuilt, Derived):
        _name = _base.__name__ + ('Ninja' if _generator == NINJA else 'Make')
        globals()[_name] = type(_name, (_base, unittest.TestCase), {'generator': _generator, '__module__': __name__})

if __name__ == '__main__':
    if not (GENERATORS and shutil.which('cmake') and shutil.which('arm-none-eabi-gcc')):
        print('skipped: needs cmake, make or ninja, and arm-none-eabi-gcc')
        sys.exit(77)
    unittest.main()
