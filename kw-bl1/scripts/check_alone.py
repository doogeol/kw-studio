#!/usr/bin/env python3
"""Proves that this project needs nothing but its own folder.

  check_alone.py [--static] [--build PRESET ...] [--keep] [--root DIR]

First it reads every file: no path may leave the folder ("..", a link, an absolute path, the folder of one of the other two
boot projects).  Then it copies the folder, without build directories, into a new temporary directory, and configures,
builds and tests the presets there (default: host and ref_m0).  --static stops after the first part.

Where Ninja is missing the twin of the preset for Unix Makefiles is used.  A preset whose cross compiler is missing is
reported as "not built".  The tests of the copy run without the label "alone", which is the label of this check itself.
"""
import argparse
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile

SKIP = {'build', '.git', '__pycache__'}
# A path component "..": after a quote, a separator, a blank or a bracket, and before "/" or the end of a string.  Runs of
# them, also as separate arguments of os.path.join(), count together.  A range such as 0..35 is none.
# 경로 요소 ".."는 따옴표, 구분자, 공백 또는 괄호 뒤에 오고 "/" 또는 문자열 끝 바로 앞에 온다. 연속해서 나오면 os.path.join()의
# 별도 인수여도 함께 센다. 0..35 같은 범위는 해당하지 않는다.
UPWARDS = re.compile(r'''(?:^|(?<=[\s"'(/=}<]))\.\.(?:(?:/|["'],\s*["'])\.\.)*(?=[/"'])''', re.M)
ABSOLUTE = re.compile(r'''(?:^|(?<=[\s"'(=<`]))/(?:Users|home|root|opt|usr|etc|var|tmp|private|Volumes|Applications|mnt)/[^\s"'`)]*''',
                      re.M)
OTHERS = re.compile(r'\bkw-(?:rom|rtos)/')
STEP_SECONDS = 7200                     # wall clock of one step; generous, because the machine may be busy with other work
                                        # 단계 하나의 실제 경과 시간이다. 머신이 다른 작업으로 바쁠 수 있어 여유 있게 잡는다.


def files_of(root):
    for folder, folders, names in os.walk(root):
        folders[:] = sorted(d for d in folders if d not in SKIP)
        for name in sorted(names) + [d for d in folders if os.path.islink(os.path.join(folder, d))]:
            yield os.path.join(folder, name)


def check_paths(root):
    """(number of files, list of errors)."""
    errors, count = [], 0
    root = os.path.realpath(root)
    for full in files_of(root):
        path = os.path.relpath(full, root)
        count += 1
        if os.path.islink(full):
            target = os.path.realpath(full)
            if os.path.commonpath([root, target]) != root:
                errors.append('%s: a link to %s' % (path, target))
            continue
        with open(full, encoding='utf-8', errors='replace') as f:
            text = f.read()
        if text.startswith('#!'):       # the interpreter of a script is a tool, not a file of a project
                                        # 스크립트의 인터프리터는 도구이므로 프로젝트 파일로 취급하지 않는다.
            text = text[len(text.split('\n', 1)[0]):]
        depth = path.count(os.sep)
        for pattern, why in ((UPWARDS, 'leaves the folder'), (ABSOLUTE, 'is an absolute path'),
                             (OTHERS, 'belongs to another project')):
            for m in pattern.finditer(text):
                if pattern is not UPWARDS or m.group(0).count('..') > depth:
                    errors.append('%s:%d: %s %s' % (path, 1 + text.count('\n', 0, m.start()), m.group(0), why))
    return count, errors


def run(command, folder):
    """(exit code, output); a step that takes too long is ended with everything it has started."""
    drop = re.compile(r'(?:CMAKE_|CTEST_|KW_)|(?:CC|CXX|CFLAGS|LDFLAGS|CPATH|C_INCLUDE_PATH|PYTHONPATH|MAKEFLAGS|MAKELEVEL)$')
    env = {k: v for k, v in os.environ.items() if not drop.match(k)}
    p = subprocess.Popen(command, cwd=folder, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                         errors='replace', start_new_session=True)
    try:
        output = p.communicate(timeout=STEP_SECONDS)[0]
        return p.returncode, output
    except BaseException as e:
        os.killpg(p.pid, signal.SIGKILL)
        p.wait()
        if isinstance(e, subprocess.TimeoutExpired):
            return -1, 'no end after %d s' % STEP_SECONDS
        raise


def check_preset(copy, preset):
    """True if the preset builds and passes in the copy, or cannot be built for want of a compiler."""
    name = preset if shutil.which('ninja') or preset.endswith('-make') else preset + '-make'
    for command in (['cmake', '--preset', name], ['cmake', '--build', '--preset', name],
                    ['ctest', '--preset', name, '-LE', 'alone', '-j', '1', '--no-tests=error']):
        code, output = run(command, copy)
        if code:
            print('%s\ncheck_alone.py: "%s" failed in the copy' % (output, ' '.join(command)), file=sys.stderr)
            return False
        missing = re.search(r'not built: no \S+', output)
        if missing:
            print('%s: %s on this machine' % (name, missing.group(0)))
            return True
    print('%s: built, %s' % (name, re.search(r'\d+% tests passed.*', output).group(0)))
    return True


def main():
    p = argparse.ArgumentParser(description='Proves that this project needs nothing but its own folder.')
    p.add_argument('--root', default=os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    p.add_argument('--static', action='store_true', help='only read the files')
    p.add_argument('--build', action='append', metavar='PRESET', help='preset to build in the copy, may be repeated')
    p.add_argument('--keep', action='store_true', help='leave the copy where it is')
    a = p.parse_args()
    count, errors = check_paths(a.root)
    for e in errors:
        print('check_alone.py: ' + e, file=sys.stderr)
    print('%d files, %s' % (count, 'FAILED' if errors else 'no path leaves the folder'))
    if errors or a.static:
        return 1 if errors else 0
    top = tempfile.mkdtemp(prefix='bl1-alone-')
    try:
        copy = os.path.join(top, 'copy')
        shutil.copytree(a.root, copy, symlinks=True, ignore=lambda _, names: SKIP & set(names))
        return 0 if all([check_preset(copy, preset) for preset in a.build or ['host', 'ref_m0']]) else 1
    finally:
        if a.keep:
            print('the copy is in ' + top)
        else:
            shutil.rmtree(top, ignore_errors=True)


if __name__ == '__main__':
    sys.exit(main())
