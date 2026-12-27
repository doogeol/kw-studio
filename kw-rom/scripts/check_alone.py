#!/usr/bin/env python3
"""kw-rom: shows that this folder stands alone: it shares nothing with any other project and leads nowhere.

usage: check_alone.py [--paths-only] [--build PRESET ...]

(a) Reads every file of the folder. Refused are: a path that climbs out of the folder ("../" beyond the root, also as '..'
    in os.path.join), an absolute path of a computer, a symbolic link that leaves the folder, the environment as a source
    of build settings, and the name of the folder of one of the other two boot projects, except in the prose of a .md file.
(b) Copies the folder without build directories into a new temporary directory and there configures, builds and tests the
    presets (default: host and ref_m0) without the tests of the label "alone", which would start this program again.

Presets need Ninja; without Ninja their twins for Unix Makefiles are used. Exit code 0: alone. 1: not. 77: (b) could not run
because the cross compiler is missing."""
import argparse
import os
import re
import shutil
import sys
import tempfile

import runner
from runner import Failed, run

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CLIMB = re.compile(r'''\.\.(?:/|(?=["']))(?:["'\s,]*\.\.(?:/|(?=["'])))*''')
ABSOLUTE = re.compile(r'''(?<![\w.*})>/-])/(?:Users|home|opt|usr|private|Volumes|Applications|tmp|mnt|root|etc|var)/'''
                      r'''|\b[A-Z]:\\\\?[A-Z]''')
OTHERS = re.compile(r'\bkw[-_]?(?:bl1|rtos)\b', re.I)       # the folder names of the BL1 and of the firmware
                                                            # BL1과 펌웨어의 폴더 이름
SHEBANG = '#!/' + 'usr/bin/env python3'                     # the one absolute path allowed, in the first line
                                                            # 첫 줄에만 허용하는 유일한 절대 경로
ENVIRONMENT = re.compile(r'\$ENV\{')


def files(root):
    for folder, dirs, names in os.walk(root):
        top = os.path.samefile(folder, root)
        dirs[:] = sorted(d for d in dirs if d not in ('.git', '__pycache__') and not (top and d in ('build', 'release')))
        for name in sorted(names + [d for d in dirs if os.path.islink(os.path.join(folder, d))]):
            yield os.path.relpath(os.path.join(folder, name), root).replace(os.sep, '/')


def check_file(root, path):
    full = os.path.join(root, path)
    if os.path.islink(full):
        inside = os.path.realpath(full).startswith(os.path.realpath(root) + os.sep)
        return [] if inside else ['%s: a symbolic link out of the folder' % path]
    try:
        with open(full, encoding='utf-8') as f:
            lines = f.read().splitlines()
    except UnicodeDecodeError:
        return ['%s: not a text file: nobody can check it' % path]
    depth, prose, errors = path.count('/'), path.endswith('.md'), []
    for number, line in enumerate(lines, 1):
        if number == 1 and line == SHEBANG:
            continue
        for m in CLIMB.finditer(line):
            if m[0].count('..') > depth:
                errors.append('%s:%d: "%s" leaves the folder' % (path, number, m[0]))
        m = ABSOLUTE.search(line)
        if m:
            errors.append('%s:%d: absolute path "%s..."' % (path, number, m[0]))
        m = OTHERS.search(line)
        if m and (not prose or line[m.end():m.end() + 1] == '/'):
            errors.append('%s:%d: names another project: "%s"' % (path, number, m[0]))
        if ENVIRONMENT.search(line):
            errors.append('%s:%d: takes a setting from the environment' % (path, number))
    return errors


def check_paths(root):
    found = list(files(root))
    if 'CMakeLists.txt' not in found:
        return ['%s is not the folder of the project' % root]
    return [error for path in found for error in check_file(root, path)]


def check_build(presets):
    with tempfile.TemporaryDirectory(prefix='alone-') as tmp:
        copy = os.path.join(os.path.realpath(tmp), 'copy')
        runner.copy_project(ROOT, copy)
        for name in presets:
            preset = name if shutil.which('ninja') or name.endswith('-make') else name + '-make'
            run(['cmake', '--preset', preset], copy)
            run(['cmake', '--build', '--preset', preset, '-j', str(runner.JOBS)], copy, seconds=3600)
            output = run(['ctest', '--preset', preset, '-LE', 'alone', '-j', '1', '--no-tests=error'], copy, seconds=10800)
            summary = [line for line in output.splitlines() if 'tests passed' in line]
            print('check_alone.py: %s in %s: %s' % (preset, copy, summary[-1] if summary else 'passed'), flush=True)


def main():
    p = argparse.ArgumentParser(description='Shows that this folder shares nothing with any other project.')
    p.add_argument('--paths-only', action='store_true', help='part (a) alone')
    p.add_argument('--build', nargs='+', metavar='PRESET', default=['host', 'ref_m0'], help='presets for part (b)')
    a = p.parse_args()
    runner.stop_on_sigterm()
    errors = check_paths(ROOT)
    if errors:
        sys.exit('\n'.join('check_alone.py: ' + e for e in errors))
    print('check_alone.py: no path leaves the folder')
    if a.paths_only:
        return
    if not shutil.which('arm-none-eabi-gcc'):
        print('check_alone.py: arm-none-eabi-gcc is missing: the folder was not built alone')
        sys.exit(77)
    try:
        check_build(a.build)
    except (Failed, OSError) as error:
        sys.exit('check_alone.py: %s' % error)


if __name__ == '__main__':
    main()
