#!/usr/bin/env python3
"""kw-rom: every file has its place (scripts/check_tree.py), and no test case has disappeared.

usage: test_tree.py --build DIR --name NAME --ctest PROGRAM

DIR is the build directory this test was started from, NAME its board, or "host". check-inventory.tsv, one directory up, lists
the test cases that the project has: build, ctest name, case, and what the case reported when the list was made. A case may get
another name, which check-inventory.renames then tells; it may not go away. From the last column only the number of cases of a
host test is used: the test gets it as an argument and fails with fewer. Everything else there is for people."""
import argparse
import ast
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'scripts'))
import check_tree       # noqa: E402
import runner           # noqa: E402

ARGS = None


def read(path):
    with open(path, encoding='utf-8') as f:
        return f.read()


class Tree(unittest.TestCase):
    def test_clean(self):
        self.assertEqual(check_tree.check(ROOT), [])

    def test_planted(self):
        def write(path, text=''):
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, 'w', encoding='utf-8') as f:
                f.write(text)
        plants = (
            ('src/: unknown directory', lambda at: write(at('src/x.c'))),
            ('lib/: missing', lambda at: shutil.rmtree(at('lib'))),
            ('drivers/i2c/: an empty directory', lambda at: os.mkdir(at('drivers/i2c'))),
            ('drivers/spi/other.c: no binding', lambda at: write(at('drivers/spi/other.c'))),
            ('the source drivers/spi/xspi.c does not exist', lambda at: os.remove(at('drivers/spi/xspi.c'))),
            ('class "spi" has no header', lambda at: os.remove(at('include/kw/drivers/spi.h'))),
            ('soc/new/: soc.dtsi is missing', lambda at: write(at('soc/new/soc.cmake'), 'set(KW_SOC_BASE kwref_arm)')),
            ('soc/new/: kw_soc.h is missing', lambda at: (write(at('soc/new/soc.cmake')), write(at('soc/new/soc.dtsi')))),
            ('boards/new/: board.cmake is missing', lambda at: write(at('boards/new/board.dts'))),
            ('boards/ref_m0/hooks.h: this kind', lambda at: write(at('boards/ref_m0/hooks.h'))))
        for text, plant in plants:
            with self.subTest(text=text), tempfile.TemporaryDirectory() as tmp:
                copy = os.path.join(tmp, 'copy')
                runner.copy_project(ROOT, copy)
                plant(lambda path, copy=copy: os.path.join(copy, *path.split('/')))
                self.assertIn(text, '\n'.join(check_tree.check(copy)))


class Inventory(unittest.TestCase):
    """The tests of this build against the list."""

    def test_cases(self):
        renames = dict(line.split('\t') for line in read(os.path.join(ROOT, 'tests', 'check-inventory.renames')).splitlines()
                       if line and line[0] != '#')
        listed = subprocess.run([ARGS.ctest, '--show-only=json-v1'], cwd=ARGS.build, check=True, capture_output=True, text=True,
                                timeout=600).stdout
        commands = {t['name']: t.get('command', []) for t in json.loads(listed)['tests']}
        count = 0
        for line in read(os.path.join(ROOT, 'tests', 'check-inventory.tsv')).splitlines():
            if not line or line[0] == '#':
                continue
            build, test, case, reported = line.split('\t')
            build, test, case = (renames.get(name, name) for name in (build, test, case))
            if build != ARGS.name:
                continue
            count += 1
            with self.subTest(test=test, case=case):
                self.assertIn(test, commands)
                if case != '-':
                    self.assertIn(case, self.cases(commands[test]))
                if test.startswith('host.'):
                    self.assertEqual(commands[test][1:], [case, re.match(r'(\d+) cases, ', reported)[1]])
        self.assertTrue(count or ARGS.name not in renames.values(), 'the list has no case of this build')

    def test_too_few_cases(self):
        """A host test that runs fewer cases than it had fails; as many or more are right."""
        if ARGS.name != 'host':
            self.skipTest('the host tests belong to another build')
        program = os.path.join(ARGS.build, 'tests', 'host_dw')
        for least, code in (('9', 0), ('10', 0), ('11', 1)):
            done = subprocess.run([program, 'T8', least], capture_output=True, text=True, timeout=600)
            self.assertEqual(done.returncode, code, done.stdout)
        self.assertIn('10 cases, but it had 11', done.stdout)

    @staticmethod
    def cases(command):
        """Names of the cases that a test program has: arguments T1, T2, ... of the host tests, the numbers that begin the
        docstrings of the emulator tests, or the methods of a unittest."""
        script = next((a for a in command if a.endswith('.py')), None)
        if not script:
            return command[1:]
        found = []
        for node in ast.parse(read(script)).body:
            if isinstance(node, ast.ClassDef):
                found += ['%s.%s' % (node.name, f.name) for f in node.body if isinstance(f, ast.FunctionDef)]
            elif isinstance(node, ast.FunctionDef):
                m = re.match(r'([A-Z]+\d*): ', ast.get_docstring(node) or '')
                found += [m[1]] if m else []
        return found


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('--build', required=True)
    p.add_argument('--name', required=True)
    p.add_argument('--ctest', required=True)
    ARGS, rest = p.parse_known_args()
    unittest.main(argv=[sys.argv[0]] + rest, verbosity=0)
