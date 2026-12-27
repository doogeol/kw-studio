"""The built-in runner, python3 scripts/kwemu, with the image diag_shell (tests/target/diag): console in both directions,
command line, exit statuses, resets.

Usage: test_runner.py diag_shell.elf devicetree_generated.json"""
import os
import subprocess
import sys
import unittest
import zlib

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
sys.path[:0] = [os.path.join(ROOT, 'scripts'), os.path.join(ROOT, 'tests', 'tools')]
from kwcli import link, mline                                                   # noqa: E402
from kwcli.run import end_group                                                 # noqa: E402

STEPS = 400_000_000                                     # 4 s of the chip, most of them asleep
                                                        # 칩에서 4초이며 대부분 잠들어 있다.
ELF, DT = '', ''


def command(*options):
    return [sys.executable, '-B', os.path.join(ROOT, 'scripts', 'kwemu'), ELF, '--dt', DT, *map(str, options)]


class Runner(unittest.TestCase):
    def run_it(self, text, *options, status=0, steps=STEPS):
        """Runs the image with this input, which then ends; checks the exit status. (output, messages)"""
        child = subprocess.Popen(command('--steps', steps, *options), stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                 stderr=subprocess.PIPE, start_new_session=True)
        try:
            out, err = child.communicate(text, timeout=240)
        finally:
            end_group(child)
        self.assertEqual(child.returncode, status, (out[-300:], err[-600:]))
        return out, err.decode()

    def starts(self, out):
        return [[x.number(0), x.number(1)] for x in mline.lines(out) if x.type == 'Z']

    def test_exit_code(self):
        out, err = self.run_it(b'echo one  two\rquit 7\r', status=7)
        self.assertIn(b'\r\none two\r\nkw> ', out)
        self.assertEqual(err, '')
        self.run_it(b'quit 0\r')
        self.run_it(b'quit 256\r', status=1)            # not 0, whatever fits into a status
                                                        # 상태 코드에 들어가는 값 중 0 이외의 값

    def test_first_start(self):
        out, _ = self.run_it(b'starts\rquit 0\r')
        line, = mline.lines(out)
        self.assertEqual((line.type, line.fields), ('Z', ['1', '1', mline.Text('one\ntwo')]))   # power-on
            # 전원 켜기

    def test_ends(self):
        for text, options, status, message in ((b'', (), 124, 'stopped after 3000000 steps'),
                                               (b'reset\r', (), 125, r'reset number 1 .*--warm-resets 1'),
                                               (b'reset\r', ('--warm-resets', 1), 124, 'stopped after')):
            with self.subTest(text=text, options=options):
                _, err = self.run_it(text, *options, status=status, steps=3_000_000 if not text else 30_000_000)
                self.assertRegex(err, message)

    def test_warm_reset(self):
        """RAM stays, the block says why the start happened, and input that nobody has read yet is still there."""
        child = subprocess.Popen(command('--steps', STEPS, '--warm-resets', 2), stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                 start_new_session=True)
        try:
            seen = b''
            for text in (b'starts\rreset\r', b'starts\rreset\r', b'starts\rquit 5\r'):
                child.stdin.write(text)
                child.stdin.flush()
                want = seen.count(b'$KZ') + 1
                while seen.count(b'$KZ') < want:
                    data = os.read(child.stdout.fileno(), 4096)
                    self.assertTrue(data, seen)
                    seen += data
            self.assertEqual(child.wait(120), 5)
        finally:
            end_group(child)
            child.stdin.close()
            child.stdout.close()
        self.assertEqual(self.starts(seen), [[1, 1], [2, 4], [3, 4]])

    def test_options(self):
        out, _ = self.run_it(b'starts\rcores\rquit 0\r', '--no-bootinfo', '--cores', 1)
        self.assertEqual(self.starts(out), [[1, 0xFF]])
        self.run_it(b'quit 3\r', '--fill', '0', '--chip-id', '0x4B01', status=3)
        for wrong in (('--fill', '256'), ('--chip-id', '0x10000'), ('--cores', '-1')):
            child = subprocess.run(command(*wrong), stdin=subprocess.DEVNULL, capture_output=True, timeout=120)
            self.assertEqual(child.returncode, 2)

    def test_not_an_image(self):
        for elf, dt, message in ((DT, DT, 'not a 32-bit little-endian ELF file'), (ELF, ELF + '.missing', 'not the files of a build')):
            child = subprocess.run([sys.executable, '-B', os.path.join(ROOT, 'scripts', 'kwemu'), elf, '--dt', dt],
                                   stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=120)
            self.assertEqual((child.returncode, 'Traceback' in child.stderr), (125, False), child.stderr)
            self.assertIn(message, child.stderr)

    def test_reader_leaves(self):
        child = subprocess.Popen(command('--steps', STEPS), stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                 start_new_session=True)
        try:
            os.read(child.stdout.fileno(), 1)
            child.stdout.close()
            _, err = child.communicate(b'help\r' * 50, timeout=240)
        finally:
            end_group(child)
        self.assertEqual((child.returncode, err), (125, b'kwemu: nobody reads the output any more\n'))

    def test_link(self):
        """A dialogue through CommandLink, with every byte value towards the device: nothing is lost, and the clock of the
        firmware, whose shell gives a sender 3 seconds, waits for this side."""
        data = bytes(range(256)) * 5
        with link.CommandLink(command('--steps', 20 * STEPS)) as device:
            reader, text = mline.Reader(), b''

            def until(what):
                nonlocal text
                while what not in text:
                    got = device.read(60)
                    self.assertTrue(got, (what, text[-300:]))
                    text += got
                before, _, text = text.partition(what)
                return before + what

            until(b'kw> ')
            device.write(f'take {len(data)}\r'.encode())
            until(b'send 1280 bytes\r\n')
            device.write(data[:700])
            self.assertEqual(device.read(2), b'')       # below the 3 s, which last a fraction of it on an unpaced simulator
                                                        # 3초 미만이다. 속도 제한이 없는 시뮬레이터에서는 실제로 그보다 훨씬 짧다.
            device.write(data[700:])
            self.assertIn(b'1280 bytes, crc %08x' % zlib.crc32(data), until(b'kw> '))
            device.write(b'starts\r')
            items = reader.feed(until(b'\nkw> '))
            self.assertEqual([x.type for x in items if isinstance(x, mline.Line)], ['Z'])
            device.write(b'quit 0\r')
            while device.read(60) is not None:
                pass


if __name__ == '__main__':
    ELF, DT = sys.argv[1:3]
    unittest.main(argv=[sys.argv[0], *sys.argv[3:]])
