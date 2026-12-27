"""Crashes from end to end, on the image of tests/target/crash: a run ends for real, the chip resets, the next run tells what
its record says, and "kw crash" names the function and the line. A module that fails is unloaded while the firmware goes on.

Usage: test_crash.py crash.elf devicetree_generated.json crashing.kwm"""
import json
import os
import re
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
sys.path[:0] = [os.path.join(ROOT, 'scripts'), os.path.join(ROOT, 'tests', 'tools')]
import kwelf                                                                    # noqa: E402
from kwcli import crash, ident, link, mline, status                             # noqa: E402

STEPS = 4_000_000_000
PROMPT = b'kw> '
FAULT, FAULT_MODULE, FATAL, SUPERVISION, PANIC = 1, 2, 4, 5, 6
KILLED, ENOENT = -128, -11
HALT, UNLOAD, RESET = 0, 2, 3
POWER, SOFTWARE = 1, 4
ELF, DT, KWM = '', '', ''


class Crash(unittest.TestCase):
    def setUp(self):
        self.text, self.rest = b'', b''

    def machine(self, resets):
        """The image on a chip that may reset itself this often."""
        self.device = link.CommandLink([sys.executable, '-B', os.path.join(ROOT, 'scripts', 'kwemu'), ELF, '--dt', DT, '--cores', '1',
                                        '--steps', str(STEPS), '--warm-resets', str(resets)])
        self.addCleanup(self.device.close)
        self.until(PROMPT)

    def until(self, what):
        while what not in self.rest:
            got = self.device.read(120)
            self.assertTrue(got, (what, self.text[-600:]))
            self.text += got
            self.rest += got
        before, _, self.rest = self.rest.partition(what)
        return before

    def run_command(self, text):
        """What the command prints; the prompt has come back."""
        self.device.write(text.encode() + b'\r')
        self.until(b'\r\n')
        return self.until(PROMPT)

    def dies(self, text):
        """A command that ends the run: the next run says hello."""
        self.device.write(text.encode() + b'\r')
        self.until(b'\r\n')
        self.until(PROMPT)

    def sample(self):
        return status.parse(mline.lines(self.run_command('status')))

    def record(self):
        got = crash.Collector()
        for line in mline.lines(self.run_command('crash')):
            got.add(line)
        self.assertIsNotNone(got.data())
        return crash.Record(got.data())

    def decode(self, *options, state=0):
        """kw crash on everything that the console has said so far."""
        with tempfile.NamedTemporaryFile(suffix='.txt') as console:
            console.write(self.text)
            console.flush()
            child = subprocess.run([sys.executable, '-B', os.path.join(ROOT, 'scripts', 'kw'), 'crash', '--file', console.name, *options],
                                   capture_output=True, text=True, timeout=240)
        self.assertEqual(child.returncode, state, child.stderr)
        return child.stdout

    def quit(self):
        self.device.write(b'quit\r')
        while self.device.read(120) is not None:
            pass
        self.assertEqual(self.device.child.wait(60), 0)

    def reset_reason(self, s):
        return s['boot']['start'] >> 16 & 0xFF

    def test_fault(self):
        elf = kwelf.Elf(ELF)
        self.machine(1)
        self.assertEqual(self.run_command('crash'), b'')                         # power-on: no record
            # 전원을 켰을 때는 기록이 없다.
        s = self.sample()
        self.assertEqual((s['up']['crash_record'], s['up']['abnormal_starts'], self.reset_reason(s)), (0, 0, POWER))
        self.dies('undef')
        s = self.sample()
        self.assertEqual((s['up']['crash_record'], s['up']['crash_age'], s['up']['abnormal_starts'], self.reset_reason(s)), (1, 1, 1, SOFTWARE))
        r = self.record()
        self.assertEqual((r.cause, r.action, r.name, r.build_id), (FAULT, RESET, 'shell', ident.build_id(elf)[:8]))
        self.assertEqual(r.regs['pc'], elf.symbol('undefined_instruction') & ~1)
        self.assertGreaterEqual(len(r.stack), 32)
        got = json.loads(self.decode('--elf', ELF, '--json'))
        self.assertEqual((got['cause'], got['age']), (FAULT, 1))
        self.assertRegex(got['where'][0]['place'], r'^undefined_instruction at main\.c:\d+$')
        with open(os.path.join(ROOT, 'tests', 'target', 'crash', 'main.c'), encoding='utf-8') as f:
            line = f.read().splitlines()[int(got['where'][0]['place'].rpartition(':')[2]) - 1]
        self.assertIn('udf #5', line)
        self.assertIn('fails at main.c', ' '.join(w['place'] for w in got['callers']))
        self.assertIn('undefined_instruction at main.c', self.decode('--elf', ELF))
        self.assertIn('registers', self.decode(state=1))                        # no ELF file
            # ELF 파일이 없다.
        self.assertEqual(self.run_command('crash clear'), b'')
        self.assertEqual(self.sample()['up']['crash_record'], 0)
        self.quit()

    def test_other_ends(self):
        """Supervision, a panic and a fatal error of the kernel."""
        self.machine(3)
        for command, cause, code, name, aux in (('late', SUPERVISION, 0, 'pump', None), ('panic', PANIC, 0, 'no sensor', 0x55AA),
                                                ('twice', FATAL, 3, '', None)):
            self.device.write(command.encode() + b'\r')
            self.until(b'\r\n')
            if command == 'late':
                self.until(PROMPT)                      # the client has some time left
                                                        # 클라이언트에 시간이 좀 남아 있다.
            self.until(PROMPT)
            r = self.record()
            self.assertEqual((r.cause, r.code, r.name, r.action), (cause, code, name, RESET), command)
            if aux is not None:
                self.assertEqual(r.aux[0], aux)
            self.assertEqual(self.sample()['up']['abnormal_starts'], 1)
            place = json.loads(self.decode('--elf', ELF, '--json'))['where']
            if cause != SUPERVISION:
                self.assertRegex(place[0]['place'], {PANIC: 'cmd_panic at main', FATAL: r'\S+ at \S+'}[cause])
            self.run_command('healthy')
        self.quit()

    def test_again_and_again(self):
        """Starts that end badly one after the other: normal, safe, and in the end the chip stays as it is."""
        self.machine(6)
        levels = []
        for _ in range(6):
            levels.append(self.sample()['up']['recovery_level'])
            self.dies('undef')
        s = self.sample()['up']
        self.assertEqual((levels, s['recovery_level'], s['abnormal_starts']), ([0, 0, 0, 1, 1, 1], 2, 6))
        self.device.write(b'undef\r')
        self.until(b'\r\n')
        seen = self.device.read(5)                      # nothing: no seventh reset, which kwemu would report with an exit
                                                        # 아무 일도 없다. 일곱 번째 리셋이 있었다면 kwemu가 종료로 알렸을 것이다.
        self.assertEqual(seen, b'')

    def test_module(self):
        with open(KWM, 'rb') as f:
            module = f.read()
        self.machine(0)
        self.assertNotIn(b'error', self.run_command('mount'))
        numbers = lambda text: [x.numbers() for x in mline.lines(text) if x.type in 'YZ'][0]           # noqa: E731
        self.run_command('mem')
        free = numbers(self.run_command('left'))
        self.assertEqual((free[0], free[2]), (0, 0))
        for i in range(12):
            self.device.write(f'insmod {len(module)} 20 {i}\r'.encode())
            self.until(b'\r\n')
            self.until(b'\n')                           # "send ..."
                                                        # "send ..." 명령
            self.device.write(module)
            self.until(PROMPT)
            result, code = (x - (x >> 31 << 32) for x in numbers(self.run_command('wait crashing')))
            self.assertIn((result, code), ((0, KILLED), (ENOENT, 0)))           # ENOENT: it has gone before
                # ENOENT이면 이미 사라졌다.
            r = self.record()
            self.assertEqual((r.cause, r.action, r.name, r.flags & 0x20), (FAULT_MODULE, UNLOAD, 'crashing', 0x20 * (i > 0)))
            for _ in range(20):                         # the unload is the work of another thread
                                                        # 언로드는 다른 스레드가 담당한다.
                left = numbers(self.run_command('left'))
                if left[0] == 0:
                    break
            self.assertEqual(left, free, 'module, memory or file left behind')
            s = self.sample()
            self.assertEqual((s['sup'], s['up']['abnormal_starts'], s['up']['crash_age']), ([], 0, 0))
        queue, = (t for t in s['thr'] if t['name'] == 'sysworkq')
        used = queue['stack_size'] - queue['stack_unused']
        print(f'system work queue: {used} of {queue["stack_size"]} bytes used')
        self.assertLess(used, queue['stack_size'])
        self.quit()


if __name__ == '__main__':
    ELF, DT, KWM = sys.argv[1:4]
    unittest.main(argv=[sys.argv[0], *sys.argv[4:]])
