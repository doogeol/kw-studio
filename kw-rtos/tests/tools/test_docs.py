#!/usr/bin/env python3
"""The guides that a person follows: the blocks of doc/porting/GUIDE.md and doc/ops/OPERATING.md with the mark "walk" are run as they are printed, and the tables of the runbook are those
the tools decode with."""
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import unittest

from kwtree import environment, kw
from tooltest import ROOT, SCRIPTS, ToolTest

sys.path.insert(0, SCRIPTS)
from kwcli import commands, doc, port, run, tables                             # noqa: E402

GUIDE = os.path.join('doc', 'porting', 'GUIDE.md')
OPERATING = os.path.join('doc', 'ops', 'OPERATING.md')
RUNBOOK = os.path.join('doc', 'ops', 'RUNBOOK.md')
STEP = re.compile(r'^<!-- walk(?: status=(\d+))? -->\n```sh\n(.*?)^```\n(?:\n```text\n(.*?)^```\n)?', re.M | re.S)


LIMIT = 3000                    # seconds of one step on a busy machine
                                # 바쁜 머신에서 한 단계에 허용하는 시간(초)


def shell(script, cwd, env):
    """(exit status, output with the error output) of a script; at the time limit all its processes are ended."""
    with subprocess.Popen(['sh', '-e', '-c', script], cwd=cwd, env=env, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, text=True, start_new_session=True) as child:
        try:
            out, _ = child.communicate(timeout=LIMIT)
        except BaseException:
            os.killpg(child.pid, signal.SIGKILL)
            raise
    return child.returncode, out


def text_of(name):
    with open(os.path.join(ROOT, name), encoding='utf-8') as f:
        return f.read()


class Runbook(ToolTest):
    def tree(self, runbook):
        """A tree that holds what the tables are made from."""
        shutil.copytree(os.path.join(ROOT, 'include'), self.path('include'))
        self.write('doc/ops/RUNBOOK.md', runbook)
        return run.Context(self.dir.name)

    def made(self, runbook):
        doc.runbook_md(self.tree(runbook), self.path('new.md'))
        with open(self.path('new.md'), encoding='utf-8') as f:
            return f.read()

    def test_committed(self):
        doc.runbook_md(run.Context(ROOT), self.path('new.md'))
        with open(self.path('new.md'), encoding='utf-8') as f:
            self.assertEqual(f.read(), text_of(RUNBOOK), 'write it anew: kw doc')

    def test_a_changed_row_comes_back(self):
        good = text_of(RUNBOOK)
        bad = good.replace('image for another chip or board', 'image for another planet')
        self.assertNotEqual(bad, good)
        self.assertEqual(self.made(bad), good)

    def test_a_lost_table(self):
        for old, new in (('<!-- kw doc: table reject -->', ''), ('table crash -->', 'table crush -->')):
            with self.assertRaises(run.Stop) as e:
                doc.runbook_md(run.Context(self.tree(text_of(RUNBOOK).replace(old, new)).root), self.path('new.md'))
            self.assertIn('needs each table once', str(e.exception))
            shutil.rmtree(self.path('include'))

    def test_every_code_is_there(self):
        for table in doc.RUNBOOK_TABLES:
            shown = doc.table_md(ROOT, table)
            rows = tables.read(ROOT, table)
            self.assertEqual(shown.count('\n'), len(rows) + 2, table)
            for number, (name, meaning) in rows.items():
                self.assertIn(name if table == 'reject' else f'| {number} | `{name}` |', shown)
                self.assertNotIn('\n', meaning)
                self.assertNotIn('/*', meaning)


class Evidence(ToolTest):
    """kw port report for a board outside the tree."""

    def test_root_and_relative_path(self):
        self.write('root/boards/far_m3/board.cmake', 'set(KW_BOARD_BASE emu_m3)\nset(KW_BOARD_BOOT_BOARD_ID 0x0077)\n')
        shutil.copytree(os.path.join(ROOT, port.EVIDENCE, 'emu_m3'), self.path(os.path.join('root', port.EVIDENCE, 'far_m3')))
        os.mkdir(self.path('here'))
        r = kw('--root', self.path('root'), 'port', 'report', '-o', '../status.md', cwd=self.path('here'))
        self.assertNotIn('Traceback', r.stderr)
        self.assertEqual(r.returncode, 1, r.stderr)                             # the logs are of emu_m3
            # emu_m3의 로그다.
        self.assertIn('it is a log of emu_m3, not of far_m3', r.stderr)
        with open(self.path('status.md'), encoding='utf-8') as f:
            row = next(line for line in f if line.startswith('| far_m3 '))
        self.assertNotIn('no port-check.json', row)
        self.assertIn('boot.entry did not run', row)


class Links(unittest.TestCase):
    def test_every_command_has_its_handler(self):
        """The document of the commands calls nothing "not built yet" that is in the tree, and nothing is missing any more."""
        self.assertNotIn(commands.NOT_BUILT.strip(), text_of('doc/COMMANDS.md').split('| Command | |', 1)[1])


@unittest.skipUnless(shutil.which('cmake') and shutil.which('make') and shutil.which('arm-none-eabi-gcc'), 'needs cmake, make and arm-none-eabi-gcc')
class Walk(ToolTest):
    """A reader who types what the guides say gets what they promise."""

    def test_a_derived_board(self):
        said = self.walk(GUIDE, 8)
        self.assertRegex(said, r'(?m)^\| acme_dev \| emu_m3 \| .* \| cortex-m3 \| 4 \|')
        self.assertRegex(said, r'acme_dev: \d+ DONE, 0 MISSING, 0 PLACEHOLDER')

    def test_operating(self):
        self.walk(OPERATING, 6)

    def walk(self, document, least):
        """Does every step in a copy of the tree. Returns everything that was printed."""
        steps = STEP.findall(text_of(document))
        self.assertEqual(len(steps), text_of(document).count('<!-- walk'), 'a step without a block')
        self.assertGreater(len(steps), least)
        with tempfile.TemporaryDirectory(prefix='kw-walk-') as scratch:
            src = os.path.join(os.path.realpath(scratch), 'kw-rtos')
            shutil.copytree(ROOT, src, ignore=lambda folder, names: [
                n for n in names if n in ('__pycache__', '.git') or n == 'build' and folder == ROOT])
            # The guide shows the names of Unix Makefiles, so the build must not find Ninja.
            # 안내서에 Unix Makefiles의 이름을 보여 주므로 빌드에서 Ninja를 찾으면 안 된다.
            tools = os.path.join(os.path.realpath(scratch), 'bin')
            os.mkdir(tools)
            for tool in ('cmake', 'make', 'python3', 'git'):
                if shutil.which(tool):
                    os.symlink(shutil.which(tool), os.path.join(tools, tool))
            hidden = os.pathsep.join([tools] + [d for d in os.environ['PATH'].split(os.pathsep) if not os.path.exists(os.path.join(d, 'ninja'))])
            env = environment(CMAKE_BUILD_PARALLEL_LEVEL='2', PATH=hidden)
            before = self.files(src)
            said = []
            for status, script, shown in steps:
                code, out = shell(script, src, env)
                self.assertEqual(code, int(status or 0), (script, out[-3000:]))
                self.assertNotIn('Traceback', out)
                said.append(out)
                for line in shown.splitlines():                                 # a path may be longer than the printed one
                    # 실제 경로가 출력된 것보다 길 수 있다.
                    for part in re.split(r'\s{2,}', line.strip()):
                        self.assertIn(part, said[-1], script)
            self.assertEqual(self.files(src), before, 'the walk changed the tree')
        return '\n'.join(said)

    @staticmethod
    def files(top):
        found = {}
        for folder, dirs, names in os.walk(top):
            dirs[:] = [d for d in dirs if d != '__pycache__' and not (d == 'build' and folder == top)]
            for n in names:
                s = os.stat(os.path.join(folder, n))
                found[os.path.relpath(os.path.join(folder, n), top)] = (s.st_size, s.st_mtime_ns)
        return found


if __name__ == '__main__':
    unittest.main()
