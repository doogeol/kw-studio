#!/usr/bin/env python3
"""kw-rom: the configuration stops with a clear message when the compiler is older than the oldest supported release.

usage: test_compiler_version.py --cc COMPILER --cmake CMAKE --generator NAME --board BOARD

No old compiler is needed: a program of the same name in front of PATH starts the real one and lets it name another version, by
the macros that CMake asks."""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
ARGS = None


class CompilerVersion(unittest.TestCase):
    def configure(self, version):
        """(exit code, output) of a configuration with a compiler that calls itself so"""
        with tempfile.TemporaryDirectory(prefix='version-') as tmp:
            cc = os.path.join(tmp, 'arm-none-eabi-gcc')
            macros = ' '.join('-U%s -D%s=%s' % (name, name, number) for name, number in
                              zip(('__GNUC__', '__GNUC_MINOR__', '__GNUC_PATCHLEVEL__'), version.split('.')))
            with open(cc, 'w', encoding='utf-8') as f:
                f.write('#!/bin/sh\nexec "%s" %s "$@"\n' % (shutil.which(ARGS.cc), macros))
            os.chmod(cc, 0o755)
            env = dict(os.environ, PATH=tmp + os.pathsep + os.path.dirname(shutil.which(ARGS.cc)) + os.pathsep + os.environ['PATH'])
            done = subprocess.run([ARGS.cmake, '-S', ROOT, '-B', os.path.join(tmp, 'build'), '-G', ARGS.generator,
                                   '-DCMAKE_TOOLCHAIN_FILE=' + os.path.join(ROOT, 'cmake', 'toolchain', 'arm-none-eabi.cmake'),
                                   '-DKW_BOARD=' + ARGS.board], env=env, stdout=subprocess.PIPE,
                                  stderr=subprocess.STDOUT, text=True, timeout=1800)
            return done.returncode, ' '.join(done.stdout.split())       # CMake breaks the lines of a message
                # CMake는 메시지를 여러 줄로 나눈다

    def test_too_old(self):
        for version in ('4.9.3', '9.3.1', '10.2.1'):
            with self.subTest(version=version):
                code, output = self.configure(version)
                self.assertNotEqual(code, 0, output)
                self.assertIn('needs arm-none-eabi-gcc 10.3 or later, this one is ' + version, output)

    def test_oldest(self):
        code, output = self.configure('10.3.0')
        self.assertEqual(code, 0, output)
        self.assertIn('GNU 10.3.0', output)             # the version did arrive: else the other test would prove nothing
                                                        # 버전이 실제로 전달됐는지 확인한다. 그래야 다른 테스트가 의미 있다


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    for option in ('--cc', '--cmake', '--generator', '--board'):
        p.add_argument(option, required=True)
    ARGS, rest = p.parse_known_args()
    unittest.main(argv=[sys.argv[0]] + rest, verbosity=0)
