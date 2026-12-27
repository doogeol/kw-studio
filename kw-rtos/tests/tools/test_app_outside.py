#!/usr/bin/env python3
"""An application outside the tree (cmake/KwRtosConfig.cmake) with boards, a chip, a binding and a driver of its own:
tests/tools/data/app_outside and root_outside, copied beside a copy of the tree. Works as test_build_system.py, whose steps it
uses. Needs cmake and arm-none-eabi-gcc; without them the exit status is 77 (skipped)."""
import json
import os
import re
import shutil
import subprocess
import sys
import unittest

import test_build_system as base
from kwtree import environment
from test_build_system import JOBS, BuildSystem, run, tree_hash
from tooltest import ROOT

DATA = os.path.join(ROOT, 'tests', 'tools', 'data')
MODULE = '''
kw_add_image(host COMPONENTS ${KW_FIRMWARE_COMPONENTS} SOURCES main.c table.c CONFIG KW_CFG_MODULES=1 EXPORTS ALL)
kw_add_module(tick FIRMWARE host SOURCES tick.c KIND app STACK 256)
'''


class Outside(BuildSystem):
    def app(self, name, *roots, **files):
        """A new application below top/<name>. roots: "root": root_outside beside it, "own": its contents in the application."""
        folder = self.at(name)
        shutil.copytree(os.path.join(DATA, 'app_outside'), folder)
        if 'own' in roots:
            shutil.copytree(os.path.join(DATA, 'root_outside'), folder, dirs_exist_ok=True)
        for file, text in files.items():
            self.put(os.path.join(folder, file.replace('_dot_', '.').replace('_slash_', '/')), text)
        return folder

    def cmake_app(self, folder, *args, board='far_m3', env=None):
        """Configures as the comment in the CMakeLists.txt says: the environment variable KW_ROOT names the tree."""
        tree = os.path.join(folder, 'build', board or 'none')
        more = [f'-DKW_BOARD={board}'] if board else []
        return tree, run(['cmake', '-S', folder, '-B', tree, '-G', self.generator, *more, *args], {'KW_ROOT': self.src, **(env or {})})

    def made(self, folder, *args, target=(), **more):
        tree, r = self.cmake_app(folder, *args, **more)
        self.expect(r, 0)
        r = self.build(tree, *target)
        self.expect(r, 0)
        return tree, r

    def bytes(self, tree, name, image='hello'):
        with open(os.path.join(tree, 'images', image, name), 'rb') as f:
            return f.read()

    def test_messages(self):
        folder = self.app('messages')
        for board in (None, 'sim'):
            self.expect(self.cmake_app(folder, board=board)[1], 1, r'KwRtos: set KW_BOARD to a target board \(-DKW_BOARD=<board>\); the '
                                                                  'default board sim builds host tests only')
        self.expect(self.cmake_app(folder, board='far_m3')[1], 1, "KW_BOARD: no board 'far_m3'")
        text = self.read(folder, 'CMakeLists.txt')
        find = 'find_package(KwRtos REQUIRED HINTS $ENV{KW_ROOT})\n'
        project = 'project(hello LANGUAGES C ASM)\n'
        self.put(os.path.join(folder, 'CMakeLists.txt'), text.replace(find + project, project + find))
        self.expect(self.cmake_app(folder, board='ref_m3')[1], 1, r'belongs into the top-level CMakeLists\.txt, in front of project\(\)')

    def test_same_files_from_two_directories(self):
        """Nothing that a build leaves tells where it was made, and nothing is written into the tree."""
        before = tree_hash(self.src)
        far = shutil.copytree(os.path.join(DATA, 'root_outside'), self.at('far'))
        moved = shutil.copytree(os.path.join(DATA, 'root_outside'), self.at('a_directory_with_a_longer_name', 'far'))
        one, _ = self.made(self.app('a'), f'-DKW_EXTRA_ROOTS={far}', '-DKW_CFG_IMAGE_INFO=1')
        two, _ = self.made(self.app('a_directory_with_a_longer_name/a'), f'-DKW_EXTRA_ROOTS={moved}', '-DKW_CFG_IMAGE_INFO=1')
        for name in ('hello.elf', 'hello.bin', 'hello.img', 'size.json', 'kw_autoconf.h'):
            text = self.bytes(one, name)
            self.assertTrue(text == self.bytes(two, name), f'{name} differs')
            self.assertNotIn(self.top.encode(), text, name)
        elf = self.bytes(one, 'hello.elf')
        for name in (b'app/main.c', b'extra1/drivers/none/acme_latch.c', b'./kernel/kw_kernel.c', b'hello, kw-rtos 0.1.0-dev'):
            self.assertIn(name, elf)
        config = self.bytes(one, 'kw_autoconf.h').decode()
        self.assertRegex(config, r'NUM_CORES 2 /\* board far_m3 in extra1/boards/far_m3/board\.cmake \*/')
        self.assertRegex(config, r'KW_BOOT_CHIP_ID 19326 /\* soc far_soc in extra1/soc/far_soc/soc\.cmake \*/')
        self.assertEqual(tree_hash(self.src), before, 'a build changed the tree')
        self.assertFalse(os.path.exists(os.path.join(self.src, 'build')))

    def test_roots_in_the_application(self):
        """Its directory is searched like an extra root, whether or not somebody names it as one."""
        folder = self.app('own', 'own')
        tree, r = self.made(folder)
        self.assertIn('acme_latch.c', r.text)
        self.assertIn('app/boards/far_m3/board.cmake', self.bytes(tree, 'kw_autoconf.h').decode())
        self.expect(self.cmake_app(folder, f'-DKW_EXTRA_ROOTS={folder}')[1], 0)
        # a new driver file of the application reaches the image without a configure run by hand
        # 수동으로 다시 구성하지 않아도 앱의 새 드라이버 파일이 이미지에 들어간다.
        self.put(os.path.join(folder, 'drivers/none/acme_latch.c'),
                 self.read(folder, 'drivers/none/acme_latch.c').replace('return KW_OK', 'return KW_ENODEV'))
        r = self.build(tree)
        self.expect(r, 0)
        self.assertEqual((r.count('Building C object'), r.count('Linking C')), (1, 1))

    def test_application_below_the_tree(self):
        folder = self.app('src/apps/inside')
        try:
            tree, _ = self.made(folder, board='ref_m3')
            elf = self.bytes(tree, 'hello.elf')
            self.assertIn(b'app/main.c', elf)
            self.assertNotIn(self.top.encode(), elf)
        finally:
            shutil.rmtree(self.at('src/apps'))

    def test_budgets(self):
        """The file of the application wins over the one of the board; a line of it that names no image is an error, a line of
        the board for an image of the tree is not."""
        folder = self.app('budgets', budgets_dot_conf='hello load=64000\n')
        with self.edit_budget('boards/ref_m3/budgets.conf', 'smp_demo load=30000\nhello load=100\n'):
            tree, _ = self.made(folder, board='ref_m3')
            limits = {x['key']: (x['limit'], x['where']) for x in json.loads(self.bytes(tree, 'size.json'))['limits']}
            self.assertEqual(limits['load'], (64000, 'app/budgets.conf:1'))
            self.assertRegex(limits['ram'][1], r'^boards/ref_m3/budgets\.conf:\d+$')
            self.put(os.path.join(folder, 'budgets.conf'), 'hallo load=64000\n')
            self.expect(self.build(tree), 1, r"budgets\.conf:1: no image or module 'hallo' \(did you mean hello\?\)")

    def test_words_of_cmake_c_flags(self):
        folder = self.app('flags')
        tree, r = self.cmake_app(folder, '-DCMAKE_C_FLAGS=-DEXTRA=1 -fstack-usage', board='ref_m3', env={'CFLAGS': '-DEVIL'})
        self.expect(r, 0)
        lines = [e['command'] for e in json.loads(self.read(tree, 'compile_commands.json'))]
        self.assertGreater(len(lines), 20)
        for line in lines:
            self.assertEqual((line.count('-DEXTRA=1'), line.count('EVIL')), (1, 0), line)

    def test_modules_and_components(self):
        """kw_add_module(), kw_component() and a directory lib/ of its own in the application."""
        folder = self.app('modules', tick_dot_c='int main(void);\nint main(void) { return 7; }\n',
                          table_dot_c='#include <kw/kw_export.h>\nconst void *volatile kept;\nvoid keep(void);\n'
                                      'void keep(void) { kept = kw_export_table; }\n',
                          lib_slash_CMakeLists_dot_txt='kw_component(twice SOURCES twice.c)\n',
                          lib_slash_twice_dot_c='int twice(int a);\nint twice(int a) { return 2 * a; }\n')
        text = self.read(folder, 'CMakeLists.txt').replace('kw_add_image(hello COMPONENTS', 'add_subdirectory(lib)\nkw_add_image(hello COMPONENTS twice')
        self.put(os.path.join(folder, 'CMakeLists.txt'), text + MODULE)
        tree, _ = self.made(folder, board='ref_m3')
        self.assertTrue(os.path.getsize(os.path.join(tree, 'tick.kwm')))
        sizes = json.loads(self.read(tree, 'images/host/modules/tick.size.json'))
        self.assertEqual({x['where'].rsplit(':', 1)[0] for x in sizes['limits']}, {'boards/ref_m3/budgets.conf'})
        self.assertIn('twice.c', self.read(tree, 'images/hello/sources.txt'))
        flags = self.read(tree, 'images/host/sdk/cflags.txt')
        self.assertNotIn(self.top, flags)

    def test_driver_without_its_last_check(self):
        """The build stops at a driver outside the tree that leaves out its last check in front of a storage device, and leaves no load
        image: a copy of the eMMC host driver under a name and a binding of its own, which the application puts under its eMMC."""
        def renamed(text):
            return text.replace('dw_mshc', 'acme_mshc').replace('DW_MSHC', 'ACME_MSHC').replace('snps,dw-mshc', 'acme,mshc')

        folder = self.app('unasked', acme_dot_dts='&emmc_dw {\n\tcompatible = "acme,mshc";\n};\n')
        for end in '.c', '.h', '_regs.h':
            self.put(os.path.join(folder, f'drivers/mmc/acme_mshc{end}'), renamed(self.read(self.src, f'drivers/mmc/dw_mshc{end}')))
        self.put(os.path.join(folder, 'dts/bindings/mmc/acme_mshc.json'), renamed(self.read(self.src, 'dts/bindings/mmc/dw_mshc.json')))
        self.put(os.path.join(folder, 'CMakeLists.txt'), self.read(folder, 'CMakeLists.txt').replace(
            'SOURCES main.c', 'SOURCES main.c DT_OVERLAYS acme.dts'))
        tree, _ = self.made(folder, board='ref_m3')
        self.assertIn('/unasked/drivers/mmc/acme_mshc.c', self.read(tree, 'images/hello/sources.txt'))
        driver = os.path.join(folder, 'drivers/mmc/acme_mshc.c')
        good = self.read(driver)
        for call, what in (('kw_mmc_pass', r'acme_mshc_request\(\) has to ask kw_mmc_pass'), ('kw_mmc_life', r'acme_mshc_probe\(\) has to ask kw_mmc_life')):
            self.put(driver, re.sub(call + r'\([^()]*\)', 'KW_OK', good))
            for _ in range(2):                              # the second build must not take the first one for done
                                                            # 두 번째 빌드는 첫 빌드의 결과만 보고 완료로 판단하면 안 된다.
                self.expect(self.build(tree), 1, r'unasked/drivers/mmc/acme_mshc\.c:\d+: emmc-commands: ' + what)
                for name in ('hello.bin', 'hello.img', 'map.ok'):
                    self.assertFalse(os.path.exists(os.path.join(tree, 'images/hello', name)), name)
        self.put(driver, good)
        self.expect(self.build(tree), 0)
        self.assertTrue(self.bytes(tree, 'hello.bin'))

    def test_front_end(self):
        """scripts/kw with --app: build, size, show and list work on the application."""
        folder = self.app('front', 'own')

        def kw(*args, status=0):
            r = subprocess.run([sys.executable, '-B', os.path.join(self.src, 'scripts/kw'), '--app', folder, *args], cwd=self.top,
                               capture_output=True, text=True, env=environment(CMAKE_BUILD_PARALLEL_LEVEL=JOBS), timeout=600)
            self.assertEqual(r.returncode, status, r.stdout[-2000:] + r.stderr[-2000:])
            return r.stdout

        if self.generator != ('Ninja' if shutil.which('ninja') else 'Unix Makefiles'):
            return                                      # kw chooses the generator itself
                                                        # kw가 생성기를 직접 선택한다.
        before = tree_hash(self.src)
        out = kw('build', 'far_m3')
        self.assertRegex(out, r'kwbuild: \$ cmake -S \S*/front -B \S*/front/build/far_m3\S* -G .* -DKwRtos_DIR=\S*/src/cmake')
        self.assertRegex(out, r'kwbuild: far_m3 +PASS')
        self.assertTrue(os.path.exists(os.path.join(folder, 'build/summary.json')))
        self.assertRegex(kw('size', 'far_m3'), r'far_m3 .*cortex-m3 +hello')
        self.assertRegex(kw('show', 'board', 'far_m3'), r'NUM_CORES +2 .*app/boards/far_m3/board\.cmake')
        self.assertIn('far_m3', kw('list', 'boards'))
        kw('compdb', 'far_m3')
        self.assertTrue(json.loads(self.read(folder, 'compile_commands.json')))
        self.assertEqual(tree_hash(self.src), before, 'kw --app changed the tree')
        self.assertFalse(os.path.exists(os.path.join(self.src, 'build')))

    def test_field_profile(self):
        """KW_PROFILE_FIELD as a board uses it, with what the profile leaves to the board."""
        folder = self.app('field', 'own')
        board = os.path.join(folder, 'boards/far_m3/board.cmake')
        text = self.read(board)
        more = 'KW_CFG_SHELL=1 KW_CFG_MODULES=1 KW_CFG_SYS_WORKQ_STACK_SIZE=1024'
        self.put(board, text.replace('NUM_CORES=2)', 'NUM_CORES=2 ${KW_PROFILE_FIELD})'))
        self.expect(self.cmake_app(folder)[1], 1, 'they need KW_CFG_SHELL=1')
        self.put(board, text.replace('NUM_CORES=2)', 'NUM_CORES=2 ${KW_PROFILE_FIELD} ' + more + ')'))
        tree, r = self.cmake_app(folder)
        self.expect(r, 0)
        config = self.bytes(tree, 'kw_autoconf.cmake').decode()
        for name in ('IMAGE_INFO', 'CRASH_RECORD', 'RECOVERY', 'DIAG_SHELL', 'XFER'):
            self.assertIn(f'set(CFG_{name} "1")', config)
        self.assertIn('set(CFG_LOG_LEVEL "2")', config)


class Version(unittest.TestCase):
    def test_three_lines(self):
        """Tools read the numbers with a regular expression: each stands on a line of its own, as a plain number."""
        with open(os.path.join(ROOT, 'include/kw/kw_version.h'), encoding='utf-8') as f:
            found = re.findall(r'^#define KW_VERSION_(MAJOR|MINOR|PATCH) (\d+)$', f.read(), re.M)
        self.assertEqual([name for name, _ in found], ['MAJOR', 'MINOR', 'PATCH'])
        self.assertTrue(all(int(n) < 256 for _, n in found))


for _generator in base.GENERATORS:
    _name = 'Outside' + ('Ninja' if _generator == base.NINJA else 'Make')
    globals()[_name] = type(_name, (Outside, unittest.TestCase), {'generator': _generator, '__module__': __name__})

if __name__ == '__main__':
    if not (base.GENERATORS and shutil.which('cmake') and shutil.which('arm-none-eabi-gcc')):
        print('skipped: needs cmake, make or ninja, and arm-none-eabi-gcc')
        sys.exit(77)
    unittest.main()
