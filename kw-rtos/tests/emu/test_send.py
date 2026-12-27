"""kw send (scripts/kwcli/xfer.py) to the command take of real firmware on the simulator: image diag_shell of tests/target/diag.

Usage: test_send.py diag_shell.elf devicetree_generated.json"""
import os
import random
import shlex
import subprocess
import sys
import tempfile
import unittest
import zlib

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'scripts'))
from kwcli.run import end_group                                                 # noqa: E402

STEPS = 2_000_000_000                                   # a limit only: the end of the link ends the program
                                                        # 상한일 뿐이다. 링크가 끝나면 프로그램도 끝난다.
ELF, DT = '', ''


class Send(unittest.TestCase):
    def send(self, size, *command):
        """(exit status, output, messages, CRC-32 of the file)"""
        data = random.Random(size).randbytes(size)
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, 'file')
            with open(path, 'wb') as f:
                f.write(data)
            device = shlex.join([sys.executable, '-B', os.path.join(ROOT, 'scripts', 'kwemu'), ELF, '--dt', DT, '--steps', str(STEPS)])
            child = subprocess.Popen([sys.executable, '-B', os.path.join(ROOT, 'scripts', 'kw'), 'send', '--cmd', device, path, '--', *command],
                                     stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, start_new_session=True)
            try:
                out, err = child.communicate(timeout=500)
            finally:
                end_group(child)
        return child.returncode, out, err, zlib.crc32(data)

    def test_file(self):
        status, out, err, crc = self.send(3000, 'take', '3000')
        self.assertEqual(status, 0, (out, err))
        self.assertIn(f'3000 bytes, crc {crc:08x}\n', out)

    def test_wrong_size(self):
        status, out, err, _ = self.send(200, 'take', '100')
        self.assertEqual(status, 1, (out, err))
        self.assertIn('the command took 100 bytes, the file has 200', err)


if __name__ == '__main__':
    ELF, DT = map(os.path.abspath, sys.argv[1:3])
    unittest.main(argv=sys.argv[:1])
