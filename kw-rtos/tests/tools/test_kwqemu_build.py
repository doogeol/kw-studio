#!/usr/bin/env python3
"""QEMU source selection and local edits, without a network connection or a QEMU build."""
import os
from pathlib import Path
import shutil
import subprocess
import unittest
from unittest import mock

from tooltest import ToolTest
import kwqemu_build as qemu


class QemuBuild(ToolTest):
    def setUp(self):
        super().setUp()
        self.top = Path(self.dir.name)

    @unittest.skipUnless(shutil.which('git'), 'needs git')
    def test_pinned_checkout_and_reuse(self):
        repo = self.top / 'upstream'
        repo.mkdir()

        def git(*args):
            subprocess.run(['git', '-c', 'user.email=test@example.invalid', '-c', 'user.name=Test',
                            '-c', 'commit.gpgsign=false', *args], cwd=repo, check=True)

        git('init', '-q')
        (repo / 'VERSION').write_text(qemu.VERSION)
        git('add', 'VERSION')
        git('commit', '-qm', 'fixture')
        git('tag', 'v' + qemu.VERSION)
        with mock.patch.object(qemu, 'URL', repo.as_uri()):
            with self.assertRaisesRegex(ValueError, 'expected Git commit'):
                qemu.prepare_source(self.top, None)
            self.assertFalse((self.top / 'src' / qemu.NAME).exists())
            with mock.patch.object(qemu, 'REVISION', qemu.revision(repo)):
                tree = qemu.prepare_source(self.top, None)
                repo.rename(self.top / 'offline')
                (tree / 'local.c').write_text('local edit')
                self.assertEqual(qemu.prepare_source(self.top, None), tree)
                self.assertEqual((tree / 'local.c').read_text(), 'local edit')
            with self.assertRaisesRegex(ValueError, 'expected Git commit'):
                qemu.prepare_source(self.top, None)

    def test_bad_archive(self):
        archive = Path(self.write('bad.tar.xz', 'wrong'))
        with self.assertRaisesRegex(ValueError, 'SHA-256'):
            qemu.prepare_source(self.top, archive)
        self.assertFalse((self.top / 'src' / qemu.NAME).exists())

    @unittest.skipUnless(shutil.which('patch'), 'needs patch')
    def test_edit_machine_and_change_registration(self):
        source = self.top / 'src'
        self.write('src/registration', 'old\n')
        machine = Path(self.write('custom/files/hw/arm/board.c', 'first'))
        patch = Path(self.write('custom/register.patch', '--- a/registration\n+++ b/registration\n@@ -1 +1 @@\n-old\n+new\n'))
        with mock.patch.multiple(qemu, CUSTOM=patch.parent, PATCH=patch):
            qemu.customize(source)
            self.assertEqual((source / 'registration').read_text(), 'new\n')
            machine.write_text('edited')
            qemu.customize(source)
            self.assertEqual((source / 'hw/arm/board.c').read_text(), 'edited')
            patch.write_text(patch.read_text().replace('+new', '+another'))
            qemu.customize(source)
            self.assertEqual((source / 'registration').read_text(), 'another\n')
            self.write('custom/files/registration', 'collision')
            with self.assertRaises(FileExistsError):
                qemu.customize(source)
            self.assertEqual((source / 'registration').read_text(), 'another\n')

    def test_explicit_binary_must_have_the_machine(self):
        with mock.patch.dict(os.environ, KW_QEMU_SMP='custom'), mock.patch.object(qemu, 'build') as build, \
                mock.patch.object(subprocess, 'check_output', return_value='kw-emu-m3 16 cores\n  ipi-ack=<bool>\n  ipi-packet=<bool>\n') as machines:
            self.assertEqual(qemu.resolve(self.top), 'custom')
            machines.return_value = 'kw-emu-m3-other\n'
            with self.assertRaises(SystemExit) as end:
                qemu.resolve(self.top)
            self.assertEqual(end.exception.code, 1)
            build.assert_not_called()

    def test_required_features_depend_on_image(self):
        def check(props, **kw):
            with mock.patch.object(subprocess, 'check_output', side_effect=['kw-emu-m3 16 cores\n', props]) as run:
                self.assertEqual(qemu.check_machine('custom', **kw), 'custom')
                run.assert_called_with(['custom', '-M', 'kw-emu-m3,help'], text=True, timeout=60)
        legacy = '  ipi-ack=<bool>\n'
        packet = legacy + '  ipi-packet=<bool> - mailbox\n'
        check(legacy, packet=False)
        with self.assertRaisesRegex(ValueError, 'ipi-packet'):
            check(legacy + '  fake-ipi-packet=<bool>\n')
        check(packet)
        with self.assertRaisesRegex(ValueError, 'frame-irq'):
            check(packet, frame=True)
        frame = packet + '  frame-irq=<bool>\n'
        check(frame, frame=True)
        with self.assertRaisesRegex(ValueError, 'vblank'):
            check(frame, vblank=True)
        check(frame + '  vblank=<bool>\n', vblank=True)

    def test_older_launcher_leaves_interpreter_discovery_to_qemu(self):
        source = self.top / 'source'
        script = Path(self.write('source/configure', '#!/bin/sh\nfor arg do echo "$arg"; done\n'))
        script.chmod(0o755)
        with mock.patch.dict(os.environ, PYTHON=''), mock.patch.object(qemu.sys, 'version_info', (3, 11)):
            qemu.configure(self.top, source, self.top / 'install')
        self.assertNotIn('--python=', (self.top / 'kw-configure.log').read_text())
        with mock.patch.dict(os.environ, PYTHON='/opt/custom/python3'), mock.patch.object(qemu.sys, 'version_info', (3, 11)):
            qemu.configure(self.top, source, self.top / 'install')
        self.assertIn('--python=/opt/custom/python3', (self.top / 'kw-configure.log').read_text())

    def test_venv_failure_keeps_the_subprocess_detail(self):
        source = self.top / 'source'
        script = Path(self.write('source/configure', '#!/bin/sh\necho "ensurepip failed" >&2\necho "VENV creation subprocess failed." >&2\nexit 1\n'))
        script.chmod(0o755)
        with mock.patch.dict(os.environ, PYTHON='python3'), self.assertRaisesRegex(ValueError, 'mkvenv.py'):
            qemu.configure(self.top, source, self.top / 'install')
        self.assertIn('ensurepip failed', (self.top / 'kw-configure.log').read_text())

    def test_automatic_build_honors_parallel_limit(self):
        with mock.patch.dict(os.environ, KW_QEMU_SMP='', CMAKE_BUILD_PARALLEL_LEVEL='2'), \
                mock.patch.object(qemu, 'JOBS', 9), mock.patch.object(qemu, 'build') as build:
            for limit, count in [('2', 2), ('1', 1), ('12', 9), ('', 9)]:
                os.environ['CMAKE_BUILD_PARALLEL_LEVEL'] = limit
                qemu.resolve(self.top)
                self.assertEqual(build.call_args[0][1], count, limit)
            os.environ['CMAKE_BUILD_PARALLEL_LEVEL'] = '2'
            qemu.resolve(self.top, jobs=1)
            self.assertEqual(build.call_args[0][1], 1)

    def test_zero_limit_cannot_enable_unlimited_ninja_jobs(self):
        with mock.patch.dict(os.environ, KW_QEMU_SMP='', CMAKE_BUILD_PARALLEL_LEVEL='0'), \
                mock.patch.object(qemu, 'build') as build, mock.patch('sys.stderr'), self.assertRaises(SystemExit):
            qemu.resolve(self.top)
        build.assert_not_called()

    def test_single_core_uses_local_build_or_system(self):
        with mock.patch.object(shutil, 'which', return_value='system') as which, \
                mock.patch.object(qemu, 'build', return_value='local'):
            self.assertEqual(qemu.resolve(self.top, smp=False), 'system')
            which.return_value = None
            self.assertEqual(qemu.resolve(self.top, smp=False), 'local')
            self.write('build/qemu-system-arm', '')
            which.return_value = 'system'
            self.assertEqual(qemu.resolve(self.top, smp=False), 'local')


if __name__ == '__main__':
    unittest.main()
