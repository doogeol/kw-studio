#!/usr/bin/env python3
"""scripts/kw matrix with stand-ins for the compilers, cmake and ctest: which commands run, with which compiler in PATH, and what
counts as a failure."""
import json
import os
import sys
import unittest

from kwtree import SmallTree

CMAKE = '''import os, shutil, sys
a = sys.argv[1:]
board = os.path.basename(a[a.index('-B' if '-B' in a else '--build') + 1])
gcc = shutil.which('arm-none-eabi-gcc')
version = os.path.basename(os.path.dirname(os.path.dirname(gcc)))
target = a[a.index('--target') + 1] if '--target' in a else None
if target == 'help':
    print('... all\\n... check-emu\\n... test-modules')
elif target:
    print('100% tests passed, 0 tests failed out of 5' if version != 'bad-tests' else
          '60% tests passed, 2 tests failed out of 5\\n 3 - emu.x (Failed)')
    sys.exit(version == 'bad-tests')
elif '--build' in a:
    if version == 'warns' and board == 'child':
        print('b.c:1:1: warning: a new one')
    if version == 'as-warns':
        print('b.S:3: Warning: value 0x1ffffffff truncated to 0xffffffff')
    if version == 'breaks':
        print('b.c:1:1: error: a bad one\\nmake: *** all')
        sys.exit(2)
    print("kwmod: warning: weak reference to 'demo_new_feature', which x does not have: always absent")
else:
    print('CMake Warning at cmake/kw_image.cmake:315 (message):\\n  Board x describes TEMPORARY\\n  placeholder hardware: no image')
    if version == 'cmake-warns':
        print('CMake Warning (dev) at x.cmake:4 (file):\\n  Policy CMP0053 is not set')
'''
CTEST = '''import sys
print('100% tests passed, 0 tests failed out of 7')
'''


class Matrix(SmallTree):
    def setUp(self):
        super().setUp()
        self.program('cmake', CMAKE)
        self.program('ctest', CTEST)

    def compiler(self, folder, version, inner='bin/'):
        path = self.write(f'tc/{folder}/{inner}arm-none-eabi-gcc', f'#!/bin/sh\n[ "$1" = -dumpfullversion ] && echo {version}\n')
        os.chmod(path, 0o755)
        return f'tc/{folder}'

    def rows(self, *args, status=0):
        r = self.kw('matrix', '--json', '-j', '1', *args)
        self.expect(r, status)
        return {(row['version'], row['board']): row for row in json.loads(r.stdout)['rows']}

    def test_every_version_with_every_board(self):
        rows = self.rows(self.compiler('old', '10.3.1'), self.compiler('new', '15.3.1') + '/bin')
        self.assertEqual(sorted(rows), [(v, b) for v in ('10.3.1', '15.3.1') for b in ('base', 'child', 'other')])       # not: riscy, sim
            # riscy와 sim은 제외한다.
        for row in rows.values():
            self.assertEqual((row['state'], row['tests'], row['warnings']), ('PASS', None, 0))
        with open(rows['10.3.1', 'base']['log'], encoding='utf-8') as f:
            text = f.read()
        self.assertIn('-DKW_CROSS_COMPILE=' + os.path.join(self.tree, 'tc/old/bin/arm-none-eabi-'), text)
        self.assertEqual(rows['10.3.1', 'base']['log'], os.path.join(self.tree, 'build/matrix/10.3.1/base/matrix.log'))

    def test_tests_and_host_tree(self):
        rows = self.rows(self.compiler('old', '10.3.1'), '--board', 'other', '--test', '--host', '-o', 'far')
        self.assertEqual({b: (row['state'], row['tests']) for (_, b), row in rows.items()}, {'other': ('PASS', 10), 'host': ('PASS', 7)})
        self.assertTrue(os.path.exists(self.path('far/10.3.1/host/matrix.log')))

    def test_failures(self):
        rows = self.rows(self.compiler('warns', '12.3.1'), self.compiler('breaks', '14.3.1'), self.compiler('bad-tests', '15.3.1'),
                         '--test', status=1)
        self.assertEqual({key: row['state'] for key, row in rows.items() if row['state'] == 'PASS'}, dict.fromkeys(
            (('12.3.1', 'base'), ('12.3.1', 'other')), 'PASS'))
        row = rows['12.3.1', 'child']                                       # a warning is a failure, and its tests do not run
            # 경고가 나면 실패로 보고 해당 테스트를 실행하지 않는다.
        self.assertEqual((row['warnings'], row['detail'], row['tests']), (1, 'b.c:1:1: warning: a new one', None))
        self.assertEqual(rows['14.3.1', 'base']['detail'], 'b.c:1:1: error: a bad one')
        row = rows['15.3.1', 'base']                                        # the second target runs after the first has failed
            # 첫 대상이 실패해도 두 번째 대상은 실행한다.
        self.assertEqual((row['tests'], row['failed']), (10, 4))
        self.assertIn('(Failed)', row['detail'])

    def test_warnings_of_every_tool(self):
        """The assembler and CMake write theirs in other ways than the compiler; that of a board with invented hardware is known."""
        rows = self.rows(self.compiler('good', '13.3.1'), self.compiler('as-warns', '14.3.1'), self.compiler('cmake-warns', '15.3.1'),
                         '--board', 'base', status=1)
        self.assertEqual({v: (row['state'], row['warnings'], row['detail']) for (v, _), row in rows.items()},
                         {'13.3.1': ('PASS', 0, ''), '14.3.1': ('FAIL', 1, 'b.S:3: Warning: value 0x1ffffffff truncated to 0xffffffff'),
                          '15.3.1': ('FAIL', 1, 'CMake Warning (dev) at x.cmake:4 (file):')})

    def test_wrong_calls(self):
        a = self.compiler('a', '15.3.1')
        for pattern, *args in (('no arm-none-eabi-gcc in there', 'cmake'), (r'are both 15\.3\.1', a, self.compiler('b', '15.3.1', '')),
                               ('no board "nosuch"', a, '--board', 'nosuch'), ('is this computer', a, '--board', 'sim')):
            self.expect(self.kw('matrix', *args), 2, pattern)

    def test_dry(self):
        lines = self.lines(self.kw('-n', 'matrix', self.compiler('old', '10.3.1'), '--board', 'base'))
        self.assertEqual(len(lines), 2)
        self.assertFalse(os.path.exists(self.path('build')))


if __name__ == '__main__':
    if sys.platform == 'win32':
        sys.exit(77)
    unittest.main()
