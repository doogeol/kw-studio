#!/usr/bin/env python3
"""Validate the active workflow, CLI arguments, immutable action pins and verified Arm archive."""
import hashlib
import os
import re
import shlex
import subprocess
import tarfile
import unittest
from unittest import mock

from tooltest import ROOT, ToolTest

from kwcli import boards, commands, run  # noqa: E402  (tooltest puts scripts/ on the path)

FOLDER = os.path.join(ROOT, 'ci', 'github')
WORKFLOW = os.path.join(os.path.dirname(ROOT), '.github', 'workflows', 'kw-rtos.yml')
SCRIPT = './ci/github/toolchain.sh'
QEMU = './ci/github/qemu16.sh'
BINARY = 'kw-rtos/build/kwqemu/build/qemu-system-arm'
KEY = re.compile(r'( *)(- )?([\w-]+):(?: +(.*))?$')
UPLOADED = ['kw-rtos/build/SIZES.md', 'kw-rtos/build/summary.json', 'kw-rtos/build/headroom.md',
            'kw-rtos/build/qemu16.log', 'kw-rtos/build/kwqemu/build/kw-configure.log']


def read(name):
    with open(WORKFLOW if name == 'kw-rtos.yml' else os.path.join(FOLDER, name), encoding='utf-8') as f:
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
        elif key == 'path' and value != BINARY:
            found.append(f'{number}: the paths stand one per line behind "path: |"')
        if key == 'run' and item:
            steps.append((number, value))
        if key == 'uses' and not re.fullmatch(r'[\w./-]+@[0-9a-f]{40}', value):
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
    if command in (SCRIPT, QEMU + ' prepare', QEMU + ' verify'):
        script = command.split()[0]
        return [] if os.access(os.path.join(tree, script), os.X_OK) else [f'{script} is no program of the tree']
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


# kw-rtos itself is also distributed without the containing kw-studio repository.
# kw-rtos 단독 배포에는 상위 kw-studio의 워크플로가 없다.
@unittest.skipUnless(os.path.isfile(WORKFLOW) or
                     any(os.path.isdir(os.path.join(os.path.dirname(ROOT), d)) for d in ('kw-rom', 'kw-bl1')),
                     'the workflow belongs to the parent kw-studio repository')
class Workflow(unittest.TestCase):
    def test_it_is_correct(self):
        found, steps, paths = problems(read('kw-rtos.yml'))
        self.assertEqual(found, [])
        self.assertEqual(steps[:2], [SCRIPT, QEMU + ' prepare'])
        self.assertEqual(steps[-1], QEMU + ' verify')
        self.assertEqual([shlex.split(s)[2] for s in steps[2:-1]], ['doctor', 'build', 'size', 'doc'])
        self.assertIn('python3 scripts/kw build qemu_m3_c16', steps)
        self.assertEqual(paths, UPLOADED)

    def test_the_uploaded_files_are_those_that_the_steps_write(self):
        _, steps, paths = problems(read('kw-rtos.yml'))
        outputs = [w[w.index('-o') + 1] for w in map(shlex.split, steps) if '-o' in w]
        self.assertEqual(outputs, ['build/SIZES.md'])
        self.assertIn('kw-rtos/build/summary.json', paths)
        self.assertIn('>build/headroom.md', read('qemu16.sh'))
        self.assertIn('| tee build/qemu16.log', read('qemu16.sh'))
        self.assertIn('set -euo pipefail', read('qemu16.sh'))
        for name in ('headroom.md', 'qemu16.log'):
            self.assertIn('kw-rtos/build/' + name, paths)

    def test_mistakes_are_found(self):
        text = read('kw-rtos.yml')
        for old, new, message in (
                ('scripts/kw doc --check', 'scripts/kw doc --fast', 'does not take this'),
                ('scripts/kw size', 'scripts/kwsize.py report', 'not a command of scripts/kw'),
                ('scripts/kw doctor --require qemu_m3_c16', 'scripts/kw doctor --require emu_m9', 'no board "emu_m9"'),
                (SCRIPT, './ci/github/tools.sh', 'not a command of scripts/kw'),
                ('          path: |\n            kw-rtos/build/SIZES.md\n', '          path: kw-rtos/build/SIZES.md\n', 'one per line'),
                ('SIZES.md\n            kw-rtos/build/summary', 'SIZES.md kw-rtos/build/summary', 'one path per line'),
                (re.search(r'checkout@[a-f0-9]{40}', text)[0], 'checkout@v4', '40 digits'),
                ('permissions: {contents: read}', 'permissions: {contents: write}', 'more than read'),
                ("'kw-rtos-${{ github.ref }}'", 'kw-rtos: ${{ github.ref }', 'quotes or brackets'),
                ('    timeout-minutes', '     timeout-minutes', 'indented by 5'),
                ('    timeout-minutes', '\ttimeout-minutes', 'a tab'),
                ('name: kw-rtos\non:', 'on:', '"name" stands 0 times')):
            with self.subTest(new):
                self.assertEqual(text.count(old), 1, old)
                self.assertIn(message, '\n'.join(problems(text.replace(old, new))[0]))

    def test_active_pr_and_main(self):
        text = read('kw-rtos.yml')
        self.assertIn('pull_request:', text)
        self.assertIn('push: {branches: [main]', text)
        self.assertIn('persist-credentials: false', text)
        self.assertIn(BINARY, text)
        for path in ('build/qemu-host.txt', 'scripts/kwqemu_build.py', 'third_party/qemu-kw-emu-m3/**'):
            self.assertIn('kw-rtos/' + path, text)
        self.assertNotIn('PIN-ME', text + read('toolchain.sh'))
        for case in ('planted_deadline', 'urgent_icount', 'urgent_mt', 'urgent_stall', 'urgent_noslice',
                     'app_native_mt', 'stress_native_mt', 'planted_atomic', 'planted_no_lock', 'planted', 'fan_mt'):
            self.assertIn(case, read('qemu16.sh'))
        self.assertIn('--no-tests=error', read('qemu16.sh'))
        subprocess.run(['bash', '-n', os.path.join(ROOT, QEMU)], check=True)


class Verification(unittest.TestCase):
    def test_host_scheduler_suite_is_also_cross_built(self):
        script = read('qemu16.sh')
        binary = script.index('export KW_QEMU_SMP')
        config = script.index('-DKW_BOARD=qemu_m3\n')
        build = script.index('--target kern_suite_sched')
        execute = script.index("-R '^qemu[.]kern_suite_sched$'")
        self.assertLess(binary, config)
        self.assertLess(config, build)
        self.assertLess(build, execute)
        self.assertIn('qemu[.]kern_suite_sched +[.]+ +Passed', script[execute:])

    def test_driver_stack_uses_both_boards_and_rejects_skips(self):
        script = read('qemu16.sh')
        self.assertIn('for model in emu_m0 emu_m3; do', script)
        section = script.split('for model in emu_m0 emu_m3; do', 1)[1].split('\ndone', 1)[0]
        self.assertIn('-DKW_BOARD="$model"', section)
        self.assertIn('--target kern_stub drv_1 drv_2 drv_dma', section)
        self.assertIn("-R '^emu[.]drv_(1|2|dma|planted)$'", section)
        self.assertIn('--no-tests=error', section)
        self.assertIn('for image in drv_1 drv_2 drv_dma drv_planted; do', section)
        self.assertIn('emu[.]${image} +[.]+ +Passed', section)

    def test_current_firmware_is_built_first(self):
        script = read('qemu16.sh')
        build = script.index('cmake --build "$board"')
        self.assertLess(build, script.index('scripts/kwsize.py headroom'))
        vectors = script.index('check_smp_vectors.py')
        self.assertLess(build, vectors)
        self.assertLess(vectors, script.index('ctest --test-dir'))
        self.assertLess(build, script.index('ctest --test-dir'))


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
        pins = re.findall(r'^sha256=([a-f0-9]{64})$', text, re.M)
        self.assertEqual(len(pins), 1)
        script = self.write('toolchain.sh', text.replace(pins[0], digits or hashlib.sha256(data).hexdigest()))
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


if __name__ == '__main__':
    unittest.main()
