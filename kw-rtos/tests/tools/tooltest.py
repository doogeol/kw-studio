"""Shared by the tool tests: paths, a scratch directory, running a script."""
import contextlib
import io
import os
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SCRIPTS = os.path.join(ROOT, 'scripts')
sys.path.insert(0, SCRIPTS)


class ToolTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.dir.cleanup)

    def path(self, name):
        return os.path.join(self.dir.name, name)

    def write(self, name, text):
        os.makedirs(os.path.dirname(self.path(name)), exist_ok=True)
        with open(self.path(name), 'wb' if isinstance(text, bytes) else 'w') as f:
            f.write(text)
        return self.path(name)

    def run_tool(self, tool, *args, **kw):
        return subprocess.run([sys.executable, '-B', os.path.join(SCRIPTS, tool), *map(str, args)],
                              capture_output=True, text=True, **kw)

    def run_in_process(self, tool, *args):
        """main() of a tool in this process, for tests with many runs: an exception that leaves it fails the test."""
        with mock.patch.object(sys, 'argv', [tool.__name__, *map(str, args)]), \
                contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            return tool.main()

    def expect(self, r, status, text=''):
        self.assertEqual(r.returncode, status, r.stdout + r.stderr)
        self.assertNotIn('Traceback', r.stderr)
        if text:
            self.assertRegex(' '.join((r.stdout + r.stderr).split()), text)
