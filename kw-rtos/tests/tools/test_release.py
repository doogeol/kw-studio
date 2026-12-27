#!/usr/bin/env python3
"""kw release (scripts/kwcli/release.py). Most cases work on small repositories with a stand-in for kwbuild.py
(data/release_kwbuild.py); the class Real builds an application with a module from a copy of this tree."""
import hashlib
import io
import json
import os
import shutil
import subprocess
import sys
import tarfile
import unittest
from unittest import mock

from kwtree import environment, kw
from tooltest import ROOT, ToolTest

import kwimg  # noqa: E402  (tooltest puts scripts/ on the path)
from kwcli import ident, release, run  # noqa: E402

DATA = os.path.join(ROOT, 'tests', 'tools', 'data')
GIT = {'GIT_AUTHOR_NAME': 'a', 'GIT_AUTHOR_EMAIL': 'a@example.com', 'GIT_COMMITTER_NAME': 'a', 'GIT_COMMITTER_EMAIL': 'a@example.com',
       'GIT_AUTHOR_DATE': '1766540000 +0000', 'GIT_COMMITTER_DATE': '1766540000 +0000', 'GIT_CONFIG_GLOBAL': os.devnull,
       'GIT_CONFIG_SYSTEM': os.devnull}
PORT = '''

def check(ctx, a):                                  # the real one builds an image
    bad = int('port' in os.environ['RELEASE_PLANT'].split())
    with open(os.path.join(ctx.tree(a.board), 'port-check.json'), 'w', encoding='utf-8') as f:
        json.dump({'counts': {'DONE': 41, 'MISSING': bad, 'PLACEHOLDER': 7, 'SKIP': 0}, 'file': os.path.join(ctx.root, 'x')}, f)
    return bad
'''
HOOK = '''import os, sys
signed, sig, size, wrong = sys.argv[1], sys.argv[2], int(sys.argv[3]), len(sys.argv) > 4
with open(os.environ['SIGNED_COPY'], 'wb') as f:
    f.write(open(signed, 'rb').read())
with open(sig, 'wb') as f:
    f.write((bytes((7, 0, size - 4, 0)) + b'S' * size)[:size - wrong])
'''
CMAKE = '''#!/bin/sh
case "$1" in
--version) echo "cmake version 3.30.1" ;;
--build) echo "$RELEASE_TESTS"; exit ${RELEASE_TESTS_STATUS:-0} ;;
esac
'''
CC = '''#!/bin/sh
case "$1" in
--version) echo "cc (test) 13.3.1" ;;
-print-prog-name=*) echo "$0" ;;
esac
'''


def git(folder, *args):
    r = subprocess.run(['git', '-C', folder, *args], env={**os.environ, **GIT}, capture_output=True, text=True, timeout=300)
    if r.returncode:
        raise AssertionError(r.stdout + r.stderr)
    return r.stdout


def tree_of(folder):
    found = {}
    for here, _, files in os.walk(folder):
        for name in files:
            with open(os.path.join(here, name), 'rb') as f:
                found[os.path.relpath(os.path.join(here, name), folder)] = f.read()
    return found


class ReleaseInputs(ToolTest):
    def test_head_is_read_once(self):
        """Somebody may commit during a release: files, date, name and notes are those of the commit in the manifest."""
        calls = []

        def capture(cmd, limit=None):
            what, *rest = cmd[3:]
            calls.append(cmd[3:])
            if what == 'archive':
                with tarfile.open(rest[-2], 'w'):
                    pass
            return 0, {'rev-parse': '1' * 40, 'show': '5', 'describe': 'kw-rtos-1'}.get(what, '')

        with mock.patch.object(release, 'capture', capture), mock.patch.object(release.shutil, 'which', return_value='git'):
            source = release.Source(self.dir.name, 'tree')
            source.export(self.path('tree'))
            source.notes()
        self.assertEqual([call for call in calls[2:] if 'HEAD' in ' '.join(call)], [])
        self.assertEqual([call[0] for call in calls[2:]], ['show', 'describe', '--no-optional-locks', 'archive', 'describe', 'log'])

    def test_damaged_image_with_intact_identity(self):
        from types import SimpleNamespace
        from test_xfer_host import image
        data = image(11, 'B')
        args, sources = SimpleNamespace(image_version=11), [SimpleNamespace(commit='0' * 40)]
        header, build_id = release.check_identity('app.img', args, sources, False, data)
        self.assertEqual((header.version, build_id), (11, '42' * 20))
        for broken in (data[:100], data[:-1], data + bytes(1), data[:5000] + b'x' + data[5001:]):
            with self.subTest(size=len(broken)), self.assertRaisesRegex(run.Stop, 'no loader would take it'):
                release.check_identity('app.img', args, sources, False, broken)
        with self.assertRaisesRegex(run.Stop, 'the image says version 8'):
            release.check_identity('app.img', args, sources, False, image(8, 'B'))


@unittest.skipUnless(shutil.which('git'), 'needs git')
class Release(ToolTest):
    def setUp(self):
        super().setUp()
        self.top = os.path.realpath(self.dir.name)
        for tool, text in (('bin/cmake', CMAKE), ('toolchain/bin/cc', CC)):
            os.chmod(self.write(tool, text), 0o755)
        self.hook = self.write('hook.py', HOOK)
        self.write('home/x', '')
        self.log = self.path('calls')
        self.tree = self.make_tree('repo')

    def make_tree(self, name):
        """A repository <name> with a small tree in its directory kw-rtos. Returns the tree."""
        tree = os.path.join(self.top, name, 'kw-rtos')
        for part in ('scripts', 'include/kw', 'cmake'):
            shutil.copytree(os.path.join(ROOT, part), os.path.join(tree, part), ignore=shutil.ignore_patterns('__pycache__'))
        with open(os.path.join(tree, 'scripts', 'kwcli', 'port.py'), 'a', encoding='utf-8') as f:
            f.write(PORT)
        shutil.copy(os.path.join(DATA, 'release_kwbuild.py'), os.path.join(tree, 'scripts', 'kwbuild.py'))
        for board, text in (('base', 'set(KW_SOC one)\nset(KW_CPU_DEFAULT cortex-m0)\n'), ('alike', 'set(KW_BOARD_BASE base)\n'),
                            ('other', 'set(KW_BOARD_BASE alike)\n'), ('alone', 'set(KW_SOC one)\nset(KW_CPU_DEFAULT cortex-m0)\n'),
                            ('sim', 'set(KW_SOC one)\nset(KW_CPU_DEFAULT host)\n')):
            self.write(f'{name}/kw-rtos/boards/{board}/board.cmake', text)
        self.write(f'{name}/kw-rtos/soc/one/soc.cmake', '')
        self.write(f'{name}/kw-rtos/lib/text.c', 'one')
        self.write(f'{name}/.gitignore', 'build/\n')
        git(os.path.dirname(tree), 'init', '-q')
        self.commit(tree, 'first subject')
        return tree

    def commit(self, tree, subject):
        git(tree, 'add', '-A')
        git(tree, 'commit', '-q', '-m', subject)

    def release(self, *args, tree=None, plant='', tests='100% tests passed, 0 tests failed out of 7', before=(), **env):
        path = os.pathsep.join((self.path('bin'), os.environ['PATH']))
        return kw(*before, 'release', *args, cwd=tree or self.tree, env=environment(
            PATH=path, HOME=os.path.join(self.top, 'home'), RELEASE_TOOLS=os.path.join(ROOT, 'tests', 'tools'), RELEASE_LOG=self.log,
            RELEASE_PLANT=plant, RELEASE_TESTS=tests, RELEASE_CC=self.path('toolchain/bin/cc'), PYTHONDONTWRITEBYTECODE='1',
            SIGNED_COPY=self.path('signed'), **env))

    def good(self, *args, out='out', **more):
        """The files of a release that has to succeed."""
        out = self.path(out)
        self.expect(self.release(*args, '-o', out, **more), 0)
        files = tree_of(out)
        manifest = json.loads(files['manifest.json'])
        listed = dict(reversed(line.split('  ')) for line in files['SHA256SUMS'].decode().splitlines())
        self.assertEqual(listed, {n: hashlib.sha256(d).hexdigest() for n, d in files.items() if n != 'SHA256SUMS'})
        self.assertEqual(manifest['files'], {n: {'sha256': hashlib.sha256(d).hexdigest(), 'bytes': len(d)} for n, d in files.items()
                                             if n not in ('SHA256SUMS', 'manifest.json')})
        for row in manifest['boards']:
            for name in [n for i in row['images'] for n in i['files'].values()] + [m['file'] for m in row['modules']]:
                self.assertIn(name, files)
        return manifest, files

    def refused(self, text, *args, status=1, **more):
        self.expect(self.release(*args, '-o', self.path('refused/out'), **more), status, text)
        self.assertEqual(tree_of(self.path('refused')), {})

    def calls(self):
        with open(self.log) as f:
            return [json.loads(line) for line in f]

    ONE = ('base', '--image', 'app', '--image-version', '7')

    def test_what_a_release_holds(self):
        manifest, files = self.good(*self.ONE, '-j', '2')
        self.assertEqual(sorted(files), ['NOTES.md', 'SHA256SUMS', 'SIZES.md', 'base/app-sdk.tar.gz', 'base/app.autoconf.h', 'base/app.bin',
                                         'base/app.devicetree.json', 'base/app.elf', 'base/app.img', 'base/app.map', 'base/port-check.json', 'manifest.json'])
        commit = git(self.tree, 'rev-parse', 'HEAD').strip()
        self.assertEqual(manifest['source'], {'commit': commit, 'describe': commit[:12], 'dirty': False, 'epoch': 1766540000})
        self.assertEqual((manifest['format'], manifest['project'], manifest['command']),
                         (1, 'kw-rtos', 'kw release base --image-version 7 --image app'))
        self.assertEqual(manifest['checks'], {'host_tests': 'passed 7 of 7', 'reproducible': True,
                                              'port_check': {'base': 'DONE 41, PLACEHOLDER 7'}})
        self.assertEqual((manifest['toolchain']['cc'], manifest['toolchain']['cmake']), ('cc (test) 13.3.1', '3.30.1'))
        self.assertEqual(manifest['toolchain']['cc_sha256'], hashlib.sha256(CC.encode()).hexdigest())
        self.assertEqual(set(manifest['toolchain']), {'cc', 'cc_sha256', 'ld', 'cmake', 'python'})     # what the format says
            # 형식에 명시된 내용
        self.assertEqual(set(manifest), {'format', 'project', 'kw_version', 'command', 'source', 'toolchain', 'checks', 'boards', 'files'})
        board, = manifest['boards']
        image, = board.pop('images')
        self.assertEqual(board, {'board': 'base', 'chain': ['base'], 'soc_chain': ['one'], 'cpu': 'cortex-m0', 'placeholder': False, 'modules': []})
        header = kwimg.Header(files['base/app.img'])
        self.assertEqual((image['version'], image['min_bl1'], image['min_rom'], image['cpu_kind']), (7, 5, 0, header.cpu))
        self.assertEqual(image['load'], {'addr': '0x10000000', 'bytes': header.payload_size})
        self.assertEqual(image['runs_on'], [{'chip': '0x0001', 'board': '0x0002'}, {'chip': '0x0001', 'board': '0x0003'}])
        self.assertEqual(image['build_id'], bytes(range(20)).hex())
        self.assertEqual(sorted(image['sizes']), ['bss', 'code', 'data', 'noinit', 'rodata', 'stacks'])
        self.assertEqual(files['base/app.map'], b'LOAD <sources>/kw-rtos/build/x.obj\nLOAD <toolchain>/bin/../lib/libgcc.a\n')
        self.assertIn('first subject', files['NOTES.md'].decode())
        self.assertIn('| base ', files['SIZES.md'].decode())
        self.assertTrue(files['manifest.json'].endswith(b'}\n'))
        one, two = self.calls()
        self.assertEqual(one['args'], two['args'])
        self.assertNotEqual(len(one['source']), len(two['source']))
        text = ' '.join(one['args'])
        for part in ('--boards base --require-all --target app ', '-D KW_CFG_BOOT_VERSION=7', '-D KW_CFG_IMAGE_INFO=1',
                     '-D KW_ALLOW_PLACEHOLDER=OFF', '-j 2'):
            self.assertIn(part, text)
        for name, value in (('LC_ALL', 'C'), ('TZ', 'UTC'), ('SOURCE_DATE_EPOCH', '1766540000'), ('KW_SOURCE_ID', commit), ('KW_SOURCE_FLAGS', '0')):
            self.assertEqual(one['env'][name], value)

    def test_same_files_from_two_repositories(self):
        """Nothing tells where, when or by which program the files were made."""
        self.write('notes', 'by hand\n')
        _, one = self.good(*self.ONE, '--notes', self.path('notes'))
        far = self.make_tree('another/place/of/the/repository')
        _, two = self.good(*self.ONE, '--notes', self.path('notes'), out='far/out2', tree=far)
        self.assertEqual(one, two)
        self.assertEqual(one['NOTES.md'], b'by hand\n')
        for name, data in one.items():
            self.assertNotIn(self.top.encode(), data, name)

    def test_sdk(self):
        _, files = self.good(*self.ONE, '--skip-tests')
        data = files['base/app-sdk.tar.gz']
        self.assertEqual(data[4:8], bytes(4))                               # no time in the header of gzip, no file name
            # gzip 헤더에 시각과 파일 이름을 넣지 않는다.
        self.assertEqual(data[3], 0)
        with tarfile.open(fileobj=io.BytesIO(data)) as tar:
            found = [(m.name, m.uid, m.uname, m.mtime, m.mode) for m in tar]
        self.assertEqual(found, [(f'app-sdk/{n}', 0, '', 1766540000, 0o644) for n in ('exports.keys', 'include/kw/x.h')])

    def test_wrong_call(self):
        for args, text in ((('base', '--image', 'app'), '--image-version'),
                           (('base', '--image-version', '7'), 'name the images'),
                           (('base', '--image', 'app', '--image-version', '0'), '1 to 4294967295'),
                           (('base', '--image', 'app', '--image-version', '4294967296'), '1 to 4294967295'),
                           (('base', '--image', '../app', '--image-version', '1'), 'not the name of an image'),
                           (('nothing', '--image', 'app', '--image-version', '1'), 'no board "nothing"'),
                           (('sim', '--image', 'app', '--image-version', '1'), 'is this computer'),
                           ((*self.ONE, '--sign-cmd', 'x {signed} {sig}'), 'belong together'),
                           ((*self.ONE, '--sig-size', '8'), 'belong together'),
                           ((*self.ONE, '--sign-cmd', 'x {signed}', '--sig-size', '8'), 'needs {signed}'),
                           ((*self.ONE, '--sign-cmd', 'x {signed} {sig}', '--sig-size', '4097'), 'at most 4096'),
                           ((*self.ONE, '--notes', self.path('no file')), '--notes')):
            with self.subTest(args):
                self.refused(text, *args, status=2)
        self.assertFalse(os.path.exists(self.log))

    def test_changes_that_are_in_no_commit(self):
        self.write('repo/kw-rtos/lib/text.c', 'two')
        self.write('repo/kw-rtos/lib/new.c', '')
        self.refused(r'changes that are in no commit .* M kw-rtos/lib/text.c kw-rtos: \?\? kw-rtos/lib/new.c', *self.ONE)
        self.assertFalse(os.path.exists(self.log))
        self.refused(r'version 7, source [0-9a-f]{8}, flags 0x0: not what is released', *self.ONE, '--allow-dirty', plant='clean')
        os.unlink(self.log)
        r = self.release(*self.ONE, '--allow-dirty')                        # its name says it, too
            # 이름에도 표시된다.
        self.expect(r, 0, r'not part of the release, because git does not know them: kw-rtos/lib/new.c')
        name, = os.listdir(os.path.join(self.tree, 'build', 'release'))
        self.assertRegex(name, r'^base-v7-kw\d+\.\d+\.\d+.*-dirty$')
        files = tree_of(os.path.join(self.tree, 'build', 'release', name))
        self.assertIn(b'two', files['base/app.bin'])
        self.assertTrue(json.loads(files['manifest.json'])['source']['dirty'])
        self.assertEqual([c['env']['KW_SOURCE_FLAGS'] for c in self.calls()], ['1', '1'])

    def test_changes_beside_the_tree_do_not_count(self):
        self.write('repo/other project/x', 'new')
        self.good(*self.ONE, '--skip-tests')

    def test_only_what_the_commit_holds_is_built(self):
        self.write('repo/kw-rtos/lib/text.c', 'two')
        self.commit(self.tree, 'second')
        self.write('repo/kw-rtos/build/left_over', '')
        _, files = self.good(*self.ONE, '--skip-tests')
        self.assertIn(b'two', files['base/app.bin'])
        for call in self.calls():
            self.assertFalse(call['source'].startswith(self.tree))

    def test_sources_that_are_in_no_commit(self):
        shutil.rmtree(self.path('repo/.git'))
        self.refused('is in no commit of a git repository', *self.ONE)
        git(self.top, 'init', '-q')                                         # inside another repository that does not hold them
            # 해당 파일을 관리하지 않는 다른 저장소 안에 있다.
        self.write('x', '')
        git(self.top, 'add', 'x')
        git(self.top, 'commit', '-q', '-m', 'x')
        self.refused('is in no commit of a git repository', *self.ONE)

    def test_planted_mistakes_of_a_build(self):
        for plant, args, text in (('length', (), r'not the same: base/app.bin differs from byte \d+ \(0x[0-9a-f]+\) on'),
                                  ('late', (), r'not the same: build/base[-\w]*/images/app/size.json differs from byte'),
                                  ('path', ('--once',), 'base/app.autoconf.h holds a path of this computer'),
                                  ('info', (), 'the image says version 8'),
                                  ('no_source', (), 'flags 0x4: not what is released'), ('fail', (), 'the build failed')):
            with self.subTest(plant):
                self.refused(text, *self.ONE, *args, plant=plant)

    def test_paths_in_text(self):
        home = os.path.join(self.top, 'home')
        self.refused('NOTES.md holds a path of this computer', *self.ONE, '--notes', self.write('notes', f'see {home}/x\n'))
        self.good(*self.ONE, '--skip-tests', '--notes', self.write('notes', f'{home}less\n'))

    def test_port_check(self):
        _, files = self.good(*self.ONE, '--skip-tests')
        self.assertEqual(json.loads(files['base/port-check.json'])['file'], 'kw-rtos/x')
        self.refused('ended with status 1', *self.ONE, '--skip-tests', plant='port')

    def test_once(self):
        manifest, _ = self.good(*self.ONE, '--once', '--skip-tests')
        self.assertEqual((manifest['checks']['reproducible'], manifest['checks']['host_tests'], len(self.calls())), (None, 'skipped', 1))

    def test_host_tests(self):
        for text in ('90% tests passed, 1 tests failed out of 10', 'nothing that ctest writes'):
            self.refused('the host tests failed', *self.ONE, tests=text)
        self.refused('the host tests failed', *self.ONE, RELEASE_TESTS_STATUS='2')      # a test that was not built, for example
            # 예를 들어 빌드하지 않은 테스트다.

    def test_existing_directory(self):
        self.write('out/x', 'mine')
        self.expect(self.release(*self.ONE, '-o', self.path('out')), 1, 'a release is never replaced')
        self.assertEqual(tree_of(self.path('out')), {'x': b'mine'})

    def test_family(self):
        manifest, files = self.good('--family', 'base', '--image', 'app', '--image-version', '7', '--allow-placeholder', '--skip-tests')
        self.assertEqual([(b['board'], b['chain'], b['placeholder']) for b in manifest['boards']], [
            ('base', ['base'], False), ('alike', ['base', 'alike'], False), ('other', ['base', 'alike', 'other'], True)])
        self.assertEqual([b['images'][0]['files']['img'] for b in manifest['boards']], ['base/app.img', 'base/app.img', 'other/app.img'])
        self.assertNotIn('alike/app.img', files)
        self.assertNotIn('KW_ALLOW_PLACEHOLDER=OFF', self.calls()[0]['args'])

    def test_application(self):
        """Its own repository; without --image everything that it has. Modules come along."""
        self.write('app/CMakeLists.txt', '')
        git(self.path('app'), 'init', '-q')
        self.refused('is in no commit', 'base', '--image-version', '7', before=('--app', self.path('app')))
        self.commit(self.path('app'), 'app subject')
        manifest, files = self.good('base', '--image-version', '7', '--skip-tests', before=('--app', self.path('app')))
        self.assertEqual([i['name'] for i in manifest['boards'][0]['images']], ['app', 'second'])
        self.assertEqual(manifest['boards'][0]['modules'], [{'name': 'plugin', 'file': 'base/modules/plugin.kwm', 'cpu_kind': 1}])
        self.assertEqual(manifest['command'], 'kw --app . release base --image-version 7 --skip-tests')
        self.assertEqual(manifest['more_sources']['app']['commit'], git(self.path('app'), 'rev-parse', 'HEAD').strip())
        self.assertIn('app subject', files['NOTES.md'].decode())
        self.assertNotIn('--target', self.calls()[0]['args'])
        self.assertTrue(self.calls()[0]['source'].endswith('/a/app'))

    def test_new_application(self):
        """What "kw new app" writes, in a repository of its own: that it was built before is no change of its sources."""
        app = self.path('fresh')
        self.expect(kw('new', 'app', 'fresh', '--dir', app, cwd=self.tree, env=environment(
            RELEASE_TOOLS=os.path.join(ROOT, 'tests', 'tools'), PYTHONDONTWRITEBYTECODE='1')), 0)
        git(app, 'init', '-q')
        self.commit(app, 'fresh')
        self.write('fresh/build/ref_m3/CMakeCache.txt', '')
        self.good('base', '--image-version', '7', '--skip-tests', before=('--app', app))

    def test_module(self):
        manifest, files = self.good(*self.ONE, '--image', 'plugin', '--skip-tests')
        self.assertEqual([m['name'] for m in manifest['boards'][0]['modules']], ['plugin'])
        self.assertEqual(files['base/modules/plugin.kwm'], b'KW module')
        self.refused('module plugin is for the firmware second', *self.ONE, '--image', 'plugin', plant='orphan')

    def test_notes_since_the_last_release(self):
        git(self.tree, 'tag', 'kw-rtos-1')
        self.write('repo/kw-rtos/lib/text.c', 'two')
        self.commit(self.tree, 'second subject')
        self.write('repo/elsewhere', '')
        self.commit(self.path('repo'), 'not of the tree')
        manifest, files = self.good(*self.ONE, '--skip-tests')
        self.assertEqual(files['NOTES.md'], b'Changes since kw-rtos-1:\n\n- second subject\n')
        self.assertRegex(manifest['source']['describe'], '^kw-rtos-1-2-g')

    def test_signature(self):
        _, plain = self.good(*self.ONE, '--skip-tests')
        command = f'{sys.executable} {self.hook} {{signed}} {{sig}} 72'
        manifest, files = self.good(*self.ONE, '--skip-tests', '--sign-cmd', command, '--sig-size', '72', out='signed-out')
        old, new = plain['base/app.img'], files['base/app.img']
        size = kwimg.Header(old).payload_size
        with open(self.path('signed'), 'rb') as f:
            signed = f.read()
        self.assertEqual(len(signed), 124 + size)
        self.assertEqual(signed, new[:124] + new[0x1000:0x1000 + size])
        self.assertEqual(new[0x1000:0x1000 + size], old[0x1000:0x1000 + size])
        at = 0x1000 + kwimg.padded(size)
        self.assertEqual(new[at:at + 72], bytes((7, 0, 68, 0)) + b'S' * 68)
        for field in kwimg.FIELDS:
            if field != 'sig_size':
                self.assertEqual(getattr(kwimg.Header(new), field), getattr(kwimg.Header(old), field), field)
        self.expect(self.run_tool('kwimg.py', 'verify', self.path('signed-out/base/app.img'), '--chip', '1', '--board', '2', '--bl1', '5'), 0)
        self.assertNotIn(self.top, json.dumps(manifest))
        self.refused('signature of 71 bytes, --sig-size says 72', *self.ONE, '--skip-tests', '--sign-cmd', command + ' short', '--sig-size', '72')
        self.refused('false ended with status 1', *self.ONE, '--skip-tests', '--sign-cmd', 'false {signed} {sig}', '--sig-size', '72')

    def test_dry(self):
        for before, more in (((), ('--dry',)), (('-n',), ())):
            r = self.release(*self.ONE, *more, '-o', self.path('out'), before=before)
            self.expect(r, 0, r'kwbuild.py --boards base .* --target check .*would write ')
        self.assertFalse(os.path.exists(self.path('out')))
        self.assertFalse(os.path.exists(self.log))


@unittest.skipUnless(shutil.which('git') and shutil.which('cmake') and shutil.which('arm-none-eabi-gcc'), 'needs git, cmake and arm-none-eabi-gcc')
class Real(ToolTest):
    def test_application_with_a_module(self):
        """Two real builds of an image for the Cortex-M3 are the same, and the files are those of this version and commit."""
        top = os.path.realpath(self.dir.name)
        tree, app = os.path.join(top, 'repo', 'kw-rtos'), os.path.join(top, 'app')
        shutil.copytree(ROOT, tree, ignore=lambda folder, names: [n for n in names if n in ('__pycache__', '.git') or n == 'build' and folder == ROOT])
        shutil.copytree(os.path.join(DATA, 'app_outside'), app)
        with open(os.path.join(app, 'CMakeLists.txt'), 'a', encoding='utf-8') as f:
            # `bare` lists its components: without diag it has no identity block
            # bare는 구성 요소를 직접 나열한다. diag가 없으면 식별 블록도 없다.
            f.write('kw_add_image(bare COMPONENTS kernel work fw arch arch_kernel arch_common soc board boot libc crc ${more} SOURCES main.c '
                    'CONFIG KW_CFG_FW=1)\n'
                    'kw_add_image(host COMPONENTS ${KW_FIRMWARE_COMPONENTS} SOURCES main.c CONFIG KW_CFG_MODULES=1 EXPORTS ALL)\n'
                    'kw_add_module(tick FIRMWARE host SOURCES tick.c KIND app STACK 256)\n')
        with open(os.path.join(app, 'tick.c'), 'w', encoding='utf-8') as f:
            f.write('int main(void)\n{\n    return 0;\n}\n')
        for folder in (os.path.dirname(tree), app):
            git(folder, 'init', '-q')
            self.assertEqual(git(folder, 'add', '-A') + git(folder, 'commit', '-q', '-m', 'x'), '')
        out = os.path.join(top, 'out')
        args = ('--app', app, 'release', 'ref_m3', '--image', 'host', '--image', 'bare', '--image', 'tick', '--image-version', '7', '--skip-tests', '-j', '2')
        self.expect(kw(*args, '-o', out, cwd=tree), 1, 'placeholder hardware')
        self.assertFalse(os.path.exists(out))
        self.expect(kw(*args, '-o', out, '--allow-placeholder', '--once', cwd=tree), 1, 'bare.img: holds no identity.* needs the component diag')
        with open(os.path.join(app, 'CMakeLists.txt'), encoding='utf-8') as f:
            text = f.read().replace('${more}', 'diag')
        with open(os.path.join(app, 'CMakeLists.txt'), 'w', encoding='utf-8') as f:
            f.write(text)
        git(app, 'commit', '-q', '-a', '-m', 'with an identity')
        self.expect(kw(*args, '-o', out, '--allow-placeholder', cwd=tree), 0, 'two builds are the same')
        files = tree_of(out)
        manifest = json.loads(files['manifest.json'])
        board, = manifest['boards']
        self.assertTrue(board['placeholder'])
        self.assertEqual([(i['name'], i['version']) for i in board['images']], [('bare', 7), ('host', 7)])
        self.assertIn('ref_m3/host-sdk.tar.gz', files)
        self.assertEqual([m['name'] for m in board['modules']], ['tick'])
        self.assertRegex(manifest['checks']['port_check']['ref_m3'], r'^DONE \d+, PLACEHOLDER \d+')
        self.assertEqual(files['ref_m3/modules/tick.kwm'][:2], b'KW')
        for image in board['images']:
            self.assertIn(bytes.fromhex(image['build_id']), files[image['files']['bin']])
        for name, data in files.items():
            self.assertNotIn(top.encode(), data, name)
        # The flag of a changed source gets into the image, though the copies that are built have no repository.
        # 빌드하는 사본에는 저장소가 없어도 소스가 바뀌었다는 플래그가 이미지에 들어간다.
        with open(os.path.join(app, 'main.c'), 'a', encoding='utf-8') as f:
            f.write('/* changed */\n')
        self.expect(kw(*args, '-o', out + '2', '--allow-placeholder', cwd=tree), 1, 'changes that are in no commit')
        self.expect(kw(*args, '-o', out + '2', '--allow-placeholder', '--allow-dirty', '--once', cwd=tree), 0, 'built once')
        images = [os.path.join(top, name, 'ref_m3', 'host.img') for name in ('out', 'out2')]
        clean, dirty = (ident.of_file(path).flags for path in images)
        self.assertEqual(dirty & ~clean, ident.DIRTY)
        self.expect(kw('version', images[1], cwd=tree), 0, 'dirty|changes')


if __name__ == '__main__':
    unittest.main()
