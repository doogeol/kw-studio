#!/usr/bin/env python3
"""cmake/subdirs.cmake: directories and files that are found without an edit of a shared list, in a small project."""
import os
import shutil
import sys
import unittest

from tooltest import ROOT, ToolTest

sys.path.insert(0, os.path.join(ROOT, 'tests', 'devicetree'))
import dt_run                                                                                           # noqa: E402

PROJECT = f'''cmake_minimum_required(VERSION 3.20)
project(lists NONE)
include({ROOT}/cmake/subdirs.cmake)
%s
get_property(seen GLOBAL PROPERTY SEEN)
file(WRITE ${{CMAKE_BINARY_DIR}}/seen.txt "${{seen}}")
add_custom_target(nothing ALL)
'''
# Leaves a variable behind and reports what it finds of the one before.
# 변수 하나를 남기고 앞선 변수에서 확인한 내용을 보고한다.
SEE = 'set_property(GLOBAL APPEND PROPERTY SEEN "%s:${common}:${CMAKE_CURRENT_SOURCE_DIR}")\nset(common %s)\n'


class Lists(ToolTest):
    def configure(self):
        dt_run.must(['cmake', '-G', 'Unix Makefiles', '-S', self.path('src'), '-B', self.path('build')])
        return self.seen()

    def seen(self):
        with open(self.path('build/seen.txt'), encoding='utf-8') as f:
            return [x.replace(os.path.realpath(self.path('src')), '').replace(self.path('src'), '') for x in f.read().split(';') if x]

    def test_files(self):
        self.write('src/CMakeLists.txt', PROJECT % 'kw_include_lists()')
        self.write('src/b.cmake', SEE % ('b', 'b'))
        self.write('src/a.cmake', SEE % ('a', 'a'))
        self.write('src/shared.inc', 'message(FATAL_ERROR "only for those that include it")\n')
        self.assertEqual(self.configure(), ['a::', 'b::'])      # sorted, each in its directory, without the variable of the other
                                                                # 정렬된 순서로 각기 자기 디렉터리에서 처리하며 다른 쪽 변수는
                                                                # 없다.
        self.write('src/c.cmake', 'include(${CMAKE_CURRENT_SOURCE_DIR}/d.inc)\n' + SEE % ('c', 'c'))
        self.write('src/d.inc', 'set(common of_d)\n')
        dt_run.must(['cmake', '--build', self.path('build')])   # a new file is found without a configure run by hand
                                                                # 수동으로 다시 구성하지 않아도 새 파일을 찾는다.
        self.assertEqual(self.seen(), ['a::', 'b::', 'c:of_d:'])

    def test_no_file(self):
        self.write('src/CMakeLists.txt', PROJECT % 'kw_include_lists()')
        self.assertEqual(self.configure(), [])

    def test_directories(self):
        self.write('src/CMakeLists.txt', PROJECT % 'kw_add_subdirectories(SKIP y)')
        for name in ('z', 'x', 'y'):
            self.write(f'src/{name}/CMakeLists.txt', f'include({ROOT}/cmake/subdirs.cmake)\nkw_include_lists()\n')
            self.write(f'src/{name}/one.cmake', SEE % (name, name))
        self.write('src/empty/readme.txt', '')
        self.assertEqual(self.configure(), ['x::/x', 'z::/z'])


if __name__ == '__main__':
    if not shutil.which('cmake') or not shutil.which('make'):
        print('skipped: no cmake or no make')
        sys.exit(77)
    unittest.main()
