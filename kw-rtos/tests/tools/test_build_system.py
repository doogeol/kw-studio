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
# Flags of the shell or of a surrounding make must not reach the builds of this test.
DROP = ('MAKEFLAGS', 'MFLAGS', 'MAKELEVEL', 'GNUMAKEFLAGS', 'CFLAGS', 'ASMFLAGS', 'LDFLAGS', 'VERBOSE',
        'CMAKE_TOOLCHAIN_FILE', 'CMAKE_GENERATOR', 'CMAKE_BUILD_PARALLEL_LEVEL', 'CMAKE_EXPORT_COMPILE_COMMANDS')
LAYOUT, MAIN_C = 'tests/target/layout/CMakeLists.txt', 'tests/target/layout/main.c'


class Result:
    def __init__(self, status, text):
        self.status, self.text = status, text
        self.flat = ' '.join(text.split())          # CMake breaks its messages over lines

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
    builds = True                                   # False: the cases only configure, time stamps do not matter

    @classmethod
    def setUpClass(cls):
        cls.scratch = tempfile.TemporaryDirectory(prefix='kwbuild-')
        cls.addClassCleanup(cls.scratch.cleanup)
        cls.top = os.path.realpath(cls.scratch.name)
        cls.src = os.path.join(cls.top, 'src')
        shutil.copytree(ROOT, cls.src, ignore=lambda folder, names: [
            n for n in names if n in ('__pycache__', '.git') or (n == 'build' and folder == ROOT)])
        cls.fresh = 0
        cls.clean = {}                              # board -> CMakeCache.txt of the first configure run
        for board in cls.boards:
            r = run(['cmake', '-S', cls.src, '-B', cls.at(board), '-G', cls.generator, f'-DKW_BOARD={board}'])
            if r.status:
                raise AssertionError(f'{board}: {r.text[-3000:]}')
            cls.clean[board] = cls.read(board, 'CMakeCache.txt')

    # ---- steps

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

    @contextlib.contextmanager
    def edit(self, name, append='', swap=()):
        """A file of the copy with another text, inside the with block only."""
        path = os.path.join(self.src, name)
        with open(path, encoding='utf-8') as f:
            old = f.read()
        new = old
        for a, b in swap:
            self.assertTrue(a in new, f'{name} no longer contains "{a}": adapt this test')
            new = new.replace(a, b)
        self.put(path, new + append)
        try:
            yield
        finally:
            self.put(path, old)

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

    def test_options_on_the_command_line(self):
        for pattern, board, *args in (
                (r'no option KW_CFG_TICKLES \(did you mean KW_CFG_TICKLESS', 'ref_m3', '-DKW_CFG_TICKLES=1'),
                (r'no option KW_CFG_NUM_CORE ', 'ref_m3', '-Dmodhost_KW_CFG_NUM_CORE=1'),
                (r"no image or set 'nosuch'", 'ref_m3', '-Dnosuch_KW_CFG_NUM_CORES=1'),
                (r'KW_CFG_NUM_CORES=64 \(cache\): must be 1\.\.32', 'ref_m3', '-DKW_CFG_NUM_CORES=64'),
                (r'larger than the number of cpu nodes', 'emu_m0', '-DKW_CFG_NUM_CORES=3'),
                (r'KW_CFG_NUM_CORES is pinned to 1 in layout_bl0, but set on the command line to 2',
                 'emu_m0', '-Dlayout_bl0_KW_CFG_NUM_CORES=2'),
                (r'needs BASEPRI, which this CPU does not have', 'emu_m0', '-DKW_CFG_KERNEL_IRQ_PRIO=64'),
                (r'KW_CFG_MPU_STACK_GUARD=1 needs the MPU of an ARMv7-M core', 'emu_m0', '-DKW_CFG_MPU_STACK_GUARD=1'),
                (r'needs exclusive-access instructions', 'emu_m0', '-DKW_CFG_ATOMIC_BACKEND=KW_ATOMIC_NATIVE'),
                (r'KW_ALLOW_PLACEHOLDER is OFF', 'ref_m3', '-DKW_ALLOW_PLACEHOLDER=OFF'),
                (r'CMAKE_C_FLAGS sets a KW_CFG_ option', 'ref_m3', '-DCMAKE_C_FLAGS=-DKW_CFG_TICK_HZ=100'),
                (r'CMAKE_C_FLAGS sets a KW_CFG_ option', 'sim', '-DCMAKE_C_FLAGS=-DKW_CFG_TICK_HZ=100'),
                (r'CMAKE_ASM_FLAGS is not used', 'ref_m3', '-DCMAKE_ASM_FLAGS=-DX=1')):
            with self.subTest(args):
                self.refuse(pattern, board, *args)
        self.expect(self.configure('emu_m0'), 0, 'board emu_m0')        # none of the refusals broke the tree

    def test_priority_that_the_chip_cannot_hold(self):
        facts = (('#define KW_DT_IRQ_PRIO_MIN 255', '#define KW_DT_IRQ_PRIO_BITS 3\\n#define KW_DT_IRQ_PRIO_MIN 7'),)
        with self.edit('cmake/kw_dts.cmake', swap=facts):
            self.refuse('implements only the upper', 'ref_m3', '-DKW_CFG_KERNEL_IRQ_PRIO=0x10')
            self.expect(self.configure('ref_m3', '-DKW_CFG_KERNEL_IRQ_PRIO=0x40'), 0)

    def test_code_ram_that_cannot_hold_a_vector_table(self):
        with self.edit('boards/emu_m0/board.cmake', swap=[('code_ram=0x10000000:', 'code_ram=0x10000040:')]):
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

    def test_options_that_nothing_implements(self):
        for option in ('KW_CFG_USERSPACE', 'KW_CFG_POSIX'):
            with self.subTest(option):
                self.refuse(f'{option}=1: .*not implemented yet', 'ref_m3', f'-D{option}=1')

    def test_tick_that_the_timer_cannot_count(self):
        for board, *args in (('ref_m3', '-DKW_CFG_TICK_HZ=5'), ('emu_m0', '-DKW_CFG_TICK_HZ=5'),
                             ('ref_m3', '-DKW_CFG_CPU_HZ=400000000', '-DKW_CFG_TICK_HZ=23'),
                             ('ref_m3', '-DKW_CFG_CPU_HZ=100000', '-DKW_CFG_TICK_HZ=100000')):
            with self.subTest(args):
                self.refuse(r'KW_CFG_CPU_HZ / KW_CFG_TICK_HZ must be 2\.\.16777216', board, *args)
        self.expect(self.configure('ref_m3', '-DKW_CFG_TICK_HZ=6'), 0)
        self.refuse('KW_CFG_FS_BLOCK_CYCLES must not be 0', 'ref_m3', '-DKW_CFG_FS_BLOCK_CYCLES=0')

    def test_declarations_of_images_and_components(self):
        image = 'kw_add_image(b KIND %s SOURCES main.c start.S)'
        for pattern, text in (
                (r"component 'kernel' may not be part of a bl0 image", image % 'bl0 COMPONENTS kernel libc'),
                (r'DTS none is for object sets', image % 'firmware DTS none COMPONENTS libc'),
                (r"builds the kinds bl0;bl1;firmware, not 'host'|expected NAME|no line for b or kind:host",
                 image % 'host COMPONENTS libc'),
                (r"no component 'nosuch'", image % 'firmware COMPONENTS nosuch'),
                (r'pinned to 1 in b, but set by CONFIG to 2', image % 'bl0 CONFIG KW_CFG_NUM_CORES=2 COMPONENTS libc'),
                (r'only a firmware image has EXPORTS', image % 'bl0 EXPORTS x.exp COMPONENTS libc'),
                (r'string\.c is compiled twice', image % 'bl0 COMPONENTS libc libc'),
                (r'nosuch\.c', 'kw_add_image(b KIND firmware COMPONENTS libc SOURCES main.c nosuch.c)'),
                (r"target 'oops' is a static library", 'add_library(oops STATIC main.c)'),
                (r'kw_component\(libc\): declared twice', 'kw_component(libc SOURCES main.c)'),
                (r'need DTS full or DTS boot',
                 'kw_add_objects(b KIND firmware DTS none DT_OVERLAYS x.dts COMPONENTS libc)'),
                (r'DT_ROOTS belongs to DTS boot', 'kw_add_objects(b KIND firmware DT_ROOTS x COMPONENTS libc)'),
                (r'DT_MODULES belongs to DTS full', 'kw_add_objects(b KIND bl0 DT_MODULES x COMPONENTS libc)'),
                (r'an enum option needs the form', 'kw_component(cc SOURCES_IF KW_CFG_ATOMIC_BACKEND main.c)\n'
                                                   'kw_add_objects(b KIND firmware COMPONENTS cc)')):
            with self.subTest(text), self.edit(LAYOUT, text + '\n'):
                self.refuse(pattern, 'emu_m0')

    def test_declarations_of_host_tests(self):
        for pattern, text in (
                (r"no variant 'c05'", 'x SOURCES test_ipc.c VARIANTS c05'),
                (r'an area name is lower case', 'x.y SOURCES test_ipc.c'),
                (r'CONFIG needs COMPONENTS', 'x SOURCES test_ipc.c CONFIG KW_CFG_FS=0')):
            with self.subTest(text), self.edit('tests/kernel/CMakeLists.txt', f'kw_add_host_test({text})\n'):
                self.refuse(pattern, 'sim')

    def test_budgets(self):
        name = 'boards/emu_m0/budgets.conf'
        with self.edit(name, swap=[('kind:firmware', '# kind:firmware')]):
            self.refuse(r'no line for layout_firmware or kind:firmware', 'emu_m0')
        with self.edit(name, 'layout_firmwares load=100\n'):
            self.refuse(r"budgets\.conf:\d+: no image or module 'layout_firmwares'", 'emu_m0')
        with self.edit(name, 'modhost load=100\n'):                     # in KW_BOARD_SKIP_IMAGES
            self.expect(self.configure('emu_m0'), 0)


class ConfigureAccepted(BuildSystem):
    """What must work, and what must be ignored."""
    boards, builds = ('emu_m0', 'ref_m3'), False

    def test_option_of_the_command_line_against_a_pin(self):
        for option, value, pinned in (('KW_CFG_NUM_CORES', 2, 1), ('KW_CFG_TICK_CORE', 1, 0)):
            with self.subTest(option):
                r = self.configure('emu_m0', f'-D{option}={value}')
                self.expect(r, 0, f'layout_bl0: {option} pinned to {pinned}, command line value {value} not applied',
                            f'layout_bl1: {option} pinned to {pinned}')
        images = self.at('emu_m0', 'images')            # the second case: one notice for every one-core set
        one_core = [s for s in os.listdir(images)
                    if re.search(r'define KW_CFG_NUM_CORES 1 ', self.read(images, s, 'kw_autoconf.h'))]
        self.assertGreater(len(one_core), 2)
        self.assertEqual(r.count('KW_CFG_TICK_CORE pinned'), len(one_core))

    def test_pins_of_the_boot_images(self):
        text = 'kw_get_config(layout_%s KW_CFG_%s x)\nmessage(STATUS "%s %s=${x}.")\n'
        want = [(kind, *pin) for kind in ('bl0', 'bl1') for pin in (
            ('NUM_CORES', '1'), ('ATOMIC_BACKEND', 'KW_ATOMIC_UP'), ('TICK_CORE', '0'), ('DRIVER_MODEL', '0'), ('HANDLER_STACK_SIZE', '2048'))]
        with self.edit(LAYOUT, ''.join(text % (kind, name, kind, name) for kind, name, _ in want)):
            r = self.configure('emu_m0')
        self.expect(r, 0, *(rf'{kind} {name}={value}\.' for kind, name, value in want))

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
        self.assertEqual(lists, {frozenset(('emu_m0', 'emu_m0_s', 'tiny'))})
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
                ' KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP start.S)\nkw_add_objects(b KIND firmware COMPONENTS cc)\n'
                'get_property(x GLOBAL PROPERTY KW_SET_b_SOURCES)\nmessage(STATUS "chosen: ${x}.")\n')
        with self.edit(LAYOUT, text):
            self.expect(self.configure('emu_m0'), 0, r'chosen: [^;]*/main\.c\.')

    def test_presets(self):
        presets = json.loads(self.read('src/CMakePresets.json'))
        found = {p['name']: p for p in presets['configurePresets']}
        names = []
        for board in sorted(os.listdir(os.path.join(self.src, 'boards'))):
            if 'KW_BOARD_BASE' not in self.read('src/boards', board, 'board.cmake'):    # derived boards have none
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
                     'samples/modhost/modhost.elf', 'samples/modules/hello_drv.kwm',
                     'samples/modules/counter_app.kwm', 'samples/modules/shellcmd_drv.kwm'):
            self.assertTrue(os.path.getsize(os.path.join(tree, name)), name)

    def test_boards_from_the_host_tree(self):
        tree = self.new_tree()
        self.expect(self.cmake(tree, '-DKW_BOARD=sim', '-DKW_CROSS_BOARD=emu_m0_s'), 0)
        r = run(['cmake', '--build', tree, '--target', 'arm'], {'CMAKE_BUILD_PARALLEL_LEVEL': JOBS})
        self.expect(r, 0, r'emu_m0_s \| cortex-m0 \| layout_firmware|emu_m0_s +cortex-m0 +layout_firmware',
                    r'kwbuild: emu_m0_s +PASS')

    def test_riscv_sources_are_parsed(self):
        r = run([sys.executable, '-B', os.path.join(self.src, 'scripts/kwbuild.py'), '--boards', 'ref_rv32',
                 '--generator', self.generator, '-j', JOBS])
        self.expect(r, 0, r'kwbuild: ref_rv32 +(PASS|FRONT END ONLY .* [1-9]\d+ sources parsed|NOT BUILT)')


class BuildRefused(BuildSystem):
    """Mistakes that the compiler, the linker or a gate must find. No load image may be left after any of them."""
    boards = ('emu_m0', 'ref_m3')

    def attempt(self, status, *patterns, target='layout_firmware', tree='emu_m0'):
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
                ('firmware reaches the BL1 area', True, r'firmware load image reaches the BL1 area',
                 'volatile const char big[120000] = {1}; int probe(void) { return big[1]; }'),
                ('initial value of a KW_NOINIT object', True, r'attempt to store non-zero value in section .\.kw_noinit',
                 'KW_NOINIT volatile int lost = 5; int probe(void) { return lost; }'),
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
                self.edit('tests/target/layout/start.S', '#if KW_CFG_TICKLES\n#endif\n'):
            self.attempt(1, r'KW_CFG_TICKLES.* is not defined')
        self.attempt(0)

    def test_load_over_budget(self):
        self.configure('emu_m0')
        over = r'load is \d+ bytes, budget 400 .*budgets\.conf:\d+\): \d+ bytes over'
        with self.edit('boards/emu_m0/budgets.conf', 'layout_firmware load=400\n'):
            self.attempt(1, over)
            self.attempt(1, over)                       # and again at the next build
        self.attempt(0)

    def test_deny_list_of_the_boot_rom(self):
        call = [('int main(void);\n', 'int main(void); __attribute__((noinline)) int kw_thread_x(void);\n'),
                ('uint32_t bad = 0, i;', 'uint32_t bad = 0, i; (void)kw_thread_x();')]
        self.configure('emu_m0')
        with self.edit(MAIN_C, 'volatile int gx; int kw_thread_x(void) { return gx; }\n', call):
            self.attempt(1, r'kw_thread_x[.a-z0-9]*: on the deny list .*boot/bl0/forbidden\.txt', target='layout_bl0')

    def test_initial_value_that_link_time_optimisation_sees(self):
        self.configure('emu_m0')
        with self.edit(MAIN_C, swap=[('untouched KW_NOINIT;', 'untouched KW_NOINIT = 5;')]):
            self.attempt(1, r'attempt to store non-zero value in section .\.kw_noinit', target='layout_bl0')

    def test_build_attributes_of_another_cpu(self):
        with self.edit('cmake/kw_cpu.cmake', swap=[('ATTRS 6=12 ', 'ATTRS 6=11 ')]):
            self.expect(self.configure('emu_m0'), 0)
            self.attempt(1, r'build attribute 6 is 12, must be 11')

    def test_vector_table_of_the_architecture(self):
        """Each of these images is dead on reset or at the first interrupt; nothing else in the build tells."""
        name = 'arch/arm/kw_arm_start.c'
        self.configure('ref_m3')
        for swap, pattern in (((('    PendSV_Handler,\n    SysTick_Handler,\n', '    SysTick_Handler,\n    PendSV_Handler,\n'),),
                               r'vector 14 is 0x\w+: not PendSV_Handler.* vector 15 is 0x\w+: not SysTick_Handler'),
                              ((('    0, 0, 0, 0,\n', '    0, 0, 0,\n'),), r'vector 13 is 0x\w+: not|vector 14 is 0x\w+: not PendSV_Handler'),
                              ((('    kw_reset,\n', '    kw_arm_stop,\n'),), r'vector 1 is 0x\w+: not kw_reset'),
                              ((('(kw_arch_hstack[0] + KW_CFG_HANDLER_STACK_SIZE),', '(kw_arch_hstack[0]),'),), r'vector 0 is .*not the end of a handler stack')):
            with self.subTest(pattern), self.edit(name, swap=swap):
                self.attempt(1, pattern, target='smp_demo', tree='ref_m3')
        self.attempt(0, target='smp_demo', tree='ref_m3')

    def test_start_code_of_the_architecture(self):
        """kw_arm_start.c runs on the simulator: a defect in it fails check-emu."""
        self.configure('emu_m0')
        for old, new in (('    SCB_VTOR = (uint32_t)', '    (void)(uint32_t)'), ('        memset(__kw_bss_start, 0,', '        memset(__kw_bss_start, 0, 0 *'),
                         ('        memset(__kw_shared_start, 0,', '        memset(__kw_shared_start, 0, 0 *'),
                         ('        memcpy(__kw_data_start, __kw_data_load,', '        memcpy(__kw_data_start, __kw_data_load, 0 *'),
                         ('adds r1, r0, #1 ', 'adds r1, r0, #0 '), ('muls r1, r2, r1 ', 'mov  r1, r2      ')):
            with self.subTest(old), self.edit('arch/arm/kw_arm_start.c', swap=[(old, new)]):
                r = self.build(self.at('emu_m0'), 'check-emu')
                self.expect(r, 1, r'emu\.start_firmware [ .]*\*\*\*Failed')
        with self.edit('arch/common/image.ld.in', swap=[('__kw_code_free_start = ALIGN(__kw_image_end, 8);', '__kw_code_free_start = __kw_image_start;')]):
            self.expect(self.build(self.at('emu_m0'), 'check-emu'), 1, r'emu\.layout_firmware [ .]*\*\*\*Failed')
        with self.edit('arch/common/image.ld.in', swap=[('#ifndef KW_DT_SHARED_RAM_BASE\n    __kw_data_free_start = .;\n#endif\n', '')]):
            self.expect(self.build(self.at('emu_m0'), 'check-emu'), 1, r'emu\.layout_firmware [ .]*\*\*\*Failed')
        self.expect(self.build(self.at('emu_m0'), 'check-emu'), 0, '0 tests failed out of 6')

    def test_boot_image_on_a_cpu_with_an_fpu(self):
        """Boot code never switches the FPU on: one FPU instruction in it is a fault at run time."""
        folder = os.path.join(self.src, 'samples/bootdemo')
        self.addCleanup(shutil.rmtree, folder, True)
        self.put(os.path.join(folder, 'CMakeLists.txt'),
                 'foreach(kind bl0 firmware)\n  kw_add_image(fpu_${kind} KIND ${kind} COMPONENTS arch soc board libc SOURCES main.c LTO OFF)\nendforeach()\n')
        self.put(os.path.join(folder, 'main.c'), 'volatile float gx = 3;\nint main(void);\nint main(void) { gx = gx * 2.5f; return 0; }\n')
        tree = self.new_tree()
        self.expect(self.cmake(tree, '-DKW_BOARD=ref_m4f'), 0)
        self.expect(self.build(tree, 'fpu_bl0'), 1, 'floating-point instruction in an image that never enables the FPU')

    def test_boot_image_of_the_common_components(self):
        """bl0 with the start code of the architecture; link-time optimisation is on by default there."""
        folder = os.path.join(self.src, 'samples/bootdemo')
        self.addCleanup(shutil.rmtree, folder, True)
        self.put(os.path.join(folder, 'CMakeLists.txt'),
                 'kw_add_image(bootdemo KIND bl0 COMPONENTS arch soc board libc SOURCES main.c)\n')
        self.put(os.path.join(folder, 'main.c'),
                 'volatile int gx = 3;\nint main(void);\nint main(void) { return gx++; }\n')
        self.expect(self.configure('ref_m3'), 0)
        self.attempt(0, r'kwsize: bootdemo \(bl0', target='bootdemo', tree='ref_m3')
        self.put(os.path.join(folder, 'main.c'), '__attribute__((weak)) int absent(void);\nint main(void);\n'
                                                 'int main(void) { return absent(); }\n')
        self.attempt(1, r'undefined weak symbol absent', target='bootdemo', tree='ref_m3')


class Rebuilt(BuildSystem):
    """What is built again after a change: everything that depends on it and nothing else."""
    KEYS = {'C': 'Building C object', 'asm': 'Building ASM object', 'script': 'Linker script of', 'link': 'Linking C',
            'size': 'Size of', 'lint': 'Instructions of'}

    def again(self, name, **want):
        with self.subTest(name):
            r = self.build(self.at('t'))
            self.expect(r, 0)
            self.assertEqual({k: r.count(text) for k, text in self.KEYS.items()}, {**dict.fromkeys(self.KEYS, 0), **want})

    def layout_runs(self):
        r = run(['ctest', '--test-dir', self.at('t'), '-L', '^emu$', '--no-tests=error', '--output-on-failure'])
        self.expect(r, 0, 'tests passed, 0 tests failed out of 6')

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
        self.expect(self.cmake(self.at('t'), '-DKW_BOARD=emu_m0', '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON'), 0)
        everything = self.compiled('t')
        images, one = self.compiled('t', '(layout|start)_'), self.compiled('t', 'layout_firmware')
        string_c = sum(e['file'].endswith('lib/libc/string.c') for e in json.loads(self.read('t/compile_commands.json')))
        self.assertTrue(0 < one < images < everything)
        # Six images: layout_* with an assembly source, start_* without
        gates, every = {'size': 3, 'lint': 3}, {'script': 6, 'link': 6, 'size': 6, 'lint': 6}
        self.again('first build', C=everything, asm=3, **every)
        self.again('nothing changed')
        self.configure_again()
        self.again('configured again')
        # Assembly has one dependency list per file, not per set: start.S of all three images, and so three links.
        self.configure_again('-Dlayout_firmware_KW_CFG_LOCK_STATS=1')
        self.again('one option of one image', C=one, asm=3, script=1, link=3, **gates)
        self.configure_again('-Dlayout_firmware_KW_CFG_HANDLER_STACK_SIZE=768')
        self.again('an option that the linker script reads', C=one, asm=3, script=1, link=3, **gates)
        self.layout_runs()
        self.swap('include/kw/kw_config.h', '#define KW_CFG_HANDLER_STACK_SIZE 1024', '#define KW_CFG_HANDLER_STACK_SIZE 1032')
        self.again('a default of the option table', C=everything, asm=3, **every)
        self.swap('boards/emu_m0/board.cmake', 'irq_lines=32', 'irq_lines=16')
        self.again('a fact of the board', C=images, asm=3, **every)
        self.layout_runs()
        self.swap('boards/emu_m0/budgets.conf', 'kind:firmware', '# a comment\nkind:firmware')
        self.again('budgets.conf', size=6)
        self.swap('arch/common/image.ld.in', 'MEMORY\n{', '/* a comment */\nMEMORY\n{')
        self.again('the template of the linker script', **every)
        self.touch('scripts/kwlint.py')
        self.again('a tool', lint=6)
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
        self.put(budgets, 'smp_demo load=9000\n')
        before, tree = tree_hash(self.src), self.at('mine')
        self.expect(self.cmake(tree, '-DKW_BOARD=mine', f'-DKW_EXTRA_ROOTS={far}'), 0,
                    'board ref_m3 <- ref_m3_r2 <- mine, SoC kwref_arm <- myc')
        self.expect(self.build(tree), 0, r'kwsize: smp_demo \(firmware, cortex-m3, mine')
        self.assertTrue(os.path.exists(os.path.join(tree, 'samples/modules/hello_drv.kwm')))
        self.assertEqual(tree_hash(self.src), before, 'a build changed the source tree')

        config = ' '.join(self.read('mine/images/smp_demo/kw_autoconf.h').split())       # every value names its file
        self.assertRegex(config, r'NUM_CORES 2 /\* board mine in [^ ]*/boards/mine/board\.cmake \*/')
        self.assertRegex(config, r'PRIO_LEVELS 8 /\* board ref_m3 in boards/ref_m3/board\.cmake \*/')
        self.assertRegex(config, r'SWLOCK /\* soc kwref_arm in soc/kwref_arm/soc\.cmake')
        limits = {x['key']: x for x in json.loads(self.read('mine/images/smp_demo/size.json'))['limits']}
        self.assertEqual(limits['load']['limit'], 9000)
        self.assertRegex(limits['load']['where'], r'/boards/mine/budgets\.conf:1$')
        self.assertRegex(limits['ram']['where'], r'src/boards/ref_m3/budgets\.conf:\d+$')
        # soc.c of the base sees the header of the derivative (0x104 = 260)
        self.assertIn('#260', self.function(os.path.join(tree, 'images/smp_demo/smp_demo.elf'), 'kw_board_ipi_send'))

        # a change in the base reaches the derivative
        with self.edit('boards/ref_m3/board.cmake', swap=[('KW_CFG_NUM_CORES=4', 'KW_CFG_NUM_CORES=4 KW_CFG_SHELL_LINE=72')]):
            self.expect(self.build(tree, 'smp_demo'), 0, 'Building C')
            self.assertRegex(self.read('mine/images/smp_demo/kw_autoconf.h'), r'SHELL_LINE +72 +/\* board ref_m3 in')
            with self.edit('boards/ref_m3/budgets.conf', 'smp_demo load=100\n'):
                self.expect(self.build(tree, 'smp_demo'), 0)                # the derivative has a line of its own
                self.tick()
                os.remove(budgets)
                self.expect(self.build(tree, 'smp_demo'), 1, r'budget 100 .*src/boards/ref_m3/budgets\.conf')

    def test_what_the_derivative_replaces(self):
        """Per file name and per option the derivative wins, also when its base is outside the tree, too."""
        far = self.far(soc_c1='set(KW_SOC_BASE kwref_arm)\nset(KW_SOC_CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_NATIVE KW_CFG_TICK_HZ=100)\n',
                       soc_c2='set(KW_SOC_BASE c1)\nset(KW_SOC_CONFIG KW_CFG_TICK_HZ=200)\n',
                       board_b1='set(KW_BOARD_BASE ref_m3)\nset(KW_SOC c1)\n', board_b2='set(KW_BOARD_BASE b1)\nset(KW_SOC c2)\n')
        soc = self.read('src/soc/kwref_arm/soc.c') + 'const char *kw_where(void);\nconst char *kw_where(void) { return __FILE__; }\n'
        self.put(os.path.join(far, 'soc/c1/kw_soc.h'), '#ifndef C1_H\n#define C1_H\n#include <kwref_arm/kw_soc.h>\n#undef KW_SOC_IPI_SET_ADDR\n'
                                                       '#define KW_SOC_IPI_SET_ADDR 0x40000104\n#define KW_SOC_C1 1\n#endif\n')
        self.put(os.path.join(far, 'soc/c2/kw_soc.h'), '#ifndef C2_H\n#define C2_H\n#include <c1/kw_soc.h>\n#undef KW_SOC_CORE_RUN_ADDR\n'
                                                       '#define KW_SOC_CORE_RUN_ADDR (0x40000200 + KW_SOC_C1)\n#endif\n')
        self.put(os.path.join(far, 'soc/c2/soc.c'), soc)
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
            self.assertEqual([s for s in sources if s.endswith('/soc.c')], [os.path.join(far, 'soc/c2/soc.c')])
            self.assertEqual([s for s in sources if s.endswith('/board.c')], [os.path.join(far, 'boards/b1/board.c')])
            config = self.read(image, 'kw_autoconf.h')
            self.assertRegex(config, r'KW_CFG_TICK_HZ 200 /\* soc c2 in ')
            self.assertRegex(config, r'KW_CFG_ATOMIC_BACKEND KW_ATOMIC_NATIVE /\* soc c1 in ')
            self.assertRegex(config, r'uses pins\.h: [^ ]*/boards/b1/pins\.h')
            self.assertIn('#260', self.function(elf, 'kw_board_ipi_send'))              # 0x104, from c1
            self.assertIn('#81', self.function(elf, 'kw_led'))
            with open(self.at(image, 'smp_demo.bin'), 'rb') as f:
                binary = f.read()
            self.assertIn(b'extra1/soc/c2/soc.c', binary)
            self.assertNotIn(self.top.encode(), binary)                 # no directory of the build machine

            # a header that the derived board gets later
            everything = self.compiled('b2', 'smp_demo(?=[.])')
            self.put(os.path.join(far, 'boards/b2/pins.h'), '#define LED 0x52\n')
            r = self.build(tree, 'smp_demo')
            self.expect(r, 0)
            self.assertEqual(r.count('Building C object'), everything)
            self.assertIn('#82', self.function(elf, 'kw_led'))

            # a header below the directory of the chip; files that nothing includes
            self.put(os.path.join(far, 'soc/c1/clk/clk.h'), '#define CLK 0x11\n')
            self.put(os.path.join(far, 'soc/c2/soc.c'), '#include <clk/clk.h>\n' + soc.replace('1u << c;', 'CLK;'))
            self.put(os.path.join(far, 'boards/b2/board.c'), board)
            self.expect(self.build(tree, 'smp_demo'), 0)
            self.assertIn('#17', self.function(elf, 'board_start_secondary_cores'))
            self.put(os.path.join(far, 'soc/c2/clk/clk.h'), '#define CLK 0x22\n')
            self.expect(self.build(tree, 'smp_demo'), 0)
            self.assertIn('#34', self.function(elf, 'board_start_secondary_cores'))
            for name in ('soc/c2/.DS_Store', 'soc/c2/clk/._clk.h', 'soc/c2/kw_soc.h~', 'boards/b2/README.md', 'boards/b2/pins.h.orig'):
                self.put(os.path.join(far, name), 'x\n')
            r = self.build(tree, 'smp_demo')
            self.expect(r, 0)
            self.assertEqual(r.count('Building C object'), 0)

            # a quoted include is refused at the next build, without a configure run by hand
            self.put(os.path.join(far, 'boards/b1/board.c'), '#include "pins.h"\n')
            self.expect(self.build(tree, 'smp_demo'), 1, r'boards/b1/board\.c:1: write #include <pins\.h>: a quoted include finds')

    def test_mistakes_in_a_derived_file(self):
        """Each of them would silently build an image with the values of the base. scripts/kwcheck.py chain has the details."""
        far = self.far(soc_c1='set(KW_SOC_BASE kwref_arm)\n', board_ok='set(KW_BOARD_BASE ref_m3)\nset(KW_SOC c1)\n',
                       board_b1='set(KW_BOARD_BASE ref_m3)\nset(KW_BOARD_MEMROY rom=0x0:0x4000)\n',
                       board_b2='set(KW_BOARD_BASE ref_m3)\nset(KW_SOC_CONFIG KW_CFG_TICK_HZ=100)\n',
                       board_b3='set(KW_BOARD_BSAE ref_m3)\n', board_b4='set(KW_CPU_DEFAULT cortex-m3)\n')
        header = os.path.join(far, 'soc/c1/kw_soc.h')
        for board, text, status, pattern in (
                ('b1', '', 1, r'b1/board\.cmake:2: board\.cmake sets no variable KW_BOARD_MEMROY \(did you mean KW_BOARD_MEMORY\?\)'),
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
        everything = self.compiled('r2', '(smp_demo|modhost)(?=[.])')
        self.assertGreater(everything, 20)
        with_erratum = self.function(elf, 'kw_soc_ipi_isr')
        with open(header, encoding='utf-8') as f:
            old = f.read()

        self.tick()
        os.remove(header)
        r = self.build(tree, *targets)
        self.expect(r, 0)
        self.assertEqual(r.count('Building C object'), everything)
        self.assertIn('uses kw_soc.h: soc/kwref_arm/kw_soc.h', self.read('r2/images/smp_demo/kw_autoconf.h'))
        self.assertNotEqual(self.function(elf, 'kw_soc_ipi_isr'), with_erratum)

        self.put(header, re.sub(r'(?m)^#endif.*', '#undef  KW_SOC_IPI_SET_ADDR\n#define KW_SOC_IPI_SET_ADDR 0x40000104\n#endif', old))
        r = self.build(tree, *targets)
        self.expect(r, 0)
        self.assertEqual(r.count('Building C object'), everything)
        self.assertIn('#260', self.function(elf, 'kw_board_ipi_send'))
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
