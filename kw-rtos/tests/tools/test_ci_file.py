#!/usr/bin/env python3
"""The workflow of continuous integration (ci/github/kw-rtos.yml): written, not enabled. Its shape, by a reader of lines (there is
no YAML library here); every step is a command that scripts/kw knows; ci/github/toolchain.sh against a stand-in for curl.
Prints what is to do before the file may be enabled."""
import hashlib
import os
import re
import shlex
import subprocess
import sys
import tarfile
import unittest
from unittest import mock

from tooltest import ROOT, ToolTest

from kwcli import boards, commands, run  # noqa: E402  (tooltest puts scripts/ on the path)

FOLDER = os.path.join(ROOT, 'ci', 'github')
SCRIPT = './ci/github/toolchain.sh'                 # the one step that is no command of the table
                                                    # 테이블의 명령에 해당하지 않는 유일한 단계
KEY = re.compile(r'( *)(- )?([\w-]+):(?: +(.*))?$')
UPLOADED = ['kw-rtos/build/SIZES.md', 'kw-rtos/build/summary.json', 'kw-rtos/build/release']


def read(name):
    with open(os.path.join(FOLDER, name), encoding='utf-8') as f:
        return f.read()


def without_comment(line):
    """A comment begins at a # that is the first character or follows a blank."""
    return re.sub(r'(^|\s+)#.*$', '', line)


def closed(value):
    """Brackets in pairs and quotes closed, on one line."""
    bare = re.sub(r"'[^']*'", '', value)
    depth = 0
    for c in bare:
        depth += {'{': 1, '[': 1, '}': -1, ']': -1}.get(c, 0)
        if depth < 0:
            return False
    return depth == 0 and "'" not in bare


def problems(text, tree=ROOT):
    """What is wrong with a workflow, one line each."""
    found, steps, block, levels, paths, top = [], [], None, [0], [], []
    for number, line in enumerate(text.split('\n'), 1):
        line = without_comment(line)
        if '\t' in line:
            found.append(f'{number}: a tab')
        if not line.strip():
            continue
        depth = len(line) - len(line.lstrip(' '))
        if block is not None and depth > block:             # the lines of "path: |"
                                                            # "path: |" 아래의 줄들
            if ' ' in line.strip():
                found.append(f'{number}: one path per line: {line.strip()}')
            paths.append(line.strip())
            continue
        block = None
        m = KEY.match(line)
        if not m:
            found.append(f'{number}: not "key: value": {line.strip()}')
            continue
        blanks, item, key, value = m.groups()
        value = value or ''
        while levels[-1] > depth:
            levels.pop()
        if depth > levels[-1]:
            levels.append(depth)
        if depth % 2 or depth != levels[-1]:
            found.append(f'{number}: indented by {depth}')
        if item:
            levels.append(depth + 2)
        if depth == 0:
            top.append(key)
        if not value.startswith("'") and ': ' in re.sub(r'\{.*\}', '', value) or not closed(value):
            found.append(f'{number}: this value needs quotes or brackets: {value}')
        if value == '|':
            block = depth
        elif key == 'path':
            found.append(f'{number}: the paths stand one per line behind "path: |"')
        if key == 'run' and item:
            steps.append((number, value))
        if key == 'uses' and not re.fullmatch(r'[\w./-]+@([0-9a-f]{40}|PIN-ME-40-hex-commit-id)', value):
            found.append(f'{number}: an action is named by the 40 digits of its commit: {value}')
    for key in ('name', 'on', 'permissions', 'jobs'):
        if top.count(key) != 1:
            found.append(f'"{key}" stands {top.count(key)} times at the top')
    if 'permissions: {contents: read}' not in text:
        found.append('the job may do more than read')
    if not steps:
        found.append('no step runs anything')
    for number, command in steps:
        found += [f'{number}: {x}' for x in command_problems(command, tree)]
    return found, [c for _, c in steps], paths


def command_problems(command, tree):
    if command == SCRIPT:
        return [] if os.access(os.path.join(tree, SCRIPT), os.X_OK) else [f'{SCRIPT} is no program of the tree']
    words = shlex.split(command)
    if words[:2] != ['python3', 'scripts/kw']:
        return [f'not a command of scripts/kw: {command}']
    try:
        with mock.patch('sys.stderr'), mock.patch('sys.stdout'):
            a = commands.parse(words[2:])
    except SystemExit:
        return [f'scripts/kw does not take this: {command}']
    if not a.chosen.function():
        return [f'not built yet: {command}']
    named = [*(a.board if isinstance(getattr(a, 'board', None), list) else []), *((getattr(a, 'require', None) or '').split(','))]
    known = boards.load(run.Context(tree))
    return [f'no board "{b}"' for b in named if b and b not in known]


class Workflow(unittest.TestCase):
    def test_it_is_correct(self):
        found, steps, paths = problems(read('kw-rtos.yml'))
        self.assertEqual(found, [])
        self.assertEqual(steps[0], SCRIPT)
        self.assertEqual([shlex.split(s)[2] for s in steps[1:]], ['doctor', 'check', 'build', 'size', 'doc', 'release'])
        self.assertEqual(paths, UPLOADED)

    def test_the_uploaded_files_are_those_that_the_steps_write(self):
        _, steps, paths = problems(read('kw-rtos.yml'))
        outputs = [w[w.index('-o') + 1] for w in map(shlex.split, steps) if '-o' in w]
        self.assertEqual(sorted(paths), sorted(['kw-rtos/' + o for o in outputs] + ['kw-rtos/build/summary.json']))

    def test_mistakes_are_found(self):
        text = read('kw-rtos.yml')
        for old, new, message in (
                ('scripts/kw check --quick', 'scripts/kw check --fast', 'does not take this'),
                ('scripts/kw size', 'scripts/kwsize.py report', 'not a command of scripts/kw'),
                ('scripts/kw doctor --require emu_m0', 'scripts/kw doctor --require emu_m9', 'no board "emu_m9"'),
                ('release emu_m0 --image smp_demo --image-version 1', 'release emu_m0 --image smp_demo', 'does not take this'),
                (SCRIPT, './ci/github/tools.sh', 'not a command of scripts/kw'),
                ('          path: |\n            kw-rtos/build/SIZES.md\n', '          path: kw-rtos/build/SIZES.md\n', 'one per line'),
                ('SIZES.md\n            kw-rtos/build/summary', 'SIZES.md kw-rtos/build/summary', 'one path per line'),
                ('checkout@PIN-ME-40-hex-commit-id', 'checkout@v4', '40 digits'),
                ('permissions: {contents: read}', 'permissions: {contents: write}', 'more than read'),
                ("'kw-rtos-${{ github.ref }}'", 'kw-rtos: ${{ github.ref }', 'quotes or brackets'),
                ('    timeout-minutes', '     timeout-minutes', 'indented by 5'),
                ('    timeout-minutes', '\ttimeout-minutes', 'a tab'),
                ('name: kw-rtos\non:', 'on:', '"name" stands 0 times')):
            with self.subTest(new):
                self.assertEqual(text.count(old), 1, old)
                self.assertIn(message, '\n'.join(problems(text.replace(old, new))[0]))

    def test_it_is_not_enabled(self):
        """Neither here nor, by a copy with marks left in it, at the top of the repository."""
        for top in (ROOT, os.path.dirname(ROOT)):
            copy = os.path.join(top, '.github', 'workflows', 'kw-rtos.yml')
            if os.path.exists(copy):
                with open(copy, encoding='utf-8') as f:
                    self.assertNotIn('PIN-ME', without_comment_lines(f.read()), copy)
        self.assertTrue(read('kw-rtos.yml').startswith('# NOT ACTIVE'))


def without_comment_lines(text):
    return '\n'.join(map(without_comment, text.split('\n')))


class Toolchain(ToolTest):
    def fetch(self, digits=None, damaged=False):
        """Runs a copy of the script with the hash filled in and a curl that finds the archive on this disk."""
        gcc = self.write('in/toolchain/bin/arm-none-eabi-gcc', '#!/bin/sh\necho "gcc 13.3.1"\n')
        os.chmod(gcc, 0o755)
        archive = self.path('archive')
        with tarfile.open(archive, 'w') as tar:
            tar.add(self.path('in/toolchain'), 'toolchain')
        with open(archive, 'rb') as f:
            data = f.read()
        text = read('toolchain.sh')
        self.assertEqual(text.count('PIN-ME-64-hex-digits'), 1)
        script = self.write('toolchain.sh', text.replace('PIN-ME-64-hex-digits', digits or hashlib.sha256(data).hexdigest()))
        if damaged:
            self.write('archive', data + b'x')
        os.chmod(self.write('bin/curl', f'#!/bin/sh\necho "$@" >>"{self.path("calls")}"\n'
                                        'while [ "$1" != -o ]; do shift; done\n' f'cp "{archive}" "$2"\n'), 0o755)
        env = {**os.environ, 'PATH': self.path('bin') + os.pathsep + os.environ['PATH'], 'RUNNER_TEMP': self.path('temp'),
               'GITHUB_PATH': self.path('github_path')}
        return subprocess.run(['sh', script], env=env, capture_output=True, text=True, timeout=300)

    def test_fetched(self):
        self.expect(self.fetch(), 0, 'gcc 13.3.1')
        with open(self.path('github_path')) as f:
            self.assertEqual(f.read(), self.path('temp/toolchain/bin') + '\n')
        self.assertFalse(os.path.exists(self.path('temp/toolchain/archive')))
        with open(self.path('calls')) as f:
            self.assertRegex(f.read(), r"--proto =https .* https://developer\.arm\.com/\S+/arm-gnu-toolchain-13\.3\.rel1-x86_64-arm-none-eabi\.tar\.xz$")

    def test_wrong_archive(self):
        self.expect(self.fetch(damaged=True), 1, 'has the SHA-256 .* expected')
        self.assertFalse(os.path.exists(self.path('github_path')))
        self.assertEqual(os.listdir(self.path('temp/toolchain')), [])

    def test_nothing_is_fetched_without_a_hash(self):
        self.expect(self.fetch(digits='PIN-ME-64-hex-digits'), 2, 'is not filled in')
        self.assertFalse(os.path.exists(self.path('calls')))


def marks():
    """[(file, line, text)] of every PIN-ME that is not in a comment."""
    return [(name, n, line.strip()) for name in ('kw-rtos.yml', 'toolchain.sh')
            for n, line in enumerate(read(name).split('\n'), 1) if 'PIN-ME' in without_comment(line)]


if __name__ == '__main__':
    for _name, _number, _line in marks():
        print(f'to do before enabling: ci/github/{_name}:{_number}: {_line}')
    sys.stdout.flush()
    unittest.main()
