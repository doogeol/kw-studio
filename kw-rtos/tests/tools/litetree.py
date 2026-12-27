"""For the tool tests that build: a copy of the tree without its samples and tests, and an application without an image of its own.
Both configure in seconds. The host tree of the copy has the tests that a test puts into it, and those of the extra roots."""
import glob
import os
import re
import shutil
import sys
import unittest

from kwtree import environment, kw
from tooltest import ROOT, ToolTest

JOBS = '2'
APP = '''cmake_minimum_required(VERSION 3.21)
find_package(KwRtos REQUIRED HINTS $ENV{KW_ROOT})
project(ports LANGUAGES C ASM)
'''


def need(*tools):
    """Ends the file with the status for "skipped" if one of the programs is missing."""
    missing = [t for t in tools if not shutil.which(t)]
    if missing:
        print('skipped: no ' + ', '.join(missing))
        sys.exit(77)


def copy(target):
    """The tree as target, without build trees and with empty lists of samples and tests."""
    drop = shutil.ignore_patterns('__pycache__', '.git')

    def ignore(folder, names):
        top = os.path.relpath(folder, ROOT)
        out = set(drop(folder, names))
        if top == '.':
            out |= {n for n in names if n in ('build', 'samples')}
        elif top == 'tests':
            out |= {n for n in names if n not in ('harness', 'models', 'port', 'CMakeLists.txt')}
        elif top == os.path.join('tests', 'models'):
            out |= {'CMakeLists.txt'}
        return out
    shutil.copytree(ROOT, target, ignore=ignore)
    for name in ('samples', 'tests/build', 'tests/doc', 'tests/target', 'tests/target/qemu'):
        os.makedirs(os.path.join(target, name))
        with open(os.path.join(target, name, 'CMakeLists.txt'), 'w', encoding='utf-8'):
            pass
    os.makedirs(os.path.join(target, 'tests', 'drivers'))
    for name in ('CMakeLists.txt', 'planted.inc'):                          # tests/port includes the second one
        # tests/port가 두 번째 파일을 포함한다.
        shutil.copy(os.path.join(ROOT, 'tests', 'drivers', name), os.path.join(target, 'tests', 'drivers'))
    for path in glob.glob(os.path.join(glob.escape(target), 'boards', '*', 'budgets.conf')):     # no lines for images that are not there
        # 존재하지 않는 이미지의 줄은 없다.
        with open(path, encoding='utf-8') as f:
            lines = [line for line in f if re.match('image:|module:[*]', line)]
        with open(path, 'w', encoding='utf-8') as f:
            f.writelines(lines)
    return target


class LiteTest(ToolTest):
    """self.top: the scratch directory. self.kw(): kw of this tree; every build with two jobs."""

    def setUp(self):
        super().setUp()
        self.top = os.path.realpath(self.dir.name)

    def at(self, *names):
        return os.path.join(self.top, *names)

    def kw(self, *args, status=None, text='', **more):
        r = kw(*args, env=environment(CMAKE_BUILD_PARALLEL_LEVEL=JOBS), **more)
        self.assertNotIn('Traceback', r.stderr)
        if status is not None:
            self.expect(r, status, text)
        return r

    def app(self, name='app'):
        """The application without an image."""
        self.write(f'{name}/CMakeLists.txt', APP)
        return self.at(name)


main = unittest.main
