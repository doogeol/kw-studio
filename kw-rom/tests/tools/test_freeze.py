#!/usr/bin/env python3
"""kw-rom: test of scripts/freeze.py: two identical builds, a manifest, and a check that finds a changed source.

usage: test_freeze.py BOARD

Works on a copy of the project in a temporary directory, so that nothing here is released. Git is played by a small
program: this test must not make commits. Ends with 77 (skipped) when the cross compiler is missing."""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'scripts'))
import runner           # noqa: E402

BOARD = 'board'
COMMIT = '0123456789abcdef0123456789abcdef01234567'
GIT = '''#!%s
import os, sys
a = sys.argv[sys.argv.index('-C') + 2:]
root = sys.argv[sys.argv.index('-C') + 1]
state = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'state')).read()
if a[0] not in ('rev-parse', 'status', 'ls-files'):
    sys.exit('freeze.py must not call git ' + a[0])
if state == 'none':
    print('fatal: not a git repository', file=sys.stderr); sys.exit(128)
if a[0] == 'rev-parse':
    print('%s')
elif a[0] == 'status' and state == 'changed':
    print(' M drivers/flash/spi_nor.c')
elif a[0] == 'ls-files' and state != 'ignored':
    for d, _, names in os.walk(root):
        for n in names:
            path = os.path.relpath(os.path.join(d, n), root)
            if state != 'one ignored' or path != 'drivers/flash/spi_nor.c':
                print(path)
''' % (sys.executable, COMMIT)


class Freeze(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory(prefix='freeze-')
        cls.root = os.path.join(os.path.realpath(cls.tmp.name), 'project')
        runner.copy_project(ROOT, cls.root)
        cls.bin = os.path.join(cls.tmp.name, 'bin')
        os.mkdir(cls.bin)
        with open(os.path.join(cls.bin, 'git'), 'w', encoding='utf-8') as f:
            f.write(GIT)
        os.chmod(os.path.join(cls.bin, 'git'), 0o755)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def freeze(self, *arguments, git='clean'):
        """(exit code, output); git: what the played checkout looks like"""
        with open(os.path.join(self.bin, 'state'), 'w', encoding='ascii') as f:
            f.write(git)
        env = {**os.environ, 'PATH': self.bin + os.pathsep + os.environ['PATH'], 'CFLAGS': '-DWRONG', 'CPPFLAGS': '-DWRONG'}
        process = subprocess.Popen([sys.executable, '-B', os.path.join(self.root, 'scripts', 'freeze.py'), *arguments],
                                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, env=env, start_new_session=True)
        try:
            output, _ = process.communicate(timeout=5400)
        except BaseException:
            process.terminate()                         # not killed: at SIGTERM it takes the commands it started with it
                                                        # 강제 종료하지 않는다. SIGTERM을 받으면 자신이 시작한 명령도 함께
                                                        # 종료한다
            process.communicate()
            raise
        return process.returncode, output

    def edit(self, path, old, new):
        path = os.path.join(self.root, path)
        with open(path, encoding='utf-8') as f:
            text = f.read()
        self.assertIn(old, text)
        with open(path, 'w', encoding='utf-8') as f:
            f.write(text.replace(old, new, 1))
        return lambda: self.write(path, text)

    @staticmethod
    def write(path, text):
        with open(path, 'w', encoding='utf-8') as f:
            f.write(text)

    def test_git_step(self):
        for state, text in (('none', 'not a git repository'), ('changed', 'uncommitted'), ('ignored', 'not in the commit')):
            code, output = self.freeze('make', BOARD, git=state)
            self.assertEqual(code, 1, output)
            self.assertIn(text, output)
            self.assertIn('every file of the folder must be committed', output)
        code, output = self.freeze('make', BOARD, git='one ignored')
        self.assertIn('not in the commit: drivers/flash/spi_nor.c', output)
        self.assertEqual(code, 1)
        self.assertFalse(os.path.exists(os.path.join(self.root, 'release')))

    def test_release_and_verify(self):
        register = os.path.join(self.root, 'doc', 'FROZEN.md')
        with open(register, encoding='utf-8') as f:
            before = f.read()
        code, output = self.freeze('make', BOARD)
        self.assertEqual(code, 0, output)
        self.assertIn('two builds are identical', output)
        folder = os.path.join(self.root, 'release', os.listdir(os.path.join(self.root, 'release'))[0])
        self.assertEqual(sorted(os.listdir(folder)), ['MANIFEST.txt', 'gen', 'rom.bin', 'rom.elf', 'rom.lst', 'rom.map'])
        self.assertEqual(sorted(os.listdir(os.path.join(folder, 'gen'))), [
            'devicetree_facts.h', 'devicetree_generated.c', 'devicetree_generated.cmake', 'devicetree_generated.h'])
        with open(os.path.join(folder, 'MANIFEST.txt'), encoding='utf-8') as f:
            manifest = f.read()
        self.assertIn('commit     ' + COMMIT, manifest)
        soc = os.path.basename(folder).rsplit('-v', 1)[0]
        for wanted in ('subsys/boot/rom_main.c', 'arch/arm/rom.ld.in', 'soc/%s/soc.dtsi' % soc, 'soc/%s/soc.cmake' % soc,
                       'soc/%s/kw_soc.h' % soc, 'boards/%s/board.dts' % BOARD, 'boards/%s/board.cmake' % BOARD,
                       'cmake/kw_chain.cmake', 'cmake/toolchain/arm-none-eabi.cmake', 'CMakeLists.txt',
                       'scripts/kwdtgen.py', 'dts/bindings/classes.json', 'dts/bindings/serial/xuart.json'):
            self.assertRegex(manifest, r'file +[0-9a-f]{64}  %s\n' % re.escape(wanted))
        self.assertRegex(manifest, r'command +python3 .*scripts/kwdtgen.py --root \. ')
        self.assertNotIn(self.tmp.name, manifest)
        self.assertNotIn('WRONG', manifest)
        with open(register, encoding='utf-8') as f:
            after = f.read()
        self.assertTrue(after.startswith(before))
        self.assertEqual(after[len(before):].count('\n'), 1)
        code, output = self.freeze('make', BOARD)
        self.assertEqual((code, 'every mask' in output), (1, True), output)

        code, output = self.freeze('verify', folder)
        self.assertEqual(code, 0, output)
        self.assertNotIn('note:', output)
        undo = self.edit('drivers/flash/spi_nor.c', '/* kw-rom:', '/* kw-rom :')           # a comment: other source, same ROM
            # 주석만 바꾸면 소스는 달라도 ROM은 같다
        code, output = self.freeze('verify', folder)
        self.assertEqual(code, 0, output)
        self.assertIn('note: file drivers/flash/spi_nor.c: changed', output)
        undo()
        undo = self.edit('scripts/kwdtgen.py', ': do not edit', ': do not edit it')     # other generated text, same ROM
            # 생성된 텍스트가 달라도 ROM은 같다
        code, output = self.freeze('verify', folder)
        self.assertEqual(code, 0, output)
        self.assertIn('note: gen/devicetree_facts.h: the present devicetree and generator give another text', output)
        undo()
        undo = self.edit('drivers/flash/spi_nor.c', 'n = 500', 'n = 501')                  # one number: another ROM
            # 숫자 하나를 바꾸면 ROM도 달라진다
        code, output = self.freeze('verify', folder)
        self.assertEqual(code, 1, output)
        self.assertEqual(re.findall(r'^  (.*)$', output, flags=re.M), ['file drivers/flash/spi_nor.c: changed'])
        undo()
        with open(os.path.join(folder, 'rom.bin'), 'r+b') as f:
            f.write(b'\x5A')
        code, output = self.freeze('verify', folder)
        self.assertEqual((code, 'the release itself was changed' in output), (1, True), output)

    def test_moving_source(self):
        """Sources whose ROM depends on the place of the build are refused."""
        undo = self.edit('lib/utils/kw_crc.c', '#include <kw/rom.h>', '#include <kw/rom.h>\n__attribute__((used, section('
                         '".rodata.x"))) static const char place[] = PLACE;')
        undo_flags = self.edit('CMakeLists.txt', 'PRIVATE ${KW_CPU_FLAGS} -g', 'PRIVATE ${KW_CPU_FLAGS} -g '
                                                                              '"-DPLACE=\\"${CMAKE_BINARY_DIR}\\""')
        code, output = self.freeze('make', BOARD, '--trial', os.path.join(self.tmp.name, 'trial'))
        undo()
        undo_flags()
        self.assertEqual(code, 1, output)
        self.assertIn('two builds of the same sources', output)


if __name__ == '__main__':
    BOARD = sys.argv.pop(1)
    if not shutil.which('arm-none-eabi-gcc'):
        print('skipped: arm-none-eabi-gcc is missing')
        sys.exit(77)
    runner.stop_on_sigterm()
    unittest.main(verbosity=0)
